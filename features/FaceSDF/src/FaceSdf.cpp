#include "FaceSdf.h"

#include "FaceSdfContract.h"
#include "Log.h"
#include "Render/Annotation.h"
#include "Render/Engine.h"
#include "Render/FaceTransportPublicationContract.h"
#include "Render/FeatureShaderBindings.h"
#include "Render/PrepassTechnique.h"
#include "Render/ShaderInjection.h"
#include "Render/ShaderSubclassHooks.h"
#include "Render/SubstrateSlots.h"
#include "Telemetry/Telemetry.h"
#include "Utils/CSBuffer.h"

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
#include "RE/T/TESDataHandler.h"
#include "RE/T/TESObjectREFR.h"
#include "RE/T/TESRace.h"

namespace cs::features
{
	struct FaceSDF::Profile : face_sdf::ProfileDefinition
	{
		std::uint32_t raceFormId = 0;
		winrt::com_ptr<ID3D11ShaderResourceView> srv;
	};

	struct FaceSDF::ProfileSet
	{
		std::vector<Profile> values;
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
	};

	namespace
	{
		auto* L = cs::log::Get("cs.feature.facesdf");
		constexpr std::size_t kSelectionStackCapacity = 16;

		struct ImmediateSelection
		{
			FaceSDF* owner = nullptr;
			RE::BSRenderPass* pass = nullptr;
			std::array<float, 24> constants{};
			winrt::com_ptr<ID3D11ShaderResourceView> texture;
			bool eligible = false;
		};
		thread_local ImmediateSelection t_selection;
		thread_local std::array<ImmediateSelection, kSelectionStackCapacity> t_selectionStack{};
		thread_local std::size_t t_selectionDepth = 0;
		thread_local std::size_t t_selectionOverflow = 0;

		template <class Profile>
		bool MatchesExplicitProfile(RE::BSRenderPass* a_pass, const Profile& a_profile, RE::Actor*& a_actor) noexcept
		{
			a_actor = nullptr;
			if (!a_pass || !a_pass->geometry)
				return false;
			const auto* shapeName = a_pass->geometry->name.c_str();
			if (!shapeName || std::string_view(shapeName) != a_profile.shape)
				return false;
			auto* property = netimmerse_cast<RE::BSLightingShaderProperty*>(a_pass->GetShaderProperty());
			auto* material = property ? static_cast<RE::BSLightingShaderMaterialBase*>(property->material) : nullptr;
			if (!material || !face_sdf::IsFacePassDescriptorCompatible(
								 a_pass->passEnum, material->GetFeature() == RE::BSShaderMaterial::Feature::kFace))
				return false;
			auto* reference = RE::TESObjectREFR::FindReferenceFor3D(a_pass->geometry);
			a_actor = reference ? reference->As<RE::Actor>() : nullptr;
			return a_actor && a_actor->race && a_actor->race->GetFormID() == a_profile.raceFormId;
		}

	}

	FaceSDF* FaceSDF::GetSingleton()
	{
		static FaceSDF instance;
		return &instance;
	}

	bool FaceSDF::Configure(const toml::table& a_config, std::string& a_error)
	{
		a_error.clear();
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
		parsed->values.reserve(catalog.profiles.size());
		for (auto& definition : catalog.profiles) {
			Profile profile;
			static_cast<face_sdf::ProfileDefinition&>(profile) = std::move(definition);
			parsed->values.push_back(std::move(profile));
		}
		_profiles.store(std::shared_ptr<const ProfileSet>(std::move(parsed)), std::memory_order_release);
		{
			std::scoped_lock lock(_telemetryMutex);
			_configurationState = catalog.profiles.empty() ? "no_valid_profiles_native_fallback" : "profiles_parsed_waiting_for_data_loaded";
		}
		_resourcesReady.store(false, std::memory_order_release);
		_racesResolved.store(0, std::memory_order_release);
		_texturesReadyProfiles.store(0, std::memory_order_release);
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
				}
			})) {
			FailLoad("Face SDF shader contribution registration failed.");
			return;
		}
		if (!engine::RegisterPrepassImmediateDrawCallback(*this, &PrepareImmediateDraw, this)) {
			FailLoad("Face SDF could not join the existing immediate prepass SetupGeometry hook.");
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
		ShaderInjectionFeature::_registrationsReady.store(true, std::memory_order_release);
	}

	void FaceSDF::OnDataLoaded()
	{
		auto current = _profiles.load(std::memory_order_acquire);
		auto resolved = std::make_shared<ProfileSet>();
		if (current)
			resolved->values = current->values;
		auto* handler = RE::TESDataHandler::GetSingleton();
		std::size_t count = 0;
		for (auto& profile : resolved->values) {
			auto* form = handler ? handler->LookupForm(profile.raceLocalFormId, profile.racePlugin) : nullptr;
			auto* race = form ? form->As<RE::TESRace>() : nullptr;
			if (!race) {
				L->warn("Ignoring Face SDF profile {}: race {}:{:06X} is missing or not a RACE", profile.id, profile.racePlugin, profile.raceLocalFormId);
				continue;
			}
			profile.raceFormId = race->GetFormID();
			++count;
		}
		_racesResolved.store(count, std::memory_order_release);
		_profiles.store(std::shared_ptr<const ProfileSet>(std::move(resolved)), std::memory_order_release);
		{
			std::scoped_lock lock(_telemetryMutex);
			_configurationState = count == 0 ? "profiles_unresolved" : "profiles_resolved";
		}
		L->info("Face SDF race resolution: profiles_resolved={} profiles_loaded={}", count, _profilesParsed.load(std::memory_order_acquire));
	}

	void FaceSDF::OnD3D11Ready(IDXGIAdapter*, ID3D11Device* a_device)
	{
		if (!ShaderInjectionFeature::_registrationsReady.load(std::memory_order_acquire) || !a_device)
			return;
		try {
			auto drawDesc = buffer::ConstantBufferDesc<DrawConstants>();
			DX::ThrowIfFailed(a_device->CreateBuffer(&drawDesc, nullptr, _drawConstants.put()));
			cs::render::annotation::SetName(_drawConstants.get(), "FaceSDF/DrawConstants");
			const std::array<std::byte, buffer::GetCBufferSize(sizeof(DrawConstants))> drawOff{};
			auto drawOffDesc = buffer::ConstantBufferDesc<DrawConstants>(false);
			D3D11_SUBRESOURCE_DATA drawOffData{ .pSysMem = drawOff.data() };
			DX::ThrowIfFailed(a_device->CreateBuffer(&drawOffDesc, &drawOffData, _drawConstantsOff.put()));
			cs::render::annotation::SetName(_drawConstantsOff.get(), "FaceSDF/DrawConstantsOff");
			struct alignas(16) ConsumerConstants
			{
				std::uint32_t valid = 0;
				std::uint32_t padding[15]{};
			};
			static_assert(sizeof(ConsumerConstants) == buffer::GetCBufferSize(16));
			auto consumerDesc = buffer::ConstantBufferDesc<ConsumerConstants>();
			consumerDesc.Usage = D3D11_USAGE_DEFAULT;
			consumerDesc.CPUAccessFlags = 0;
			const ConsumerConstants consumerOn{ .valid = 1 };
			const ConsumerConstants consumerOff{};
			D3D11_SUBRESOURCE_DATA consumerOnData{ .pSysMem = &consumerOn };
			D3D11_SUBRESOURCE_DATA consumerOffData{ .pSysMem = &consumerOff };
			DX::ThrowIfFailed(a_device->CreateBuffer(&consumerDesc, &consumerOnData, _consumerConstants.put()));
			DX::ThrowIfFailed(a_device->CreateBuffer(&consumerDesc, &consumerOffData, _consumerConstantsOff.put()));
			cs::render::annotation::SetName(_consumerConstants.get(), "FaceSDF/ConsumerConstants");
			cs::render::annotation::SetName(_consumerConstantsOff.get(), "FaceSDF/ConsumerConstantsOff");
			auto current = _profiles.load(std::memory_order_acquire);
			auto prepared = std::make_shared<ProfileSet>();
			if (current)
				prepared->values = current->values;
			std::size_t loaded = 0;
			for (auto& profile : prepared->values) {
				if (!profile.raceFormId) {
					L->warn("Skipping Face SDF texture load for unresolved race profile {}", profile.id);
					continue;
				}
				DirectX::ScratchImage image;
				DirectX::TexMetadata metadata{};
				if (FAILED(DirectX::LoadFromDDSFile(profile.texturePath.c_str(), DirectX::DDS_FLAGS_NONE, &metadata, image)) ||
					metadata.dimension != DirectX::TEX_DIMENSION_TEXTURE2D || metadata.arraySize != 1 ||
					!face_sdf::IsTextureFormatCompatible(profile.encoding, static_cast<unsigned int>(metadata.format))) {
					L->warn("Ignoring Face SDF profile {}: DDS format does not match its encoding", profile.id);
					continue;
				}
				try {
					winrt::com_ptr<ID3D11ShaderResourceView> srv;
					DX::ThrowIfFailed(DirectX::CreateShaderResourceView(a_device, image.GetImages(), image.GetImageCount(), metadata, srv.put()));
					cs::render::annotation::SetName(srv.get(), std::format("FaceSDF/{}", profile.id));
					profile.srv = std::move(srv);
					++loaded;
				} catch (const std::exception& error) {
					L->warn("Ignoring Face SDF profile {}: DDS resource creation failed: {}", profile.id, error.what());
				}
			}
			_profiles.store(std::shared_ptr<const ProfileSet>(std::move(prepared)), std::memory_order_release);
			_texturesReadyProfiles.store(loaded, std::memory_order_release);
			_resourcesReady.store(loaded != 0, std::memory_order_release);
			_consumerReady.store(true, std::memory_order_release);
			Log()->info(
				"Face SDF initialization: shader_registration=succeeded feature_effective_enabled={} profiles_discovered={} "
				"profiles_loaded={} races_resolved={} dds_resource_ready={} textures_ready={} profile_files={}",
				IsEnabled(),
				_profilesDiscovered.load(std::memory_order_acquire),
				_profilesParsed.load(std::memory_order_acquire),
				_racesResolved.load(std::memory_order_acquire),
				_resourcesReady.load(std::memory_order_acquire),
				loaded,
				_profileFilesDiscovered.load(std::memory_order_acquire));
			{
				std::scoped_lock lock(_telemetryMutex);
				_configurationState = loaded == 0 ?
				                          (_profilesParsed.load(std::memory_order_relaxed) == 0 ? "no_valid_profiles_native_fallback" : "profiles_without_valid_sdf_resource") :
				                          "profiles_ready";
			}
			L->info("Face SDF readiness: feature_effective_enabled={} active_profiles={}", IsEnabled(), IsEnabled() ? CountActiveProfiles() : 0);
		} catch (const std::exception& a_error) {
			L->error("Face SDF resources unavailable; keeping Native rendering: {}", a_error.what());
			_resourcesReady.store(false, std::memory_order_release);
			_texturesReadyProfiles.store(0, std::memory_order_release);
			_consumerReady.store(false, std::memory_order_release);
			_consumerConstants = nullptr;
			_consumerConstantsOff = nullptr;
		}
	}

	bool FaceSDF::IsCandidatePass(RE::BSRenderPass* a_pass, const Profile& a_profile, RE::Actor*& a_actor) noexcept
	{
		return MatchesExplicitProfile(a_pass, a_profile, a_actor);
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
		if (!self->IsEnabled() || !self->_resourcesReady.load(std::memory_order_acquire))
			return;
		const auto profiles = self->_profiles.load(std::memory_order_acquire);
		if (!profiles)
			return;
		for (const auto& profile : profiles->values) {
			RE::Actor* actor = nullptr;
			if (!profile.raceFormId || !profile.srv || !IsCandidatePass(a_pass, profile, actor))
				continue;
			auto& constants = t_selection.constants;
			std::copy(profile.forward.begin(), profile.forward.end(), constants.begin());
			std::copy(profile.right.begin(), profile.right.end(), constants.begin() + 4);
			std::copy(profile.up.begin(), profile.up.end(), constants.begin() + 8);
			std::copy(profile.uvScaleBias.begin(), profile.uvScaleBias.end(), constants.begin() + 12);
			constants[16] = 1.0f;
			constants[17] = profile.softness;
			constants[18] = profile.strength;
			constants[19] = profile.encoding == face_sdf::TextureEncoding::kAngleThresholdCoverage ? 1.0f : 0.0f;
			constants[20] = profile.coverageThreshold;
			constants[21] = profile.angleBias;
			t_selection.texture = profile.srv;
			t_selection.eligible = true;
			self->_profileMatchedDraws.fetch_add(1, std::memory_order_relaxed);
			return;
		}
		self->_fallbackDraws.fetch_add(1, std::memory_order_relaxed);
	}

	void FaceSDF::BindDraw(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context || !_drawConstants)
			return;
		const bool eligible = t_selection.owner == this && t_selection.pass == engine::GetCurrentImmediatePrepassPass() &&
		                      t_selection.eligible && IsEnabled() && _resourcesReady.load(std::memory_order_acquire) &&
		                      HasRGBA8TransportTarget();
		auto* constants = _drawConstantsOff.get();
		if (eligible) {
			D3D11_MAPPED_SUBRESOURCE mapped{};
			if (SUCCEEDED(a_context->Map(_drawConstants.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
				std::memcpy(mapped.pData, t_selection.constants.data(), sizeof(t_selection.constants));
				a_context->Unmap(_drawConstants.get(), 0);
				constants = _drawConstants.get();
			}
		}
		if (!constants)
			return;
		const auto stage = engine::GetActiveShaderInjectionStage();
		engine::BindInjectionConstantBuffers(a_context, render::kFaceSdfProfileConstantsSlot.first, 1, &constants);
		if (stage == engine::ShaderStage::kPixel) {
			auto* texture = eligible ? t_selection.texture.get() : nullptr;
			engine::BindInjectionShaderResources(a_context, render::kFaceSdfProfileTextureSlot.first, 1, &texture);
			auto* sampler = render::GetLinearClampSampler();
			engine::BindInjectionSamplers(a_context, render::kFaceSdfSamplerSlot.first, 1, &sampler);
			if (eligible && constants == _drawConstants.get()) {
				_payloadBoundDraws.fetch_add(1, std::memory_order_relaxed);
				if (const auto* graphics = engine::GetGraphicsState())
					_payloadFrameStamp.store((static_cast<std::uint64_t>(graphics->frameCount) << 1) | 1u, std::memory_order_release);
			}
		}
	}

	void FaceSDF::OnTransportPublication(const engine::PrepassExtraTargetPublication& a_publication) noexcept
	{
		_publishedDebugPayload.store(nullptr, std::memory_order_release);
		if (!_producerDebugSelected.load(std::memory_order_acquire))
			return;
		const auto payloadStamp = (static_cast<std::uint64_t>(a_publication.frameSerial) << 1) | 1u;
		if (!engine::face_transport::CanExposeProducerPayloadDebug(
				a_publication.published, a_publication.resourceReady,
				a_publication.actualFormat == DXGI_FORMAT_R8G8B8A8_UNORM, a_publication.rgba8Fallback,
				_payloadFrameStamp.load(std::memory_order_acquire) == payloadStamp,
				a_publication.resourceGeneration, a_publication.publishedGeneration, a_publication.publicationId,
				a_publication.frameSerial, a_publication.frameSerial))
			return;

		auto* const srv = engine::GetPrepassExtraTargetSRV(_transportTarget);
		if (!srv)
			return;
		D3D11_SHADER_RESOURCE_VIEW_DESC descriptor{};
		srv->GetDesc(&descriptor);
		if (descriptor.Format != DXGI_FORMAT_R8G8B8A8_UNORM)
			return;

		auto snapshot = std::make_shared<PublishedDebugPayload>();
		snapshot->texture.copy_from(srv);
		snapshot->resourceGeneration = a_publication.resourceGeneration;
		snapshot->publicationId = a_publication.publicationId;
		snapshot->frameSerial = a_publication.frameSerial;
		_publishedDebugPayload.store(std::move(snapshot), std::memory_order_release);
	}

	bool FaceSDF::HasActiveProfile() const noexcept
	{
		if (!IsEnabled() || !_resourcesReady.load(std::memory_order_acquire))
			return false;
		const auto profiles = _profiles.load(std::memory_order_acquire);
		return profiles && std::ranges::any_of(profiles->values, [](const Profile& a_profile) {
			return a_profile.raceFormId != 0 && static_cast<bool>(a_profile.srv);
		});
	}

	std::size_t FaceSDF::CountActiveProfiles() const noexcept
	{
		const auto profiles = _profiles.load(std::memory_order_acquire);
		return profiles ? static_cast<std::size_t>(std::ranges::count_if(profiles->values, [](const Profile& a_profile) {
			return a_profile.raceFormId != 0 && static_cast<bool>(a_profile.srv);
		})) :
		                  0;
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
		const bool valid = IsEnabled() && _resourcesReady.load(std::memory_order_acquire) &&
		                   engine::ValidateParallaxFaceTransportConsumerView(a_context, nullptr, nullptr);
		auto* buffer = valid ? _consumerConstants.get() : _consumerConstantsOff.get();
		if (!buffer)
			return;
		engine::BindInjectionConstantBuffers(a_context, render::kFaceSdfConsumerConstantsSlot.first, 1, &buffer);
	}

	bool FaceSDF::ValidateInjectionPrerequisites(std::string& a_error)
	{
		if (!ShaderInjectionFeature::_registrationsReady.load(std::memory_order_acquire)) {
			a_error = "Face SDF routes and RT6 contributor are unavailable";
			return false;
		}
		return true;
	}

	void FaceSDF::CollectTelemetry(telemetry::Sink& a_sink) const
	{
		const auto profiles = _profiles.load(std::memory_order_acquire);
		std::string configuration;
		{
			std::scoped_lock lock(_telemetryMutex);
			configuration = _configurationState;
		}
		a_sink.Field("profiles", profiles ? profiles->values.size() : 0)
			.Field("profiles_discovered", _profilesDiscovered.load(std::memory_order_relaxed))
			.Field("profile_files_discovered", _profileFilesDiscovered.load(std::memory_order_relaxed))
			.Field("profiles_parsed", _profilesParsed.load(std::memory_order_relaxed))
			.Field("races_resolved", _racesResolved.load(std::memory_order_relaxed))
			.Field("textures_ready_profiles", _texturesReadyProfiles.load(std::memory_order_relaxed))
			.Field("active_profiles", IsEnabled() ? CountActiveProfiles() : 0)
			.Field("resources_ready", _resourcesReady.load(std::memory_order_relaxed))
			.Field("consumer_ready", _consumerReady.load(std::memory_order_relaxed))
			.Field("profile_match_route", std::string_view("immediate_setup_geometry_only"))
			.Field("immediate_profile_matched_draws", _profileMatchedDraws.load(std::memory_order_relaxed))
			.Field("immediate_payload_bound_pixel_stages", _payloadBoundDraws.load(std::memory_order_relaxed))
			.Field("immediate_fallback_draws", _fallbackDraws.load(std::memory_order_relaxed))
			.Field("command_buffer_profile_matched_draws", 0)
			.Field("command_buffer_payload_bound_pixel_stages", 0)
			.Field("command_buffer_policy", std::string_view("unassociated_replay_native_fallback"))
			.Field("lighting_consumer_veto", std::string_view("view_identity_and_writer_coverage_unverified"))
			.Field("configuration", configuration);
	}

	std::string FaceSDF::GetFeatureSummary() const
	{
		const auto discovered = _profilesDiscovered.load(std::memory_order_acquire);
		const auto loaded = _profilesParsed.load(std::memory_order_acquire);
		const auto races = _racesResolved.load(std::memory_order_acquire);
		const auto textures = _texturesReadyProfiles.load(std::memory_order_acquire);
		const auto active = IsEnabled() ? CountActiveProfiles() : 0;
		std::string state;
		{
			std::scoped_lock lock(_telemetryMutex);
			state = _configurationState;
		}
		return std::format(
			"Profiles loaded: {} (discovered {}) | Race resolved: {} | Textures ready: {} | Active profiles: {}{}",
			loaded, discovered, races, textures, active,
			!IsEnabled() ? " | Status: disabled" : active == 0 ? " | Native fallback: " + state :
																 "");
	}

	std::span<const FeatureDebugView> FaceSDF::GetDebugViews() const noexcept
	{
		static constexpr std::array views{ FeatureDebugView{
			.id = "producer_payload",
			.label = "Producer Payload Debug: RT6 R=Parallax, G=FaceSDF factor, B=valid marker; not final lighting",
			.kind = FeatureDebugViewKind::kTexturePreview,
			.textureProvider = [](const Feature& a_feature) {
				return static_cast<const FaceSDF&>(a_feature).GetProducerPayloadDebugTexture();
			} } };
		return views;
	}

	void FaceSDF::SetDebugView(std::string_view a_view) noexcept
	{
		const bool selected = a_view == "producer_payload";
		_producerDebugSelected.store(selected, std::memory_order_release);
		if (!selected)
			_publishedDebugPayload.store(nullptr, std::memory_order_release);
	}

	FeatureDebugTexture FaceSDF::GetProducerPayloadDebugTexture() const
	{
		FeatureDebugTexture result{ .unavailableText = "No current-frame Face SDF payload publication is available." };
		if (!_producerDebugSelected.load(std::memory_order_acquire) || !_hasTransportTarget)
			return result;
		const auto snapshot = _publishedDebugPayload.load(std::memory_order_acquire);
		const auto* graphics = engine::GetGraphicsState();
		if (!snapshot || !graphics || snapshot->frameSerial != graphics->frameCount ||
			snapshot->resourceGeneration == 0 || snapshot->publicationId == 0 || !snapshot->texture)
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
