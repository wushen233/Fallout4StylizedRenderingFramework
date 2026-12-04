#pragma once

#include "Render/EnmsMaterialDeclaration.h"

#include <array>
#include <cmath>
#include <cstdint>

namespace cs::engine::character_prototype
{
	struct ShapeIdentity
	{
		std::uint64_t actor;
		std::uint64_t shape;
		std::uint64_t material;
		bool operator==(const ShapeIdentity&) const = default;
	};

	struct WorldPublication
	{
		std::uint64_t frame;
		std::uint64_t view;
		std::uint64_t generation;
		std::uint32_t activeWidth, activeHeight, allocationWidth, allocationHeight;
		bool operator==(const WorldPublication&) const = default;
	};

	[[nodiscard]] inline bool Matches(
		ShapeIdentity a_selected, ShapeIdentity a_observed, const WorldPublication& a_published,
		const WorldPublication& a_current, bool a_og, bool a_opaque, bool a_faceOwnsDirect, enms::MaterialRole a_role)
	{
		return a_og && a_opaque && !a_faceOwnsDirect && a_role == enms::MaterialRole::kClothCloth &&
		       a_selected.actor != 0 && a_selected.shape != 0 && a_selected.material != 0 &&
		       a_selected == a_observed && a_published == a_current &&
		       a_current.view != 0 && a_current.generation != 0 &&
		       a_current.activeWidth != 0 && a_current.activeHeight != 0 &&
		       a_current.activeWidth <= a_current.allocationWidth && a_current.activeHeight <= a_current.allocationHeight;
	}

	// Inputs are the draw-confirmed direction and radiance. The host adapter
	// supplies surface-to-sun in view space using the current view rotation.
	// No exposure conversion is applied here.
	struct DirectLighting
	{
		std::array<float, 3> toSunVS;
		std::array<float, 3> radiance;
		float geometryWeight;
		float visibility;
	};

	[[nodiscard]] inline bool Valid(const DirectLighting& a_values)
	{
		float lengthSquared = 0;
		for (std::size_t lane = 0; lane < 3; ++lane) {
			const float direction = a_values.toSunVS[lane];
			const float color = a_values.radiance[lane];
			if (!std::isfinite(direction) || !std::isfinite(color) || color < 0)
				return false;
			lengthSquared += direction * direction;
		}
		return std::abs(lengthSquared - 1.0f) < 0.001f &&
		       std::isfinite(a_values.geometryWeight) && a_values.geometryWeight >= 0 &&
		       std::isfinite(a_values.visibility) && a_values.visibility >= 0 && a_values.visibility <= 1;
	}
	// World input is already surface-to-sun (the sign exported by
	// SharedData::SunDirection). Rows contain only the rotation to view space.
	// Use the actual directional draw's RGB, in its existing exposure space.
	[[nodiscard]] inline DirectLighting Adapt(
		const std::array<float, 3>& a_toSunWS, const std::array<std::array<float, 3>, 3>& a_worldToViewRows,
		const std::array<float, 3>& a_drawRadiance, float a_geometryWeight, float a_visibility)
	{
		DirectLighting result{ {}, a_drawRadiance, a_geometryWeight, a_visibility };
		for (std::size_t lane = 0; lane < 3; ++lane) {
			const auto& row = a_worldToViewRows[lane];
			result.toSunVS[lane] = row[0] * a_toSunWS[0] + row[1] * a_toSunWS[1] + row[2] * a_toSunWS[2];
		}
		return result;
	}

}
