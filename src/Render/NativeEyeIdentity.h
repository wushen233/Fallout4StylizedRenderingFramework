#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace cs::engine::native_eye
{
	// BSShaderMaterial::Feature::kEye. Kept as an integer so this contract is
	// testable without constructing engine objects.
	inline constexpr std::uint32_t kMaterialFeatureEye = 0x10;
	inline constexpr float kMarkerZ = 1.0F;
	inline constexpr float kMarkerW = -1.0F;

	inline constexpr std::uint32_t kObservationFrames = 3600;

	template <class Key, std::size_t Capacity>
	class ObservationBudget
	{
	public:
		constexpr bool Admit(const Key& a_key) noexcept
		{
			if (_used == Capacity)
				return false;
			for (std::size_t i = 0; i < _used; ++i) {
				if (_keys[i] == a_key)
					return false;
			}
			_keys[_used++] = a_key;
			return true;
		}

	private:
		std::array<Key, Capacity> _keys{};
		std::size_t _used{};
	};

	// Convert the end of the two-word marker to a register index, so an
	// untrusted register count never participates in a multiplication.
	[[nodiscard]] constexpr bool FitsBakedMarker(std::int32_t a_offset, std::uint32_t a_registerCount) noexcept
	{
		return a_offset >= 2 && (static_cast<std::uint32_t>(a_offset) + 1U) / 4U < a_registerCount;
	}

	[[nodiscard]] constexpr bool IsEyeMaterial(std::uint32_t a_feature, bool a_eyeReflect) noexcept
	{
		return a_feature != 0xFFFFFFFFU && (a_eyeReflect || a_feature == kMaterialFeatureEye);
	}
}
