#pragma once

#include <cstdint>

namespace cs::engine::character_inspector
{
	struct InstanceIdentity
	{
		std::uint64_t shape, property, material, renderer;
		friend constexpr bool operator==(const InstanceIdentity&, const InstanceIdentity&) = default;
	};

	[[nodiscard]] constexpr bool MatchesInventory(InstanceIdentity a_observed, InstanceIdentity a_snapshot) noexcept
	{
		return a_observed.shape && a_observed.property && a_observed.material && a_observed.renderer && a_observed == a_snapshot;
	}
	[[nodiscard]] constexpr bool RetainBakeTrace(bool a_capture, bool a_trace, bool a_active, bool a_expired, unsigned a_drops) noexcept
	{
		return a_capture && a_trace && a_active && !a_expired && a_drops == 0;
	}
	[[nodiscard]] constexpr bool SingleRecordReplay(bool a_record, bool a_terminated, unsigned a_draws, bool a_overflow) noexcept
	{
		return a_record && a_terminated && a_draws == 1 && !a_overflow;
	}
}
