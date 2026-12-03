#include "FaceSdfSettings.h"
#include "Settings/FeatureConfig.h"
#include "Settings/SettingsRegistry.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
	int failures{};

	void Check(bool a_value, std::string_view a_name, int a_line)
	{
		if (!a_value) {
			std::cerr << "CHECK failed at line " << a_line << ": " << a_name << '\n';
			++failures;
		}
	}

#define CHECK(expression) Check(static_cast<bool>(expression), #expression, __LINE__)

	void Write(const std::filesystem::path& a_path, std::string_view a_text)
	{
		std::ofstream file(a_path, std::ios::binary | std::ios::trunc);
		file << a_text;
	}

	void Run(const std::filesystem::path& a_path)
	{
		auto registry = cs::settings::BuildCoreRegistry();
		using namespace cs::features::face_sdf;
		cs::settings::AddFeatureSections(registry, "FaceSDF", cs::settings::MakeSchemaView(kLightingSettingsSchema), false, false, { "profiles" });
		Write(a_path,
			"[features.FaceSDF]\nload = true\nenabled = false\nunknown_sibling = 'discard'\n"
			"[[features.FaceSDF.profiles]]\nid = 'avatars.shinano:face.default'\nrace_plugin = 'Avatars_Race.esp'\n"
			"race_local_form_id = '000001'\nshape = 'head'\nsdf_texture = 'Data\\\\Textures\\\\F4SRF\\\\Shinano.dds'\n"
			"forward = [0.0, 1.0, 0.0]\nright = [1.0, 0.0, 0.0]\nup = [0.0, 0.0, 1.0]\n");

		const auto initialized = cs::feature_config::InitializeAt(a_path, registry);
		CHECK(initialized.error.empty());
		CHECK(std::ranges::none_of(initialized.warnings, [](const auto& a_warning) {
			return a_warning.find("features.FaceSDF.profiles") != std::string::npos;
		}));
		const auto initial = cs::feature_config::LoadFile(a_path).table;
		CHECK(initial["features"]["FaceSDF"]["profiles"].as_array());
		CHECK(initial["features"]["FaceSDF"]["profiles"].as_array()->size() == 1);
		CHECK(initial["features"]["FaceSDF"]["load"].value<bool>() == true);
		CHECK(initial["features"]["FaceSDF"]["enabled"].value<bool>() == false);
		CHECK(!initial["features"]["FaceSDF"]["unknown_sibling"]);

		CHECK(cs::feature_config::UpdateFeatureEnabled("FaceSDF", true));
		CHECK(cs::feature_config::UpdateFeatureLoad("FaceSDF", false));
		const auto saved = cs::feature_config::LoadFile(a_path).table;
		CHECK(saved["features"]["FaceSDF"]["profiles"].as_array()->size() == 1);
		CHECK(saved["features"]["FaceSDF"]["enabled"].value<bool>() == true);
		CHECK(!saved["features"]["FaceSDF"]["load"]);
		constexpr std::array faceSection{ std::string_view("features"), std::string_view("FaceSDF") };
		CHECK(cs::feature_config::UpdateOwnedSettings(
			faceSection, toml::table{ { "enabled", false } }, cs::feature_config::SectionWrite::kReplace));
		const auto replaced = cs::feature_config::LoadFile(a_path).table;
		CHECK(replaced["features"]["FaceSDF"]["profiles"].as_array()->size() == 1);
		CHECK(replaced["features"]["FaceSDF"]["enabled"].value<bool>().value_or(false) == false);

		Settings configured;
		std::string error;
		CHECK(cs::settings::Parse(kLightingSettingsSchema, *replaced["features"]["FaceSDF"].as_table(), configured, error));
		CHECK(!configured.experimentalPreview && configured.litTint[0] == 1.0f);
		configured.experimentalPreview = configured.swapSides = configured.independentCascadeBypass = true;
		configured.lightingMode = LightingMode::kReplace;
		configured.hybridWeight = configured.shadowFloor = 0.25f;
		configured.strengthScale = configured.softnessScale = 1.5f;
		configured.thresholdBiasDegrees = -12.5f;
		configured.directIntensity = configured.nativeWrapWeight = configured.nativeFresnelWeight = configured.specularWeight = 0.5f;
		configured.directContrast = 2.0f;
		configured.litTint = { 0.5f, 0.75f, 1.0f };
		configured.shadowTint = { 1.0f, 0.0f, 0.25f };
		configured.ambientIntensity = configured.ambientNormalInfluence = configured.iblInfluence = configured.ambientColorInfluence = 0.5f;
		const auto full = cs::settings::SerializeFull(kLightingSettingsSchema, configured);
		CHECK(full.size() == 20);
		CHECK(!full.contains("ForceFullyLit") && !full.contains("ShadowMapBypass") && !full.contains("LightingDebug"));
		constexpr std::array settingsSection{ std::string_view("features"), std::string_view("FaceSDF"), std::string_view("settings") };
		CHECK(cs::feature_config::UpdateOwnedSettings(settingsSection, full, cs::feature_config::SectionWrite::kMerge));
		const auto roundTrip = cs::feature_config::LoadFile(a_path).table;
		Settings readback;
		CHECK(cs::settings::Parse(kLightingSettingsSchema, *roundTrip["features"]["FaceSDF"].as_table(), readback, error));
		CHECK(cs::settings::SerializeFull(kLightingSettingsSchema, readback) == full);
		CHECK(roundTrip["features"]["FaceSDF"]["profiles"].as_array()->size() == 1);
		CHECK(!cs::settings::ParseTable(kLightingSettingsSchema, toml::table{ { "DirectIntensity", "invalid" } }, readback, error));
		CHECK(!cs::settings::ParseTable(kLightingSettingsSchema, toml::table{ { "DirectIntensity", std::numeric_limits<double>::infinity() } }, readback, error));
		CHECK(cs::feature_config::UpdateOwnedSettings(settingsSection, cs::settings::SerializeFull(kLightingSettingsSchema, Settings{}),
			cs::feature_config::SectionWrite::kMerge));
		const auto reloaded = cs::feature_config::InitializeAt(a_path, registry);
		CHECK(reloaded.error.empty());
		const auto final = cs::feature_config::LoadFile(a_path).table;
		CHECK(final["features"]["FaceSDF"]["profiles"].as_array()->size() == 1);
		CHECK(final["features"]["FaceSDF"]["enabled"].value<bool>().value_or(false) == false);
		Settings reset;
		CHECK(cs::settings::Parse(kLightingSettingsSchema, *final["features"]["FaceSDF"].as_table(), reset, error));
		CHECK(cs::settings::SerializeFull(kLightingSettingsSchema, reset) == cs::settings::SerializeFull(kLightingSettingsSchema, Settings{}));
	}
}

int main()
{
	const auto directory = std::filesystem::temp_directory_path() / "fo4cs-face-sdf-config-integration-tests";
	std::error_code ignored;
	std::filesystem::remove_all(directory, ignored);
	std::filesystem::create_directories(directory);
	try {
		Run(directory / "settings.toml");
	} catch (const std::exception& error) {
		std::cerr << "Unexpected exception: " << error.what() << '\n';
		++failures;
	}
	std::filesystem::remove_all(directory, ignored);
	if (failures != 0)
		return 1;
	std::cout << "Face SDF configuration integration tests passed\n";
	return 0;
}
