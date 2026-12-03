#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace cs::engine::face_transport
{
	struct RegistrationPlan
	{
		bool shaderBindings = false;
		bool sharedTargetContributor = false;
	};

	struct ContributorActivity
	{
		bool producerActive = false;
		bool telemetryRegistered = false;
		bool requestRGBA8 = false;
	};

	struct ContributorRegistration
	{
		bool producerCallbackRegistered = false;
		bool telemetryCallbackRegistered = false;
	};

	constexpr ContributorRegistration RegisterContributorContract(bool a_hasProducerCallback, bool a_hasTelemetryCallback) noexcept
	{
		return { .producerCallbackRegistered = a_hasProducerCallback, .telemetryCallbackRegistered = a_hasTelemetryCallback };
	}

	constexpr ContributorActivity EvaluateContributorActivity(
		const ContributorRegistration& a_registration, bool a_active, bool a_requestRGBA8 = false) noexcept
	{
		const bool producerActive = a_registration.producerCallbackRegistered && a_active;
		return { .producerActive = producerActive,
			.telemetryRegistered = a_registration.telemetryCallbackRegistered,
			.requestRGBA8 = producerActive && a_requestRGBA8 };
	}

	constexpr ContributorActivity MergeContributorActivity(ContributorActivity a_current, ContributorActivity a_next) noexcept
	{
		return { .producerActive = a_current.producerActive || a_next.producerActive,
			.telemetryRegistered = a_current.telemetryRegistered || a_next.telemetryRegistered,
			.requestRGBA8 = a_current.requestRGBA8 || a_next.requestRGBA8 };
	}

	constexpr bool CanWriteSharedTarget(bool a_targetReady, bool a_anyProducerActive) noexcept
	{
		return a_targetReady && a_anyProducerActive;
	}

	constexpr RegistrationPlan GetRegistrationPlan(bool a_configured) noexcept
	{
		return { .shaderBindings = a_configured, .sharedTargetContributor = a_configured };
	}

	constexpr bool RequiresRegistration(const RegistrationPlan& a_plan) noexcept
	{
		return a_plan.shaderBindings || a_plan.sharedTargetContributor;
	}

	constexpr bool PublicationGenerationMatches(std::uint64_t a_resourceGeneration, std::uint64_t a_publishedGeneration) noexcept
	{
		return a_resourceGeneration != 0 && a_resourceGeneration == a_publishedGeneration;
	}

	constexpr bool CanExposeProducerPayloadDebug(
		bool a_published,
		bool a_resourceReady,
		bool a_rgba8Format,
		bool a_rgba8Fallback,
		bool a_payloadDrawObserved,
		std::uint64_t a_resourceGeneration,
		std::uint64_t a_publishedGeneration,
		std::uint64_t a_publicationId,
		std::uint32_t a_publicationFrame,
		std::uint32_t a_currentFrame) noexcept
	{
		return a_published && a_resourceReady && a_rgba8Format && !a_rgba8Fallback && a_payloadDrawObserved &&
		       PublicationGenerationMatches(a_resourceGeneration, a_publishedGeneration) && a_publicationId != 0 &&
		       a_publicationFrame == a_currentFrame;
	}

	constexpr bool CanPublish(
		bool a_inProgress,
		bool a_targetObserved,
		bool a_resourceMatches,
		bool a_srvBound,
		bool a_rtvUnbound,
		bool a_contextMatches,
		bool a_bindingAttempted,
		bool a_bindingConfirmed) noexcept;

	struct PublicationState
	{
		std::uint64_t resourceGeneration = 0;
		std::uint64_t publishedGeneration = 0;
		std::uint64_t publicationId = 0;
		std::uint32_t frameSerial = 0;
		bool resourceReady = false;
		bool bindingAttempted = false;
		bool bindingConfirmed = false;
		bool srvBindingConfirmed = false;
		bool published = false;
		bool consumerEligible = false;
		bool rgba8Fallback = false;
		bool contextMatches = false;

		void BeginFrame(
			std::uint32_t a_frameSerial,
			std::uint64_t a_resourceGeneration,
			bool a_resourceReady,
			bool a_rgba8Fallback,
			bool a_contextMatches) noexcept
		{
			resourceGeneration = a_resourceGeneration;
			publishedGeneration = 0;
			frameSerial = a_frameSerial;
			resourceReady = a_resourceReady;
			bindingAttempted = false;
			bindingConfirmed = false;
			srvBindingConfirmed = false;
			published = false;
			consumerEligible = false;
			rgba8Fallback = a_rgba8Fallback;
			contextMatches = a_contextMatches;
		}

		void MarkBindingAttempted(bool a_contextMatches) noexcept
		{
			bindingAttempted = true;
			contextMatches = a_contextMatches;
		}

		void MarkBindingConfirmed(bool a_confirmed) noexcept
		{
			bindingConfirmed = a_confirmed;
		}

		void MarkPublished() noexcept
		{
			publishedGeneration = resourceGeneration;
			published = true;
		}

		bool TryPublish(bool a_inProgress, bool a_resourceMatches, bool a_srvBound, bool a_rtvUnbound) noexcept
		{
			if (!resourceReady || resourceGeneration == 0 || published || !CanPublish(a_inProgress, bindingConfirmed, a_resourceMatches, a_srvBound, a_rtvUnbound, contextMatches, bindingAttempted, bindingConfirmed))
				return false;
			srvBindingConfirmed = a_srvBound;
			MarkPublished();
			return true;
		}

		bool GenerationMatches() const noexcept
		{
			return PublicationGenerationMatches(resourceGeneration, publishedGeneration);
		}
	};

	constexpr bool CanPublish(
		bool a_inProgress,
		bool a_targetObserved,
		bool a_resourceMatches,
		bool a_srvBound,
		bool a_rtvUnbound,
		bool a_contextMatches = true,
		bool a_bindingAttempted = true,
		bool a_bindingConfirmed = true) noexcept
	{
		return a_inProgress && a_targetObserved && a_resourceMatches && a_srvBound && a_rtvUnbound &&
		       a_contextMatches && a_bindingAttempted && a_bindingConfirmed;
	}

	// A graphics flush inside an immediate route is a conservative observation,
	// not an exact draw witness. Record draws have their own final anchor.
	constexpr bool ShouldObserveImmediateWriter(bool a_outputStateOnly, bool a_compute, bool a_recordRoute) noexcept
	{
		return !a_outputStateOnly && !a_compute && !a_recordRoute;
	}

	// Bounded diagnostic sampling only. Exhaustion is not coverage evidence.
	struct OutputWitnessBudget
	{
		static constexpr std::uint32_t kTotalLimit = 16;
		static constexpr std::uint32_t kEpochLimit = 2;
		std::uint64_t epoch = 0;
		std::uint32_t total = 0;
		std::uint32_t inEpoch = 0;

		bool TryAcquire(std::uint64_t a_epoch) noexcept
		{
			if (a_epoch == 0 || a_epoch < epoch || total >= kTotalLimit)
				return false;
			if (epoch != a_epoch) {
				epoch = a_epoch;
				inEpoch = 0;
			}
			if (inEpoch >= kEpochLimit)
				return false;
			++inEpoch;
			++total;
			return true;
		}
	};

	// A profile selection is scoped to one dispatch, including nested dispatches.
	// The selection is CPU evidence only; sample actual output after callbacks.
	class MatchedFaceDispatchScope
	{
	public:
		explicit MatchedFaceDispatchScope(const void* a_context) noexcept :
			_previous(s_current), _context(a_context)
		{
			s_current = this;
		}

		~MatchedFaceDispatchScope() noexcept { s_current = _previous; }
		MatchedFaceDispatchScope(const MatchedFaceDispatchScope&) = delete;
		MatchedFaceDispatchScope& operator=(const MatchedFaceDispatchScope&) = delete;

		static void Mark(const void* a_context) noexcept
		{
			if (s_current && a_context && s_current->_context == a_context)
				s_current->_matched = true;
		}

		[[nodiscard]] bool Matched() const noexcept { return _matched; }

	private:
		inline static thread_local MatchedFaceDispatchScope* s_current = nullptr;
		MatchedFaceDispatchScope* _previous;
		const void* _context;
		bool _matched = false;
	};

	constexpr std::size_t OutputWitnessBudgetIndex(bool a_record, bool a_matched) noexcept
	{
		return (a_record ? 1u : 0u) + (a_matched ? 2u : 0u);
	}

	// A recognized shader is only a candidate, not proof of OM or writer coverage.
	constexpr bool RequiresObservedWriterVeto(bool a_transportWriting, bool a_recognizedPrepass, bool a_hasPayloadOutput) noexcept
	{
		return a_transportWriting && (!a_recognizedPrepass || !a_hasPayloadOutput);
	}

	// Independent of FrameSerial and thread-local binding epochs. A publication
	// can be leased by one enclosing deferred-light invocation only.
	enum class PassPhase : std::uint8_t
	{
		kRetired,
		kWriting,
		kPublished,
		kLighting
	};

	// Reasons accumulate for the entire lease. They are diagnostics, not proof.
	enum class WriterVetoReason : std::uint32_t
	{
		kUnspecified = 1u << 0,
		kMissingReplacement = 1u << 1,
		kNonPrepass = 1u << 2,
		kMissingPayloadOutput = 1u << 3,
		kOutputState = 1u << 4,
		kTerrainReplay = 1u << 5,
		kTerrainQueueRejected = 1u << 6,
		kTerrainExecutionRejected = 1u << 7,
		kStockReplayFallback = 1u << 8
	};

	// Classification is not proof of the final GPU writer. Keep the veto
	// independent of bounded diagnostic sampling and of callback dispatch.
	enum class WriterObservationKind : std::uint8_t
	{
		kNone,
		kMissingReplacement,
		kNonPrepass,
		kMissingPayloadOutput,
		kPrepassCandidate
	};

	constexpr WriterObservationKind ClassifyWriterObservation(bool a_transportWriting, bool a_bound,
		bool a_recognizedPrepass, bool a_hasPayloadOutput) noexcept
	{
		if (!a_transportWriting)
			return WriterObservationKind::kNone;
		if (!a_bound)
			return WriterObservationKind::kMissingReplacement;
		if (!a_recognizedPrepass)
			return WriterObservationKind::kNonPrepass;
		return a_hasPayloadOutput ? WriterObservationKind::kPrepassCandidate : WriterObservationKind::kMissingPayloadOutput;
	}

	constexpr std::optional<WriterVetoReason> WriterObservationVeto(WriterObservationKind a_kind) noexcept
	{
		switch (a_kind) {
		case WriterObservationKind::kNone:
		case WriterObservationKind::kPrepassCandidate:
			return std::nullopt;
		case WriterObservationKind::kMissingReplacement:
			return WriterVetoReason::kMissingReplacement;
		case WriterObservationKind::kNonPrepass:
			return WriterVetoReason::kNonPrepass;
		case WriterObservationKind::kMissingPayloadOutput:
			return WriterVetoReason::kMissingPayloadOutput;
		}
		return WriterVetoReason::kUnspecified;
	}

	enum class TerrainEvent : std::size_t
	{
		kReplay,
		kDepthCopyReady,
		kDepthCopyFallback,
		kOpaqueCallback,
		kColorCallback,
		kDataCallback,
		kNoTarget,
		kQueueWrongRoute,
		kQueueNoScope,
		kQueueOccupied,
		kQueued,
		kExecuted,
		kExecutionRejected,
		kWorldBatch,
		kWorldBucket,
		kHoldChecked,
		kLandscapeEligible,
		kLandscapeNotOperational,
		kHeld,
		kDecalBoundary,
		kNativeColorMarkerCandidate,
		kCount
	};

	struct PassLifetime
	{
		std::uint64_t epoch = 0;
		std::uint64_t resourceGeneration = 0;
		std::uint64_t publicationId = 0;
		std::uint32_t frameSerial = 0;
		PassPhase phase = PassPhase::kRetired;
		bool unsupportedWriter = false;
		std::uint32_t writerVetoReasons = 0;
		std::array<std::uint32_t, static_cast<std::size_t>(TerrainEvent::kCount)> terrainEvents{};

		void ObserveTerrainEvent(TerrainEvent a_event) noexcept
		{
			const auto index = static_cast<std::size_t>(a_event);
			if (phase != PassPhase::kWriting || index >= terrainEvents.size())
				return;
			auto& count = terrainEvents[index];
			if (count != (std::numeric_limits<std::uint32_t>::max)())
				++count;
		}

		[[nodiscard]] std::uint32_t TerrainCount(TerrainEvent a_event) const noexcept
		{
			const auto index = static_cast<std::size_t>(a_event);
			return index < terrainEvents.size() ? terrainEvents[index] : 0;
		}

		void Retire() noexcept
		{
			phase = PassPhase::kRetired;
			resourceGeneration = 0;
			publicationId = 0;
			unsupportedWriter = false;
			writerVetoReasons = 0;
			terrainEvents = {};
		}

		void Begin(std::uint32_t a_frame) noexcept
		{
			Retire();
			if (epoch == (std::numeric_limits<std::uint64_t>::max)())
				return;
			++epoch;
			frameSerial = a_frame;
			phase = PassPhase::kWriting;
		}

		void ObserveUnsupportedWriter(WriterVetoReason a_reason = WriterVetoReason::kUnspecified) noexcept
		{
			if (phase != PassPhase::kRetired) {
				unsupportedWriter = true;
				writerVetoReasons |= static_cast<std::uint32_t>(a_reason);
			}
		}

		bool Publish(std::uint32_t a_frame, std::uint64_t a_generation, std::uint64_t a_publication) noexcept
		{
			if (phase != PassPhase::kWriting || epoch == 0 || frameSerial != a_frame || a_generation == 0 || a_publication == 0) {
				Retire();
				return false;
			}
			resourceGeneration = a_generation;
			publicationId = a_publication;
			phase = PassPhase::kPublished;
			return true;
		}

		bool EnterLighting(std::uint32_t a_frame) noexcept
		{
			if (phase != PassPhase::kPublished || frameSerial != a_frame) {
				Retire();
				return false;
			}
			phase = PassPhase::kLighting;
			return true;
		}

		[[nodiscard]] bool Matches(std::uint32_t a_frame, std::uint64_t a_epoch, std::uint64_t a_generation, std::uint64_t a_publication) const noexcept
		{
			return phase == PassPhase::kLighting && epoch != 0 && epoch == a_epoch && frameSerial == a_frame &&
			       resourceGeneration != 0 && resourceGeneration == a_generation && publicationId != 0 && publicationId == a_publication;
		}
	};

	// Explicit non-production, session-only preview. The shader still checks
	// actual matrix values, sun direction and exact marker. Do not promote
	// viewIdentityVerified, writerCoverageVerified or publication eligibility.
	constexpr bool CanPreviewDirectionalLighting(bool a_requested, bool a_resourceRasterMatch,
		bool a_sharedDataMatch, bool a_lightMatch, bool a_snapshotsReady,
		std::uint32_t a_writerVetoMask, bool a_terrainReplay) noexcept
	{
		constexpr auto permittedVeto = static_cast<std::uint32_t>(WriterVetoReason::kNonPrepass);
		return a_requested && a_resourceRasterMatch && a_sharedDataMatch && a_lightMatch && a_snapshotsReady &&
		       !a_terrainReplay && (a_writerVetoMask & ~permittedVeto) == 0;
	}

	constexpr bool CanConsume(
		bool a_published,
		bool a_generationMatches,
		bool a_viewMatches,
		bool a_lightMatches,
		bool a_writersSupported,
		bool a_enabled) noexcept
	{
		return a_published && a_generationMatches && a_viewMatches && a_lightMatches && a_writersSupported && a_enabled;
	}
}
