#include "FaceSdfCommandBuffer.h"

#include <cstring>

namespace cs::features::face_sdf
{
	namespace
	{
		constexpr std::size_t kRecordHeaderHashSize = 0x40;
		constexpr std::size_t kMaximumProfileCount = 128;

		[[nodiscard]] std::uint64_t HashBytes(const std::byte* a_data, std::size_t a_size) noexcept
		{
			std::uint64_t hash = 14695981039346656037ull;
			for (std::size_t i = 0; i < a_size; ++i) {
				hash ^= std::to_integer<std::uint8_t>(a_data[i]);
				hash *= 1099511628211ull;
			}
			return hash;
		}
	}

	std::optional<CommandRecordFingerprint> DescribeCommandRecord(const std::byte* a_record) noexcept
	{
		if (!a_record)
			return std::nullopt;
		return CommandRecordFingerprint{
			.headerHash = HashBytes(a_record, kRecordHeaderHashSize)
		};
	}

	bool CommandBufferAssociationRegistry::Publish(
		const std::byte* a_record,
		CommandRecordFingerprint a_fingerprint,
		std::uint64_t a_catalogGeneration,
		std::uint16_t a_profileIndex,
		std::uint64_t a_profileIdHash) noexcept
	{
		if (!a_record || a_catalogGeneration == 0 ||
			(a_profileIndex != kNoProfile && a_profileIdHash == 0))
			return false;

		try {
			const auto address = reinterpret_cast<std::uintptr_t>(a_record);
			std::unique_lock lock(_mutex);
			if (_nextGeneration == 0)
				return false;
			if (auto found = _entries.find(address); found != _entries.end()) {
				auto& prior = found->second.association;
				const bool sameAssociation = !prior.ambiguous && prior.fingerprint == a_fingerprint &&
				                             prior.catalogGeneration == a_catalogGeneration &&
				                             prior.profileIndex == a_profileIndex && prior.profileIdHash == a_profileIdHash;
				if (!sameAssociation)
					prior = { .generation = prior.generation, .profileIndex = kNoProfile, .ambiguous = true };
				return sameAssociation;
			}
			if (_entries.size() >= kCommandBufferAssociationCapacity)
				return false;
			const auto generation = _nextGeneration++;
			_entries.emplace(address, Entry{ CommandRecordAssociation{
										  .fingerprint = a_fingerprint,
										  .generation = generation,
										  .profileIdHash = a_profileIdHash,
										  .catalogGeneration = a_catalogGeneration,
										  .profileIndex = a_profileIndex } });
			return true;
		} catch (...) {
			return false;
		}
	}

	void CommandBufferAssociationRegistry::Invalidate(const std::byte* a_record) noexcept
	{
		if (!a_record)
			return;
		try {
			std::unique_lock lock(_mutex);
			const auto found = _entries.find(reinterpret_cast<std::uintptr_t>(a_record));
			if (found != _entries.end()) {
				auto& association = found->second.association;
				association.profileIndex = kNoProfile;
				association.profileIdHash = 0;
				association.ambiguous = true;
			}
		} catch (...) {
		}
	}

	std::optional<CommandRecordAssociation> CommandBufferAssociationRegistry::Resolve(
		const std::byte* a_record,
		const CommandRecordFingerprint& a_fingerprint,
		std::uint64_t a_catalogGeneration) const noexcept
	{
		if (!a_record || a_catalogGeneration == 0)
			return std::nullopt;
		try {
			std::shared_lock lock(_mutex);
			const auto found = _entries.find(reinterpret_cast<std::uintptr_t>(a_record));
			if (found == _entries.end())
				return std::nullopt;
			const auto& association = found->second.association;
			if (association.ambiguous || association.profileIndex == kNoProfile || association.generation == 0 || association.catalogGeneration != a_catalogGeneration ||
				association.fingerprint != a_fingerprint)
				return std::nullopt;
			return association;
		} catch (...) {
			return std::nullopt;
		}
	}

	ReplayScheduleResult BuildReplaySchedule(
		char* const* a_records,
		const CommandBufferAssociationRegistry& a_registry,
		std::uint64_t a_catalogGeneration,
		std::span<const std::uint64_t> a_profileIdHashes,
		std::span<std::uint16_t> a_profileByDraw) noexcept
	{
		if (!a_records || a_profileIdHashes.size() > kMaximumProfileCount || a_profileByDraw.empty())
			return {};

		std::size_t drawCount = 0;
		std::size_t associatedDrawCount = 0;
		std::size_t unassociatedDrawCount = 0;
		std::size_t recordCount = 0;
		bool terminated = false;
		for (std::size_t recordIndex = 0; recordIndex < kMaxCommandBufferRecords; ++recordIndex) {
			const auto* record = reinterpret_cast<const std::byte*>(a_records[recordIndex]);
			if (!record) {
				terminated = true;
				break;
			}
			const auto fingerprint = DescribeCommandRecord(record);
			if (!fingerprint || drawCount == a_profileByDraw.size())
				return {};
			++recordCount;

			std::uint16_t profileIndex = kNoProfile;
			if (const auto association = a_registry.Resolve(record, *fingerprint, a_catalogGeneration);
				association && association->profileIndex != kNoProfile &&
				association->profileIndex < a_profileIdHashes.size() &&
				association->profileIdHash == a_profileIdHashes[association->profileIndex]) {
				profileIndex = association->profileIndex;
			}
			if (profileIndex == kNoProfile)
				++unassociatedDrawCount;
			a_profileByDraw[drawCount++] = profileIndex;
			if (profileIndex != kNoProfile)
				++associatedDrawCount;
		}
		if (!terminated) {
			return {};
		}
		return { drawCount, associatedDrawCount, unassociatedDrawCount, recordCount, true };
	}
}
