#pragma once

#include "Render/EnmsMaterialDeclaration.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace cs::engine::native_eye
{
	// BSShaderMaterial::Feature::kEye. Kept as an integer so this contract is
	// testable without constructing engine objects.
	inline constexpr std::uint32_t kMaterialFeatureEye = 0x10;
	[[nodiscard]] constexpr bool IsDeclaredVanillaImmediatePixel(std::uint32_t a_pixel) noexcept
	{
		// Observed stock female and male additional-alpha-mask draws.
		return a_pixel == 0x01000006 || a_pixel == 0x01000007;
	}
	[[nodiscard]] constexpr bool IsDeclaredVanillaCommandBufferPixel(std::uint32_t a_pixel) noexcept
	{
		// Command-buffer records normalize the observed Additional Alpha Mask draws.
		return a_pixel == 0x6 || a_pixel == 0x7;
	}
	[[nodiscard]] constexpr bool SupportsImmediatePixel(std::uint32_t a_pixel) noexcept
	{
		return a_pixel == 0x106 || IsDeclaredVanillaImmediatePixel(a_pixel);
	}
	[[nodiscard]] constexpr bool SupportsSemanticEyePixel(std::uint32_t a_pixel) noexcept
	{
		return SupportsImmediatePixel(a_pixel) || IsDeclaredVanillaCommandBufferPixel(a_pixel);
	}
	[[nodiscard]] constexpr bool UsesAdditionalAlphaMask(std::uint32_t a_pixel) noexcept
	{
		return a_pixel == 0x01000006 || a_pixel == 0x01000007 || IsDeclaredVanillaCommandBufferPixel(a_pixel);
	}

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
	enum class IdentitySource
	{
		kUnknown,
		kNative,
		kExplicit,
		kInvalid,
		kConflict
	};

	struct EyeIdentity
	{
		IdentitySource source = IdentitySource::kUnknown;
		enms::MaterialRole role = enms::MaterialRole::kNone;
		bool nativeEvidence = false;
		bool explicitDeclaration = false;
		bool colorAuthorized = false;
	};

	[[nodiscard]] constexpr bool AuthorizesImmediateColor(std::uint32_t a_pixel, EyeIdentity a_identity) noexcept
	{
		return SupportsImmediatePixel(a_pixel) && a_identity.colorAuthorized &&
		       (!IsDeclaredVanillaImmediatePixel(a_pixel) || a_identity.explicitDeclaration);
	}

	[[nodiscard]] constexpr bool AuthorizesCommandBufferColor(std::uint32_t a_pixel, EyeIdentity a_identity) noexcept
	{
		return IsDeclaredVanillaCommandBufferPixel(a_pixel) && a_identity.colorAuthorized && a_identity.explicitDeclaration;
	}

	[[nodiscard]] constexpr EyeIdentity ResolveIdentity(std::uint32_t a_feature, bool a_eyeReflect,
		unsigned a_declarationCount, enms::Declaration a_declaration) noexcept
	{
		EyeIdentity result{};
		result.explicitDeclaration = a_declarationCount != 0;
		result.nativeEvidence = IsEyeMaterial(a_feature, a_eyeReflect);
		if (a_feature == 0xFFFFFFFFU || a_declarationCount > 1 ||
			(result.explicitDeclaration && a_declaration.status != enms::DeclarationStatus::kMatched)) {
			result.source = IdentitySource::kInvalid;
			return result;
		}
		if (result.explicitDeclaration) {
			result.role = a_declaration.role;
			result.colorAuthorized = result.role == enms::MaterialRole::kEyeEyeball ||
			                         result.role == enms::MaterialRole::kEyeIris;
			result.source = result.nativeEvidence && !result.colorAuthorized ? IdentitySource::kConflict :
			                result.nativeEvidence                            ? IdentitySource::kNative :
			                                                                   IdentitySource::kExplicit;
		} else if (result.nativeEvidence) {
			result.source = IdentitySource::kNative;
			result.role = enms::MaterialRole::kEyeEyeball;
			result.colorAuthorized = true;
		}
		return result;
	}

}
