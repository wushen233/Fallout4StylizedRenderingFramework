#include "SubsurfaceScattering.h"
#include "Render/ExactDrawRuntimePreflight.h"

#include <DearModdingUI/Client.h>
#include <algorithm>
#include <cmath>
#include <span>

#include "Log.h"
#include "LogThrottle.h"
#include "Menu/Section.h"
#include "Menu/SettingsEdit.h"
#include "Render/Annotation.h"
#include "Render/CanonicalDepth.h"
#include "Render/ComputePasses.h"
#include "Render/FeatureShaderBindings.h"
#include "Render/FrameBindings.h"
#include "Render/FrameProfiler.h"
#include "Render/PrepassExtraTargets.h"
#include "Render/PrepassTechnique.h"
#include "Render/RenderExtents.h"
#include "Render/RenderHooks.h"
#include "Render/RendererContext.h"
#include "Render/ShaderSubclassHooks.h"
#include "Render/SharedData.h"
#include "Render/SubstrateSlots.h"
#include "Render/TemporalRenderer.h"
#include "SkinProfile.h"
#include "SubsurfaceScatteringKernel.h"
#include "Telemetry/Telemetry.h"
#include "Utils/CSUtil.h"

namespace cs::features
{
	namespace
	{
		auto* L = cs::log::Get("cs.feature.subsurfacescattering");
		using RT = RE::BSGraphics::RenderTargetID;
		using cs::render::ComputePasses;
		using cs::render::CreateComputeTexture;
		namespace sss = subsurface_scattering;

		// Burley and the vertical pass read the target they write.
		bool SupportsTypedUAV(ID3D11Device* a_device, DXGI_FORMAT a_format)
		{
			D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support{ a_format, 0 };
			constexpr UINT required = D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE;
			return a_device && SUCCEEDED(a_device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support))) &&
			       (support.OutFormatSupport2 & required) == required;
		}
	}

	SubsurfaceScattering* SubsurfaceScattering::GetSingleton()
	{
		static SubsurfaceScattering instance;
		return &instance;
	}

	void SubsurfaceScattering::Load()
	{
		const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
		wchar_t experiment[2]{};
		const bool optIn = GetEnvironmentVariableW(L"F4SRF_OG_SKIN_COVERAGE", experiment, 2) == 1 && experiment[0] == L'1';
		const bool runtimeSupported = version[0] == 1 && version[1] == 10 && version[2] == 163 && version[3] == 0;
		_skinExperiment = runtimeSupported && optIn;
		wchar_t eyePixel[2]{};
		const bool eyeRequested = GetEnvironmentVariableW(L"F4SRF_OG_EYE_PIXEL_PREVIEW", eyePixel, 2) == 1 && eyePixel[0] == L'1';
		_eyePixelExperiment = runtimeSupported && eyeRequested && !_skinExperiment;
		if (eyeRequested)
			L->info("MSS Eye pixel preview: enabled={} skin_conflict={} runtime_supported={} lighting_authorized=false", _eyePixelExperiment, _skinExperiment, runtimeSupported);
		wchar_t receiver[2]{};
		_skinReceiverOptIn = _skinExperiment &&
		                     GetEnvironmentVariableW(L"F4SRF_OG_SKIN_NPR", receiver, 2) == 1 && receiver[0] == L'1';
		if (!cs::engine::RegisterFeatureShaderBindings(*this, cs::engine::AttachPrepassExtraTargets)) {
			FailLoad("Subsurface Scattering shader contribution registration failed.");
			return;
		}
		_skinReceiverRegistered = _skinReceiverOptIn;
		if (_skinReceiverRegistered) {
			if (!engine::RegisterSkinLightingLifecycle())
				L->warn("Skin lighting lifecycle unavailable.");
		}
		L->info("Skin Coverage startup: runtime={} opt_in={} enabled={} requested_rt7={} producer_define_requested={} debug_views={} reason={}",
			version.string(), optIn, _skinExperiment, _skinExperiment ? "RG8_UNORM" : "R8_UNORM",
			_skinExperiment, GetDebugViews().size(), _skinExperiment ? "awaiting_prepass" : optIn ? "unsupported_runtime" :
																									"opt_in_absent");
		engine::PrepassExtraTarget profile{ .name = "SubsurfaceScattering/Profile",
			.rtvSlot = render::kSssProfileTargetSlot.first,
			.format = DXGI_FORMAT_R8_UNORM,
			.active = [this] { return CanRun(); } };
		if (_skinExperiment || _eyePixelExperiment) {
			profile.experimentalFormat = _eyePixelExperiment ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8_UNORM;
			profile.semanticEyePreview = _eyePixelExperiment;
			profile.coveragePreview = [this](auto* source, auto frame, auto generation) {
				PublishSkinCoverage(source, frame, generation);
			};
		}
		_profileTarget = engine::RegisterPrepassExtraTarget(*this, std::move(profile));
		if (!_profileTarget || !cs::engine::RegisterPrepassDrawClassifier(*this, cs::engine::PrepassLaneComponent::kW, &sss::IsHumanSkinDraw)) {
			FailLoad("Subsurface Scattering skin profile registration failed.");
			return;
		}
		if (!cs::engine::RegisterPreDeferredLightsImpl(*this, [] { GetSingleton()->ApplyNativeControls(); }) ||
			!cs::engine::RegisterPreDeferredComposite(*this, [] { GetSingleton()->OnPreDeferredComposite(); }) ||
			!cs::engine::RegisterPreSecondDeferredComposite(*this, [] { GetSingleton()->OnPreSecondDeferredComposite(); })) {
			FailLoad("Subsurface Scattering render hooks could not register.");
			return;
		}
		if (!cs::engine::RegisterPostLightingRenderPasses(*this, &OnLightingRenderPasses)) {
			FailLoad("Subsurface Scattering skin bounds hook could not register.");
			return;
		}
	}

	void SubsurfaceScattering::OnDataLoaded()
	{
		sss::ResolveBaseRaceKeywords();
	}

	bool SubsurfaceScattering::CompileShaders()
	{
		constexpr auto extract = L"Data\\Shaders\\SubsurfaceScattering\\DiffuseExtractionCS.hlsl";
		constexpr auto separable = L"Data\\Shaders\\SubsurfaceScattering\\SeparableSSSCS.hlsl";
		_prepare = cs::util::CompileComputeShader("SubsurfaceScattering/Prepare.CS", L"Data\\Shaders\\FO4\\SubsurfaceScattering\\PrepareCS.hlsl");
		_extract = cs::util::CompileComputeShader("SubsurfaceScattering/DiffuseExtraction.CS", extract);
		_extractBurley = cs::util::CompileComputeShader("SubsurfaceScattering/DiffuseExtractionBurley.CS", extract, { { "BURLEY", "" } });
		_horizontal = cs::util::CompileComputeShader("SubsurfaceScattering/HorizontalBlur.CS", separable, { { "HORIZONTAL", "" } });
		_vertical = cs::util::CompileComputeShader("SubsurfaceScattering/VerticalBlur.CS", separable);
		_burley = cs::util::CompileComputeShader("SubsurfaceScattering/Burley.CS", separable, { { "BURLEY", "" } });
		const bool ready = static_cast<bool>(_prepare) && static_cast<bool>(_extract) && static_cast<bool>(_extractBurley) && static_cast<bool>(_horizontal) && static_cast<bool>(_vertical) && static_cast<bool>(_burley);
		return ready;
	}

	void SubsurfaceScattering::OnD3D11Ready(IDXGIAdapter*, ID3D11Device* a_device)
	{
		if (!a_device)
			return;
		try {
			_constants = std::make_unique<cs::buffer::ConstantBuffer>(cs::buffer::ConstantBufferDesc<sss::Constants>());
			_consumer = std::make_unique<cs::buffer::ConstantBuffer>(cs::buffer::ConstantBufferDesc<ConsumerCB>());
			_consumerData.reset();
			_constants->SetName("SubsurfaceScattering/Constants.Buffer");
			_consumer->SetName("SubsurfaceScattering/Consumer.Buffer");
			_failed = !CompileShaders();
		} catch (const std::exception& e) {
			_failed = true;
			L->error("Subsurface Scattering initialization failed: {}", e.what());
		}
	}

	bool SubsurfaceScattering::EnsureResources(ID3D11Texture2D* a_target)
	{
		D3D11_TEXTURE2D_DESC target{};
		a_target->GetDesc(&target);
		if (_resourcesReady && target.Width == _textures.width && target.Height == _textures.height && target.Format == _textures.format)
			return true;
		_resourcesReady = false;
		if (!SupportsTypedUAV(cs::engine::GetDevice(), target.Format)) {
			_unsupported = true;
			L->error("Subsurface Scattering is unavailable: the device lacks typed UAV loads for DXGI format {}.", static_cast<int>(target.Format));
			return false;
		}
		try {
			Resources resources;
			resources.width = target.Width;
			resources.height = target.Height;
			resources.format = target.Format;
			resources.mask = CreateComputeTexture(target.Width, target.Height, DXGI_FORMAT_R8G8_UNORM, "SubsurfaceScattering/Mask");
			resources.normal = CreateComputeTexture(target.Width, target.Height, DXGI_FORMAT_R16G16_FLOAT, "SubsurfaceScattering/Normal");
			resources.albedo = CreateComputeTexture(target.Width, target.Height, DXGI_FORMAT_R16G16B16A16_FLOAT, "SubsurfaceScattering/Albedo");
			resources.diffuseNoAlbedo = CreateComputeTexture(target.Width, target.Height, target.Format, "SubsurfaceScattering/DiffuseNoAlbedo");
			resources.horizontal = CreateComputeTexture(target.Width, target.Height, target.Format, "SubsurfaceScattering/BlurHorizontalTemp");
			_textures = std::move(resources);
			_resourcesReady = true;
			return true;
		} catch (const std::exception& e) {
			_failed = true;
			L->error("Subsurface Scattering resource creation failed: {}", e.what());
			return false;
		}
	}

	void SubsurfaceScattering::UpdateKernels()
	{
		const auto& s = _settings;
		const std::array<float, 12> key{
			s.baseProfileStrength[0], s.baseProfileStrength[1], s.baseProfileStrength[2],
			s.baseProfileFalloff[0], s.baseProfileFalloff[1], s.baseProfileFalloff[2],
			s.humanProfileStrength[0], s.humanProfileStrength[1], s.humanProfileStrength[2],
			s.humanProfileFalloff[0], s.humanProfileFalloff[1], s.humanProfileFalloff[2]
		};
		if (_kernelsBuilt && key == _kernelKey)
			return;
		const std::span kernels{ _data.Kernels };
		sss::CalculateKernel(s.baseProfileStrength, s.baseProfileFalloff, kernels.first<sss::kKernelSamples>());
		sss::CalculateKernel(s.humanProfileStrength, s.humanProfileFalloff, kernels.last<sss::kKernelSamples>());
		_kernelKey = key;
		_kernelsBuilt = true;
	}

	void SubsurfaceScattering::UpdateConstants(const cs::engine::WorldCameraRecord& a_camera, const cs::render::PixelRect& a_rect)
	{
		const auto& s = _settings;
		UpdateKernels();
		// FO4: row-vector projections keep upstream's m[0][0] at _11.
		_data.SSSS_FOVY = std::atan(1.0f / a_camera.Projection._11) * 2.0f * (180.0f / 3.14159265359f);
		_data.BaseProfile = { s.baseProfileBlurRadius, s.baseProfileThickness, 0, 0 };
		_data.HumanProfile = { s.humanProfileBlurRadius, s.humanProfileThickness, 0, 0 };
		_data.BurleySamples = s.burleySamples;
		// Burley always removes and reapplies the full albedo.
		_data.ScatterMode = s.ssMode == sss::kSeparable ?
		                        static_cast<std::uint32_t>(std::clamp(s.scatterMode, static_cast<int>(sss::kPreScatter), static_cast<int>(sss::kPreAndPostScatter))) :
		                        static_cast<std::uint32_t>(sss::kPostScatter);
		_data.MeanFreePathBase = { s.meanFreePathBase[0], s.meanFreePathBase[1], s.meanFreePathBase[2], s.meanFreePathBase[3] };
		_data.MeanFreePathHuman = { s.meanFreePathHuman[0], s.meanFreePathHuman[1], s.meanFreePathHuman[2], s.meanFreePathHuman[3] };
		_data.DispatchOrigin = { a_rect.x0, a_rect.y0 };
		_constants->Update(_data);
	}

	void SubsurfaceScattering::ApplyNativeControls()
	{
		const auto controls = cs::engine::GetNativeSubsurfaceControls();
		if (!controls)
			return;
		// A feature that cannot dispatch must leave the native pipeline stock.
		if (!CanRun()) {
			RestoreNativeControls();
			return;
		}
		if (!_native)
			_native = NativeSnapshot{ controls->screenSpaceSubsurfaceScatteringEnabled, controls->characterLightEnabled,
				controls->characterLightParams.r, controls->characterLightParams.g };
		// FO4: the t15 hook needs the native flag, which adds a second composite pass.
		controls->screenSpaceSubsurfaceScatteringEnabled = SkinDrawnThisFrame();
		controls->characterLightEnabled = _settings.enableCharacterLighting;
		if (_settings.enableCharacterLighting) {
			// FO4: DFLight reads only the rim (x) and fill (y) character light lanes.
			controls->characterLightParams.r = _native->rim * _settings.characterLightingStrength;
			controls->characterLightParams.g = _native->fill * _settings.characterLightingStrength;
		}
		_nativeApplied = true;
	}

	void SubsurfaceScattering::RestoreNativeControls() noexcept
	{
		const auto controls = cs::engine::GetNativeSubsurfaceControls();
		if (controls && _native) {
			controls->screenSpaceSubsurfaceScatteringEnabled = _native->screenSpaceSubsurfaceScattering;
			controls->characterLightEnabled = _native->characterLight;
			controls->characterLightParams.r = _native->rim;
			controls->characterLightParams.g = _native->fill;
		}
		_native.reset();
		_nativeApplied = false;
	}

	void SubsurfaceScattering::UpdateConsumer(bool a_produced)
	{
		const ConsumerCB data{ a_produced, {} };
		if (_consumerData && _consumerData->Produced == data.Produced)
			return;
		_consumer->Update(data);
		_consumerData = data;
	}

	void SubsurfaceScattering::OnLightingRenderPasses(const cs::engine::LightingRenderPassesCall& a_call, const RE::BSShaderProperty::RenderPassArray* a_passes) noexcept
	{
		namespace pt = cs::engine::prepass_technique;
		auto* self = GetSingleton();
		const auto* accumulator = a_call.accumulator;
		if (!a_passes || !a_call.geometry || !accumulator || accumulator->renderMode != RE::BSShaderManager::etRenderMode::kDeferredGBuffer || !self->CanRun())
			return;
		static const auto prepassVtable = REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDFPrePassShader[0] }.address();
		// FO4: skin replays from command buffers; bound it from the pass list.
		bool skin = false;
		for (const auto* pass = a_passes->passList; pass && !skin; pass = pass->propertyNext)
			skin = pass->passEnum != UINT32_MAX && (pass->passEnum & (pt::kSkinTint | pt::kFace)) && pass->shader &&
			       *reinterpret_cast<const std::uintptr_t*>(pass->shader) == prepassVtable;
		if (!skin)
			return;
		self->_skinFrame.store(cs::engine::GetFrameCount(), std::memory_order_relaxed);
		// FO4: Prepare masks out first-person skin, so it never needs a dispatch.
		if (accumulator->firstPerson || !cs::engine::IsWorldAccumulator(accumulator))
			return;
		const auto index = self->_skinBoundCount.fetch_add(1, std::memory_order_relaxed);
		if (index < kMaxSkinBounds) {
			const auto& bound = a_call.geometry->worldBound;
			self->_skinBounds[index] = { { bound.center.x, bound.center.y, bound.center.z }, bound.fRadius };
		}
	}

	render::PixelRect SubsurfaceScattering::ResolveSkinRect()
	{
		// Overflow keeps counting, so a full buffer widens to the whole frame.
		const auto count = _skinBoundCount.exchange(0, std::memory_order_relaxed);
		if (!count)
			return {};
		const auto extent = cs::render::GetRenderResolution().render;
		const auto full = cs::render::PixelRect::Full(extent);
		const auto camera = cs::engine::GetCapturedWorldCameraRecord(cs::engine::GetFrameCount());
		if (!camera || !extent.IsValid() || count > kMaxSkinBounds)
			return full;
		// Separable taps reach 6 blur radii in world units past the skin.
		const float reach = _settings.ssMode == sss::kSeparable ? 6.0f * (std::max)(_settings.baseProfileBlurRadius, _settings.humanProfileBlurRadius) : 0.0f;
		cs::render::PixelRect rect;
		for (std::uint32_t i = 0; i < count; ++i) {
			const auto& bound = _skinBounds[i];
			const auto projected = cs::engine::ProjectSphereToPixelRect(*camera, bound.center, bound.radius + reach, extent);
			if (!projected)
				return full;
			rect.Union(*projected);
		}
		return rect;
	}

	void SubsurfaceScattering::OnPreDeferredComposite()
	{
		_produced = false;
		_skinRect = ResolveSkinRect();
		_skinRectPixels.store(_skinRect.Width() * _skinRect.Height(), std::memory_order_relaxed);
		auto* context = cs::engine::GetImmediateContext();
		if (!context || !_consumer)
			return;
		// Every frame starts on the stock blur; the dispatch opts out of it.
		UpdateConsumer(false);
		auto* cb = _consumer->CB();
		cs::engine::BindFrameConstantBuffers(context, cs::engine::ShaderStage::kPixel, cs::render::kSssConsumerSlot.first, 1, &cb);
	}

	void SubsurfaceScattering::OnPreSecondDeferredComposite()
	{
		auto* context = cs::engine::GetImmediateContext();
		if (!CanRun() || !context || !_consumer ||
			!_prepare || !_extract || !_extractBurley || !_horizontal || !_vertical || !_burley)
			return;
		// Upstream dispatches only on frames that drew skin.
		if (_skinRect.IsEmpty()) {
			_skippedFrames.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		const auto camera = cs::engine::GetCapturedWorldCameraRecord(cs::engine::GetFrameCount());
		auto* depth = cs::render::GetCanonicalSceneDepthSRV();
		// FO4: raw depth marks first-person pixels, which canonical depth cannot.
		auto* rawDepth = cs::engine::GetSceneDepthSRV();
		auto* normals = cs::engine::GetRenderTargetSRV(RT::kGBufferNormal);
		// FO4: GBufferAmbient carries the material class in its alpha.
		auto* material = cs::engine::GetRenderTargetSRV(RT::kGBufferAmbient);
		auto* albedo = cs::engine::GetRenderTargetSRV(RT::kGBufferAlbedoSpecular);
		auto* profile = _profileTarget ? cs::engine::GetPrepassExtraTargetSRV(*_profileTarget) : nullptr;
		auto* color = cs::engine::GetRenderTargetSRV(RT::kMainCopy);
		auto* colorUAV = cs::engine::GetRenderTargetUAV(RT::kMainCopy);
		auto* colorTexture = cs::engine::GetRenderTargetTexture(RT::kMainCopy);
		if (!camera || !depth || !rawDepth || !normals || !material || !albedo || !profile || !color || !colorUAV || !colorTexture ||
			!cs::render::IsSharedDataReady() || !EnsureResources(colorTexture))
			return;
		auto& t = _textures;
		const UINT width = _skinRect.Width();
		const UINT height = _skinRect.Height();
		try {
			UpdateConstants(*camera, _skinRect);
			// FO4: the main copy is the second composite's t10; blur it in place.
			cs::engine::ComputeOMScope scope(context, 8, 2, 6, 2);
			cs::render::ScopedComputeSharedDataBinding substrate(context);
			auto* sampler = cs::render::GetPointClampSampler();
			context->CSSetSamplers(0, 1, &sampler);
			auto* constants = _constants->CB();
			context->CSSetConstantBuffers(cs::render::kSssConstantsSlot.first, 1, &constants);
			ComputePasses pass(context);
			cs::render::annotation::ScopedEvent dispatch("SubsurfaceScattering::Dispatch", false);
			const bool separable = _settings.ssMode == sss::kSeparable;
			// Separable reads albedo off skin; Prepare writes it only under the mask.
			auto* scatterAlbedo = separable ? albedo : t.albedo->srv.get();
			const auto scatter = [&](ID3D11ComputeShader* a_shader, ID3D11ShaderResourceView* a_input,
									 ID3D11UnorderedAccessView* a_output, const char* a_name) {
				pass.Run(a_shader, { a_input, depth, t.mask->srv.get(), scatterAlbedo, t.normal->srv.get() },
					{ a_output }, width, height, 8, a_name);
			};
			// The passes below touch only the rect; the mask must read zero beyond it.
			constexpr float kClear[4]{};
			context->ClearUnorderedAccessViewFloat(t.mask->uav.get(), kClear);
			// Keeps the preview free of stale texels beyond the rect.
			if (SelectedPreview() == Preview::kDiffuse)
				context->ClearUnorderedAccessViewFloat(t.diffuseNoAlbedo->uav.get(), kClear);
			pass.Run(_prepare.get(), { normals, material, albedo, rawDepth, profile },
				{ t.mask->uav.get(), t.normal->uav.get(), t.albedo->uav.get() }, width, height, 8, "SubsurfaceScattering::Prepare");
			pass.Run(separable ? _extract.get() : _extractBurley.get(), { color, nullptr, separable ? nullptr : t.mask->srv.get(), scatterAlbedo },
				{ t.diffuseNoAlbedo->uav.get() }, width, height, 8, "SubsurfaceScattering::DiffuseExtraction");
			if (separable) {
				scatter(_horizontal.get(), t.diffuseNoAlbedo->srv.get(), t.horizontal->uav.get(), "SubsurfaceScattering::HorizontalBlur");
				scatter(_vertical.get(), t.horizontal->srv.get(), colorUAV, "SubsurfaceScattering::VerticalBlur");
			} else {
				scatter(_burley.get(), t.diffuseNoAlbedo->srv.get(), colorUAV, "SubsurfaceScattering::Burley");
			}
			_lastMode = static_cast<std::uint8_t>(_settings.ssMode);
		} catch (const std::exception& e) {
			CS_LOG_EVERY_MS(L, 2000, spdlog::level::err, "Subsurface Scattering dispatch failed: {}", e.what());
			return;
		}
		// UAV write unbound the main copy behind engine t10/t3 shadow state.
		cs::engine::ResubmitPixelShaderResource(color);
		// The second composite's proxy copy predates this write.
		cs::render::TemporalRenderer::GetSingleton()->InvalidateProxy(RT::kMainCopy);
		++_dispatches;
		_produced = true;
		UpdateConsumer(true);
	}

	bool SubsurfaceScattering::HasShaderDefine(engine::ShaderInjectionTarget a_target) const
	{
		return (_skinReceiverOptIn && (a_target == engine::ShaderInjectionTarget::kBsdfLight || a_target == engine::ShaderInjectionTarget::kBsdfComposite)) ||
		       subsurface_scattering_shader::kShaderDefines.HasShaderDefine(a_target);
	}

	engine::ShaderDefineOptions SubsurfaceScattering::GetShaderDefineOptions(engine::ShaderInjectionTarget a_target) const
	{
		if (_skinReceiverOptIn && a_target == engine::ShaderInjectionTarget::kBsdfLight)
			return { { "F4SRF_SKIN_RECEIVER_REQUEST", "1" } };
		if (_skinReceiverOptIn && a_target == engine::ShaderInjectionTarget::kBsdfComposite)
			return { { "F4SRF_SKIN_AMBIENT_REQUEST", "1" } };
		if (_skinExperiment && a_target == engine::ShaderInjectionTarget::kDeferredPrepass)
			return { { "F4SRF_SKIN_PRODUCER_ISOLATED", "1" } };
		if (_eyePixelExperiment && a_target == engine::ShaderInjectionTarget::kDeferredPrepass)
			return { { "F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE", "1" } };
		return {};
	}

	void SubsurfaceScattering::OnDebugViewSelected(std::uint32_t) noexcept
	{
		_skinCoverageSelected.store(SelectedPreview() == Preview::kSkinCoverage);
		_skinPublication.store(nullptr);
	}

	void SubsurfaceScattering::PublishSkinCoverage(ID3D11ShaderResourceView* a_source, std::uint32_t a_frame, std::uint64_t a_generation)
	{
		_skinPublication.store(nullptr);
		if (!_skinCoverageSelected.load()) {
			_skinPreview.reset();
			_skinPreviewDevice = nullptr;
			_skinPreviewShader = nullptr;
			return;
		}
		if (!a_source || !a_generation)
			return;
		auto* context = engine::GetImmediateContext();
		auto* device = engine::GetDevice();
		const auto active = render::GetRenderResolution().render;
		D3D11_SHADER_RESOURCE_VIEW_DESC sourceView{};
		a_source->GetDesc(&sourceView);
		winrt::com_ptr<ID3D11Resource> source;
		a_source->GetResource(source.put());
		const auto texture = source.try_as<ID3D11Texture2D>();
		const auto expectedFormat = _eyePixelExperiment ? DXGI_FORMAT_R8G8B8A8_UNORM : DXGI_FORMAT_R8G8_UNORM;
		if (!context || !device || !active.IsValid() || !texture ||
			sourceView.Format != expectedFormat || sourceView.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D)
			return;
		D3D11_TEXTURE2D_DESC desc{};
		texture->GetDesc(&desc);
		if (desc.Format != sourceView.Format || desc.SampleDesc.Count != 1 || active.width > desc.Width || active.height > desc.Height)
			return;
		winrt::com_ptr<ID3D11ComputeShader> shader;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
		winrt::com_ptr<ID3D11UnorderedAccessView> uav;
		context->CSGetShader(shader.put(), nullptr, nullptr);
		context->CSGetShaderResources(0, 1, srv.put());
		context->CSGetUnorderedAccessViews(0, 1, uav.put());
		if (shader || srv || uav)
			return;

		if (!_skinPreview || _skinPreviewDevice.get() != device || _skinPreviewExtent != active) {
			auto preview = std::make_shared<render::RgbaPreview>();
			const auto* previewName = _eyePixelExperiment ? "SubsurfaceScattering/RawEyePixel" : "SubsurfaceScattering/SkinCoverage";
			preview->Create(device, active.width, active.height, previewName);
			if (_eyePixelExperiment)
				_skinPreviewShader = util::RequireComputeShader(previewName, L"Data\\Shaders\\FO4\\FaceSDF\\CoverageDebugCS.hlsl");
			else
				_skinPreviewShader = util::RequireComputeShader(previewName, L"Data\\Shaders\\FO4\\FaceSDF\\CoverageDebugCS.hlsl", { { "F4SRF_SKIN_COVERAGE", "1" } });
			_skinPreview = std::move(preview);
			_skinPreviewDevice.copy_from(device);
			_skinPreviewExtent = active;
		}
		if (!_skinPreview->Convert(context, _skinPreviewShader.get(), a_source)) {
			CS_LOG_EVERY_MS(L, 2000, spdlog::level::warn, "Skin Coverage rejected: compute_bindings frame={} generation={}", a_frame, a_generation);
			return;
		}
		CS_LOG_EVERY_MS(L, 2000, spdlog::level::info, "Skin Coverage dispatched: frame={} generation={} active={}x{}",
			a_frame, a_generation, active.width, active.height);
		if (_skinCoverageSelected.load())
			_skinPublication.store(std::make_shared<Coverage>(Coverage{ _skinPreview, a_frame, a_generation }));
	}

	std::span<const FeatureDebugView> SubsurfaceScattering::GetDebugViews() const noexcept
	{
		static constexpr std::array views{
			FeatureDebugView{ .id = "mask", .label = "Skin mask", .kind = FeatureDebugViewKind::kTexturePreview, .textureProvider = [](const Feature& a_feature) {
								 return static_cast<const SubsurfaceScattering&>(a_feature).GetDebugTexture(Preview::kMask);
							 } },
			FeatureDebugView{ .id = "diffuse", .label = "Diffuse without albedo", .kind = FeatureDebugViewKind::kTexturePreview, .textureProvider = [](const Feature& a_feature) {
								 return static_cast<const SubsurfaceScattering&>(a_feature).GetDebugTexture(Preview::kDiffuse);
							 } },
			FeatureDebugView{ .id = "skin_coverage", .label = "Skin Coverage Debug (coverage only)", .kind = FeatureDebugViewKind::kTexturePreview, .textureProvider = [](const Feature& a_feature) {
								 return static_cast<const SubsurfaceScattering&>(a_feature).GetDebugTexture(Preview::kSkinCoverage);
							 },
				.sessionOnly = true }
		};
		static constexpr auto eyeViews = [] {
			auto result = views;
			result.back().id = "mss_eye_raw";
			result.back().label = "MSS Eye Raw RT7 B (not final ownership)";
			return result;
		}();
		if (_eyePixelExperiment)
			return eyeViews;
		return std::span<const FeatureDebugView>{ views }.first(_skinExperiment ? views.size() : views.size() - 1);
	}

	FeatureDebugTexture SubsurfaceScattering::GetDebugTexture(Preview a_view) const
	{
		if (a_view == Preview::kSkinCoverage) {
			const auto current = _skinPublication.load();
			const auto* unavailable = _eyePixelExperiment ? "No current RGBA8 Eye preview. Requires active Subsurface Scattering and observed producer binding." :
			                                                "No current RG8 Skin Coverage. Requires active Subsurface Scattering and a matching prepass.";
			if (SelectedPreview() != a_view || !current || !current->generation || current->frame != engine::GetFrameCount())
				return { .unavailableText = unavailable };
			auto result = current->preview->GetDebugTexture(unavailable);
			result.lifetime = current;
			return result;
		}
		FeatureDebugTexture result{ .unavailableText = "Buffer not allocated." };
		if (SelectedPreview() == a_view && _resourcesReady) {
			result.texture = (a_view == Preview::kMask ? _textures.mask : _textures.diffuseNoAlbedo)->srv.get();
			result.width = _textures.width;
			result.height = _textures.height;
		}
		return result;
	}

	void SubsurfaceScattering::CollectTelemetry(cs::telemetry::Sink& a_sink) const
	{
		a_sink.Field("resources_ready", _resourcesReady.load()).Field("resource_init_failed", _failed.load()).Field("typed_uav_unsupported", _unsupported.load()).Field("produced", _produced.load()).Field("dispatches", static_cast<std::int64_t>(_dispatches.load())).Field("skin_drawn", SkinDrawnThisFrame()).Field("world_skin_drawn", _skinRectPixels.load(std::memory_order_relaxed) != 0).Field("skin_rect_pixels", static_cast<std::int64_t>(_skinRectPixels.load(std::memory_order_relaxed))).Field("skipped_frames", static_cast<std::int64_t>(_skippedFrames.load(std::memory_order_relaxed))).Field("mode", _lastMode.load() == sss::kSeparable ? "separable" : "burley").Field("native_controls_applied", _nativeApplied.load()).Dimensions("working", _textures.width, _textures.height);
		cs::render::profiling::CollectPassTimings(a_sink, *this);
	}

	void SubsurfaceScattering::DrawSettings()
	{
		if (_eyePixelExperiment)
			dmui::ui::Text("%s", "MSS Eye raw RT7 preview only. Requires active SSS and an admitted Eye Color or Reflection draw. No final lighting authorization.");
		else if (!_skinExperiment)
			dmui::ui::Text("%s", "Skin Coverage requires OG 1.10.163 and F4SRF_OG_SKIN_COVERAGE=1 at startup.");
		else if (!CanRun())
			dmui::ui::Text("%s", "Skin Coverage requires active Subsurface Scattering.");
		if (_skinExperiment) {
			constexpr std::array modes{ "Native", "Neutral", "Soft NPR", "Hard NPR" };
			dmui::ui::Text("%s", "Experimental Skin NPR");
			const auto state = engine::GetSkinLightingDrawStatus();
			auto draft = state.request;
			auto selection = state.policy;
			bool preview = selection == engine::skin_lighting::SelectionPolicy::kFinalMaterialClassPreview;
			const bool previousPreview = preview;
			if (dmui::ui::Button(preview ? "Selection: Material Class 5 Preview" : "Selection: Strict Skin Marker"))
				preview = !preview;
			if (preview)
				dmui::ui::Text("%s", "Material Class 5 Preview may affect non-skin surfaces sharing the same material class.");
			auto before = draft;
			for (std::uint32_t i = 0; i < modes.size(); ++i) {
				if (i != 0)
					dmui::ui::SameLine();
				if (dmui::ui::Button(modes[i])) {
					draft.mode = i;
					if (i == 2 || i == 3) {
						const bool hard = i == 3;
						draft.ramp = hard ? std::array{ 0.50f, 0.01f, 1.35f, 0.05f } : std::array{ 0.40f, 0.20f, 1.0f, 0.10f };
						draft.lightTint = hard ? std::array{ 1.0f, 0.81f, 0.58f, 0.0f } : std::array{ 1.0f, 0.93f, 0.83f, 0.0f };
						draft.shadowTint = hard ? std::array{ 0.54f, 0.30f, 0.63f, 0.0f } : std::array{ 0.86f, 0.59f, 0.75f, 0.0f };
					}
				}
			}
			if (draft.mode >= 2) {
				constexpr std::array labels{ "Ramp Threshold", "Edge Softness (half-width)", "Direct Intensity", "Direct Ramp Floor" };
				constexpr std::array defaults{ 0.40f, 0.20f, 1.0f, 0.10f };
				for (std::size_t i = 0; i < labels.size(); ++i)
					ui::EditSetting({ labels[i], { .label = labels[i] } }, draft.ramp[i], defaults[i],
						settings::Range{ i == 1 ? 0.001f : 0.0f, i == 2 ? 4.0f : 1.0f });
				for (const bool lit : { true, false }) {
					auto& tint = lit ? draft.lightTint : draft.shadowTint;
					settings::Float3 rgb{ tint[0], tint[1], tint[2] };
					ui::EditSetting({ lit ? "skin-light-tint" : "skin-shadow-tint",
										{ .label = lit ? "Light Tint (linear RGB)" : "Shadow Tint (linear RGB)" } },
						rgb, settings::Float3{ 1.0f, 1.0f, 1.0f });
					std::ranges::copy(rgb, tint.begin());
				}
			}
			if (previousPreview != preview || before.mode != draft.mode || before.ramp != draft.ramp ||
				before.lightTint != draft.lightTint || before.shadowTint != draft.shadowTint)
				engine::SetSkinLightingRequest(draft, preview ?
														  engine::skin_lighting::SelectionPolicy::kFinalMaterialClassPreview :
														  engine::skin_lighting::SelectionPolicy::kStrictSkinMarker);
			const auto veto = CanRun() ? engine::GetSkinLightingVeto() : engine::SkinLightingVeto::kProducerUnavailable;
			const char* reason = veto == engine::SkinLightingVeto::kProducerUnavailable     ? "producer unavailable" :
			                     veto == engine::SkinLightingVeto::kDecalBoundaryUnverified ? "decal boundary unverified" :
			                                                                                  "writer coverage unverified";
			dmui::ui::Text("Requested: %s | Receiver contribution: %s", modes[draft.mode], _skinReceiverRegistered ? "registered" : "off");
			const auto submitted = engine::GetSkinLightingDrawStatus();
			dmui::ui::Text("Native TriShape flush: %s | Route returned: %s | COM: %s",
				submitted.nativeFlushObserved ? "observed" : "unobserved",
				submitted.nativeRouteReturned ? "observed" : "unobserved",
				engine::face_transport::exact_draw::IsCOMDrawObservationInstalled() ? "installed" : "unavailable");
			dmui::ui::Text("Skin publication: %s | Actual PS: %s | Scoped binding: %s | Effective: %s", reason,
				submitted.shaderObserved ? "observed" : "unobserved", submitted.scopeBound ? "observed" : "unobserved",
				modes[CanRun() ? submitted.effectiveMode : 0]);
			dmui::ui::Text("Last authorized preview: %s | Native scope: %s", modes[submitted.authorizedMode], submitted.nativeRouteReturned ? "returned" : "unobserved");
			dmui::ui::Text("%s", "Experimental Hair NPR");
			dmui::ui::Text("%s", "Material Class 1 Preview can affect other surfaces in the same class.");
			const auto hairBefore = engine::GetHairPreviewSettings();
			auto hair = hairBefore;
			ui::EditSetting({ "hair-preview", { .label = "Hair Preview Enabled" } }, hair.enabled, false);
			constexpr std::array hairModes{ "Hair Native", "Hair Neutral", "Hair Soft", "Hair Hard" };
			for (unsigned i = 0; i < hairModes.size(); ++i) {
				if (i)
					dmui::ui::SameLine();
				if (dmui::ui::Button(hairModes[i])) {
					hair.mode = i;
					if (i >= 2)
						hair.softness = i == 3 ? 0.01f : 0.15f;
				}
			}
			ui::EditSetting({ "hair-threshold", { .label = "Hair Ramp Threshold" } }, hair.threshold, 0.5f, settings::Range{ 0.0f, 1.0f });
			ui::EditSetting({ "hair-softness", { .label = "Hair Edge Softness" } }, hair.softness, 0.15f, settings::Range{ 0.001f, 1.0f });
			ui::EditSetting({ "hair-dark-tint", { .label = "Hair Dark Tint (linear RGB)" } }, hair.tint, settings::Float3{ 0.55f, 0.72f, 1.0f });
			ui::EditSetting({ "hair-legacy", { .label = "Legacy Hair Diffuse" } }, hair.legacy, true);
			ui::EditSetting({ "hair-chromatic", { .label = "Chromatic Diffuse" } }, hair.chromatic, false);
			ui::EditSetting({ "hair-scalar", { .label = "Independent Diffuse Response" } }, hair.scalar, false);
			ui::EditSetting({ "hair-specular", { .label = "Hair Specular Color" } }, hair.specular, false);
			ui::EditSetting({ "hair-influence", { .label = "Hair Color Influence" } }, hair.influence, 1.0f, settings::Range{ 0.0f, 1.0f });
			ui::EditSetting({ "hair-diffuseStrength", { .label = "Hair Shadow Response" } }, hair.diffuseStrength, 1.0f, settings::Range{ 0.0f, 4.0f });
			ui::EditSetting({ "hair-specularStrength", { .label = "Hair Specular Strength" } }, hair.specularStrength, 1.0f, settings::Range{ 0.0f, 4.0f });
			ui::EditSetting({ "hair-lightTint", { .label = "Hair Light Tint (linear RGB)" } }, hair.lightTint, settings::Float3{ 1, 1, 1 });
			ui::EditSetting({ "hair-specularTint", { .label = "Hair Specular Tint (linear RGB)" } }, hair.specularTint, settings::Float3{ 1, 1, 1 });
			ui::EditSetting({ "hair-specularWidth", { .label = "Hair Specular Width (independent of tint)" } }, hair.specularWidth, 1.0f, settings::Range{ 0.5f, 2.0f });
			ui::EditSetting({ "hair-separate-scalar", { .label = "Separate Scalar Ramp (V2)" } }, hair.separateScalar, false);
			if (hair.separateScalar) {
				ui::EditSetting({ "hair-scalar-threshold", { .label = "Scalar Threshold" } }, hair.scalarThreshold, 0.5f, settings::Range{ 0.0f, 1.0f });
				ui::EditSetting({ "hair-scalar-softness", { .label = "Scalar Transition Width" } }, hair.scalarSoftness, 0.15f, settings::Range{ 0.001f, 1.0f });
			}
			if (dmui::ui::Button("Reset Hair Preview"))
				hair = {};
			if (hair != hairBefore)
				engine::SetHairPreviewSettings(hair);

			const auto ambient = engine::GetSkinAmbientSettings();
			auto enabled = ambient.enabled;
			auto intensity = ambient.intensity;
			auto tint = ambient.tint;
			ui::EditSetting({ "skin-ambient-enabled", { .label = "Skin Ambient Class 5 Preview (requires SSGI)" } }, enabled, false);
			ui::EditSetting({ "skin-ambient-intensity", { .label = "Ambient Intensity" } }, intensity, 1.0f, settings::Range{ 0.0f, 2.0f });
			ui::EditSetting({ "skin-ambient-tint", { .label = "Ambient Tint (linear RGB)" } }, tint, settings::Float3{ 1, 1, 1 });
			if (enabled != ambient.enabled || intensity != ambient.intensity || tint != ambient.tint)
				engine::SetSkinAmbientSettings(enabled, intensity, tint);
			auto hairAmbientEnabled = ambient.hairEnabled;
			auto hairAmbientIntensity = ambient.hairIntensity;
			auto hairAmbientTint = ambient.hairTint;
			ui::EditSetting({ "hair-ambient-enabled", { .label = "Hair Ambient Class 1 Preview (requires SSGI)" } }, hairAmbientEnabled, false);
			ui::EditSetting({ "hair-ambient-intensity", { .label = "Hair Ambient Intensity" } }, hairAmbientIntensity, 1.0f, settings::Range{ 0.0f, 2.0f });
			ui::EditSetting({ "hair-ambient-tint", { .label = "Hair Ambient Tint (linear RGB)" } }, hairAmbientTint, settings::Float3{ 1, 1, 1 });
			if (hairAmbientEnabled != ambient.hairEnabled || hairAmbientIntensity != ambient.hairIntensity || hairAmbientTint != ambient.hairTint)
				engine::SetSkinAmbientSettings(hairAmbientEnabled, hairAmbientIntensity, hairAmbientTint, true);
			auto lut = ambient.lutEnabled;
			auto lutStrength = ambient.lutStrength;
			ui::EditSetting({ "hair-ambient-lut", { .label = "Hair Ambient Color LUT (Original Cool)" } }, lut, false);
			ui::EditSetting({ "hair-ambient-lut-strength", { .label = "Hair Ambient LUT Strength" } }, lutStrength, 1.0f, settings::Range{ 0.0f, 1.0f });
			if (lut != ambient.lutEnabled || lutStrength != ambient.lutStrength)
				engine::SetHairAmbientLutSettings(lut, lutStrength);
			dmui::ui::Text("Character Ambient CPU binding: %s", ambient.status);
		}

		if (render::IsCharacterMaterialColorSupported()) {
			dmui::ui::Text("%s", "Experimental Hair Material Color (non-blended Prepass)");
			const auto before = render::GetHairMaterialColorSettings();
			auto material = before;
			ui::EditSetting({ "hair-material-color", { .label = "Hair Material Color Preview" } }, material.enabled, false);
			ui::EditSetting({ "hair-material-brightness", { .label = "Base Color Brightness" } }, material.brightness, 1.0f, settings::Range{ 0.0f, 2.0f });
			ui::EditSetting({ "hair-material-saturation", { .label = "Base Color Saturation" } }, material.saturation, 1.0f, settings::Range{ 0.0f, 1.0f });
			ui::EditSetting({ "hair-material-tint", { .label = "Material Tint (linear RGB)" } }, material.tint, settings::Float3{ 1, 1, 1 });
			if (dmui::ui::Button("Reset Hair Material Color"))
				material = {};
			if (material != before)
				render::SetHairMaterialColorSettings(material);
		}

		if (render::IsCharacterMaterialColorSupported() && dmui::ui::Button("Reset All Hair NPR"))
			engine::ResetAllHairNprSettings();

		settings::SettingsEdit edit{ *this };
		const auto field = edit.Bind(_live);
		// The mean free path member splits into a color and a distance field.
		const auto meanFreePath = [&](settings::Color4 Settings::* a_member) {
			auto& value = field.Values().*a_member;
			const Settings defaultSettings = _live.DefaultSettings();
			const auto& defaults = defaultSettings.*a_member;
			const std::string key(sss::kSchema.Find(a_member).key);
			settings::Float3 color{ value[0], value[1], value[2] };
			const settings::Float3 defaultColor{ defaults[0], defaults[1], defaults[2] };
			if (edit.Apply(ui::EditSetting({ key + "-color", { .label = "Mean Free Path Color", .help = "How far light travels under the surface in red, green and blue; scaled by the distance." } }, color, defaultColor)))
				std::ranges::copy(color, value.begin());
			edit.Apply(ui::EditSetting({ key + "-distance", { .label = "Mean Free Path Distance", .help = "Distance that the mean free path color travels under the surface.", .format = "%.2f" } },
				value[3], defaults[3], settings::Range{ 0.01f, 10.0f }));
		};
		if (_unsupported)
			dmui::ui::Text("%s", "Unavailable: this GPU lacks typed UAV loads for the main color format.");
		if (const ui::Section section{ "sss-method", "Method" }; section) {
			static const std::array modes{
				dmui::ChoiceOption<int>{ sss::kSeparable, "Separable SSS", "separable" },
				dmui::ChoiceOption<int>{ sss::kBurley, "Burley", "burley" }
			};
			field.Choice(&Settings::ssMode, modes, { .label = "Mode" });
			if (_live.Draft().ssMode == sss::kSeparable) {
				static const std::array scatter{
					dmui::ChoiceOption<int>{ sss::kPreScatter, "Pre-scatter", "pre" },
					dmui::ChoiceOption<int>{ sss::kPostScatter, "Post-scatter", "post" },
					dmui::ChoiceOption<int>{ sss::kPreAndPostScatter, "Pre and Post", "pre-post" }
				};
				field.Choice(&Settings::scatterMode, scatter, { .label = "Albedo Handling" });
			} else {
				field(&Settings::burleySamples, { .label = "Burley Samples" });
			}
		}
		if (_live.Draft().ssMode == sss::kSeparable) {
			if (const ui::Section section{ "sss-base-profile", "Base Profile" }; section) {
				field(&Settings::baseProfileBlurRadius, { .label = "Blur Radius", .format = "%.2f" });
				field(&Settings::baseProfileThickness, { .label = "Thickness", .format = "%.2f" });
				field(&Settings::baseProfileStrength, { .label = "Strength" });
				field(&Settings::baseProfileFalloff, { .label = "Falloff" });
			}
			if (const ui::Section section{ "sss-human-profile", "Human Profile" }; section) {
				field(&Settings::humanProfileBlurRadius, { .label = "Blur Radius", .format = "%.2f" });
				field(&Settings::humanProfileThickness, { .label = "Thickness", .format = "%.2f" });
				field(&Settings::humanProfileStrength, { .label = "Strength" });
				field(&Settings::humanProfileFalloff, { .label = "Falloff" });
			}
		} else {
			if (const ui::Section section{ "sss-base-profile", "Base Profile" }; section)
				meanFreePath(&Settings::meanFreePathBase);
			if (const ui::Section section{ "sss-human-profile", "Human Profile" }; section)
				meanFreePath(&Settings::meanFreePathHuman);
		}
		if (const ui::Section section{ "sss-character-light", "Character Light" }; section) {
			field(&Settings::enableCharacterLighting, { .label = "Enable Character Lighting" });
			if (_live.Draft().enableCharacterLighting)
				field(&Settings::characterLightingStrength, { .label = "Strength", .format = "%.2f" });
		}
	}

	namespace
	{
		cs::AutoRegister<SubsurfaceScattering> _autoRegister;
	}
}
