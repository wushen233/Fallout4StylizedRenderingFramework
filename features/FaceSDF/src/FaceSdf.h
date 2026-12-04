#pragma once

#include "DebugView.h"
#include "FaceSdfCommandBuffer.h"
#include "FaceSdfGeometryDiagnostics.h"
#include "FaceSdfLifecycle.h"
#include "FaceSdfProfileCatalog.h"
#include "FaceSdfSettings.h"
#include "Feature.h"
#include "Render/PrepassExtraTargets.h"
#include "ShaderDefines.h"

#include <DirectXMath.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <winrt/base.h>

struct ID3D11Buffer;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;

namespace RE
{
	class Actor;
	class BSRenderPass;
}

namespace cs::features
{
	class FaceSDF final : public ShaderFeature<face_sdf_shader::kShaderDefines>
	{
	public:
		static FaceSDF* GetSingleton();
		std::string_view GetName() const override { return "FaceSDF"; }
		std::string_view GetDisplayName() const override { return "Directional Face SDF"; }
		std::string GetCategory() const override { return FeatureCategories::kMaterials; }
		std::string GetFeatureSummary() const override;
		bool DefaultEnabled() const override { return false; }
		bool Configure(const toml::table&, std::string&) override;
		void Load() override;
		void DrawSettings() override;
		settings::LiveSettingsAccess* GetLiveSettings() override { return &_live; }
		void OnDataLoaded() override;
		void OnD3D11Ready(IDXGIAdapter*, ID3D11Device*) override;
		std::span<const FeatureDebugView> GetDebugViews() const noexcept override;
		void OnDebugViewSelected(std::uint32_t) noexcept override;
		bool ProducesTelemetry() const override { return true; }
		void CollectTelemetry(telemetry::Sink&) const override;

	private:
		std::atomic<std::uint64_t> _ambientBindings{ 0 };
		void PublishLightingSettings();
		std::mutex _lightingSettingsMutex;
		settings::LiveSettings<face_sdf::kLightingSettingsSchema> _live{ { .normalize = face_sdf::NormalizeLightingSettings,
			.finalize = [this](const face_sdf::Settings&) { PublishLightingSettings(); } } };
		struct Profile;
		struct ProfileSet;
		struct DrawConstants;
		struct PublishedDebugPayload;
		static void PrepareImmediateDraw(RE::BSRenderPass*, void*, bool) noexcept;
		static void ObserveCommandBufferBake(RE::BSRenderPass*, std::byte*, void*, bool) noexcept;
		static void ObserveCommandBufferReplay(char**, void*, bool) noexcept;
		bool HasActiveProfile() const noexcept;
		std::size_t CountActiveProfiles() const noexcept;
		std::size_t CountResolvedProfiles() const noexcept;
		std::size_t CountReadyTextures() const noexcept;
		void LogFinalReadinessIfComplete() noexcept;
		bool HasRGBA8TransportTarget() const noexcept;
		FeatureDebugTexture GetProducerPayloadDebugTexture() const;
		void BindDraw(ID3D11DeviceContext*) noexcept;
		void BindLighting(ID3D11DeviceContext*) noexcept;
		void OnTransportPublication(const engine::PrepassExtraTargetPublication&) noexcept;
		bool ValidateInjectionPrerequisites(std::string&) override;

		face_sdf::AtomicSnapshot<ProfileSet> _profiles;
		face_sdf::CommandBufferAssociationRegistry _commandBufferAssociations;
		std::atomic<std::uint64_t> _catalogGeneration{ 0 };
		std::atomic<std::uint64_t> _immediateSetupCalls{ 0 };
		std::atomic<std::uint64_t> _immediateNullPass{ 0 };
		std::atomic<std::uint64_t> _immediateNullGeometry{ 0 };
		std::atomic<std::uint64_t> _immediateEmptyGeometryName{ 0 };
		std::atomic<std::uint64_t> _immediateFaceDescriptorCandidates{ 0 };
		std::atomic<std::uint64_t> _immediateFaceMaterialCandidates{ 0 };
		std::atomic<std::uint64_t> _immediateNoFaceCandidateDraws{ 0 };
		std::atomic<std::uint64_t> _immediateIncompleteFaceCandidates{ 0 };
		std::atomic<std::uint64_t> _immediateGeometrySamples{ 0 };
		face_sdf::BoundedDiagnosticSampleSet<16> _immediateGeometrySampleKeys;
		std::atomic<std::uint64_t> _commandBufferBakeRecords{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeObserverCalls{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeNullPass{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeNullGeometry{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeEmptyGeometryName{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeFaceDescriptorCandidates{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeFaceMaterialCandidates{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeNoFaceCandidates{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeIncompleteFaceCandidates{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeGeometrySamples{ 0 };
		face_sdf::BoundedDiagnosticSampleSet<16> _commandBufferBakeGeometrySampleKeys;
		std::atomic<std::uint64_t> _commandBufferBakeMatched{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeRejected{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeNoActiveProfile{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeShapeRejects{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeMaterialRejects{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeOwnerRejects{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeRaceRejects{ 0 };
		std::atomic<std::uint64_t> _commandBufferBakeAmbiguous{ 0 };
		std::atomic<std::uint64_t> _commandBufferReplayRecords{ 0 };
		std::atomic<std::uint64_t> _commandBufferReplayMatchedDraws{ 0 };
		std::atomic<std::uint64_t> _commandBufferReplayUnassociatedDraws{ 0 };
		std::atomic<std::uint64_t> _commandBufferReplayInvalid{ 0 };
		std::atomic<std::uint64_t> _commandBufferPayloadBindCalls{ 0 };
		std::atomic<std::uint64_t> _immediateDisabledDraws{ 0 };
		std::atomic<std::uint64_t> _immediateResourcesNotReadyDraws{ 0 };
		std::atomic<std::uint64_t> _profileMatchedDraws{ 0 };
		std::atomic<std::uint64_t> _payloadBindCalls{ 0 };
		std::atomic<std::uint64_t> _fallbackDraws{ 0 };
		std::atomic<std::uint64_t> _shapeMismatchDraws{ 0 };
		std::atomic<std::uint64_t> _materialMismatchDraws{ 0 };
		std::atomic<std::uint64_t> _ownershipUnresolvedDraws{ 0 };
		std::atomic<std::uint64_t> _raceMismatchDraws{ 0 };
		std::atomic<std::uint64_t> _noActiveProfileDraws{ 0 };
		std::atomic<std::uint64_t> _rt6UnavailableDraws{ 0 };
		std::atomic<std::uint64_t> _profileConstantsFailures{ 0 };
		std::atomic<std::uint64_t> _runtimeSummarySamples{ 0 };
		std::atomic<unsigned> _bindingSamples{ 0 };
		std::atomic<std::uint64_t> _shaderBindingCallbackCalls{ 0 };
		std::atomic<std::uint64_t> _publicationCallbacks{ 0 };
		std::atomic<std::uint64_t> _debugPublicationAccepted{ 0 };
		std::atomic<std::uint64_t> _debugPublicationRejected{ 0 };
		mutable std::atomic_bool _transportContributorActive{ false };
		std::atomic_bool _readinessLogged{ false };
		std::atomic<std::uint64_t> _profilesDiscovered{ 0 };
		std::atomic<std::uint64_t> _profileFilesDiscovered{ 0 };
		std::atomic<std::uint64_t> _profilesParsed{ 0 };
		// All Face-specific routes and the RT6 contributor must register before D3D initialization.
		std::atomic_bool _faceRegistrationsReady{ false };
		std::atomic_bool _resourcesReady{ false };
		winrt::com_ptr<ID3D11Buffer> _drawConstantsOff;
		winrt::com_ptr<ID3D11Buffer> _consumerConstants;
		winrt::com_ptr<ID3D11Buffer> _consumerConstantsOff;
		face_sdf::LightingConstants _uploadedLightingConstants{};
		std::mutex _lightingUploadMutex;
		std::atomic_bool _consumerReady{ false };
		std::atomic_bool _producerDebugSelected{ false };
		std::atomic_bool _lightingPreviewRequested{ false };
		std::atomic<std::shared_ptr<const face_sdf::VisualCalibration>> _visualCalibration;
		std::atomic<std::uint64_t> _lightingPreviewBinds{ 0 };
		std::atomic<unsigned> _lightingPreviewSamples{ 0 };
		std::atomic<std::uint64_t> _payloadFrameStamp{ 0 };
		std::atomic_bool _coverageDebugSelected{ false };
		std::atomic<std::shared_ptr<const PublishedDebugPayload>> _publishedDebugPayload;
		engine::PrepassExtraTargetId _transportTarget{};
		bool _hasTransportTarget = false;
	};
}
