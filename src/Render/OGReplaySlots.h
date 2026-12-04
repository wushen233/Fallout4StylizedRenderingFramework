#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace cs::engine::og_replay
{
	// Conservative diagnostic prefix. Two count dwords are the largest
	// extension beyond the existing 0x40-byte fingerprint used here.
	inline constexpr std::size_t kMaxSlots = 3;
	inline constexpr std::size_t kHeaderBytes = 0x40;
	inline constexpr std::size_t kMaxRecordBytes = 0x3c + 4 * kMaxSlots;

	// The ticket advances on every Arm or Stop. A previous scope cannot
	// consume the budget of a newly armed session.
	class Sampling
	{
	public:
		void Reset(unsigned a_budget) noexcept
		{
			auto state = _state.load();
			while (!_state.compare_exchange_weak(state, ((state >> 32) + 1) << 32 | a_budget)) {}
		}

		std::uint64_t Ticket() const noexcept
		{
			const auto state = _state.load();
			return static_cast<unsigned>(state) ? state >> 32 : 0;
		}

		bool Claim(std::uint64_t a_ticket) noexcept
		{
			auto state = _state.load();
			while (a_ticket && state >> 32 == a_ticket && static_cast<unsigned>(state)) {
				if (_state.compare_exchange_weak(state, state - 1))
					return true;
			}
			return false;
		}

	private:
		std::atomic<std::uint64_t> _state{};
	};

	inline constexpr bool IsTargetCandidate(unsigned a_count, bool a_indexed) noexcept
	{
		return a_indexed && a_count == 30120;
	}

	struct Slot
	{
		std::uint32_t count{};
		std::uint32_t indexedStart{};
		std::uint8_t index{};

		// Route is unknown before submission. Match against the method the relay saw.
		constexpr bool Matches(bool a_indexed, unsigned a_count, unsigned a_start, int a_base) const noexcept
		{
			return count != 0 && count == a_count && a_base == 0 && a_start == (a_indexed ? indexedStart : 0);
		}
	};

	struct Record
	{
		std::array<Slot, kMaxSlots> draws{};
		std::size_t drawCount{};
	};

	inline bool Parse(std::span<const std::byte> a_bytes, Record& a_record) noexcept
	{
		a_record = {};
		if (a_bytes.size() < kHeaderBytes)
			return false;
		const auto count = std::to_integer<unsigned>(a_bytes[4]);
		if (count > kMaxSlots || a_bytes.size() < 0x3c + 4 * count)
			return false;
		for (unsigned i = 0; i < count; ++i) {
			Slot slot{ .index = static_cast<std::uint8_t>(i) };
			std::memcpy(&slot.count, a_bytes.data() + 0x3c + 4 * i, sizeof(slot.count));
			if (slot.count) {
				std::memcpy(&slot.indexedStart, a_bytes.data() + 0x14 + 4 * i, sizeof(slot.indexedStart));
				a_record.draws[a_record.drawCount++] = slot;
			}
		}
		return true;
	}
}
