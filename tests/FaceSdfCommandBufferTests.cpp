#include "../src/Render/CharacterInspectorIdentity.h"
#include "FaceSdfCommandBuffer.h"
#include "Render/OGReplaySlots.h"
#include <cstdlib>

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

using namespace cs::features::face_sdf;

namespace
{
	void WriteU32(std::byte* a_data, std::size_t a_offset, std::uint32_t a_value)
	{
		std::memcpy(a_data + a_offset, &a_value, sizeof(a_value));
	}

	std::vector<std::byte> MakeRecord(std::uint32_t a_resourceSlotCount, std::uint8_t a_seed)
	{
		std::vector<std::byte> result(0xA0, static_cast<std::byte>(a_seed));
		WriteU32(result.data(), 0x04, a_resourceSlotCount);
		return result;
	}
}

int main()
{
	using namespace cs::engine::character_inspector;
	using namespace std::chrono_literals;
	RecordObservationLifetime lifetime;
	const auto start = RecordObservationLifetime::TimePoint{} + 1s;
	lifetime.Arm(start);
	assert(!lifetime.Expired(start + 89s));
	assert(lifetime.Expired(start + 90s));
	lifetime.Observe(start + 91s);
	assert(!lifetime.HasObservation());  // A timed-out search cannot be revived.
	lifetime.Arm(start);
	lifetime.Observe(start + 80s);
	assert(lifetime.HasObservation() && !lifetime.Expired(start + 91s));
	lifetime.Observe(start + 800s);
	assert(lifetime.Expired(start + 980s));  // Later callbacks do not extend retention.
	for (unsigned mask = 0; mask < 16; ++mask)
		assert(ValidateCaptureEvidence(mask & 1, mask & 2, mask & 4, mask & 8) == (mask == 7));
	struct TransferCase
	{
		bool capture, armed, active, expired;
		unsigned drops, candidates;
		TraceRetention result;
	};
	const std::array transfers{
		TransferCase{ false, false, false, false, 0, 0, TraceRetention::kArmed },
		TransferCase{ true, false, false, false, 0, 0, TraceRetention::kMissing },
		TransferCase{ true, true, true, false, 0, 1, TraceRetention::kRetained },
		TransferCase{ true, true, true, false, 0, 0, TraceRetention::kNoRecord },
		TransferCase{ true, true, true, true, 0, 1, TraceRetention::kExpired },
		TransferCase{ true, true, false, false, 0, 1, TraceRetention::kStopped },
		TransferCase{ true, true, true, false, 1, 1, TraceRetention::kContended },
	};
	for (const auto& transfer : transfers) {
		assert(TraceRetentionReason(transfer.capture, transfer.armed, transfer.active, transfer.expired,
				   transfer.drops, transfer.candidates) == transfer.result);
	}
	for (unsigned delta = 0; delta < 122; ++delta)
		assert(InventoryFresh(100, 100 + delta) == (delta <= 120));
	assert(!InventoryFresh(0, 100) && !InventoryFresh(100, 99));

	// +0x04 is a resource-slot count in the replay interpreter. It must not be
	// mistaken for the number of Draw calls represented by this one record.
	auto face = MakeRecord(4, 0x11);
	auto other = MakeRecord(2, 0x22);
	const auto faceFingerprint = DescribeCommandRecord(face.data());
	const auto otherFingerprint = DescribeCommandRecord(other.data());
	assert(faceFingerprint && otherFingerprint);
	assert(faceFingerprint->headerHash != otherFingerprint->headerHash);

	CommandBufferAssociationRegistry registry;
	assert(registry.Publish(face.data(), *faceFingerprint, 7, 0, 0xA11CE));
	using cs::engine::character_inspector::SingleRecordReplay;
	for (unsigned draws = 0; draws < 4; ++draws) {
		for (bool terminated : { false, true }) {
			for (bool overflow : { false, true }) {
				const auto attach = SingleRecordReplay(true, terminated, draws, overflow);
				assert(attach == (terminated && draws == 1 && !overflow));
				if (attach)
					assert(registry.Resolve(face.data(), *faceFingerprint, 7));
			}
		}
	}
	assert(!SingleRecordReplay(false, true, 1, false));
	// Model a delayed target bake while background replay is outside the capture lane.
	CaptureReplayBudget replayBudget{ 8 };
	unsigned detailedSamples = 0;
	for (unsigned callback = 0; callback < 1048576 + 8192; ++callback) {
		if (replayBudget.Take(false))
			++detailedSamples;
	}
	assert(detailedSamples == 0 && replayBudget.Used() == 0);
	assert(TraceRetentionReason(true, true, true, false, 0, 0) == TraceRetention::kNoRecord);
	for (unsigned callback = 0; callback < 32; ++callback)
		if (replayBudget.Take(true))
			++detailedSamples;
	assert(detailedSamples == 8 && replayBudget.Used() == 8);
	assert(TraceRetentionReason(true, true, true, false, 0, 1) == TraceRetention::kRetained);
	replayBudget.Reset();
	assert(replayBudget.Take(true));
	assert(RecordWatchBit(reinterpret_cast<std::uintptr_t>(face.data())) != 0);
	const auto association = registry.Resolve(face.data(), *faceFingerprint, 7);
	assert(association && association->generation != 0 && association->profileIndex == 0);
	assert(!registry.Resolve(face.data(), *otherFingerprint, 7));
	assert(!registry.Resolve(face.data(), *faceFingerprint, 8));
	const auto savedHeaderByte = face[0x10];
	face[0x10] ^= std::byte{ 0x5A };
	const auto mutatedFingerprint = DescribeCommandRecord(face.data());
	assert(mutatedFingerprint && !registry.Resolve(face.data(), *mutatedFingerprint, 7));
	face[0x10] = savedHeaderByte;

	// One engine record occupies one replay ordinal, independent of its resource
	// slot count. Unknown records remain Native while the matched record is isolated.
	char* records[] = {
		reinterpret_cast<char*>(face.data()),
		reinterpret_cast<char*>(other.data()),
		nullptr
	};
	std::array<std::uint64_t, 2> profileHashes{ 0xA11CE, 0xB0B };
	std::array<std::uint16_t, 8> drawProfiles{};
	const auto schedule = BuildReplaySchedule(records, registry, 7, profileHashes, drawProfiles);
	assert(schedule.valid && schedule.drawCount == 2 && schedule.recordCount == 2);
	assert(schedule.associatedDrawCount == 1 && schedule.unassociatedDrawCount == 1);
	assert(drawProfiles[0] == 0 && drawProfiles[1] == kNoProfile);

	// A conflicting profile or catalog at a reused address permanently invalidates it.
	CommandBufferAssociationRegistry conflictingProfileRegistry;
	assert(conflictingProfileRegistry.Publish(face.data(), *faceFingerprint, 7, 0, 0xA11CE));
	assert(!conflictingProfileRegistry.Publish(face.data(), *faceFingerprint, 7, 1, 0xB0B));
	assert(!conflictingProfileRegistry.Resolve(face.data(), *faceFingerprint, 7));

	CommandBufferAssociationRegistry conflictingCatalogRegistry;
	assert(conflictingCatalogRegistry.Publish(face.data(), *faceFingerprint, 7, 0, 0xA11CE));
	assert(!conflictingCatalogRegistry.Publish(face.data(), *faceFingerprint, 8, 0, 0xA11CE));
	assert(!conflictingCatalogRegistry.Resolve(face.data(), *faceFingerprint, 7));
	assert(!conflictingCatalogRegistry.Resolve(face.data(), *faceFingerprint, 8));

	CommandBufferAssociationRegistry invalidatedRegistry;
	assert(invalidatedRegistry.Publish(face.data(), *faceFingerprint, 7, 0, 0xA11CE));
	invalidatedRegistry.Invalidate(face.data());
	assert(!invalidatedRegistry.Resolve(face.data(), *faceFingerprint, 7));
	assert(!invalidatedRegistry.Publish(face.data(), *faceFingerprint, 7, 0, 0xA11CE));

	char* unterminated[kMaxCommandBufferRecords];
	for (auto& record : unterminated)
		record = reinterpret_cast<char*>(other.data());
	const auto invalid = BuildReplaySchedule(unterminated, registry, 7, profileHashes, drawProfiles);
	assert(!invalid.valid);
}

namespace
{
	using cs::engine::character_inspector::MatchesInventory;
	static_assert(MatchesInventory({ 1, 2, 3, 4 }, { 1, 2, 3, 4 }));
	static_assert(!MatchesInventory({ 1, 2, 3, 4 }, { 9, 2, 3, 4 }));
	static_assert(!MatchesInventory({ 1, 2, 3, 4 }, { 1, 2, 9, 4 }));
	static_assert(!MatchesInventory({ 1, 2, 3, 0 }, { 1, 2, 3, 0 }));
}

namespace
{
	using cs::engine::character_inspector::RetainBakeTrace;
	static_assert(RetainBakeTrace(true, true, true, false, 0));
	static_assert(!RetainBakeTrace(false, true, true, false, 0));
	static_assert(!RetainBakeTrace(true, true, false, false, 0));
	static_assert(!RetainBakeTrace(true, true, true, true, 0));
	static_assert(!RetainBakeTrace(true, true, true, false, 1));
}

namespace
{
	const bool kSlotParserRegression = [] {
		using namespace cs::engine::og_replay;
		std::array<std::byte, kMaxRecordBytes> bytes{};
		Record parsed;
		const auto check = [](bool condition) {
			if (!condition)
				std::abort();
		};
		Sampling sampling;
		check(!sampling.Ticket());
		sampling.Reset(2);
		const auto outer = sampling.Ticket();
		check(!IsTargetCandidate(30120, false) && IsTargetCandidate(30120, true));
		check(sampling.Claim(outer));
		check(sampling.Ticket() == outer);
		check(sampling.Claim(outer) && !sampling.Claim(outer));
		sampling.Reset(1);
		const auto rearmed = sampling.Ticket();
		check(rearmed != outer && !sampling.Claim(outer));
		sampling.Reset(0);
		check(!sampling.Ticket() && !sampling.Claim(rearmed));
		check(Parse(bytes, parsed) && parsed.drawCount == 0);
		bytes[4] = std::byte{ 3 };
		check(Parse(bytes, parsed) && parsed.drawCount == 0);
		bytes[0x3c] = bytes[0x44] = std::byte{ 12 };
		bytes[0x14] = bytes[0x1c] = std::byte{ 7 };
		check(Parse(bytes, parsed) && parsed.drawCount == 2);
		check(parsed.draws[0].index == 0 && parsed.draws[1].index == 2);
		check(parsed.draws[0].Matches(true, 12, 7, 0) && parsed.draws[1].Matches(true, 12, 7, 0));
		check(parsed.draws[1].Matches(false, 12, 0, 0));
		check(!parsed.draws[1].Matches(true, 12, 0, 0) && !parsed.draws[1].Matches(true, 12, 7, 1));
		check(!Parse(std::span(bytes).first(kMaxRecordBytes - 1), parsed));
		bytes[4] = std::byte{ 255 };
		check(!Parse(bytes, parsed));
		return true;
	}();
}
