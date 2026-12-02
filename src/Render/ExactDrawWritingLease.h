#pragma once

#include "Render/FaceTransportPublicationContract.h"

namespace cs::engine::face_transport::exact_draw
{
	// Identity of a live writing pass, not a COM identity/OM verification.
	// The provider obtains this from the actual current RT6 entry
	// and returns no lease for a retired, published, or fallback resource.
	struct WritingLease
	{
		const void* context{};
		const void* payloadView{};
		std::uint64_t epoch{};
		std::uint64_t resourceGeneration{};
		std::uint32_t frame{};

		constexpr bool operator==(const WritingLease&) const = default;
		constexpr bool Valid() const noexcept { return context && payloadView && epoch && resourceGeneration; }
	};

	// Registry snapshot only. The caller is the serialized render owner.
	// These facts do not prove that RT6 or the expected PS is bound in D3D11.
	struct WritingLeaseFacts
	{
		WritingLease identity;
		const void* immediateContext{};
		std::uintptr_t prepassContextIdentity{};
		std::uint64_t beginGeneration{};
		std::uint32_t currentFrame{};
		bool open{};
		bool eligible{};
	};

	inline std::optional<WritingLease> SelectWritingLease(
		const WritingLeaseFacts& a_facts, const PassLifetime& a_pass, const PublicationState& a_publication) noexcept
	{
		const auto& lease = a_facts.identity;
		if (!a_facts.open || !a_facts.eligible || !lease.Valid() ||
			lease.context != a_facts.immediateContext ||
			reinterpret_cast<std::uintptr_t>(lease.context) != a_facts.prepassContextIdentity ||
			lease.frame != a_facts.currentFrame || lease.resourceGeneration != a_facts.beginGeneration ||
			a_pass.phase != PassPhase::kWriting || a_pass.epoch != lease.epoch || a_pass.frameSerial != lease.frame ||
			!a_publication.resourceReady || !a_publication.contextMatches || a_publication.published || a_publication.rgba8Fallback ||
			a_publication.frameSerial != lease.frame || a_publication.resourceGeneration != lease.resourceGeneration)
			return std::nullopt;
		// bindingConfirmed is evaluated during publication, not before the
		// first producer callback. Actual output state is a separate witness.
		return lease;
	}
}
