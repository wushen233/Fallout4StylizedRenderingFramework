#pragma once

#include <cstdint>

namespace cs::engine::native_eye
{
	// BSShaderMaterial::Feature::kEye. Kept as an integer so this contract is
	// testable without constructing engine objects.
	inline constexpr std::uint32_t kMaterialFeatureEye = 0x10;
	inline constexpr float kMarkerZ = 1.0F;
	inline constexpr float kMarkerW = -1.0F;

	[[nodiscard]] constexpr bool IsEyeMaterial(std::uint32_t a_feature, bool a_eyeReflect) noexcept
	{
		return a_eyeReflect || a_feature == kMaterialFeatureEye;
	}
}
