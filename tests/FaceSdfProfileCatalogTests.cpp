#include "Check.h"
#include "FaceSdfProfileCatalog.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <ranges>
#include <string>

namespace
{
	void Write(const std::filesystem::path& a_path, const std::string& a_text)
	{
		std::ofstream file(a_path, std::ios::binary | std::ios::trunc);
		file << a_text;
	}

	std::string Profile(std::string_view a_id, std::string_view a_plugin, std::string_view a_localId, std::string_view a_shape)
	{
		return "[[profiles]]\nid = '" + std::string(a_id) + "'\nrace_plugin = '" + std::string(a_plugin) +
		       "'\nrace_local_form_id = '" + std::string(a_localId) + "'\nshape = '" + std::string(a_shape) +
		       "'\nsdf_texture = 'Data\\Textures\\" + std::string(a_shape) +
		       ".dds'\n"
		       "forward = [0.0, 1.0, 0.0]\nright = [1.0, 0.0, 0.0]\nup = [0.0, 0.0, 1.0]\n";
	}

	void TestEmptyFallback(const std::filesystem::path& a_root)
	{
		const auto result = cs::features::face_sdf::DiscoverProfiles(nullptr, a_root / "empty");
		CHECK(result.profiles.empty());
		CHECK(result.entriesDiscovered == 0);
		CHECK(result.inlineValid);
	}

	void TestMultipleFilesAndIsolation(const std::filesystem::path& a_root)
	{
		const auto directory = a_root / "valid";
		std::filesystem::create_directories(directory);
		Write(directory / "zeta.toml", Profile("test.zeta:face", "Zeta.esp", "000002", "FaceZ"));
		Write(directory / "Alpha.toml", Profile("test.alpha:face", "Alpha.esp", "000001", "FaceA"));
		Write(directory / "broken.toml", "[[profiles]\nid = ");
		const auto result = cs::features::face_sdf::DiscoverProfiles(nullptr, directory);
		CHECK(result.filesDiscovered == 3);
		CHECK(result.entriesDiscovered == 2);
		CHECK(result.entriesParsed == 2);
		CHECK(result.profiles.size() == 2);
		if (result.profiles.size() == 2) {
			CHECK(result.profiles[0].id == "test.alpha:face");
			CHECK(result.profiles[1].id == "test.zeta:face");
			CHECK(result.profiles[0].texturePath == L"Data\\Textures\\FaceA.dds");
		}
		CHECK(result.warnings.size() == 1);
	}

	void TestInvalidEntryDoesNotRejectValidSiblings(const std::filesystem::path& a_root)
	{
		const auto directory = a_root / "partial";
		std::filesystem::create_directories(directory);
		Write(directory / "mixed.toml",
			Profile("test.good:face", "Good.esp", "000001", "GoodFace") +
				"\n[[profiles]]\nid = 'bad-profile-id'\n");
		const auto result = cs::features::face_sdf::DiscoverProfiles(nullptr, directory);
		CHECK(result.entriesDiscovered == 2);
		CHECK(result.entriesParsed == 1);
		CHECK(result.profiles.size() == 1);
		CHECK(result.profiles.front().id == "test.good:face");
		CHECK(result.warnings.size() == 1);
	}

	void TestDuplicateIdRejectsAllDefinitions(const std::filesystem::path& a_root)
	{
		const auto directory = a_root / "duplicate-id";
		std::filesystem::create_directories(directory);
		Write(directory / "a.toml", Profile("test.shared:face", "A.esp", "000001", "FaceA"));
		Write(directory / "b.toml", Profile("test.shared:face", "B.esp", "000002", "FaceB"));
		Write(directory / "c.toml", Profile("test.other:face", "C.esp", "000003", "FaceC"));
		const auto result = cs::features::face_sdf::DiscoverProfiles(nullptr, directory);
		CHECK(result.profiles.size() == 1);
		CHECK(result.profiles.front().id == "test.other:face");
		CHECK(std::ranges::any_of(result.warnings, [](const auto& a_warning) { return a_warning.find("Duplicate") != std::string::npos; }));
	}

	void TestDuplicateSelectorRejectsAllDefinitions(const std::filesystem::path& a_root)
	{
		const auto directory = a_root / "duplicate-selector";
		std::filesystem::create_directories(directory);
		Write(directory / "a.toml", Profile("test.first:face", "Race.esp", "000001", "head"));
		Write(directory / "b.toml", Profile("test.second:face", "race.ESP", "000001", "head"));
		const auto result = cs::features::face_sdf::DiscoverProfiles(nullptr, directory);
		CHECK(result.profiles.empty());
		CHECK(std::ranges::any_of(result.warnings, [](const auto& a_warning) { return a_warning.find("Conflicting") != std::string::npos; }));
	}

	void TestInlineAndExternalShareResolver(const std::filesystem::path& a_root)
	{
		const auto directory = a_root / "inline";
		std::filesystem::create_directories(directory);
		Write(directory / "external.toml", Profile("test.external:face", "External.esp", "000002", "FaceB"));
		const auto inlineRoot = toml::parse(Profile("test.inline:face", "Inline.esp", "000001", "FaceA"));
		const auto inlineNode = inlineRoot.get("profiles");
		const auto result = cs::features::face_sdf::DiscoverProfiles(inlineNode, directory);
		CHECK(result.inlineValid);
		CHECK(result.profiles.size() == 2);
		CHECK(result.entriesDiscovered == 2);
		CHECK(result.entriesParsed == 2);
		const auto badInline = toml::parse("profiles = [ { id = 'invalid' } ]");
		const auto* badInlineNode = badInline.get("profiles");
		const auto partial = cs::features::face_sdf::DiscoverProfiles(badInlineNode, directory);
		CHECK(partial.inlineValid);
		CHECK(partial.profiles.size() == 1);
		CHECK(partial.profiles.front().id == "test.external:face");
		const auto malformedInline = toml::parse("profiles = true");
		const auto* malformedInlineNode = malformedInline.get("profiles");
		const auto recovered = cs::features::face_sdf::DiscoverProfiles(malformedInlineNode, directory);
		CHECK(!recovered.inlineValid);
		CHECK(recovered.profiles.size() == 1);
	}
}

int main()
{
	const auto root = std::filesystem::temp_directory_path() / "fo4cs-face-sdf-profile-catalog-tests";
	std::error_code ignored;
	std::filesystem::remove_all(root, ignored);
	std::filesystem::create_directories(root);
	try {
		TestEmptyFallback(root);
		TestMultipleFilesAndIsolation(root);
		TestInvalidEntryDoesNotRejectValidSiblings(root);
		TestDuplicateIdRejectsAllDefinitions(root);
		TestDuplicateSelectorRejectsAllDefinitions(root);
		TestInlineAndExternalShareResolver(root);
	} catch (const std::exception& error) {
		std::cerr << "Unexpected exception: " << error.what() << '\n';
		++cs::tests::failures;
	}
	std::filesystem::remove_all(root, ignored);
	if (cs::tests::failures) {
		std::cerr << cs::tests::failures << " check(s) failed\n";
		return 1;
	}
	std::cout << "Face SDF profile catalog tests passed\n";
	return 0;
}
