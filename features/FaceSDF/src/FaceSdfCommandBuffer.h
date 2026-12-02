#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <unordered_map>

namespace cs::features::face_sdf
{
	inline constexpr std::size_t kMaxCommandBufferRecords = 1u << 13;
	inline constexpr std::size_t kMaxReplayDraws = 1u << 16;
	inline constexpr std::size_t kCommandBufferAssociationCapacity = 1u << 13;
	inline constexpr std::uint16_t kNoProfile = 0xFFFF;

	struct CommandRecordFingerprint
	{
		std::uint64_t headerHash = 0;

		friend bool operator==(const CommandRecordFingerprint&, const CommandRecordFingerprint&) = default;
	};

	struct CommandRecordAssociation
	{
		CommandRecordFingerprint fingerprint{};
		std::uint64_t generation = 0;
		std::uint64_t profileIdHash = 0;
		std::uint64_t catalogGeneration = 0;
		std::uint16_t profileIndex = kNoProfile;
		bool ambiguous = false;
	};

	// Hashes the fixed 0x40-byte record header while the engine-owned record is live in
	// the enclosing Builder or Replay callback. ProcessCommandBuffer uses +0x04 as a
	// shader-resource slot count, not as a Draw count.
	[[nodiscard]] std::optional<CommandRecordFingerprint> DescribeCommandRecord(const std::byte* a_record) noexcept;

	class CommandBufferAssociationRegistry
	{
	public:
		// Entries are never evicted or reset: catalog changes and address conflicts must
		// remain fail-closed for stale replay lists. Capacity exhaustion rejects new keys.
		[[nodiscard]] bool Publish(
			const std::byte* a_record,
			CommandRecordFingerprint a_fingerprint,
			std::uint64_t a_catalogGeneration,
			std::uint16_t a_profileIndex,
			std::uint64_t a_profileIdHash) noexcept;
		void Invalidate(const std::byte* a_record) noexcept;
		[[nodiscard]] std::optional<CommandRecordAssociation> Resolve(
			const std::byte* a_record,
			const CommandRecordFingerprint& a_fingerprint,
			std::uint64_t a_catalogGeneration) const noexcept;

	private:
		struct Entry
		{
			CommandRecordAssociation association;
		};
		mutable std::shared_mutex _mutex;
		std::unordered_map<std::uintptr_t, Entry> _entries;
		std::uint64_t _nextGeneration = 1;
	};

	struct ReplayScheduleResult
	{
		std::size_t drawCount = 0;
		std::size_t associatedDrawCount = 0;
		std::size_t unassociatedDrawCount = 0;
		std::size_t recordCount = 0;
		bool valid = false;
	};

	[[nodiscard]] ReplayScheduleResult BuildReplaySchedule(
		char* const* a_records,
		const CommandBufferAssociationRegistry& a_registry,
		std::uint64_t a_catalogGeneration,
		std::span<const std::uint64_t> a_profileIdHashes,
		std::span<std::uint16_t> a_profileByDraw) noexcept;
}
