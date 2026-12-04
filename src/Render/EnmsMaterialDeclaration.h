#pragma once

#include <string_view>

namespace cs::engine::enms
{
	inline constexpr std::string_view kDeclarationName = "ENMS.Profile";

	enum class MaterialRole
	{
		kNone,
		kEyeEyeball,
		kEyeIris,
		kEyeSclera,
		kEyeCornea,
		kEyeLash,
		kEyeBrow,
		kEyeOverlay,
		kFaceFace,
		kClothCloth
	};

	enum class DeclarationStatus
	{
		kInvalid,
		kUnsupported,
		kMatched
	};

	struct Declaration
	{
		DeclarationStatus status;
		MaterialRole role = MaterialRole::kNone;
	};

	// Shape-scoped NiStringExtraData value. Role values have no GPU encoding.
	[[nodiscard]] constexpr Declaration Resolve(std::string_view a_value)
	{
		const auto dot = a_value.find('.');
		if (dot == 0 || dot == std::string_view::npos || dot + 1 == a_value.size() ||
			a_value.find('.', dot + 1) != std::string_view::npos ||
			a_value.find_first_of(" \t\r\n") != std::string_view::npos)
			return { DeclarationStatus::kInvalid };

		constexpr std::string_view roles[]{
			"eye.eyeball", "eye.iris", "eye.sclera", "eye.cornea", "eye.lash",
			"eye.brow", "eye.overlay", "face.face", "cloth.cloth"
		};
		for (unsigned i = 0; i < sizeof(roles) / sizeof(roles[0]); ++i) {
			if (a_value == roles[i])
				return { DeclarationStatus::kMatched, static_cast<MaterialRole>(i + 1) };
		}
		return { DeclarationStatus::kUnsupported };
	}
}
