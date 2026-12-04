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
}
