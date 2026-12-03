#include "Render/FaceTransportPublicationContract.h"

#include <array>
#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

int main()
{
	using cs::engine::face_transport::CanConsume;
	using cs::engine::face_transport::CanPreviewDirectionalLighting;
	constexpr auto nonPrepass = static_cast<std::uint32_t>(cs::engine::face_transport::WriterVetoReason::kNonPrepass);
	assert(CanPreviewDirectionalLighting(true, true, true, true, true, nonPrepass, false));
	assert(CanPreviewDirectionalLighting(true, true, true, true, true, 0, false));
	assert(!CanPreviewDirectionalLighting(false, true, true, true, true, nonPrepass, false));
	assert(!CanPreviewDirectionalLighting(true, false, true, true, true, nonPrepass, false));
	assert(!CanPreviewDirectionalLighting(true, true, false, true, true, nonPrepass, false));
	assert(!CanPreviewDirectionalLighting(true, true, true, false, true, nonPrepass, false));
	assert(!CanPreviewDirectionalLighting(true, true, true, true, false, nonPrepass, false));
	assert(!CanPreviewDirectionalLighting(true, true, true, true, true, nonPrepass | 0x10u, false));
	assert(!CanPreviewDirectionalLighting(true, true, true, true, true, nonPrepass, true));
	using cs::engine::face_transport::CanExposeProducerPayloadDebug;
	using cs::engine::face_transport::CanPublish;
	using cs::engine::face_transport::CanWriteSharedTarget;
	using cs::engine::face_transport::GetRegistrationPlan;
	using cs::engine::face_transport::MergeContributorActivity;
	using cs::engine::face_transport::PublicationGenerationMatches;
	using cs::engine::face_transport::PublicationState;
	using cs::engine::face_transport::RegisterContributorContract;
	using cs::engine::face_transport::RequiresObservedWriterVeto;
	using cs::engine::face_transport::RequiresRegistration;
	using cs::engine::face_transport::ShouldObserveImmediateWriter;

	// Exhaustive classification including contradictory input combinations.
	// In the actual caller recognizedPrepass implies bound. Missing binding
	// must nevertheless remain conservative if a future caller violates that.
	{
		using cs::engine::face_transport::ClassifyWriterObservation;
		using cs::engine::face_transport::WriterObservationKind;
		using cs::engine::face_transport::WriterObservationVeto;
		using cs::engine::face_transport::WriterVetoReason;
		for (const bool writing : { false, true }) {
			for (const bool bound : { false, true }) {
				for (const bool recognized : { false, true }) {
					for (const bool payload : { false, true }) {
						const auto kind = ClassifyWriterObservation(writing, bound, recognized, payload);
						const auto veto = WriterObservationVeto(kind);
						if (!writing) {
							assert(kind == WriterObservationKind::kNone && !veto);
						} else if (!bound) {
							assert(kind == WriterObservationKind::kMissingReplacement && veto == WriterVetoReason::kMissingReplacement);
						} else if (!recognized) {
							assert(kind == WriterObservationKind::kNonPrepass && veto == WriterVetoReason::kNonPrepass);
						} else if (!payload) {
							assert(kind == WriterObservationKind::kMissingPayloadOutput && veto == WriterVetoReason::kMissingPayloadOutput);
						} else {
							assert(kind == WriterObservationKind::kPrepassCandidate && !veto);
						}
					}
				}
			}
		}
		assert(WriterObservationVeto(static_cast<WriterObservationKind>(255)) == WriterVetoReason::kUnspecified);
	}

	const auto disabled = GetRegistrationPlan(false);
	assert(!disabled.shaderBindings && !disabled.sharedTargetContributor);
	assert(!RequiresRegistration(disabled));
	const auto enabled = GetRegistrationPlan(true);
	assert(enabled.shaderBindings && enabled.sharedTargetContributor);
	assert(RequiresRegistration(enabled));
	// Exercise the same contributor aggregation used by the RT6 registry: FaceSDF
	// can produce and publish with no Diagnostic contributor or telemetry callback.
	const auto faceRegistration = RegisterContributorContract(true, false);
	assert(faceRegistration.producerCallbackRegistered && !faceRegistration.telemetryCallbackRegistered);
	const auto invalidRegistration = RegisterContributorContract(false, false);
	assert(!invalidRegistration.producerCallbackRegistered);  // Production registration rejects this entry.
	const auto faceOnly = cs::engine::face_transport::EvaluateContributorActivity(faceRegistration, true, true);
	assert(faceOnly.producerActive && !faceOnly.telemetryRegistered && faceOnly.requestRGBA8);
	assert(CanWriteSharedTarget(true, faceOnly.producerActive));
	assert(!CanWriteSharedTarget(true, false));
	assert(!CanWriteSharedTarget(false, faceOnly.producerActive));
	const auto diagnosticRegistration = RegisterContributorContract(true, true);
	const auto diagnosticOnly = cs::engine::face_transport::EvaluateContributorActivity(diagnosticRegistration, false, true);
	assert(!diagnosticOnly.producerActive && diagnosticOnly.telemetryRegistered && !diagnosticOnly.requestRGBA8);
	auto contributors = MergeContributorActivity(faceOnly, diagnosticOnly);
	assert(contributors.producerActive && contributors.telemetryRegistered && contributors.requestRGBA8);
	// FaceSDF can work with Diagnostic and Extended Materials both disabled.
	const auto faceDisabled = cs::engine::face_transport::EvaluateContributorActivity(faceRegistration, false, true);
	const auto diagnosticDisabled = cs::engine::face_transport::EvaluateContributorActivity(diagnosticRegistration, false, true);
	const auto noActivePayload = MergeContributorActivity(faceDisabled, diagnosticDisabled);
	assert(!noActivePayload.producerActive && !noActivePayload.requestRGBA8);
	assert(!CanWriteSharedTarget(true, noActivePayload.producerActive));
	// Extended Materials alone preserves Parallax-only R8; FaceSDF independently requests RGBA8.
	const auto extendedMaterialsRegistration = RegisterContributorContract(true, false);
	const auto extendedMaterialsOnly = cs::engine::face_transport::EvaluateContributorActivity(extendedMaterialsRegistration, true);
	assert(extendedMaterialsOnly.producerActive && !extendedMaterialsOnly.requestRGBA8 && !extendedMaterialsOnly.telemetryRegistered);
	const auto extendedMaterialsAndFace = MergeContributorActivity(extendedMaterialsOnly, faceOnly);
	assert(extendedMaterialsAndFace.producerActive && extendedMaterialsAndFace.requestRGBA8);
	// Publication state advances for the producer even when it has no telemetry
	// callback; telemetry subscribers remain observational only.
	PublicationState independentProducer;
	independentProducer.BeginFrame(7, 11, true, false, true);
	independentProducer.MarkBindingAttempted(true);
	independentProducer.MarkBindingConfirmed(true);
	assert(!independentProducer.TryPublish(true, false, true, true));  // A mismatched RT6 description cannot advance publication.
	assert(independentProducer.TryPublish(true, true, true, true));
	assert(independentProducer.published && independentProducer.srvBindingConfirmed && independentProducer.GenerationMatches());
	assert(CanExposeProducerPayloadDebug(true, true, true, false, true, independentProducer.resourceGeneration,
		independentProducer.publishedGeneration, 1, independentProducer.frameSerial, independentProducer.frameSerial));
	assert(!CanExposeProducerPayloadDebug(false, true, true, false, true, 11, 11, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, false, true, false, true, 11, 11, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, false, false, true, 11, 11, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, true, true, true, 11, 11, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, true, false, false, 11, 11, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, true, false, true, 11, 10, 1, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, true, false, true, 11, 11, 0, 7, 7));
	assert(!CanExposeProducerPayloadDebug(true, true, true, false, true, 11, 11, 1, 6, 7));
	assert(CanPublish(true, true, true, true, true));
	for (std::size_t failed = 0; failed < 5; ++failed) {
		std::array<bool, 5> facts{ true, true, true, true, true };
		facts[failed] = false;
		assert(!CanPublish(facts[0], facts[1], facts[2], facts[3], facts[4]));
	}
	assert(!CanPublish(true, true, true, true, true, false));              // Immediate context differs.
	assert(!CanPublish(true, true, true, true, true, true, false));        // No binding attempt.
	assert(!CanPublish(true, true, true, true, true, true, true, false));  // No actual RTV confirmation.
	assert(!CanPublish(true, true, false, true, true));                    // Invalid resource/publication transaction.

	PublicationState state;
	state.BeginFrame(100, 7, true, true, true);
	state.bindingAttempted = true;
	state.bindingConfirmed = true;
	state.srvBindingConfirmed = true;
	state.published = true;
	state.publishedGeneration = 7;
	state.publicationId = 12;
	state.consumerEligible = false;
	assert(state.GenerationMatches());
	assert(state.rgba8Fallback);
	assert(state.bindingAttempted && state.bindingConfirmed);
	assert(state.published && !state.consumerEligible);
	state.BeginFrame(101, 0, false, false, true);
	assert(!state.resourceReady && !state.bindingAttempted && !state.bindingConfirmed);
	assert(!state.srvBindingConfirmed && !state.published && !state.consumerEligible);
	assert(!state.GenerationMatches());
	assert(state.publicationId == 12);  // Publication IDs remain monotonic across frame reset.
	assert(PublicationGenerationMatches(8, 8));
	assert(!PublicationGenerationMatches(8, 7));
	assert(!PublicationGenerationMatches(0, 0));
	state.resourceReady = true;
	state.MarkBindingAttempted(true);
	assert(state.bindingAttempted && !state.bindingConfirmed);
	assert(!state.TryPublish(true, true, true, true));
	state.MarkBindingConfirmed(true);
	assert(!state.TryPublish(true, true, true, true));  // No resource generation may publish.
	state.BeginFrame(102, 9, true, false, false);
	state.MarkBindingAttempted(false);
	assert(!CanPublish(true, true, true, true, true, state.contextMatches, state.bindingAttempted, state.bindingConfirmed));
	assert(!state.contextMatches);
	state.BeginFrame(103, 10, true, true, true);
	state.MarkBindingAttempted(true);
	state.MarkBindingConfirmed(true);
	assert(CanPublish(true, true, true, true, true, state.contextMatches, state.bindingAttempted, state.bindingConfirmed));
	state.MarkPublished();
	assert(state.published && state.GenerationMatches());
	assert(!CanConsume(true, true, true, false, true, true));  // View identity absent.
	assert(!CanConsume(true, true, true, true, false, true));  // Unsupported writer.
	assert(!CanConsume(true, true, true, true, true, false));  // Candidate disabled.
	assert(!CanConsume(true, true, false, true, true, true));  // SharedData pointer is not a view token.
	assert(CanConsume(true, true, true, true, true, true));

	// Independent bounded observation budgets never grant a coverage proof.
	cs::engine::face_transport::OutputWitnessBudget recordBudget;
	cs::engine::face_transport::OutputWitnessBudget immediateBudget;
	assert(!recordBudget.TryAcquire(0));
	for (std::uint64_t epoch = 1; epoch <= 8; ++epoch) {
		assert(recordBudget.TryAcquire(epoch));
		assert(recordBudget.TryAcquire(epoch));
		assert(!recordBudget.TryAcquire(epoch));
	}
	assert(recordBudget.total == 16);
	assert(!recordBudget.TryAcquire(9));
	assert(immediateBudget.TryAcquire(4));
	assert(!immediateBudget.TryAcquire(3));
	assert(immediateBudget.TryAcquire(4));
	assert(!immediateBudget.TryAcquire(4));
	assert(immediateBudget.TryAcquire(5));
	assert(immediateBudget.total == 3);

	// Exhausting ordinary samples cannot consume the matched-profile budgets.
	using cs::engine::face_transport::MatchedFaceDispatchScope;
	using cs::engine::face_transport::OutputWitnessBudgetIndex;
	std::array<cs::engine::face_transport::OutputWitnessBudget, 4> budgets{};
	for (std::uint64_t epoch = 1; epoch <= 8; ++epoch) {
		for (const bool record : { false, true }) {
			auto& budget = budgets[OutputWitnessBudgetIndex(record, false)];
			assert(budget.TryAcquire(epoch));
			assert(budget.TryAcquire(epoch));
		}
	}
	for (const bool record : { false, true }) {
		assert(!budgets[OutputWitnessBudgetIndex(record, false)].TryAcquire(100));
		assert(budgets[OutputWitnessBudgetIndex(record, true)].TryAcquire(100));
	}
	const int context = 1;
	const int otherContext = 2;
	{
		MatchedFaceDispatchScope outer(&context);
		MatchedFaceDispatchScope::Mark(&otherContext);
		assert(!outer.Matched());
		{
			MatchedFaceDispatchScope nested(&context);
			MatchedFaceDispatchScope::Mark(&context);
			assert(nested.Matched());
		}
		assert(!outer.Matched());
		MatchedFaceDispatchScope::Mark(&context);
		assert(outer.Matched());
	}
	{
		MatchedFaceDispatchScope disabledScope(nullptr);
		MatchedFaceDispatchScope::Mark(&context);
		assert(!disabledScope.Matched());
	}

	// Only a normal immediate graphics flush contributes an observation.
	assert(ShouldObserveImmediateWriter(false, false, false));
	for (const bool outputOnly : { false, true }) {
		for (const bool compute : { false, true }) {
			for (const bool recordRoute : { false, true })
				assert(ShouldObserveImmediateWriter(outputOnly, compute, recordRoute) == !(outputOnly || compute || recordRoute));
		}
	}
	// Unknown, non-prepass and missing-output draws veto only active transport.
	for (const bool writing : { false, true }) {
		for (const bool recognized : { false, true }) {
			for (const bool output : { false, true })
				assert(RequiresObservedWriterVeto(writing, recognized, output) == (writing && (!recognized || !output)));
		}
	}
	// Recognizing a payload output does not establish complete writer coverage.
	assert(!CanConsume(true, true, true, true, false, true));

	using cs::engine::face_transport::PassLifetime;
	using cs::engine::face_transport::PassPhase;
	PassLifetime pass;
	assert(!pass.EnterLighting(10));
	pass.Begin(10);
	const auto firstEpoch = pass.epoch;
	assert(firstEpoch != 0 && pass.phase == PassPhase::kWriting);
	assert(pass.Publish(10, 7, 1));
	assert(!pass.Matches(10, firstEpoch, 7, 1));  // Not inside lighting.
	assert(pass.EnterLighting(10));
	assert(pass.Matches(10, firstEpoch, 7, 1));
	assert(!pass.Matches(11, firstEpoch, 7, 1));
	assert(!pass.Matches(10, firstEpoch, 8, 1));
	assert(!pass.Matches(10, firstEpoch, 7, 2));
	assert(!pass.EnterLighting(10));  // Duplicate or nested lighting retires the lease.
	assert(!pass.Matches(10, firstEpoch, 7, 1));
	pass.Begin(10);  // A new prepass in the same graphics frame is distinct.
	assert(pass.epoch == firstEpoch + 1);
	pass.ObserveUnsupportedWriter();
	pass.ObserveUnsupportedWriter(cs::engine::face_transport::WriterVetoReason::kTerrainReplay);
	pass.ObserveUnsupportedWriter(cs::engine::face_transport::WriterVetoReason::kTerrainReplay);
	assert(pass.writerVetoReasons == 33);
	using cs::engine::face_transport::TerrainEvent;
	pass.ObserveTerrainEvent(TerrainEvent::kReplay);
	pass.ObserveTerrainEvent(TerrainEvent::kColorCallback);
	pass.ObserveTerrainEvent(TerrainEvent::kColorCallback);
	pass.ObserveTerrainEvent(TerrainEvent::kQueueWrongRoute);
	assert(pass.TerrainCount(TerrainEvent::kColorCallback) == 2);
	assert(pass.TerrainCount(TerrainEvent::kQueueWrongRoute) == 1);
	assert(pass.TerrainCount(TerrainEvent::kExecuted) == 0);
	assert(pass.Publish(10, 7, 2));
	pass.ObserveTerrainEvent(TerrainEvent::kExecuted);
	assert(pass.TerrainCount(TerrainEvent::kExecuted) == 0);
	assert(pass.EnterLighting(10));
	assert(pass.unsupportedWriter);
	assert(pass.writerVetoReasons == 33);
	assert(!pass.Matches(10, firstEpoch, 7, 2));
	assert(!CanConsume(true, true, true, true, !pass.unsupportedWriter, true));
	pass.Retire();
	assert(!pass.Matches(10, firstEpoch + 1, 7, 2));
	pass.Begin(11);
	assert(!pass.unsupportedWriter);
	assert(pass.writerVetoReasons == 0);
	assert(pass.TerrainCount(TerrainEvent::kReplay) == 0);
	assert(pass.TerrainCount(TerrainEvent::kColorCallback) == 0);
	assert(!pass.Publish(10, 7, 3));
	pass.Begin(11);
	assert(!pass.Publish(11, 0, 3));
	pass.Begin(11);
	assert(pass.Publish(11, 7, 3));
	assert(!pass.EnterLighting(12));  // Old publication cannot cross frames.
	pass.epoch = (std::numeric_limits<std::uint64_t>::max)();
	pass.Begin(12);
	assert(pass.phase == PassPhase::kRetired);
}
