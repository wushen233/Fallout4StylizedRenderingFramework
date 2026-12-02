#pragma once

#include "FaceSdfContract.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <toml++/toml.hpp>

namespace cs::features::face_sdf
{
	struct ProfileDefinition
	{
		std::string id;
		std::string racePlugin;
		std::uint32_t raceLocalFormId = 0;
		std::string shape;
		std::wstring texturePath;
		Float3 forward{};
		Float3 right{};
		Float3 up{};
		Float4 uvScaleBias{ 0.0f, 0.0f, 1.0f, 1.0f };
		TextureEncoding encoding = TextureEncoding::kDirectionalDistancePair;
		float coverageThreshold = 0.5f;
		float angleBias = 0.0f;
		float softness = 0.03f;
		float strength = 1.0f;
	};

	struct ProfileCatalogResult
	{
		std::vector<ProfileDefinition> profiles;
		std::vector<std::string> warnings;
		std::size_t filesDiscovered = 0;
		std::size_t entriesDiscovered = 0;
		std::size_t entriesParsed = 0;
		bool inlineValid = true;
		std::string inlineError;
	};

	// Inline profiles retain strict legacy behavior. Files under the fixed profile directory are isolated:
	// an unreadable or malformed file/entry is skipped without discarding other valid profiles.
	ProfileCatalogResult DiscoverProfiles(
		const toml::node* a_inlineProfiles,
		const std::filesystem::path& a_profileDirectory);
}
