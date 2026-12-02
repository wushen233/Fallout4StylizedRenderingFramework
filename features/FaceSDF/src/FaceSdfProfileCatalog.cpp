#include "FaceSdfProfileCatalog.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <ranges>
#include <set>
#include <string_view>

namespace cs::features::face_sdf
{
	namespace
	{
		constexpr std::size_t kMaximumFiles = 32;
		constexpr std::size_t kMaximumFileBytes = 256 * 1024;
		constexpr std::size_t kMaximumProfilesPerFile = 16;
		constexpr std::size_t kMaximumProfilesTotal = 128;

		bool ReadFloat3(const toml::table& a_table, std::string_view a_key, Float3& a_value)
		{
			const auto* array = a_table[a_key].as_array();
			if (!array || array->size() != 3)
				return false;
			for (std::size_t i = 0; i < a_value.size(); ++i) {
				const auto value = (*array)[i].value<double>();
				if (!value || !std::isfinite(*value))
					return false;
				a_value[i] = static_cast<float>(*value);
			}
			return true;
		}

		bool ReadFloat4(const toml::table& a_table, std::string_view a_key, Float4& a_value)
		{
			const auto* array = a_table[a_key].as_array();
			if (!array || array->size() != 4)
				return false;
			for (std::size_t i = 0; i < a_value.size(); ++i) {
				const auto value = (*array)[i].value<double>();
				if (!value || !std::isfinite(*value))
					return false;
				a_value[i] = static_cast<float>(*value);
			}
			return true;
		}

		bool IsSafeRelativePath(std::string_view a_path)
		{
			return !a_path.empty() && a_path.size() <= 240 && a_path.starts_with("Data\\") &&
			       a_path.find("..") == std::string_view::npos && a_path.find(':') == std::string_view::npos &&
			       a_path.find('/') == std::string_view::npos &&
			       std::ranges::all_of(a_path, [](unsigned char c) { return c >= 0x20 && c < 0x7F; });
		}

		bool IsValidProfileId(std::string_view a_id)
		{
			if (a_id.empty() || a_id.size() > 96)
				return false;
			const auto separator = a_id.find(':');
			if (separator == 0 || separator == std::string_view::npos || separator + 1 == a_id.size() ||
				a_id.find(':', separator + 1) != std::string_view::npos)
				return false;
			const auto validPart = [](std::string_view a_part) {
				return std::ranges::all_of(a_part, [](unsigned char c) {
					return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
				});
			};
			return validPart(a_id.substr(0, separator)) && validPart(a_id.substr(separator + 1));
		}

		bool ParseHexFormId(std::string_view a_text, std::uint32_t& a_formId)
		{
			if (a_text.empty() || a_text.size() > 8)
				return false;
			const auto [end, error] = std::from_chars(a_text.data(), a_text.data() + a_text.size(), a_formId, 16);
			return error == std::errc{} && end == a_text.data() + a_text.size() && a_formId != 0;
		}

		bool ParseProfile(const toml::node& a_node, ProfileDefinition& a_profile, std::string& a_error)
		{
			const auto* table = a_node.as_table();
			if (!table) {
				a_error = "each profile must be a table";
				return false;
			}
			std::string formId;
			std::string path;
			const auto idValue = (*table)["id"].value<std::string>();
			const auto pluginValue = (*table)["race_plugin"].value<std::string>();
			const auto localIdValue = (*table)["race_local_form_id"].value<std::string>();
			const auto shapeValue = (*table)["shape"].value<std::string>();
			const auto textureValue = (*table)["sdf_texture"].value<std::string>();
			const auto encodingValue = (*table)["texture_encoding"].value<std::string>().value_or("directional_distance_pair");
			if (!idValue || !pluginValue || !localIdValue || !shapeValue || !textureValue) {
				a_error = "profile requires id, race_plugin, race_local_form_id, shape and sdf_texture";
				return false;
			}
			a_profile.id = *idValue;
			a_profile.racePlugin = *pluginValue;
			formId = *localIdValue;
			a_profile.shape = *shapeValue;
			path = *textureValue;
			if (encodingValue == "directional_distance_pair")
				a_profile.encoding = TextureEncoding::kDirectionalDistancePair;
			else if (encodingValue == "angle_threshold_coverage")
				a_profile.encoding = TextureEncoding::kAngleThresholdCoverage;
			else {
				a_error = "texture_encoding must be directional_distance_pair or angle_threshold_coverage";
				return false;
			}
			if (!IsValidProfileId(a_profile.id) || a_profile.racePlugin.empty() || a_profile.racePlugin.size() > 128 ||
				a_profile.shape.empty() || a_profile.shape.size() > 128 ||
				!std::ranges::all_of(a_profile.shape, [](unsigned char c) { return c >= 0x20 && c < 0x7F; }) ||
				!IsSafeRelativePath(path) || !ParseHexFormId(formId, a_profile.raceLocalFormId) ||
				!ReadFloat3(*table, "forward", a_profile.forward) || !ReadFloat3(*table, "right", a_profile.right) ||
				!ReadFloat3(*table, "up", a_profile.up) || !IsValidBasis(a_profile.forward, a_profile.right, a_profile.up)) {
				a_error = "profile identity, path or orthonormal basis is invalid";
				return false;
			}
			if (table->get("uv_scale_bias") && !ReadFloat4(*table, "uv_scale_bias", a_profile.uvScaleBias)) {
				a_error = "uv_scale_bias must contain four finite numbers";
				return false;
			}
			if (const auto softness = (*table)["softness"].value<double>(); softness)
				a_profile.softness = static_cast<float>(*softness);
			if (const auto coverage = (*table)["coverage_threshold"].value<double>(); coverage)
				a_profile.coverageThreshold = static_cast<float>(*coverage);
			if (const auto angleBias = (*table)["angle_bias"].value<double>(); angleBias)
				a_profile.angleBias = static_cast<float>(*angleBias);
			if (const auto strength = (*table)["strength"].value<double>(); strength)
				a_profile.strength = static_cast<float>(*strength);
			if (!std::isfinite(a_profile.softness) || a_profile.softness <= 0.001f || a_profile.softness > 0.25f ||
				!IsCoverageThresholdValid(a_profile.coverageThreshold) || !std::isfinite(a_profile.angleBias) ||
				a_profile.angleBias < -0.25f || a_profile.angleBias > 0.25f ||
				!std::isfinite(a_profile.strength) || a_profile.strength < 0.0f || a_profile.strength > 1.0f) {
				a_error = "softness, coverage threshold, angle bias or strength is outside its supported range";
				return false;
			}
			a_profile.texturePath.assign(path.begin(), path.end());
			return true;
		}

		std::string LowerAscii(std::string a_value)
		{
			std::ranges::transform(a_value, a_value.begin(), [](unsigned char c) {
				return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
			});
			return a_value;
		}

		std::string SelectorKey(const ProfileDefinition& a_profile)
		{
			return LowerAscii(a_profile.racePlugin) + "|" + std::to_string(a_profile.raceLocalFormId) + "|" + a_profile.shape;
		}
	}

	ProfileCatalogResult DiscoverProfiles(const toml::node* a_inlineProfiles, const std::filesystem::path& a_profileDirectory)
	{
		ProfileCatalogResult result;
		std::vector<ProfileDefinition> candidates;
		if (a_inlineProfiles) {
			const auto* array = a_inlineProfiles->as_array();
			if (!array || array->empty() || array->size() > kMaximumProfilesPerFile) {
				result.inlineValid = false;
				result.inlineError = "inline profiles must be an array containing 1 to 16 profiles";
			} else {
				result.entriesDiscovered += array->size();
				for (std::size_t i = 0; i < array->size(); ++i) {
					ProfileDefinition profile;
					std::string error;
					if (!ParseProfile((*array)[i], profile, error)) {
						result.warnings.push_back("Invalid inline Face SDF profile at index " + std::to_string(i) + ": " + error);
						continue;
					}
					candidates.push_back(std::move(profile));
					++result.entriesParsed;
				}
			}
		}

		std::error_code ec;
		if (std::filesystem::is_directory(a_profileDirectory, ec) && !ec) {
			const auto canonicalDirectory = std::filesystem::weakly_canonical(a_profileDirectory, ec);
			if (ec) {
				result.warnings.push_back("Profile directory cannot be canonicalized; independent profiles skipped");
			} else {
				std::vector<std::filesystem::path> files;
				for (std::filesystem::directory_iterator it(a_profileDirectory, ec), end; !ec && it != end; it.increment(ec)) {
					const auto extension = LowerAscii(it->path().extension().string());
					if (extension == ".toml" && it->is_regular_file(ec) && !ec)
						files.push_back(it->path());
				}
				if (ec)
					result.warnings.push_back("Profile directory enumeration failed: " + ec.message());
				std::ranges::sort(files, [](const auto& a_lhs, const auto& a_rhs) {
					const auto left = LowerAscii(a_lhs.filename().string());
					const auto right = LowerAscii(a_rhs.filename().string());
					return left == right ? a_lhs.filename().string() < a_rhs.filename().string() : left < right;
				});
				if (files.size() > kMaximumFiles) {
					result.warnings.push_back("Profile file limit exceeded; files after the first 32 in sorted order are skipped");
					files.resize(kMaximumFiles);
				}
				result.filesDiscovered = files.size();
				for (const auto& file : files) {
					const auto canonicalFile = std::filesystem::weakly_canonical(file, ec);
					if (ec || canonicalFile.parent_path() != canonicalDirectory) {
						result.warnings.push_back("Profile file escapes its configured directory and was skipped: " + file.filename().string());
						ec.clear();
						continue;
					}
					const auto size = std::filesystem::file_size(file, ec);
					if (ec || size > kMaximumFileBytes) {
						result.warnings.push_back("Profile file is unreadable or exceeds 256 KiB and was skipped: " + file.filename().string());
						ec.clear();
						continue;
					}
					try {
						const auto table = toml::parse_file(file.string());
						const auto* node = table.get("profiles");
						const auto* array = node ? node->as_array() : nullptr;
						if (!array || array->empty() || array->size() > kMaximumProfilesPerFile) {
							result.warnings.push_back("Profile file must contain 1 to 16 [[profiles]] entries: " + file.filename().string());
							continue;
						}
						result.entriesDiscovered += array->size();
						for (std::size_t i = 0; i < array->size(); ++i) {
							ProfileDefinition profile;
							std::string error;
							if (!ParseProfile((*array)[i], profile, error)) {
								result.warnings.push_back("Invalid profile in " + file.filename().string() + " at index " + std::to_string(i) + ": " + error);
								continue;
							}
							if (candidates.size() >= kMaximumProfilesTotal) {
								result.warnings.push_back("Total profile limit of 128 reached; remaining profiles skipped");
								break;
							}
							candidates.push_back(std::move(profile));
							++result.entriesParsed;
						}
					} catch (const toml::parse_error& error) {
						result.warnings.push_back("Cannot parse profile file " + file.filename().string() + ": " + std::string(error.description()));
					} catch (const std::exception& error) {
						result.warnings.push_back("Cannot read profile file " + file.filename().string() + ": " + error.what());
					}
				}
			}
		} else if (ec) {
			result.warnings.push_back("Profile directory unavailable: " + ec.message());
		}

		std::map<std::string, std::size_t> ids;
		std::map<std::string, std::size_t> selectors;
		for (const auto& profile : candidates) {
			++ids[profile.id];
			++selectors[SelectorKey(profile)];
		}
		std::set<std::string> rejected;
		for (const auto& [id, count] : ids) {
			if (count > 1) {
				result.warnings.push_back("Duplicate Face SDF profile ID; all definitions rejected: " + id);
				rejected.insert("id|" + id);
			}
		}
		for (const auto& [selector, count] : selectors) {
			if (count > 1) {
				result.warnings.push_back("Conflicting Face SDF race/shape selector; all definitions rejected: " + selector);
				rejected.insert("selector|" + selector);
			}
		}
		for (auto& profile : candidates) {
			if (!rejected.contains("id|" + profile.id) && !rejected.contains("selector|" + SelectorKey(profile)))
				result.profiles.push_back(std::move(profile));
		}
		return result;
	}
}
