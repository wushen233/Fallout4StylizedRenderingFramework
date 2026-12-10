#pragma once

#include "Render/ExactDrawWritingLease.h"
#include "Render/SkinLightingReceiver.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include <dxgiformat.h>

struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;
struct ID3D11DeviceContext;
struct ID3D11PixelShader;

namespace cs
{
	class Feature;
}

namespace cs::engine
{
	namespace face_transport
	{
		enum class WriterVetoReason : std::uint32_t;
		enum class TerrainEvent : std::size_t;
	}
	struct ShaderReplacementRegistration;

	// A feature-owned target the deferred prepass writes beside the G-buffer.
	struct PrepassExtraTarget
	{
		std::string name;                          // debug-name prefix
		std::uint32_t rtvSlot = 0;                 // SV_Target index, past the engine's six
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;  // screen-sized, render target and SRV
		std::array<float, 4> clear{};
		std::optional<std::uint32_t> publishSlot;  // pixel SRV slot bound after the prepass
		std::function<bool()> active;              // evaluated once per prepass start
		DXGI_FORMAT experimentalFormat = DXGI_FORMAT_UNKNOWN;
		bool semanticEyePreview = false;  // Raw RT7 B diagnostic only, never lighting authorization.
		std::function<void(ID3D11ShaderResourceView*, std::uint32_t, std::uint64_t)> coveragePreview;
	};

	using PrepassExtraTargetId = std::size_t;
	enum class SkinLightingVeto : std::uint8_t
	{
		kProducerUnavailable,
		kWriterCoverageUnverified,
		kDecalBoundaryUnverified
	};
	[[nodiscard]] SkinLightingVeto GetSkinLightingVeto() noexcept;

	bool RegisterSkinLightingLifecycle() noexcept;
	struct HairPreviewSettings
	{
		bool enabled{};
		unsigned mode{};
		float threshold{ 0.5f }, softness{ 0.15f };
		std::array<float, 3> tint{ 0.55f, 0.72f, 1.0f };
		bool legacy{ true }, chromatic{}, scalar{}, specular{}, separateScalar{};
		float scalarThreshold{ 0.5f }, scalarSoftness{ 0.15f };
		float influence{ 1 }, diffuseStrength{ 1 }, specularStrength{ 1 }, specularWidth{ 1 };
		std::array<float, 3> lightTint{ 1, 1, 1 }, specularTint{ 1, 1, 1 };
		bool operator==(const HairPreviewSettings&) const = default;
	};
	[[nodiscard]] HairPreviewSettings GetHairPreviewSettings() noexcept;
	void SetHairPreviewSettings(const HairPreviewSettings&);
	void SetSkinLightingRequest(const skin_lighting::ReceiverConstants&,
		skin_lighting::SelectionPolicy = skin_lighting::SelectionPolicy::kStrictSkinMarker);
	void BeginSkinDecalPhase() noexcept;
	void EndSkinDecalPhase() noexcept;
	void ObserveSkinDecalReplayBypass(ID3D11DeviceContext* a_context) noexcept;
	void StageSkinLightingDraw(ID3D11DeviceContext*, std::optional<skin_lighting::ScopedReceiverBindings>&, bool (*)(ID3D11DeviceContext*) noexcept, bool a_record = false) noexcept;
	void FinishSkinLightingDraw(bool) noexcept;
	void BeginNativeSkinReceiverRoute(bool) noexcept;
	void EndNativeSkinReceiverRoute(bool) noexcept;
	void BeginNativeSkinReceiverFlush(bool) noexcept;
	void StageNativeSkinReceiverFlush(ID3D11DeviceContext*) noexcept;
	[[nodiscard]] bool NativeSkinReceiverScopePresent() noexcept;
	struct SkinLightingDrawStatus
	{
		bool shaderObserved{};
		bool scopeBound{};
		unsigned effectiveMode{};
		bool nativeFlushObserved{};
		bool nativeRouteReturned{};
		std::uint64_t requestRevision{}, epoch{}, generation{};
		unsigned requestedMode{}, authorizedMode{};
		bool retired{};
		bool hairRequested{}, hairAuthorized{}, hairScopeReturned{};
		skin_lighting::SelectionPolicy policy{};
		skin_lighting::BindingResult lastResult{};
		skin_lighting::ReceiverConstants request{};
	};
	[[nodiscard]] SkinLightingDrawStatus GetSkinLightingDrawStatus() noexcept;

	// Load/OnPostPostLoad only; nullopt if the slot is taken or hooks failed.
	[[nodiscard]] std::optional<PrepassExtraTargetId> RegisterPrepassExtraTarget(Feature& a_owner, PrepassExtraTarget a_target);
	// RT6 is shared by Parallax, Face SDF, and the bounded transport diagnostic.
	struct PrepassExtraTargetPublication
	{
		enum class Veto : std::uint8_t
		{
			kNoActiveProducer,
			kResourceUnavailable,
			kBindingNotAttempted,
			kBindingNotConfirmed,
			kContextMismatch,
			kGenerationMismatch,
			kPublicationFailed,
			kDiagnosticFormatUnavailable,
			kUnverifiedViewAndLightAssociation
		};

		std::uint64_t resourceGeneration = 0;
		std::uint64_t publishedGeneration = 0;
		std::uint64_t publicationId = 0;
		std::uint32_t frameSerial = 0;
		DXGI_FORMAT requestedFormat = DXGI_FORMAT_UNKNOWN;
		DXGI_FORMAT actualFormat = DXGI_FORMAT_UNKNOWN;
		bool resourceReady = false;
		bool bindingAttempted = false;
		bool bindingConfirmed = false;
		bool srvBindingConfirmed = false;
		bool published = false;
		bool consumerEligible = false;
		bool viewIdentityConfirmed = false;
		bool writerCoverageConfirmed = false;
		bool rgba8Fallback = false;
		Veto veto = Veto::kNoActiveProducer;
	};

	using PrepassExtraTargetPublicationCallback = std::function<void(const PrepassExtraTargetPublication&)>;
	[[nodiscard]] std::optional<PrepassExtraTargetId> RegisterParallaxFaceTransportTarget(
		Feature& a_owner, std::function<bool()> a_active, std::function<bool()> a_requestRGBA8,
		PrepassExtraTargetPublicationCallback a_publication = {});
	void AttachParallaxFaceTransportTarget(ShaderReplacementRegistration& a_registration);
	void AttachParallaxFaceTransportTargetWithCallback(ShaderReplacementRegistration& a_registration, std::function<void(ID3D11DeviceContext*)> a_afterBind);
	void CaptureParallaxFaceTransportProducerView(ID3D11DeviceContext* a_context) noexcept;
	// Callback-time resource/raster evidence for a matched Face SDF PS draw.
	void ObserveParallaxFaceTransportMatchedDraw(ID3D11DeviceContext* a_context) noexcept;
	// Borrow the current pass's frozen native VS matrices. Never returns an
	// earlier publication's snapshot.
	[[nodiscard]] ID3D11ShaderResourceView* GetParallaxFaceTransportMatrixWitness(ID3D11DeviceContext* a_context, bool a_vertex, bool a_lighting) noexcept;
	// An unsupported writer vetoes its current pass without disabling the writer.
	void NotifyParallaxFaceTransportUnsupportedWriter(face_transport::WriterVetoReason a_reason) noexcept;
	[[nodiscard]] ID3D11RenderTargetView* GetParallaxFaceTransportWritingRTV(ID3D11DeviceContext* a_context) noexcept;
	// Only on the serialized render owner, with no concurrent entry mutation.
	// The returned identity is not proof of actual OM/PS binding.
	[[nodiscard]] std::optional<face_transport::exact_draw::WritingLease> GetExactDrawWritingLease(ID3D11DeviceContext* a_context) noexcept;
	// Bounded, negative-only diagnostic after feature bindings are complete.
	void ObserveParallaxFaceTransportOutputState(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS, bool a_recordDraw, bool a_matchedFace) noexcept;
	// Bounded RT7-only observation; never establishes final pixel ownership.
	enum class SemanticEyeWriterRoute : std::uint8_t
	{
		kImmediateFlush,
		kCommandBufferDraw,
		kImmediateCOMDraw,
		kCount
	};
	void ObserveSemanticEyeWriter(ID3D11DeviceContext* a_context, SemanticEyeWriterRoute a_route) noexcept;
	[[nodiscard]] bool SemanticEyeCaptureOutputReady(ID3D11DeviceContext* a_context) noexcept;
	void ObserveSemanticEyeDirectionalConsumer(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expected, bool a_record) noexcept;
	void ObserveParallaxFaceTransportTerrainEvent(face_transport::TerrainEvent a_event) noexcept;
	void ObserveParallaxFaceTransportNonPrepass(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS, std::uint8_t a_target, std::uint32_t a_pixelId, bool a_recordDraw) noexcept;
	void BeginFaceSdfReceiverRoute(bool a_triShape) noexcept;
	void FaceSdfReceiverFlush(bool a_graphics) noexcept;
	void RequestFaceSdfShadowReceiver() noexcept;
	void StageFaceSdfShadowReceiver(ID3D11DeviceContext* a_context) noexcept;
	std::uint64_t FaceSdfShadowBindingsSucceeded() noexcept;
	void SetFaceSdfCompositeAmbient(std::array<float, 4> a_values) noexcept;
	struct SkinAmbientSettings
	{
		bool enabled{};
		float intensity{ 1.0f };
		std::array<float, 3> tint{ 1.0f, 1.0f, 1.0f };
		std::uint64_t boundCount{};
		const char* status{ "disabled" };
		std::uint64_t revision{}, viewEpoch{};
		bool authorized{}, retired{};
		bool hairEnabled{};
		bool lutEnabled{};
		float lutStrength{ 1 };
		std::uint64_t lutBoundCount{};
		float hairIntensity{ 1.0f };
		std::array<float, 3> hairTint{ 1.0f, 1.0f, 1.0f };
	};
	void ResetAllHairNprSettings();
	void SetHairAmbientLutSettings(bool a_enabled, float a_strength);
	void SetSkinAmbientSettings(bool, float, std::array<float, 3>, bool a_hair = false);
	[[nodiscard]] SkinAmbientSettings GetSkinAmbientSettings() noexcept;
	void BindSkinCompositeAmbient(ID3D11DeviceContext*) noexcept;
	bool BindFaceSdfCompositeAmbient(ID3D11DeviceContext* a_context) noexcept;
	void RequestFaceSdfMainWitness() noexcept;
	void StageFaceSdfMainWitness(ID3D11DeviceContext* a_context) noexcept;
	void EndFaceSdfReceiverRoute(bool a_normalReturn) noexcept;

	void ObserveFaceSdfAccumulationDraw(ID3D11DeviceContext* a_context, bool a_shadowOnly, std::uint32_t a_descriptor) noexcept;

	[[nodiscard]] bool ValidateParallaxFaceTransportConsumerView(
		ID3D11DeviceContext* a_context, std::uint64_t* a_resourceGeneration, std::uint64_t* a_publicationId, bool a_preview = false) noexcept;
	// Plugs the target bind into a feature's kDeferredPrepass registration.
	void AttachPrepassExtraTargets(ShaderReplacementRegistration& a_registration);
	// The target's SRV for a compute consumer; null unless written this frame.
	[[nodiscard]] ID3D11ShaderResourceView* GetPrepassExtraTargetSRV(PrepassExtraTargetId a_id) noexcept;
}
