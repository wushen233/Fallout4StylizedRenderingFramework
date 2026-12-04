#include "FaceSdf.h"
#include "Menu/SettingsEdit.h"

#include "FaceSdfContract.h"
#include "FaceSdfPayloadReadback.h"
#include "Log.h"
#include "Render/Annotation.h"
#include "Render/CharacterInspector.h"
#include "Render/Engine.h"
#include "Render/FaceSdfShaderBindingContract.h"
#include "Render/FaceTransportPublicationContract.h"
#include "Render/FeatureShaderBindings.h"
#include "Render/PrepassTechnique.h"
#include "Render/RenderExtents.h"
#include "Render/RenderHooks.h"
#include "Render/ShaderInjection.h"
#include "Render/ShaderSubclassHooks.h"
#include "Render/SubstrateSlots.h"
#include "Telemetry/Telemetry.h"
#include "Utils/CSBuffer.h"
#include "Utils/CSUtil.h"

#include <DearModdingUI/UI.h>
#include <DirectXTex.h>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <d3d11.h>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <ranges>
#include <string_view>

#include "RE/A/Actor.h"
#include "RE/B/BSLightingShaderMaterialBase.h"
#include "RE/B/BSLightingShaderProperty.h"
#include "RE/B/BSRenderPass.h"
#include "RE/B/BSTriShape.h"
#include "RE/T/TESDataHandler.h"
#include "RE/T/TESObjectREFR.h"
#include "RE/T/TESRace.h"

namespace cs::features
{
	namespace
	{
		using ProfileConstantData = std::array<float, buffer::GetCBufferSize(96) / sizeof(float)>;

		// The profile identity and authored bytes never change. Only matched PS
		// callbacks on the immediate context upload changed calibration bytes.
		struct ProfileCalibrationUpload
		{
			ProfileConstantData base{};
			ProfileConstantData uploaded{};
			std::mutex mutex;

			void Apply(ID3D11DeviceContext* a_context, ID3D11Buffer* a_buffer, const face_sdf::VisualCalibration& a_calibration)
			{
				const auto next = face_sdf::CalibrateDrawConstants(base, a_calibration);
				std::scoped_lock lock(mutex);
				if (uploaded != next) {
					a_context->UpdateSubresource(a_buffer, 0, nullptr, next.data(), 0, 0);
					uploaded = next;
				}
			}
		};
	}

	struct FaceSDF::Profile : face_sdf::ProfileDefinition
	{
		std::uint32_t raceFormId = 0;
		face_sdf::DdsLoadState ddsState = face_sdf::DdsLoadState::kNotAttempted;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
		winrt::com_ptr<ID3D11Buffer> constants;
		std::shared_ptr<ProfileCalibrationUpload> calibration;
	};

	struct FaceSDF::ProfileSet
	{
		std::vector<Profile> values;
		std::uint64_t catalogGeneration = 0;
		bool raceResolutionComplete = false;
		bool ddsLoadComplete = false;
		bool d3dResourcesReady = false;
		bool d3dInitializationFailed = false;
	};

	struct alignas(16) FaceSDF::DrawConstants
	{
		DirectX::XMFLOAT4 forward{};
		DirectX::XMFLOAT4 right{};
		DirectX::XMFLOAT4 up{};
		DirectX::XMFLOAT4 uvScaleBias{};
		DirectX::XMFLOAT4 parameters{};
		DirectX::XMFLOAT4 textureParameters{};
	};
	static_assert(sizeof(DirectX::XMFLOAT4) * 6 == 96);

	struct FaceSDF::PublishedDebugPayload
	{
		winrt::com_ptr<ID3D11ShaderResourceView> texture;
		std::uint64_t resourceGeneration = 0;
		std::uint64_t publicationId = 0;
		std::uint32_t frameSerial = 0;
		bool coverage = false;
	};

	namespace
	{
		auto* L = cs::log::Get("cs.feature.facesdf");
		constexpr std::size_t kSelectionStackCapacity = 16;

		struct FaceCoveragePreviewCache
		{
			winrt::com_ptr<ID3D11Device> device;
			winrt::com_ptr<ID3D11ComputeShader> shader;
			winrt::com_ptr<ID3D11ShaderResourceView> srv;
			winrt::com_ptr<ID3D11UnorderedAccessView> uav;
			render::Extent extent;
		};
		FaceCoveragePreviewCache g_faceCoveragePreview;

		// Called on the existing producer publication boundary. No engine UAV or
		// material slot is borrowed. Reject occupied compute state instead of
		// clearing another feature's bindings.
		ID3D11ShaderResourceView* BuildFaceCoveragePreview(ID3D11ShaderResourceView* a_source)
		{
			auto* context = engine::GetImmediateContext();
			const auto active = render::GetRenderResolution().render;
			if (!context || !active.IsValid())
				return nullptr;
			winrt::com_ptr<ID3D11Resource> source;
			a_source->GetResource(source.put());
			const auto texture = source.try_as<ID3D11Texture2D>();
			if (!texture)
				return nullptr;
			D3D11_TEXTURE2D_DESC input{};
			texture->GetDesc(&input);
			if (active.width > input.Width || active.height > input.Height || input.SampleDesc.Count != 1)
				return nullptr;
			winrt::com_ptr<ID3D11ComputeShader> previous;
			winrt::com_ptr<ID3D11ShaderResourceView> previousSource;
			winrt::com_ptr<ID3D11UnorderedAccessView> previousOutput;
			context->CSGetShader(previous.put(), nullptr, nullptr);
			context->CSGetShaderResources(0, 1, previousSource.put());
			context->CSGetUnorderedAccessViews(0, 1, previousOutput.put());
			if (previous || previousSource || previousOutput)
				return nullptr;

			winrt::com_ptr<ID3D11Device> device;
			context->GetDevice(device.put());
			auto& cache = g_faceCoveragePreview;
			if (cache.device.get() != device.get() || cache.extent != active) {
				FaceCoveragePreviewCache next{ .device = device, .extent = active };
				next.shader = util::RequireComputeShader("FaceSDF/CoverageDebug", L"Data\\Shaders\\FO4\\FaceSDF\\CoverageDebugCS.hlsl");
				D3D11_TEXTURE2D_DESC desc{};
				desc.Width = active.width;
				desc.Height = active.height;
				desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
				desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
				desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
				winrt::com_ptr<ID3D11Texture2D> output;
				if (FAILED(device->CreateTexture2D(&desc, nullptr, output.put())) ||
					FAILED(device->CreateShaderResourceView(output.get(), nullptr, next.srv.put())) ||
					FAILED(device->CreateUnorderedAccessView(output.get(), nullptr, next.uav.put())))
					return nullptr;
				cache = std::move(next);
			}
			context->CSSetShaderResources(0, 1, &a_source);
			winrt::com_ptr<ID3D11ShaderResourceView> bound;
			context->CSGetShaderResources(0, 1, bound.put());
			ID3D11ShaderResourceView* noSource = nullptr;
			if (bound.get() != a_source) {
				context->CSSetShaderResources(0, 1, &noSource);
				return nullptr;
			}
			auto* uav = cache.uav.get();
			context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
			winrt::com_ptr<ID3D11UnorderedAccessView> boundOutput;
			context->CSGetUnorderedAccessViews(0, 1, boundOutput.put());
			if (boundOutput.get() == uav) {
				context->CSSetShader(cache.shader.get(), nullptr, 0);
				context->Dispatch((active.width + 7) / 8, (active.height + 7) / 8, 1);
				context->CSSetShader(nullptr, nullptr, 0);
			}
			uav = nullptr;
			context->CSSetUnorderedAccessViews(0, 1, &uav, nullptr);
			context->CSSetShaderResources(0, 1, &noSource);
			return boundOutput.get() == cache.uav.get() ? cache.srv.get() : nullptr;
		}

		// Render-thread only. Warmed-up, spaced samples; no blocking Map/Flush.
		// The copy is taken after successful RT6 publication, not at UI display time.
		struct DebugPayloadProbe
		{
			winrt::com_ptr<ID3D11Texture2D> staging;
			ID3D11DeviceContext* context = nullptr;
			std::uint64_t publication = 0;
			std::uint64_t generation = 0;
			std::uint32_t frame = 0;
			face_sdf::PayloadReadbackSchedule schedule;
			unsigned polls = 0;

			void Poll(bool a_selected) noexcept
			{
				schedule.SetSelected(a_selected);
				if (!staging)
					return;
				if (!a_selected || context != engine::GetImmediateContext() || ++polls > 120) {
					staging = nullptr;
					return;
				}
				D3D11_MAPPED_SUBRESOURCE mapped{};
				const auto hr = context->Map(staging.get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
				if (hr == DXGI_ERROR_WAS_STILL_DRAWING)
					return;
				if (FAILED(hr)) {
					L->warn("Face SDF RT6 readback map failed: frame={} publication={} hr={:#x}", frame, publication, static_cast<unsigned>(hr));
					staging = nullptr;
					return;
				}
				D3D11_TEXTURE2D_DESC desc{};
				staging->GetDesc(&desc);
				const auto stats = face_sdf::ReadPayloadPixels(mapped.pData, desc.Width, desc.Height, mapped.RowPitch);
				context->Unmap(staging.get(), 0);
				staging = nullptr;
				if (stats) {
					L->info("Face SDF RT6 readback: frame={} publication={} generation={} size={}x{} pixels={} clear_red={} green_nonzero={} blue_nonzero={} valid_marker={} valid_green_min={} valid_green_max={} coverage_verified=false",
						frame, publication, generation, desc.Width, desc.Height, stats->pixels, stats->clearRed, stats->greenNonzero, stats->blueNonzero, stats->validMarker,
						stats->validMarker ? stats->minValidGreen : 0u, stats->maxValidGreen);
				}
			}

			void Queue(ID3D11ShaderResourceView* a_srv, const engine::PrepassExtraTargetPublication& a_publication) noexcept
			{
				const bool due = schedule.ObserveAccepted(a_publication.frameSerial, a_publication.resourceGeneration);
				if (staging || !due || !a_srv)
					return;
				auto* current = engine::GetImmediateContext();
				auto* device = engine::GetDevice();
				if (!current || !device)
					return;
				winrt::com_ptr<ID3D11Resource> resource;
				a_srv->GetResource(resource.put());
				if (!resource)
					return;
				auto source = resource.try_as<ID3D11Texture2D>();
				if (!source)
					return;
				winrt::com_ptr<ID3D11Device> sourceDevice;
				source->GetDevice(sourceDevice.put());
				D3D11_TEXTURE2D_DESC desc{};
				source->GetDesc(&desc);
				if (sourceDevice.get() != device || desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM || desc.SampleDesc.Count != 1 ||
					desc.MipLevels != 1 || desc.ArraySize != 1 || !desc.Width || !desc.Height || desc.Width > 4096 || desc.Height > 4096)
					return;
				schedule.ConsumeAttempt();
				desc.Usage = D3D11_USAGE_STAGING;
				desc.BindFlags = 0;
				desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
				desc.MiscFlags = 0;
				const auto hr = device->CreateTexture2D(&desc, nullptr, staging.put());
				if (FAILED(hr)) {
					L->warn("Face SDF RT6 staging allocation failed: hr={:#x}", static_cast<unsigned>(hr));
					return;
				}
				context = current;
				publication = a_publication.publicationId;
				generation = a_publication.resourceGeneration;
				frame = a_publication.frameSerial;
				polls = 0;
				context->CopyResource(staging.get(), source.get());
			}
		};
		DebugPayloadProbe g_debugPayloadProbe;

		struct ImmediateSelection
		{
			FaceSDF* owner = nullptr;
			RE::BSRenderPass* pass = nullptr;
			winrt::com_ptr<ID3D11Buffer> constants;
			winrt::com_ptr<ID3D11ShaderResourceView> texture;
			std::shared_ptr<ProfileCalibrationUpload> calibration;
			bool eligible = false;
		};
		thread_local ImmediateSelection t_selection;
		thread_local std::array<ImmediateSelection, kSelectionStackCapacity> t_selectionStack{};
		thread_local std::size_t t_selectionDepth = 0;
		thread_local std::size_t t_selectionOverflow = 0;

		struct BakeAssociationSelection
		{
			std::uint64_t catalogGeneration = 0;
			std::uint64_t profileIdHash = 0;
			std::uint16_t profileIndex = face_sdf::kNoProfile;
			bool prepassPass = false;
		};
		thread_local std::array<BakeAssociationSelection, 16> t_bakeSelections{};
		thread_local std::size_t t_bakeSelectionDepth = 0;
		thread_local std::size_t t_bakeSelectionOverflow = 0;

		struct ReplayProfileSchedule
		{
			FaceSDF* owner = nullptr;
			std::uint64_t catalogGeneration = 0;
			std::size_t drawCount = 0;
			bool valid = false;
			std::array<std::uint16_t, face_sdf::kMaxReplayDraws> profileByDraw{};
		};
		thread_local ReplayProfileSchedule t_replayProfileSchedule;

		struct FacePassFacts
		{
			RE::BSRenderPass* pass = nullptr;
			RE::BSGeometry* geometry = nullptr;
			RE::Actor* actor = nullptr;
			std::string_view geometryName;
			std::uint32_t descriptor = 0;
			std::uint32_t materialFeature = std::numeric_limits<std::uint32_t>::max();
			std::uint32_t actorFormId = 0;
			std::uint32_t raceFormId = 0;
			std::uint64_t vertexDescriptor = 0;
			std::uint8_t geometryType = 0;
			std::uint32_t vertexCount = 0;
			std::uint32_t triangleCount = 0;
			bool faceDescriptor = false;
			bool faceMaterial = false;
			bool faceCandidate = false;
			bool descriptorCompatible = false;
		};

		[[nodiscard]] std::uint64_t HashProfileId(std::string_view a_id) noexcept
		{
			std::uint64_t hash = 14695981039346656037ull;
			for (const auto character : a_id) {
				hash ^= static_cast<std::uint8_t>(character);
				hash *= 1099511628211ull;
			}
			return hash == 0 ? 1 : hash;
		}

		template <class Profile, std::size_t N>
		void FillDrawConstants(const Profile& a_profile, std::array<float, N>& a_constants) noexcept
		{
			static_assert(N >= 24);
			std::copy(a_profile.forward.begin(), a_profile.forward.end(), a_constants.begin());
			std::copy(a_profile.right.begin(), a_profile.right.end(), a_constants.begin() + 4);
			std::copy(a_profile.up.begin(), a_profile.up.end(), a_constants.begin() + 8);
			std::copy(a_profile.uvScaleBias.begin(), a_profile.uvScaleBias.end(), a_constants.begin() + 12);
			a_constants[16] = 1.0f;
			a_constants[17] = a_profile.softness;
			a_constants[18] = a_profile.strength;
			a_constants[19] = a_profile.encoding == face_sdf::TextureEncoding::kAngleThresholdCoverage ? 1.0f : 0.0f;
			a_constants[20] = a_profile.coverageThreshold;
			a_constants[21] = a_profile.angleBias;
		}

		[[nodiscard]] FacePassFacts InspectFacePass(RE::BSRenderPass* a_pass) noexcept
		{
			FacePassFacts facts{ .pass = a_pass };
			if (!a_pass)
				return facts;
			facts.descriptor = a_pass->passEnum;
			facts.faceDescriptor = (facts.descriptor & cs::engine::prepass_technique::kFace) != 0;
			facts.geometry = a_pass->geometry;
			auto* property = netimmerse_cast<RE::BSLightingShaderProperty*>(a_pass->GetShaderProperty());
			auto* material = property ? static_cast<RE::BSLightingShaderMaterialBase*>(property->material) : nullptr;
			if (material) {
				const auto feature = material->GetFeature();
				facts.materialFeature = static_cast<std::uint32_t>(feature);
				facts.faceMaterial = feature == RE::BSShaderMaterial::Feature::kFace;
			}
			facts.faceCandidate = face_sdf::IsFaceDiagnosticCandidate(facts.faceDescriptor, facts.faceMaterial);
			if (facts.faceCandidate && facts.geometry) {
				if (const auto* name = facts.geometry->name.c_str())
					facts.geometryName = name;
				facts.vertexDescriptor = facts.geometry->vertexDesc.desc;
				facts.geometryType = facts.geometry->type;
				if (auto* triShape = facts.geometry->IsTriShape()) {
					facts.vertexCount = triShape->numVertices;
					facts.triangleCount = triShape->numTriangles;
				}
			}
			facts.descriptorCompatible = facts.faceCandidate && face_sdf::IsFacePassDescriptorCompatible(facts.descriptor, facts.faceMaterial);
			return facts;
		}

		void ResolveFaceOwner(FacePassFacts& a_facts) noexcept
		{
			if (a_facts.actor || !a_facts.geometry)
				return;
			auto* reference = RE::TESObjectREFR::FindReferenceFor3D(a_facts.geometry);
			a_facts.actor = reference ? reference->As<RE::Actor>() : nullptr;
			if (a_facts.actor) {
				a_facts.actorFormId = a_facts.actor->GetFormID();
				if (a_facts.actor->race)
					a_facts.raceFormId = a_facts.actor->race->GetFormID();
			}
		}

		template <class Profile>
		face_sdf::FaceSdfMatchResult MatchesExplicitProfile(FacePassFacts& a_facts, const Profile& a_profile) noexcept
		{
			switch (face_sdf::ClassifyFaceProfileGeometry(
				a_facts.faceCandidate, a_facts.descriptorCompatible, a_facts.pass != nullptr,
				a_facts.geometry != nullptr, a_facts.geometryName, a_profile.shape)) {
			case face_sdf::FaceProfileGeometryResult::kNotFaceCandidate:
				return face_sdf::FaceSdfMatchResult::kNotFaceCandidate;
			case face_sdf::FaceProfileGeometryResult::kDescriptorIncompatible:
				return face_sdf::FaceSdfMatchResult::kMaterialMismatch;
			case face_sdf::FaceProfileGeometryResult::kRenderPassMissing:
				return face_sdf::FaceSdfMatchResult::kRenderPassMissing;
			case face_sdf::FaceProfileGeometryResult::kGeometryMissing:
				return face_sdf::FaceSdfMatchResult::kGeometryMissing;
			case face_sdf::FaceProfileGeometryResult::kNameMissing:
				return face_sdf::FaceSdfMatchResult::kShapeNameMissing;
			case face_sdf::FaceProfileGeometryResult::kNameMismatch:
				return face_sdf::FaceSdfMatchResult::kShapeMismatch;
			case face_sdf::FaceProfileGeometryResult::kMatch:
				ResolveFaceOwner(a_facts);
				if (!a_facts.actor || a_facts.raceFormId == 0)
					return face_sdf::FaceSdfMatchResult::kOwnershipUnresolved;
				return a_facts.raceFormId == a_profile.raceFormId ? face_sdf::FaceSdfMatchResult::kMatch :
				                                                    face_sdf::FaceSdfMatchResult::kRaceMismatch;
			}
			return face_sdf::FaceSdfMatchResult::kMaterialMismatch;
		}

		[[nodiscard]] std::uint64_t HashGeometryCandidate(
			const FacePassFacts& a_facts,
			std::string_view a_profileId,
			bool a_commandBufferRoute) noexcept
		{
			std::uint64_t hash = 14695981039346656037ull;
			const auto mix = [&hash](std::uint64_t a_value) {
				for (unsigned shift = 0; shift < 64; shift += 8) {
					hash ^= static_cast<std::uint8_t>(a_value >> shift);
					hash *= 1099511628211ull;
				}
			};
			const auto mixString = [&mix](std::string_view a_value) {
				for (const auto character : a_value)
					mix(static_cast<std::uint8_t>(character));
			};
			mixString(a_facts.geometryName);
			mixString(a_profileId);
			mix(reinterpret_cast<std::uintptr_t>(a_facts.geometry));
			mix(a_facts.descriptor);
			mix(a_facts.materialFeature);
			mix(a_facts.vertexDescriptor);
			mix(a_facts.geometryType);
			mix(a_facts.vertexCount);
			mix(a_facts.triangleCount);
			mix(a_commandBufferRoute ? 1 : 0);
			return hash == 0 ? 1 : hash;
		}

		template <class Profile, std::size_t N>
		void LogGeometryCandidate(
			const FacePassFacts& a_facts,
			const Profile& a_profile,
			bool a_commandBufferRoute,
			face_sdf::BoundedDiagnosticSampleSet<N>& a_samples,
			std::atomic<std::uint64_t>& a_sampleCount) noexcept
		{
			if (!face_sdf::IsFaceDiagnosticCandidate(a_facts.faceDescriptor, a_facts.faceMaterial))
				return;
			if (a_samples.Claim(HashGeometryCandidate(a_facts, a_profile.id, a_commandBufferRoute)) != face_sdf::DiagnosticSampleClaim::kNew)
				return;
			a_sampleCount.fetch_add(1, std::memory_order_relaxed);
			auto facts = a_facts;
			ResolveFaceOwner(facts);
			L->info(
				"Face SDF geometry candidate: route={} geometry_name='{}' geometry_ptr={:p} descriptor=0x{:08X} descriptor_compatible={} face_descriptor={} material_feature={} face_material={} vertex_desc=0x{:016X} geometry_type={} vertices={} triangles={} owner_resolved={} actor_form=0x{:08X} race_form=0x{:08X} profile_id={} profile_shape='{}' selector_match={}",
				a_commandBufferRoute ? "CommandBufferBake" : "ImmediateSetup",
				facts.geometryName,
				static_cast<void*>(facts.geometry),
				facts.descriptor,
				facts.descriptorCompatible,
				facts.faceDescriptor,
				facts.materialFeature,
				facts.faceMaterial,
				facts.vertexDescriptor,
				facts.geometryType,
				facts.vertexCount,
				facts.triangleCount,
				facts.actor != nullptr && facts.raceFormId != 0,
				facts.actorFormId,
				facts.raceFormId,
				a_profile.id,
				a_profile.shape,
				facts.geometryName == a_profile.shape);
		}

	}

	FaceSDF* FaceSDF::GetSingleton()
	{
		static FaceSDF instance;
		return &instance;
	}

	void FaceSDF::PublishLightingSettings()
	{
		std::scoped_lock lock(_lightingSettingsMutex);
		const auto previous = _visualCalibration.load(std::memory_order_acquire);
		auto current = previous ? *previous : face_sdf::VisualCalibration{};
		face_sdf::ApplyLightingSettings(_live.Get(), current);
		_visualCalibration.store(std::make_shared<const face_sdf::VisualCalibration>(current), std::memory_order_release);
		const auto preview = _live.Get().experimentalPreview;
		if (_lightingPreviewRequested.exchange(preview, std::memory_order_acq_rel) != preview)
			_lightingPreviewSamples.store(0, std::memory_order_relaxed);
	}

	bool FaceSDF::Configure(const toml::table& a_config, std::string& a_error)
	{
		if (!_live.Configure(a_config, a_error))
			return false;
		PublishLightingSettings();
		const auto directory = std::filesystem::path("Data") / "F4SE" / "Plugins" / "FO4CommunityShaders" / "FaceSDF" / "Profiles";
		auto catalog = face_sdf::DiscoverProfiles(a_config.get("profiles"), directory);
		_profilesDiscovered.store(catalog.entriesDiscovered, std::memory_order_release);
		_profileFilesDiscovered.store(catalog.filesDiscovered, std::memory_order_release);
		_profilesParsed.store(catalog.profiles.size(), std::memory_order_release);
		for (const auto& warning : catalog.warnings)
			L->warn("Face SDF profile discovery: {}", warning);
		if (!catalog.inlineValid)
			L->warn("Face SDF inline configuration ignored: {}", catalog.inlineError);
		auto parsed = std::make_shared<ProfileSet>();
		parsed->catalogGeneration = _catalogGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
		if (parsed->catalogGeneration == 0) {
			a_error = "Face SDF profile catalog generation overflow";
			return false;
		}
		parsed->values.reserve(catalog.profiles.size());
		for (auto& definition : catalog.profiles) {
			Profile profile;
			static_cast<face_sdf::ProfileDefinition&>(profile) = std::move(definition);
			parsed->values.push_back(std::move(profile));
		}
		_profiles.Store(std::shared_ptr<const ProfileSet>(std::move(parsed)));
		_resourcesReady.store(false, std::memory_order_release);
		_readinessLogged.store(false, std::memory_order_release);
		L->info("Face SDF profile discovery: files={} entries_discovered={} profiles_loaded={}",
			catalog.filesDiscovered, catalog.entriesDiscovered, catalog.profiles.size());
		return true;
	}

	void FaceSDF::Load()
	{
		if (!engine::RegisterFeatureShaderBindings(*this, [this](engine::ShaderReplacementRegistration& a_registration) {
				if (a_registration.targetId == engine::ShaderInjectionTarget::kDeferredPrepass) {
					engine::AttachParallaxFaceTransportTargetWithCallback(a_registration, [this](ID3D11DeviceContext* a_context) {
						BindDraw(a_context);
					});
					a_registration.stages |= engine::ShaderStageBit(engine::ShaderStage::kVertex);
					a_registration.bindWhileDisabled = true;
				} else if (a_registration.targetId == engine::ShaderInjectionTarget::kBsdfLight) {
					a_registration.bind = [this](ID3D11DeviceContext* a_context) { BindLighting(a_context); };
					a_registration.bindWhileDisabled = true;
				} else if (a_registration.targetId == engine::ShaderInjectionTarget::kBsdfComposite) {
					a_registration.bind = [this](ID3D11DeviceContext* a_context) {
						if (IsEnabled() && _lightingPreviewRequested.load(std::memory_order_acquire) &&
							engine::BindFaceSdfCompositeAmbient(a_context))
							_ambientBindings.fetch_add(1, std::memory_order_relaxed);
					};
				}
			})) {
			FailLoad("Face SDF shader contribution registration failed.");
			return;
		}
		if (!engine::RegisterPrepassImmediateDrawCallback(*this, &PrepareImmediateDraw, this)) {
			FailLoad("Face SDF could not join the existing immediate prepass SetupGeometry hook.");
			return;
		}
		if (!engine::RegisterPrepassCommandBufferCallback(*this, &ObserveCommandBufferBake, this) ||
			!engine::RegisterCommandBufferReplayRecordsObserver(*this, &ObserveCommandBufferReplay, this)) {
			FailLoad("Face SDF could not register the bounded CommandBuffer bake/replay observers.");
			return;
		}
		auto target = engine::RegisterParallaxFaceTransportTarget(
			*this, [this] { return HasActiveProfile(); }, [this] { return HasActiveProfile(); },
			[this](const engine::PrepassExtraTargetPublication& a_publication) { OnTransportPublication(a_publication); });
		if (!target) {
			FailLoad("Face SDF could not register as a shared RT6 contributor.");
			return;
		}
		_transportTarget = *target;
		_hasTransportTarget = true;
		_faceRegistrationsReady.store(true, std::memory_order_release);
	}

	void FaceSDF::OnDataLoaded()
	{
		const auto current = _profiles.Load();
		auto* handler = RE::TESDataHandler::GetSingleton();
		std::vector<face_sdf::RaceResolution> updates;
		if (current)
			updates.reserve(current->values.size());
		if (current)
			for (const auto& profile : current->values) {
				auto* form = handler ? handler->LookupForm(profile.raceLocalFormId, profile.racePlugin) : nullptr;
				auto* race = form ? form->As<RE::TESRace>() : nullptr;
				if (!race) {
					L->warn("Face SDF race resolution failed for {}: {}:{:06X} is missing or not a RACE", profile.id, profile.racePlugin, profile.raceLocalFormId);
					updates.push_back({ profile.id, 0 });
				} else {
					updates.push_back({ profile.id, race->GetFormID() });
				}
			}
		_profiles.Update([&](ProfileSet& a_next) {
			face_sdf::PublishRaceResolution(a_next, updates, [](Profile& a_profile, const face_sdf::RaceResolution& a_update) {
				a_profile.raceFormId = a_update.formId;
			});
		});
		L->info("Face SDF race resolution: profiles_resolved={} profiles_loaded={}", CountResolvedProfiles(), _profilesParsed.load(std::memory_order_acquire));
		LogFinalReadinessIfComplete();
	}

	void FaceSDF::OnD3D11Ready(IDXGIAdapter*, ID3D11Device* a_device)
	{
		const auto markDdsFailure = [&](face_sdf::DdsLoadState a_state, bool a_d3dFailed) {
			_profiles.Update([&](ProfileSet& a_next) {
				for (auto& profile : a_next.values) {
					profile.ddsState = a_state;
					profile.srv = nullptr;
					profile.constants = nullptr;
					profile.calibration.reset();
				}
				a_next.ddsLoadComplete = true;
				a_next.d3dResourcesReady = false;
				a_next.d3dInitializationFailed = a_d3dFailed;
			});
			_resourcesReady.store(false, std::memory_order_release);
			_consumerReady.store(false, std::memory_order_release);
		};
		if (!_faceRegistrationsReady.load(std::memory_order_acquire) || !a_device) {
			L->error("Face SDF D3D11 initialization unavailable: registration_ready={} device_present={}",
				_faceRegistrationsReady.load(std::memory_order_acquire), a_device != nullptr);
			markDdsFailure(face_sdf::DdsLoadState::kDeviceUnavailable, true);
			LogFinalReadinessIfComplete();
			return;
		}
		try {
			const std::array<std::byte, buffer::GetCBufferSize(sizeof(DrawConstants))> drawOff{};
			auto drawOffDesc = buffer::ConstantBufferDesc<DrawConstants>(false);
			drawOffDesc.Usage = D3D11_USAGE_IMMUTABLE;
			D3D11_SUBRESOURCE_DATA drawOffData{ .pSysMem = drawOff.data() };
			DX::ThrowIfFailed(a_device->CreateBuffer(&drawOffDesc, &drawOffData, _drawConstantsOff.put()));
			cs::render::annotation::SetName(_drawConstantsOff.get(), "FaceSDF/DrawConstantsOff");
			using ConsumerConstants = face_sdf::LightingConstants;
			static_assert(sizeof(ConsumerConstants) == buffer::GetCBufferSize(96));
			auto consumerDesc = buffer::ConstantBufferDesc<ConsumerConstants>();
			consumerDesc.Usage = D3D11_USAGE_DEFAULT;
			consumerDesc.CPUAccessFlags = 0;
			const ConsumerConstants consumerOn{ .valid = 1 };
			const ConsumerConstants consumerOff{};
			_uploadedLightingConstants = consumerOn;
			D3D11_SUBRESOURCE_DATA consumerOnData{ .pSysMem = &consumerOn };
			D3D11_SUBRESOURCE_DATA consumerOffData{ .pSysMem = &consumerOff };
			DX::ThrowIfFailed(a_device->CreateBuffer(&consumerDesc, &consumerOnData, _consumerConstants.put()));
			DX::ThrowIfFailed(a_device->CreateBuffer(&consumerDesc, &consumerOffData, _consumerConstantsOff.put()));
			cs::render::annotation::SetName(_consumerConstants.get(), "FaceSDF/ConsumerConstants");
			cs::render::annotation::SetName(_consumerConstantsOff.get(), "FaceSDF/ConsumerConstantsOff");
			struct TextureUpdate : face_sdf::DdsLoadResult
			{
				winrt::com_ptr<ID3D11ShaderResourceView> srv;
				winrt::com_ptr<ID3D11Buffer> constants;
				std::shared_ptr<ProfileCalibrationUpload> calibration;
			};
			const auto profileDesc = buffer::ConstantBufferDesc<DrawConstants>(false);
			const auto current = _profiles.Load();
			std::vector<TextureUpdate> updates;
			if (current)
				updates.reserve(current->values.size());
			if (current)
				for (const auto& profile : current->values) {
					TextureUpdate update;
					update.id = profile.id;
					DirectX::ScratchImage image;
					DirectX::TexMetadata metadata{};
					const auto loadResult = DirectX::LoadFromDDSFile(profile.texturePath.c_str(), DirectX::DDS_FLAGS_NONE, &metadata, image);
					if (FAILED(loadResult)) {
						update.state = face_sdf::DdsLoadState::kOpenFailed;
						L->warn("Face SDF DDS open failed for {}: HRESULT=0x{:08X}", profile.id, static_cast<std::uint32_t>(loadResult));
						updates.push_back(std::move(update));
						continue;
					}
					if (metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.arraySize != 1 ||
						!face_sdf::IsTextureFormatCompatible(profile.encoding, static_cast<unsigned int>(metadata.format))) {
						update.state = face_sdf::DdsLoadState::kIncompatible;
						L->warn("Face SDF DDS is incompatible with profile {}: format={} dimension={} array_size={}",
							profile.id, static_cast<unsigned int>(metadata.format), static_cast<unsigned int>(metadata.dimension), metadata.arraySize);
						updates.push_back(std::move(update));
						continue;
					}
					try {
						DX::ThrowIfFailed(DirectX::CreateShaderResourceView(a_device, image.GetImages(), image.GetImageCount(), metadata, update.srv.put()));
						cs::render::annotation::SetName(update.srv.get(), std::format("FaceSDF/{}", profile.id));
					} catch (const std::exception& error) {
						update.state = face_sdf::DdsLoadState::kSrvCreationFailed;
						L->warn("Face SDF SRV creation failed for {}: {}", profile.id, error.what());
						updates.push_back(std::move(update));
						continue;
					}
					// VS and PS retain one buffer identity; its basis and UV never
					// change. Session controls alter only the PS evaluation lanes.
					static_assert(sizeof(ProfileConstantData) == buffer::GetCBufferSize(sizeof(DrawConstants)));
					update.calibration = std::make_shared<ProfileCalibrationUpload>();
					FillDrawConstants(profile, update.calibration->base);
					update.calibration->uploaded = update.calibration->base;
					D3D11_SUBRESOURCE_DATA initialData{ .pSysMem = update.calibration->base.data() };
					const auto constantsResult = a_device->CreateBuffer(&profileDesc, &initialData, update.constants.put());
					if (FAILED(constantsResult)) {
						update.srv = nullptr;
						update.calibration.reset();
						update.state = face_sdf::DdsLoadState::kDeviceUnavailable;
						_profileConstantsFailures.fetch_add(1, std::memory_order_relaxed);
						L->warn("Face SDF profile constant buffer creation failed for {}: HRESULT=0x{:08X}", profile.id, static_cast<std::uint32_t>(constantsResult));
					} else {
						cs::render::annotation::SetName(update.constants.get(), std::format("FaceSDF/{}/Constants", profile.id));
						update.state = face_sdf::DdsLoadState::kReady;
					}
					updates.push_back(std::move(update));
				}
			_profiles.Update([&](ProfileSet& a_next) {
				face_sdf::PublishDdsResults(a_next, updates, true, false, [](Profile& a_profile, TextureUpdate& a_update) {
					a_profile.ddsState = a_update.state;
					a_profile.srv = std::move(a_update.srv);
					a_profile.constants = std::move(a_update.constants);
					a_profile.calibration = std::move(a_update.calibration);
				});
			});
			_resourcesReady.store(true, std::memory_order_release);
			_consumerReady.store(true, std::memory_order_release);
			L->info("Face SDF DDS load: attempted={} succeeded={} open_failed={} incompatible={} srv_failed={}",
				updates.size(), CountReadyTextures(),
				std::ranges::count_if(updates, [](const auto& a_update) { return a_update.state == face_sdf::DdsLoadState::kOpenFailed; }),
				std::ranges::count_if(updates, [](const auto& a_update) { return a_update.state == face_sdf::DdsLoadState::kIncompatible; }),
				std::ranges::count_if(updates, [](const auto& a_update) { return a_update.state == face_sdf::DdsLoadState::kSrvCreationFailed; }));
			LogFinalReadinessIfComplete();
		} catch (const std::exception& a_error) {
			L->error("Face SDF resources unavailable; keeping Native rendering: {}", a_error.what());
			_consumerConstants = nullptr;
			_consumerConstantsOff = nullptr;
			markDdsFailure(face_sdf::DdsLoadState::kDeviceUnavailable, true);
			LogFinalReadinessIfComplete();
		}
	}

	void FaceSDF::PrepareImmediateDraw(RE::BSRenderPass* a_pass, void* a_context, bool a_begin) noexcept
	{
		auto* self = static_cast<FaceSDF*>(a_context);
		if (!self)
			return;
		if (!a_begin) {
			if (t_selectionOverflow != 0) {
				--t_selectionOverflow;
				return;
			}
			if (t_selectionDepth == 0 || t_selection.pass != a_pass)
				return;
			t_selection = std::move(t_selectionStack[--t_selectionDepth]);
			t_selectionStack[t_selectionDepth] = {};
			return;
		}
		if (t_selectionDepth == t_selectionStack.size()) {
			++t_selectionOverflow;
			t_selection = {};
			return;
		}
		t_selectionStack[t_selectionDepth++] = std::move(t_selection);
		t_selection = { .owner = self, .pass = a_pass };
		self->_immediateSetupCalls.fetch_add(1, std::memory_order_relaxed);
		if (!self->IsEnabled()) {
			self->_immediateDisabledDraws.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		if (!self->_resourcesReady.load(std::memory_order_acquire)) {
			self->_immediateResourcesNotReadyDraws.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		const auto profiles = self->_profiles.Load();
		if (!profiles)
			return;
		auto facts = InspectFacePass(a_pass);
		if (!facts.pass)
			self->_immediateNullPass.fetch_add(1, std::memory_order_relaxed);
		if (facts.pass && !facts.geometry)
			self->_immediateNullGeometry.fetch_add(1, std::memory_order_relaxed);
		if (facts.geometry && facts.geometryName.empty())
			self->_immediateEmptyGeometryName.fetch_add(1, std::memory_order_relaxed);
		if (facts.faceDescriptor)
			self->_immediateFaceDescriptorCandidates.fetch_add(1, std::memory_order_relaxed);
		if (facts.faceMaterial)
			self->_immediateFaceMaterialCandidates.fetch_add(1, std::memory_order_relaxed);
		for (const auto& profile : profiles->values) {
			if (face_sdf::IsActiveProfile(profile))
				LogGeometryCandidate(facts, profile, false, self->_immediateGeometrySampleKeys, self->_immediateGeometrySamples);
		}
		bool shapeMatched = false;
		bool materialMatched = false;
		bool ownershipResolved = false;
		bool raceMatched = false;
		bool faceCandidateSeen = false;
		bool incompleteFaceCandidate = false;
		bool incompatibleFaceCandidate = false;
		for (const auto& profile : profiles->values) {
			if (!face_sdf::IsActiveProfile(profile))
				continue;
			const auto result = MatchesExplicitProfile(facts, profile);
			if (result == face_sdf::FaceSdfMatchResult::kNotFaceCandidate)
				continue;
			faceCandidateSeen = true;
			if (result == face_sdf::FaceSdfMatchResult::kRenderPassMissing ||
				result == face_sdf::FaceSdfMatchResult::kGeometryMissing ||
				result == face_sdf::FaceSdfMatchResult::kShapeNameMissing) {
				incompleteFaceCandidate = true;
				continue;
			}
			if (result == face_sdf::FaceSdfMatchResult::kShapeMismatch)
				continue;
			if (result == face_sdf::FaceSdfMatchResult::kMaterialMismatch && !facts.descriptorCompatible) {
				incompatibleFaceCandidate = true;
				continue;
			}
			shapeMatched = true;
			if (result == face_sdf::FaceSdfMatchResult::kMaterialMismatch)
				continue;
			materialMatched = true;
			if (result == face_sdf::FaceSdfMatchResult::kOwnershipUnresolved)
				continue;
			ownershipResolved = true;
			if (result == face_sdf::FaceSdfMatchResult::kRaceMismatch)
				continue;
			raceMatched = true;
			if (result != face_sdf::FaceSdfMatchResult::kMatch)
				continue;
			t_selection.constants = profile.constants;
			t_selection.calibration = profile.calibration;
			t_selection.texture = profile.srv;
			t_selection.eligible = true;
			self->_profileMatchedDraws.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		self->_fallbackDraws.fetch_add(1, std::memory_order_relaxed);
		if (std::ranges::none_of(profiles->values, face_sdf::IsActiveProfile<Profile>)) {
			self->_noActiveProfileDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (!faceCandidateSeen) {
			self->_immediateNoFaceCandidateDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (incompleteFaceCandidate) {
			self->_immediateIncompleteFaceCandidates.fetch_add(1, std::memory_order_relaxed);
		} else if (!shapeMatched && incompatibleFaceCandidate) {
			self->_materialMismatchDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (!shapeMatched) {
			self->_shapeMismatchDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (!materialMatched) {
			self->_materialMismatchDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (!ownershipResolved) {
			self->_ownershipUnresolvedDraws.fetch_add(1, std::memory_order_relaxed);
		} else if (!raceMatched) {
			self->_raceMismatchDraws.fetch_add(1, std::memory_order_relaxed);
		} else {
			self->_materialMismatchDraws.fetch_add(1, std::memory_order_relaxed);
		}
	}

	void FaceSDF::ObserveCommandBufferBake(RE::BSRenderPass* a_pass, std::byte* a_record, void* a_context, bool a_begin) noexcept
	{
		auto* self = static_cast<FaceSDF*>(a_context);
		if (!self)
			return;
		if (a_begin) {
			self->_commandBufferBakeObserverCalls.fetch_add(1, std::memory_order_relaxed);
			if (!a_pass)
				self->_commandBufferBakeNullPass.fetch_add(1, std::memory_order_relaxed);
			if (t_bakeSelectionOverflow != 0 || t_bakeSelectionDepth == t_bakeSelections.size()) {
				++t_bakeSelectionOverflow;
				self->_commandBufferBakeRejected.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			BakeAssociationSelection selection{
				.catalogGeneration = self->_catalogGeneration.load(std::memory_order_acquire),
				.prepassPass = a_pass != nullptr
			};
			// Record identity is independent of the live Enabled switch. A record
			// baked while disabled may replay after the user enables the feature.
			// BindDraw still gates all GPU bindings on IsEnabled().
			if (a_pass && self->_resourcesReady.load(std::memory_order_acquire)) {
				const auto profiles = self->_profiles.Load();
				if (profiles && profiles->catalogGeneration == selection.catalogGeneration && profiles->values.size() <= 128) {
					auto facts = InspectFacePass(a_pass);
					if (!facts.geometry)
						self->_commandBufferBakeNullGeometry.fetch_add(1, std::memory_order_relaxed);
					if (facts.geometry && facts.geometryName.empty())
						self->_commandBufferBakeEmptyGeometryName.fetch_add(1, std::memory_order_relaxed);
					if (facts.faceDescriptor)
						self->_commandBufferBakeFaceDescriptorCandidates.fetch_add(1, std::memory_order_relaxed);
					if (facts.faceMaterial)
						self->_commandBufferBakeFaceMaterialCandidates.fetch_add(1, std::memory_order_relaxed);
					for (const auto& profile : profiles->values) {
						if (face_sdf::IsActiveProfile(profile))
							LogGeometryCandidate(facts, profile, true, self->_commandBufferBakeGeometrySampleKeys, self->_commandBufferBakeGeometrySamples);
					}
					std::size_t matches = 0;
					bool hasActiveProfile = false;
					bool shapeMatched = false;
					bool materialMatched = false;
					bool ownerResolved = false;
					bool raceMatched = false;
					bool faceCandidateSeen = false;
					bool incompleteFaceCandidate = false;
					bool incompatibleFaceCandidate = false;
					for (std::size_t index = 0; index < profiles->values.size(); ++index) {
						const auto& profile = profiles->values[index];
						if (!face_sdf::IsActiveProfile(profile))
							continue;
						hasActiveProfile = true;
						const auto result = MatchesExplicitProfile(facts, profile);
						if (result == face_sdf::FaceSdfMatchResult::kNotFaceCandidate)
							continue;
						faceCandidateSeen = true;
						if (result == face_sdf::FaceSdfMatchResult::kRenderPassMissing ||
							result == face_sdf::FaceSdfMatchResult::kGeometryMissing ||
							result == face_sdf::FaceSdfMatchResult::kShapeNameMissing) {
							incompleteFaceCandidate = true;
							continue;
						}
						if (result == face_sdf::FaceSdfMatchResult::kShapeMismatch)
							continue;
						if (result == face_sdf::FaceSdfMatchResult::kMaterialMismatch && !facts.descriptorCompatible) {
							incompatibleFaceCandidate = true;
							continue;
						}
						shapeMatched = true;
						if (result == face_sdf::FaceSdfMatchResult::kMaterialMismatch)
							continue;
						materialMatched = true;
						if (result == face_sdf::FaceSdfMatchResult::kOwnershipUnresolved)
							continue;
						ownerResolved = true;
						if (result == face_sdf::FaceSdfMatchResult::kRaceMismatch)
							continue;
						raceMatched = true;
						if (result != face_sdf::FaceSdfMatchResult::kMatch)
							continue;
						selection.profileIndex = static_cast<std::uint16_t>(index);
						selection.profileIdHash = HashProfileId(profile.id);
						++matches;
					}
					if (matches != 1) {
						selection.profileIndex = face_sdf::kNoProfile;
						selection.profileIdHash = 0;
						if (matches > 1)
							self->_commandBufferBakeAmbiguous.fetch_add(1, std::memory_order_relaxed);
						else if (!hasActiveProfile)
							self->_commandBufferBakeNoActiveProfile.fetch_add(1, std::memory_order_relaxed);
						else if (!faceCandidateSeen)
							self->_commandBufferBakeNoFaceCandidates.fetch_add(1, std::memory_order_relaxed);
						else if (incompleteFaceCandidate)
							self->_commandBufferBakeIncompleteFaceCandidates.fetch_add(1, std::memory_order_relaxed);
						else if (!shapeMatched && incompatibleFaceCandidate)
							self->_commandBufferBakeMaterialRejects.fetch_add(1, std::memory_order_relaxed);
						else if (!shapeMatched)
							self->_commandBufferBakeShapeRejects.fetch_add(1, std::memory_order_relaxed);
						else if (!materialMatched)
							self->_commandBufferBakeMaterialRejects.fetch_add(1, std::memory_order_relaxed);
						else if (!ownerResolved)
							self->_commandBufferBakeOwnerRejects.fetch_add(1, std::memory_order_relaxed);
						else if (!raceMatched)
							self->_commandBufferBakeRaceRejects.fetch_add(1, std::memory_order_relaxed);
					}
				} else {
					self->_commandBufferBakeRejected.fetch_add(1, std::memory_order_relaxed);
				}
			}
			t_bakeSelections[t_bakeSelectionDepth++] = selection;
			return;
		}
		if (t_bakeSelectionOverflow != 0) {
			--t_bakeSelectionOverflow;
			self->_commandBufferAssociations.Invalidate(a_record);
			return;
		}
		if (t_bakeSelectionDepth == 0)
			return;
		const auto selection = t_bakeSelections[--t_bakeSelectionDepth];
		t_bakeSelections[t_bakeSelectionDepth] = {};
		if (!a_record)
			return;
		if (!selection.prepassPass) {
			self->_commandBufferAssociations.Invalidate(a_record);
			return;
		}
		self->_commandBufferBakeRecords.fetch_add(1, std::memory_order_relaxed);
		if (selection.catalogGeneration == 0) {
			self->_commandBufferAssociations.Invalidate(a_record);
			return;
		}
		const auto fingerprint = face_sdf::DescribeCommandRecord(a_record);
		if (!fingerprint) {
			self->_commandBufferAssociations.Invalidate(a_record);
			self->_commandBufferBakeRejected.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		const bool selected = selection.profileIndex != face_sdf::kNoProfile;
		if (!selected) {
			self->_commandBufferAssociations.Invalidate(a_record);
			return;
		}
		if (!self->_commandBufferAssociations.Publish(
				a_record, *fingerprint, selection.catalogGeneration,
				selection.profileIndex, selection.profileIdHash)) {
			self->_commandBufferBakeRejected.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		if (selected)
			self->_commandBufferBakeMatched.fetch_add(1, std::memory_order_relaxed);
	}

	void FaceSDF::ObserveCommandBufferReplay(char** a_records, void* a_context, bool a_begin) noexcept
	{
		auto* self = static_cast<FaceSDF*>(a_context);
		if (!self)
			return;
		if (!a_begin) {
			if (t_replayProfileSchedule.owner == self)
				t_replayProfileSchedule.valid = false;
			return;
		}
		t_replayProfileSchedule.owner = self;
		t_replayProfileSchedule.valid = false;
		t_replayProfileSchedule.drawCount = 0;
		const auto profiles = self->_profiles.Load();
		if (!profiles || profiles->catalogGeneration == 0 || profiles->values.size() > 128) {
			self->_commandBufferReplayInvalid.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		std::array<std::uint64_t, 128> hashes{};
		for (std::size_t i = 0; i < profiles->values.size(); ++i)
			hashes[i] = HashProfileId(profiles->values[i].id);
		const auto result = face_sdf::BuildReplaySchedule(
			a_records, self->_commandBufferAssociations, profiles->catalogGeneration,
			std::span(hashes).first(profiles->values.size()), t_replayProfileSchedule.profileByDraw);
		if (!result.valid) {
			self->_commandBufferReplayInvalid.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		t_replayProfileSchedule.catalogGeneration = profiles->catalogGeneration;
		t_replayProfileSchedule.drawCount = result.drawCount;
		t_replayProfileSchedule.valid = true;
		self->_commandBufferReplayRecords.fetch_add(1, std::memory_order_relaxed);
		self->_commandBufferReplayMatchedDraws.fetch_add(result.associatedDrawCount, std::memory_order_relaxed);
		self->_commandBufferReplayUnassociatedDraws.fetch_add(result.unassociatedDrawCount, std::memory_order_relaxed);
	}

	void FaceSDF::BindDraw(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context)
			return;
		const auto stage = engine::GetActiveShaderInjectionStage();
		const auto* defines = engine::GetActiveShaderInjectionVariantDefines(engine::ShaderInjectionTarget::kDeferredPrepass);
		if (!defines)
			return;
		// Both graphics stages must agree with the HLSL profile inputs.
		if (!engine::face_transport::HasFaceSdfProfileInputs(*defines))
			return;
		const bool enabled = IsEnabled() && _resourcesReady.load(std::memory_order_acquire);
		winrt::com_ptr<ID3D11Buffer> selectedConstants;
		winrt::com_ptr<ID3D11ShaderResourceView> selectedTexture;
		std::shared_ptr<ProfileCalibrationUpload> selectedCalibration;
		bool commandBufferRoute = false;
		if (enabled) {
			if (const auto ordinal = engine::GetCurrentCommandBufferReplayDrawOrdinal()) {
				commandBufferRoute = true;
				const auto profiles = _profiles.Load();
				if (profiles && t_replayProfileSchedule.valid && t_replayProfileSchedule.owner == this &&
					profiles->catalogGeneration == t_replayProfileSchedule.catalogGeneration &&
					*ordinal < t_replayProfileSchedule.drawCount) {
					const auto index = t_replayProfileSchedule.profileByDraw[*ordinal];
					if (index != face_sdf::kNoProfile && index < profiles->values.size()) {
						const auto& profile = profiles->values[index];
						if (face_sdf::IsActiveProfile(profile)) {
							selectedConstants = profile.constants;
							selectedCalibration = profile.calibration;
							selectedTexture = profile.srv;
						}
					}
				}
			} else if (t_selection.owner == this && t_selection.pass == engine::GetCurrentImmediatePrepassPass() &&
					   t_selection.eligible && t_selection.texture) {
				selectedConstants = t_selection.constants;
				selectedCalibration = t_selection.calibration;
				selectedTexture = t_selection.texture;
			}
		}
		const bool selected = selectedConstants && selectedTexture;
		if (commandBufferRoute && stage == engine::ShaderStage::kPixel)
			engine::character_inspector::NoteFaceReplay(selected);
		const bool eligible = selected && selectedCalibration && a_context == engine::GetImmediateContext() && HasRGBA8TransportTarget();
		if (selected && !eligible)
			_rt6UnavailableDraws.fetch_add(1, std::memory_order_relaxed);
		// Persistent host PS slots must be explicitly neutralized, even when disabled.
		// Null is also a neutral fallback when initialization did not create the off CB.
		auto* constants = eligible ? selectedConstants.get() : _drawConstantsOff.get();
		if (eligible && stage == engine::ShaderStage::kPixel) {
			const auto calibration = _visualCalibration.load(std::memory_order_acquire);
			selectedCalibration->Apply(a_context, constants, calibration ? *calibration : face_sdf::VisualCalibration{});
		}
		engine::BindInjectionConstantBuffers(a_context, render::kFaceSdfProfileConstantsSlot.first, 1, &constants);
		if (stage != engine::ShaderStage::kPixel) {
			auto* matrixWitness = eligible ? engine::GetParallaxFaceTransportMatrixWitness(a_context, true, false) : nullptr;
			engine::BindInjectionShaderResources(a_context, render::kFaceSdfViewSnapshotSlot.first, 1, &matrixWitness);
			return;
		}
		auto* texture = eligible ? selectedTexture.get() : nullptr;
		engine::BindInjectionShaderResources(a_context, render::kFaceSdfProfileTextureSlot.first, 1, &texture);
		if (eligible)
			engine::ObserveParallaxFaceTransportMatchedDraw(a_context);
		auto* matrixWitness = eligible ? engine::GetParallaxFaceTransportMatrixWitness(a_context, false, false) : nullptr;
		engine::BindInjectionShaderResources(a_context, render::kFaceSdfViewSnapshotSlot.first, 1, &matrixWitness);
		if (!eligible)
			return;
		_shaderBindingCallbackCalls.fetch_add(1, std::memory_order_relaxed);
		auto* sampler = render::GetLinearClampSampler();
		engine::BindInjectionSamplers(a_context, render::kFaceSdfSamplerSlot.first, 1, &sampler);
		if (commandBufferRoute)
			_commandBufferPayloadBindCalls.fetch_add(1, std::memory_order_relaxed);
		else
			_payloadBindCalls.fetch_add(1, std::memory_order_relaxed);
		if (const auto* graphics = engine::GetGraphicsState())
			_payloadFrameStamp.store((static_cast<std::uint64_t>(graphics->frameCount) << 1) | 1u, std::memory_order_release);

		// One sample per route. These are callback-time D3D11 readbacks, not GPU pixel proof.
		const unsigned routeBit = commandBufferRoute ? 2u : 1u;
		if ((_bindingSamples.fetch_or(routeBit, std::memory_order_relaxed) & routeBit) == 0) {
			winrt::com_ptr<ID3D11Buffer> vs;
			winrt::com_ptr<ID3D11Buffer> ps;
			winrt::com_ptr<ID3D11ShaderResourceView> srv;
			winrt::com_ptr<ID3D11ShaderResourceView> vsWitness;
			winrt::com_ptr<ID3D11ShaderResourceView> psWitness;
			winrt::com_ptr<ID3D11SamplerState> boundSampler;
			a_context->VSGetConstantBuffers(render::kFaceSdfProfileConstantsSlot.first, 1, vs.put());
			a_context->PSGetConstantBuffers(render::kFaceSdfProfileConstantsSlot.first, 1, ps.put());
			a_context->PSGetShaderResources(render::kFaceSdfProfileTextureSlot.first, 1, srv.put());
			a_context->PSGetSamplers(render::kFaceSdfSamplerSlot.first, 1, boundSampler.put());
			a_context->VSGetShaderResources(render::kFaceSdfViewSnapshotSlot.first, 1, vsWitness.put());
			a_context->PSGetShaderResources(render::kFaceSdfViewSnapshotSlot.first, 1, psWitness.put());
			L->info("Face SDF binding sample: route={} vs_b8={} ps_b8={} ps_t67={} ps_s6={} matrix_witness={} vs_t68={} ps_t68={} (callback-time only)",
				commandBufferRoute ? "command_buffer" : "immediate", vs.get() == constants, ps.get() == constants,
				srv.get() == texture, sampler && boundSampler.get() == sampler, matrixWitness != nullptr,
				matrixWitness && vsWitness.get() == matrixWitness, matrixWitness && psWitness.get() == matrixWitness);
		}
	}

	void FaceSDF::OnTransportPublication(const engine::PrepassExtraTargetPublication& a_publication) noexcept
	{
		_publicationCallbacks.fetch_add(1, std::memory_order_relaxed);
		g_debugPayloadProbe.Poll(_producerDebugSelected.load(std::memory_order_acquire));
		if (IsEnabled() && _transportContributorActive.load(std::memory_order_relaxed)) {
			const auto sample = _runtimeSummarySamples.fetch_add(1, std::memory_order_relaxed) + 1;
			if (sample == 120 || sample == 600 || sample == 1800) {
				try {
					telemetry::Sink sink;
					CollectTelemetry(sink);
					L->info("Face SDF runtime summary: sample={} frame={} published={} debug_selected={} {}",
						sample, a_publication.frameSerial, a_publication.published,
						_producerDebugSelected.load(std::memory_order_relaxed), sink.ToLine());
				} catch (...) {
				}
			}
		}
		_publishedDebugPayload.store(nullptr, std::memory_order_release);
		const bool coverage = _coverageDebugSelected.load(std::memory_order_acquire);
		if (!coverage)
			g_faceCoveragePreview = {};
		if (!coverage && !_producerDebugSelected.load(std::memory_order_acquire))
			return;
		const auto payloadStamp = (static_cast<std::uint64_t>(a_publication.frameSerial) << 1) | 1u;
		const auto* graphics = engine::GetGraphicsState();
		if (!graphics || !engine::face_transport::CanExposeProducerPayloadDebug(
							 a_publication.published, a_publication.resourceReady,
							 a_publication.actualFormat == DXGI_FORMAT_R8G8B8A8_UNORM, a_publication.rgba8Fallback,
							 _payloadFrameStamp.load(std::memory_order_acquire) == payloadStamp,
							 a_publication.resourceGeneration, a_publication.publishedGeneration, a_publication.publicationId,
							 a_publication.frameSerial, graphics->frameCount)) {
			_debugPublicationRejected.fetch_add(1, std::memory_order_relaxed);
			return;
		}

		auto* const srv = engine::GetPrepassExtraTargetSRV(_transportTarget);
		if (!srv) {
			_debugPublicationRejected.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		D3D11_SHADER_RESOURCE_VIEW_DESC descriptor{};
		srv->GetDesc(&descriptor);
		if (descriptor.Format != DXGI_FORMAT_R8G8B8A8_UNORM) {
			_debugPublicationRejected.fetch_add(1, std::memory_order_relaxed);
			return;
		}

		try {
			auto* texture = coverage ? BuildFaceCoveragePreview(srv) : srv;
			if (!texture) {
				_debugPublicationRejected.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			auto snapshot = std::make_shared<PublishedDebugPayload>();
			snapshot->texture.copy_from(texture);
			snapshot->resourceGeneration = a_publication.resourceGeneration;
			snapshot->publicationId = a_publication.publicationId;
			snapshot->frameSerial = a_publication.frameSerial;
			snapshot->coverage = coverage;
			_publishedDebugPayload.store(std::move(snapshot), std::memory_order_release);
			_debugPublicationAccepted.fetch_add(1, std::memory_order_relaxed);
			if (!coverage)
				g_debugPayloadProbe.Queue(srv, a_publication);
		} catch (...) {
			_debugPublicationRejected.fetch_add(1, std::memory_order_relaxed);
		}
	}

	bool FaceSDF::HasActiveProfile() const noexcept
	{
		if (!IsEnabled() || !_resourcesReady.load(std::memory_order_acquire)) {
			_transportContributorActive.store(false, std::memory_order_release);
			return false;
		}
		const auto profiles = _profiles.Load();
		const bool active = profiles && std::ranges::any_of(profiles->values, face_sdf::IsActiveProfile<Profile>);
		_transportContributorActive.store(active, std::memory_order_release);
		return active;
	}

	std::size_t FaceSDF::CountActiveProfiles() const noexcept
	{
		const auto profiles = _profiles.Load();
		return profiles ? static_cast<std::size_t>(std::ranges::count_if(profiles->values, face_sdf::IsActiveProfile<Profile>)) :
		                  0;
	}

	std::size_t FaceSDF::CountResolvedProfiles() const noexcept
	{
		const auto profiles = _profiles.Load();
		return profiles ? static_cast<std::size_t>(std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.raceFormId != 0;
		})) :
		                  0;
	}

	std::size_t FaceSDF::CountReadyTextures() const noexcept
	{
		const auto profiles = _profiles.Load();
		return profiles ? static_cast<std::size_t>(std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.ddsState == face_sdf::DdsLoadState::kReady && static_cast<bool>(a_profile.srv);
		})) :
		                  0;
	}

	void FaceSDF::LogFinalReadinessIfComplete() noexcept
	{
		const auto profiles = _profiles.Load();
		if (!profiles || !profiles->raceResolutionComplete || !profiles->ddsLoadComplete ||
			_readinessLogged.exchange(true, std::memory_order_acq_rel))
			return;
		const auto openFailed = std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.ddsState == face_sdf::DdsLoadState::kOpenFailed;
		});
		const auto incompatible = std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.ddsState == face_sdf::DdsLoadState::kIncompatible;
		});
		const auto srvFailed = std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.ddsState == face_sdf::DdsLoadState::kSrvCreationFailed;
		});
		L->info(
			"Face SDF final readiness: feature_enabled={} discovered={} parsed={} races_resolved={} textures_ready={} "
			"active_profiles={} dds_open_failed={} dds_incompatible={} srv_failed={} d3d_resources_ready={} d3d_initialization_failed={}",
			IsEnabled(), _profilesDiscovered.load(std::memory_order_acquire), profiles->values.size(),
			CountResolvedProfiles(), CountReadyTextures(), IsEnabled() ? CountActiveProfiles() : 0,
			openFailed, incompatible, srvFailed, profiles->d3dResourcesReady, profiles->d3dInitializationFailed);
	}

	bool FaceSDF::HasRGBA8TransportTarget() const noexcept
	{
		if (!_hasTransportTarget)
			return false;
		auto* view = engine::GetPrepassExtraTargetSRV(_transportTarget);
		if (!view)
			return false;
		D3D11_SHADER_RESOURCE_VIEW_DESC descriptor{};
		view->GetDesc(&descriptor);
		return descriptor.Format == DXGI_FORMAT_R8G8B8A8_UNORM;
	}

	void FaceSDF::BindLighting(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context || !_consumerReady.load(std::memory_order_acquire) || !_consumerConstants)
			return;
		_shaderBindingCallbackCalls.fetch_add(1, std::memory_order_relaxed);
		const bool directional = engine::ActiveShaderInjectionVariantHasDefine(engine::ShaderInjectionTarget::kBsdfLight, "DIRECTIONAL") &&
		                         !engine::ActiveShaderInjectionVariantHasDefine(engine::ShaderInjectionTarget::kBsdfLight, "SHADOW_ONLY");
		auto* matrixWitness = directional && IsEnabled() ? engine::GetParallaxFaceTransportMatrixWitness(a_context, false, true) : nullptr;
		engine::BindInjectionShaderResources(a_context, render::kFaceSdfViewSnapshotSlot.first, 1, &matrixWitness);
		const auto* graphics = engine::GetGraphicsState();
		const bool matchedFrame = graphics && _payloadFrameStamp.load(std::memory_order_acquire) ==
		                                          ((static_cast<std::uint64_t>(graphics->frameCount) << 1) | 1u);
		const bool requested = _lightingPreviewRequested.load(std::memory_order_acquire);
		std::uint64_t generation = 0;
		std::uint64_t publication = 0;
		const bool valid = matrixWitness && directional && IsEnabled() && _resourcesReady.load(std::memory_order_acquire) &&
		                   engine::ValidateParallaxFaceTransportConsumerView(a_context, &generation, &publication, requested && matchedFrame);
		const auto calibration = _visualCalibration.load(std::memory_order_acquire);
		const auto visual = calibration ? *calibration : face_sdf::VisualCalibration{};
		const auto lighting = face_sdf::MakeLightingConstants(valid, requested && matchedFrame, visual);
		if (requested && directional) {
			if (lighting.valid)
				_lightingPreviewBinds.fetch_add(1, std::memory_order_relaxed);
			const auto samples = _lightingPreviewSamples.load(std::memory_order_relaxed);
			if (samples < 8 && (lighting.valid || samples < 2)) {
				_lightingPreviewSamples.fetch_add(1, std::memory_order_relaxed);
				L->info("Face SDF experimental lighting preview: admitted={} matched_frame={} matrix_snapshot={} generation={} publication={} mode={} hybrid_weight={} gpu_matrix_guard=true coverage_verified=false",
					lighting.valid != 0, matchedFrame, matrixWitness != nullptr, generation, publication, lighting.mode, lighting.hybridWeight);
			}
		}
		auto* buffer = lighting.valid ? _consumerConstants.get() : _consumerConstantsOff.get();
		if (!buffer)
			return;
		if (lighting.valid) {
			// ValidateParallaxFaceTransportConsumerView admits only the exact
			// immediate context. Upload only changed values before binding b8.
			std::scoped_lock lock(_lightingUploadMutex);
			if (_uploadedLightingConstants != lighting) {
				a_context->UpdateSubresource(buffer, 0, nullptr, &lighting, 0, 0);
				_uploadedLightingConstants = lighting;
			}
		}
		engine::BindInjectionConstantBuffers(a_context, render::kFaceSdfConsumerConstantsSlot.first, 1, &buffer);
		if (lighting.valid && lighting.preview && lighting.mode != 0) {
			engine::SetFaceSdfCompositeAmbient(visual.ambientResponse);
			if (visual.independentCascadeBypass || visual.ambientResponse != std::array<float, 4>{ 1, 1, 1, 1 })
				engine::RequestFaceSdfMainWitness();
		}
		if (requested && matchedFrame && visual.independentCascadeBypass && IsEnabled() &&
			_resourcesReady.load(std::memory_order_acquire) && (visual.lightingMode == face_sdf::LightingMode::kReplace || (visual.lightingMode == face_sdf::LightingMode::kHybrid && visual.hybridWeight > 0.0f)))
			engine::RequestFaceSdfShadowReceiver();
	}

	bool FaceSDF::ValidateInjectionPrerequisites(std::string& a_error)
	{
		if (!_faceRegistrationsReady.load(std::memory_order_acquire)) {
			a_error = "Face SDF routes and RT6 contributor are unavailable";
			return false;
		}
		return true;
	}

	void FaceSDF::CollectTelemetry(telemetry::Sink& a_sink) const
	{
		const auto profiles = _profiles.Load();
		const auto calibration = _visualCalibration.load(std::memory_order_acquire);
		const auto visual = calibration ? *calibration : face_sdf::VisualCalibration{};
		a_sink.Field("profiles", profiles ? profiles->values.size() : 0)
			.Field("profiles_discovered", _profilesDiscovered.load(std::memory_order_relaxed))
			.Field("profile_files_discovered", _profileFilesDiscovered.load(std::memory_order_relaxed))
			.Field("profiles_parsed", _profilesParsed.load(std::memory_order_relaxed))
			.Field("race_resolution_complete", profiles && profiles->raceResolutionComplete)
			.Field("dds_load_complete", profiles && profiles->ddsLoadComplete)
			.Field("races_resolved", CountResolvedProfiles())
			.Field("textures_ready_profiles", CountReadyTextures())
			.Field("active_profiles", IsEnabled() ? CountActiveProfiles() : 0)
			.Field("resources_ready", _resourcesReady.load(std::memory_order_relaxed))
			.Field("consumer_ready", _consumerReady.load(std::memory_order_relaxed))
			.Field("experimental_lighting_preview", _lightingPreviewRequested.load(std::memory_order_relaxed))
			.Field("experimental_lighting_preview_binds", _lightingPreviewBinds.load(std::memory_order_relaxed))
			.Field("visual_strength_scale", visual.strengthScale)
			.Field("visual_softness_scale", visual.softnessScale)
			.Field("visual_threshold_bias_degrees", visual.thresholdBiasDegrees)
			.Field("visual_swap_sides", visual.swapSides)
			.Field("visual_lighting_mode", static_cast<std::uint32_t>(visual.lightingMode))
			.Field("visual_hybrid_weight", visual.hybridWeight)
			.Field("visual_direct_intensity", visual.directIntensity)
			.Field("visual_shadow_floor", visual.shadowFloor)
			.Field("visual_native_wrap_weight", visual.nativeWrapWeight)
			.Field("visual_native_fresnel_weight", visual.nativeFresnelWeight)
			.Field("visual_specular_weight", visual.specularWeight)
			.Field("visual_force_fully_lit", visual.forceFullyLit)
			.Field("visual_direct_contrast", visual.directContrast)
			.Field("visual_shadow_map_bypass", visual.shadowMapBypass)
			.Field("independent_cascade_bypass_requested", visual.independentCascadeBypass)
			.Field("independent_cascade_binding_successes", engine::FaceSdfShadowBindingsSucceeded())
			.Field("visual_lighting_debug", static_cast<std::uint32_t>(visual.lightingDebug))
			.Field("profile_match_route", std::string_view("immediate_setup_geometry_and_command_buffer_single_draw_records"))
			.Field("immediate_setup_calls", _immediateSetupCalls.load(std::memory_order_relaxed))
			.Field("immediate_null_render_pass", _immediateNullPass.load(std::memory_order_relaxed))
			.Field("immediate_null_geometry", _immediateNullGeometry.load(std::memory_order_relaxed))
			.Field("immediate_empty_geometry_name", _immediateEmptyGeometryName.load(std::memory_order_relaxed))
			.Field("immediate_face_descriptor_candidates", _immediateFaceDescriptorCandidates.load(std::memory_order_relaxed))
			.Field("immediate_face_material_candidates", _immediateFaceMaterialCandidates.load(std::memory_order_relaxed))
			.Field("immediate_geometry_samples", _immediateGeometrySamples.load(std::memory_order_relaxed))
			.Field("immediate_no_face_candidate", _immediateNoFaceCandidateDraws.load(std::memory_order_relaxed))
			.Field("immediate_incomplete_face_candidates", _immediateIncompleteFaceCandidates.load(std::memory_order_relaxed))
			.Field("immediate_disabled_draws", _immediateDisabledDraws.load(std::memory_order_relaxed))
			.Field("immediate_resources_not_ready_draws", _immediateResourcesNotReadyDraws.load(std::memory_order_relaxed))
			.Field("immediate_profile_matched_draws", _profileMatchedDraws.load(std::memory_order_relaxed))
			.Field("immediate_payload_bind_calls", _payloadBindCalls.load(std::memory_order_relaxed))
			.Field("immediate_fallback_draws", _fallbackDraws.load(std::memory_order_relaxed))
			.Field("immediate_shape_mismatch_draws", _shapeMismatchDraws.load(std::memory_order_relaxed))
			.Field("immediate_material_descriptor_mismatch_draws", _materialMismatchDraws.load(std::memory_order_relaxed))
			.Field("immediate_ownership_unresolved_draws", _ownershipUnresolvedDraws.load(std::memory_order_relaxed))
			.Field("immediate_race_mismatch_draws", _raceMismatchDraws.load(std::memory_order_relaxed))
			.Field("immediate_no_active_profile_draws", _noActiveProfileDraws.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_records", _commandBufferBakeRecords.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_observer_calls", _commandBufferBakeObserverCalls.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_null_render_pass", _commandBufferBakeNullPass.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_null_geometry", _commandBufferBakeNullGeometry.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_empty_geometry_name", _commandBufferBakeEmptyGeometryName.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_face_descriptor_candidates", _commandBufferBakeFaceDescriptorCandidates.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_face_material_candidates", _commandBufferBakeFaceMaterialCandidates.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_geometry_samples", _commandBufferBakeGeometrySamples.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_no_face_candidates", _commandBufferBakeNoFaceCandidates.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_incomplete_face_candidates", _commandBufferBakeIncompleteFaceCandidates.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_profile_matches", _commandBufferBakeMatched.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_rejected", _commandBufferBakeRejected.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_no_active_profile", _commandBufferBakeNoActiveProfile.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_shape_rejects", _commandBufferBakeShapeRejects.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_material_rejects", _commandBufferBakeMaterialRejects.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_owner_rejects", _commandBufferBakeOwnerRejects.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_race_rejects", _commandBufferBakeRaceRejects.load(std::memory_order_relaxed))
			.Field("command_buffer_bake_ambiguous", _commandBufferBakeAmbiguous.load(std::memory_order_relaxed))
			.Field("command_buffer_replay_records", _commandBufferReplayRecords.load(std::memory_order_relaxed))
			.Field("command_buffer_replay_profile_matched_draws", _commandBufferReplayMatchedDraws.load(std::memory_order_relaxed))
			.Field("command_buffer_replay_unassociated_draws", _commandBufferReplayUnassociatedDraws.load(std::memory_order_relaxed))
			.Field("command_buffer_replay_invalid", _commandBufferReplayInvalid.load(std::memory_order_relaxed))
			.Field("command_buffer_payload_bind_calls", _commandBufferPayloadBindCalls.load(std::memory_order_relaxed))
			.Field("transport_contributor_active", _transportContributorActive.load(std::memory_order_relaxed))
			.Field("shader_binding_callback_calls", _shaderBindingCallbackCalls.load(std::memory_order_relaxed))
			.Field("rt6_unavailable_draws", _rt6UnavailableDraws.load(std::memory_order_relaxed))
			.Field("profile_constant_buffer_creation_failures", _profileConstantsFailures.load(std::memory_order_relaxed))
			.Field("publication_callbacks", _publicationCallbacks.load(std::memory_order_relaxed))
			.Field("debug_publication_accepted", _debugPublicationAccepted.load(std::memory_order_relaxed))
			.Field("debug_publication_rejected", _debugPublicationRejected.load(std::memory_order_relaxed))
			.Field("command_buffer_policy", std::string_view("record_order_profile_association; invalid_or_ambiguous_records_native_fallback"))
			.Field("lighting_consumer_veto", std::string_view("view_identity_and_writer_coverage_unverified"));
	}

	std::string FaceSDF::GetFeatureSummary() const
	{
		const auto profiles = _profiles.Load();
		const auto discovered = _profilesDiscovered.load(std::memory_order_acquire);
		const auto loaded = _profilesParsed.load(std::memory_order_acquire);
		const auto races = CountResolvedProfiles();
		const auto textures = CountReadyTextures();
		const auto active = IsEnabled() ? CountActiveProfiles() : 0;
		const bool raceDone = profiles && profiles->raceResolutionComplete;
		const bool ddsDone = profiles && profiles->ddsLoadComplete;
		const auto raceFailures = loaded > races ? loaded - races : 0;
		const auto ddsFailures = loaded > textures ? loaded - textures : 0;
		const auto status = !IsEnabled() ? std::string("disabled") :
		                    active != 0  ? std::string("ready") :
		                    loaded == 0  ? std::string("no valid Profiles; Native fallback") :
		                    !raceDone    ? std::string("waiting for DataLoaded") :
		                    !ddsDone     ? std::string("waiting for D3D11 resources") :
		                                   std::format("Native fallback (Race failures {}, DDS failures {}, D3D init failed {})",
											   raceFailures, ddsFailures, profiles->d3dInitializationFailed);
		return std::format("Profiles loaded: {} (discovered {}) | Race resolved: {} | Textures ready: {} | Active profiles: {} | {}",
			loaded, discovered, races, textures, active, status);
	}

	void FaceSDF::DrawSettings()
	{
		engine::character_inspector::DrawSettings();
		const auto summary = GetFeatureSummary();
		dmui::ui::TextWrapped("%s", summary.c_str());
		using face_sdf::LightingMode;
		using face_sdf::Settings;
		settings::SettingsEdit edit{ *this };
		const auto settingsRows = edit.Bind(_live);
		auto& draft = settingsRows.Values();
		DMUI_StyleMetrics style{};
		(void)dmui::ui::GetStyleMetrics(style);
		const auto buttonWidth = [&](const char* a_label) {
			return dmui::ui::CalcTextSize(a_label, nullptr, true).x + 2 * style.framePadding.x;
		};
		const auto choiceButton = [&](const char* a_label, bool a_selected, float& a_remaining) {
			const float width = std::min(buttonWidth(a_label), std::max(1.0f, dmui::ui::GetContentRegionAvail().x));
			if (a_remaining >= width + style.itemSpacing.x) {
				dmui::ui::SameLine();
				a_remaining -= width + style.itemSpacing.x;
			} else {
				a_remaining = dmui::ui::GetContentRegionAvail().x - width;
			}
			if (a_selected)
				dmui::ui::PushStyleColor(dmui::ui::Color::kButton, dmui::ui::GetStyleColor(dmui::ui::Color::kButtonActive));
			const bool pressed = dmui::ui::Button(a_label, { width, 0 });
			if (a_selected)
				dmui::ui::PopStyleColor();
			return pressed;
		};

		dmui::ui::TextWrapped("Persistent lighting settings");
		settingsRows(&Settings::strengthScale);
		settingsRows(&Settings::softnessScale);
		settingsRows(&Settings::thresholdBiasDegrees);
		settingsRows(&Settings::swapSides);
		dmui::ui::TextWrapped("Experimental lighting settings");
		settingsRows(&Settings::experimentalPreview);
		float modeRow = -1.0f;
		for (const auto& [label, mode] : std::array{
				 std::pair{ "Multiply##FaceSdfLightingMode", LightingMode::kMultiply },
				 std::pair{ "Hybrid##FaceSdfLightingMode", LightingMode::kHybrid },
				 std::pair{ "Replace##FaceSdfLightingMode", LightingMode::kReplace } }) {
			if (choiceButton(label, draft.lightingMode == mode, modeRow)) {
				draft.lightingMode = mode;
				edit.Apply({ true, true });
			}
		}
		const auto modeName = draft.lightingMode == LightingMode::kReplace ? "Replace" : draft.lightingMode == LightingMode::kHybrid ? "Hybrid" :
		                                                                                                                               "Multiply";
		dmui::ui::TextWrapped("Lighting mode: %s", modeName);
		if (draft.lightingMode == LightingMode::kHybrid)
			settingsRows(&Settings::hybridWeight);
		settingsRows(&Settings::directIntensity);
		settingsRows(&Settings::shadowFloor);
		settingsRows(&Settings::directContrast);
		dmui::ui::TextWrapped("Tint RGB (0-255). Drag or Ctrl-click to type.");
		const auto tintEditor = [&](const char* a_label, settings::Float3& a_color) {
			const std::string reset = std::string("Reset##") + a_label;
			const float availableTitle = dmui::ui::GetContentRegionAvail().x;
			const float swatchSize = std::max(1.0f, std::min(dmui::ui::GetFrameHeight(), availableTitle));
			const auto origin = dmui::ui::GetCursorScreenPos();
			const dmui::ui::Vec2 limit{ origin.x + swatchSize, origin.y + swatchSize };
			const auto component = [](float a_value) { return static_cast<std::uint32_t>(std::lround(a_value * 255.0f)); };
			const auto color = 0xff000000u | component(a_color[0]) | (component(a_color[1]) << 8) | (component(a_color[2]) << 16);
			dmui::ui::WindowDrawList().AddRectFilled(origin, limit, color);
			dmui::ui::WindowDrawList().AddRect(origin, limit, 0xff808080u);
			dmui::ui::Dummy({ swatchSize, swatchSize });
			const float titleWidth = dmui::ui::CalcTextSize(a_label).x;
			const bool inlineTitle = availableTitle >= swatchSize + style.itemSpacing.x + titleWidth;
			if (inlineTitle)
				dmui::ui::SameLine();
			dmui::ui::TextWrapped("%s", a_label);
			const float occupied = titleWidth + (inlineTitle ? swatchSize + style.itemSpacing.x : 0.0f);
			if (availableTitle >= occupied + style.itemSpacing.x + buttonWidth(reset.c_str()))
				dmui::ui::SameLine();
			bool changed = dmui::ui::Button(reset.c_str());
			bool completed = changed;
			if (changed)
				a_color = { 1, 1, 1 };

			constexpr std::array channels{ "R %d", "G %d", "B %d" };
			constexpr int minimum = 0, maximum = 255;
			const float available = dmui::ui::GetContentRegionAvail().x;
			const float preferredWidth = dmui::ui::CalcTextSize("R 255").x + 4 * style.framePadding.x;
			const bool inlineChannels = available >= 3 * preferredWidth + 2 * style.itemSpacing.x;
			for (std::size_t i = 0; i < channels.size(); ++i) {
				if (i != 0 && inlineChannels)
					dmui::ui::SameLine();
				const auto label = std::format("##{}:{}", a_label, i);
				dmui::ui::SetNextItemWidth(std::max(1.0f, std::min(available, preferredWidth)));
				int value = static_cast<int>(std::lround(a_color[i] * 255.0f));
				if (dmui::ui::DragScalar(label.c_str(), &value, 1.0f, &minimum, &maximum, channels[i], dmui::ui::SliderFlags::kAlwaysClamp)) {
					a_color[i] = static_cast<float>(std::clamp(value, minimum, maximum)) / 255.0f;
					changed = true;
				}
				completed |= dmui::ui::IsItemDeactivatedAfterEdit();
			}
			edit.Apply({ changed, completed });
		};
		tintEditor("Lit tint (sRGB)", draft.litTint);
		tintEditor("Shadow tint (sRGB)", draft.shadowTint);
		dmui::ui::TextWrapped("Ambient Lighting (experimental OG + SSGI composite)");
		settingsRows(&Settings::ambientIntensity);
		settingsRows(&Settings::ambientNormalInfluence);
		settingsRows(&Settings::iblInfluence);
		settingsRows(&Settings::ambientColorInfluence);
		const auto ambientStatus = std::format("Ambient successful CPU bindings this session: {}", _ambientBindings.load(std::memory_order_relaxed));
		settingsRows(&Settings::nativeWrapWeight);
		settingsRows(&Settings::nativeFresnelWeight);
		settingsRows(&Settings::specularWeight);
		if (draft.experimentalPreview && draft.lightingMode != LightingMode::kMultiply)
			settingsRows(&Settings::independentCascadeBypass);
		const auto bindingStatus = std::format("Independent cascade successful CPU bindings this session: {}", engine::FaceSdfShadowBindingsSucceeded());
		if (dmui::ui::Button("Reset Lighting Settings")) {
			draft = _live.DefaultSettings();
			edit.Apply({ true, true });
		}

		dmui::ui::TextWrapped("Session-only diagnostics");
		const auto previous = _visualCalibration.load(std::memory_order_acquire);
		auto diagnostics = previous ? *previous : face_sdf::VisualCalibration{};
		bool changed = dmui::ui::Checkbox("Force fully lit (SDF factor only)", &diagnostics.forceFullyLit);
		changed |= dmui::ui::Checkbox("Main cascade shadow map bypass", &diagnostics.shadowMapBypass);
		using face_sdf::LightingDebugMode;
		const std::array debugNames{ "Off", "Consumer validity", "Applied SDF factor", "Cascade shadow visibility", "Consumer rejection reason" };
		const auto debugIndex = static_cast<std::size_t>(diagnostics.lightingDebug);
		dmui::ui::TextWrapped("Directional pass debug: %s", debugNames[debugIndex < debugNames.size() ? debugIndex : 0]);
		float debugRow = -1.0f;
		for (std::size_t i = 0; i < debugNames.size(); ++i) {
			const auto label = std::format("{}##FaceSdfLightingDebug", debugNames[i]);
			if (choiceButton(label.c_str(), debugIndex == i, debugRow)) {
				diagnostics.lightingDebug = static_cast<LightingDebugMode>(i);
				changed = true;
			}
		}
		if (choiceButton("Reset Diagnostics", false, debugRow)) {
			diagnostics.forceFullyLit = false;
			diagnostics.shadowMapBypass = false;
			diagnostics.lightingDebug = LightingDebugMode::kOff;
			changed = true;
		}
		if (changed) {
			std::scoped_lock lock(_lightingSettingsMutex);
			const auto latest = _visualCalibration.load(std::memory_order_acquire);
			auto calibration = latest ? *latest : face_sdf::VisualCalibration{};
			calibration.forceFullyLit = diagnostics.forceFullyLit;
			calibration.shadowMapBypass = diagnostics.shadowMapBypass;
			calibration.lightingDebug = diagnostics.lightingDebug;
			_visualCalibration.store(std::make_shared<const face_sdf::VisualCalibration>(calibration), std::memory_order_release);
		}
		if (!dmui::ui::CollapsingHeader("Detailed diagnostics"))
			return;
		dmui::ui::TextWrapped("%s", ambientStatus.c_str());
		dmui::ui::TextWrapped("%s", bindingStatus.c_str());
		const auto immediateDiagnostics = std::format(
			"Immediate: setup={} matched={} binds={}; Face descriptor/material candidates={}/{} samples={}; no-Face={} incomplete={} null pass/geometry/name={}/{}/{}; rejects shape/material/owner/race={}/{}/{}/{}; RT6 unavailable={}",
			static_cast<unsigned long long>(_immediateSetupCalls.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_profileMatchedDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_payloadBindCalls.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateFaceDescriptorCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateFaceMaterialCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateGeometrySamples.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateNoFaceCandidateDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateIncompleteFaceCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateNullPass.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateNullGeometry.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_immediateEmptyGeometryName.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_shapeMismatchDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_materialMismatchDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_ownershipUnresolvedDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_raceMismatchDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_rt6UnavailableDraws.load(std::memory_order_relaxed)));
		dmui::ui::TextWrapped("%s", immediateDiagnostics.c_str());
		dmui::ui::TextWrapped(
			"RT6: contributor active=%s; shader callbacks=%llu; publication callbacks=%llu; debug publication accepted=%llu rejected=%llu. Counts are since startup.",
			_transportContributorActive.load(std::memory_order_relaxed) ? "yes" : "no",
			static_cast<unsigned long long>(_shaderBindingCallbackCalls.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_publicationCallbacks.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_debugPublicationAccepted.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_debugPublicationRejected.load(std::memory_order_relaxed)));
		const auto commandBufferDiagnostics = std::format(
			"CommandBuffer: observer={} baked={} Face descriptor/material candidates={}/{} samples={}; no-Face={} incomplete={} null pass/geometry/name={}/{}/{}; matched={} record rejects={} no-profile={} rejects shape/material/owner/race={}/{}/{}/{} ambiguous={}; replay lists={} matched={} unassociated={} invalid={} binds={}",
			static_cast<unsigned long long>(_commandBufferBakeObserverCalls.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeRecords.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeFaceDescriptorCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeFaceMaterialCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeGeometrySamples.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeNoFaceCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeIncompleteFaceCandidates.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeNullPass.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeNullGeometry.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeEmptyGeometryName.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeMatched.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeRejected.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeNoActiveProfile.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeShapeRejects.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeMaterialRejects.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeOwnerRejects.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeRaceRejects.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferBakeAmbiguous.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferReplayRecords.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferReplayMatchedDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferReplayUnassociatedDraws.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferReplayInvalid.load(std::memory_order_relaxed)),
			static_cast<unsigned long long>(_commandBufferPayloadBindCalls.load(std::memory_order_relaxed)));
		dmui::ui::TextWrapped("%s", commandBufferDiagnostics.c_str());
	}

	std::span<const FeatureDebugView> FaceSDF::GetDebugViews() const noexcept
	{
		static constexpr std::array views{ FeatureDebugView{
											   .id = "producer_payload",
											   .label = "Producer Payload Debug: RT6 R=Parallax, G=FaceSDF factor, B=valid marker; not final lighting",
											   .kind = FeatureDebugViewKind::kTexturePreview,
											   .textureProvider = [](const Feature& a_feature) {
												   return static_cast<const FaceSDF&>(a_feature).GetProducerPayloadDebugTexture();
											   } },
			FeatureDebugView{ .id = "coverage_control", .label = "Face Coverage Debug (control; producer marker only)", .kind = FeatureDebugViewKind::kTexturePreview, .textureProvider = [](const Feature& a_feature) {
								 return static_cast<const FaceSDF&>(a_feature).GetProducerPayloadDebugTexture();
							 },
				.sessionOnly = true } };
		return views;
	}

	void FaceSDF::OnDebugViewSelected(std::uint32_t) noexcept
	{
		const auto index = GetDebugView();
		const auto views = GetDebugViews();
		const bool selected = index != 0 && index <= views.size() && views[index - 1].id == "producer_payload";
		_producerDebugSelected.store(selected, std::memory_order_release);
		const bool coverage = index != 0 && index <= views.size() && views[index - 1].id == "coverage_control";
		_coverageDebugSelected.store(coverage, std::memory_order_release);
		_publishedDebugPayload.store(nullptr, std::memory_order_release);
	}

	FeatureDebugTexture FaceSDF::GetProducerPayloadDebugTexture() const
	{
		FeatureDebugTexture result{ .unavailableText = "No current-frame Face SDF payload publication is available." };
		if ((!_producerDebugSelected.load(std::memory_order_acquire) && !_coverageDebugSelected.load(std::memory_order_acquire)) || !_hasTransportTarget)
			return result;
		const auto snapshot = _publishedDebugPayload.load(std::memory_order_acquire);
		const auto* graphics = engine::GetGraphicsState();
		if (!snapshot || !graphics || snapshot->frameSerial != graphics->frameCount ||
			snapshot->resourceGeneration == 0 || snapshot->publicationId == 0 || !snapshot->texture ||
			snapshot->coverage != _coverageDebugSelected.load(std::memory_order_acquire))
			return result;
		winrt::com_ptr<ID3D11Resource> resource;
		snapshot->texture->GetResource(resource.put());
		if (!resource)
			return result;
		auto texture = resource.try_as<ID3D11Texture2D>();
		if (!texture)
			return result;
		D3D11_TEXTURE2D_DESC desc{};
		texture->GetDesc(&desc);
		if (desc.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
			return { .unavailableText = "Face SDF payload preview requires the published RGBA8 target; R8 fallback is unavailable." };
		result.texture = snapshot->texture.get();
		result.width = desc.Width;
		result.height = desc.Height;
		result.unavailableText = "RT6 payload texture is unavailable.";
		result.lifetime = snapshot;
		return result;
	}

	namespace
	{
		struct AutoRegister
		{
			AutoRegister() { FeatureManager::Get().Register(FaceSDF::GetSingleton()); }
		};
		static AutoRegister g_autoRegister;
	}
}
