#include "CSSha1.h"
#include "Check.h"
#include "FeatureShaderDeclarations.h"
#include "Log.h"
#include "ParallelFor.h"
#include "Render/NativeEyeIdentity.h"
#include "Render/PrepassTechnique.h"
#include "Render/ShaderFamilyDescriptor.h"
#include "Render/ShaderVariantRecipe.h"
#include "ShaderABIChecks.h"
#include "ShaderTestCache.h"
#include "StockShaderTable.h"
#include "Utils/CSSha256.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace cs::log
{
	spdlog::logger* Get(const char*)
	{
		return spdlog::default_logger_raw();
	}
}

namespace
{
	struct Row
	{
		cs::shader_test::StockShaderRow source;
		std::string actual;
		bool owned = false;
		bool contributed = false;
	};

	using cs::shader_test::IsHex;
	using cs::shader_test::Require;

	std::filesystem::path ModulePath(HMODULE a_module)
	{
		wchar_t path[32768];
		const auto length = GetModuleFileNameW(a_module, path, static_cast<DWORD>(std::size(path)));
		Require(length != 0 && length < std::size(path), "Cannot read module path");
		return std::filesystem::path(path, path + length);
	}

	// Output identity is the real verdict; an uncalibrated compiler can only fail rows, never pass them.
	void ReportCompiler(const std::string& a_calibrated)
	{
		const auto module = GetModuleHandleW(L"d3dcompiler_47.dll");
		Require(module != nullptr, "d3dcompiler_47.dll is not loaded");
		const auto loaded = ModulePath(module);
		cs::sha256::Sha256Result digest;
		std::uint64_t length = 0;
		Require(cs::sha256::Sha256ComputeFile(loaded, digest, length), "Cannot hash compiler: " + loaded.string());
		const auto actual = cs::sha256::Sha256ToHex(digest);
		std::printf("compiler %s sha256=%s%s\n", loaded.string().c_str(), actual.c_str(),
			actual == a_calibrated ? " (calibrated)" : " (UNCALIBRATED)");
	}

	struct Table
	{
		std::vector<Row> rows;
		cs::engine::GameRuntime runtime = cs::engine::GameRuntime::kAE;
	};

	Table ReadRows(const std::filesystem::path& a_path)
	{
		std::ifstream file(a_path, std::ios::binary);
		std::ostringstream text;
		text << file.rdbuf();
		auto parsed = cs::shader_test::ParseStockShaderTable(text.str());
		const auto& compiler = parsed.header.at("compiler_sha256");
		Require(IsHex(compiler, 64), "Invalid compiler pin");
		ReportCompiler(compiler);
		std::printf("runtime %s\n", parsed.header.at("runtime").c_str());
		Table table{ .runtime = parsed.runtime };
		for (auto& source : parsed.rows)
			table.rows.push_back({ .source = std::move(source) });
		return table;
	}

	void CheckEyeCorpusCoverage(const Table& a_table)
	{
		if (a_table.runtime != cs::engine::GameRuntime::kOG)
			return;
		using namespace cs::engine::prepass_technique;
		std::size_t pixelRows = 0;
		std::size_t eyeRows = 0;
		std::vector<std::uint32_t> eyeEligible;
		for (const auto& row : a_table.rows) {
			if (row.source.targetName != "deferred_prepass" || row.source.stage != cs::engine::ShaderStage::kPixel)
				continue;
			++pixelRows;
			const auto descriptor = row.source.descriptor;
			if ((descriptor & kEye) == 0)
				continue;
			++eyeRows;
			constexpr auto eyeColorReject =
				kCombined | kDismemberment | kDismembermentMeatCuff | kBlend | kFace | kHair |
				kSkinTint | kInstanced | kLandscape | kPipboyScreen | kMenuScreen;
			if ((descriptor & kTexture) != 0 && (descriptor & eyeColorReject) == 0)
				eyeEligible.push_back(descriptor);
		}
		CHECK_MSG(pixelRows == 468, "Unexpected Deferred Prepass coverage");
		CHECK_MSG(eyeRows == 96, "Unexpected kEye technique coverage");
		CHECK_MSG(eyeEligible.size() == 1 && eyeEligible.front() == 0x00000043U,
			"The legacy EYE technique gate does not match the stock corpus");
	}

	void ResolveOwnership(std::vector<Row>& a_rows, const std::filesystem::path& a_shaderRoot)
	{
		using namespace cs::engine;
		Require(std::filesystem::is_directory(a_shaderRoot), "Shader root is not a directory: " + a_shaderRoot.string());
		for (auto& row : a_rows) {
			row.owned = IsShaderSourceAvailable(a_shaderRoot, ResolveShaderSourceName(row.source.Family()));
			row.contributed = row.owned && std::ranges::any_of(cs::shader_test::GetFeatureShaderContributions(), [&](const auto& contribution) {
				return contribution.targetId == row.source.target;
			});
		}
		for (const auto& contribution : cs::shader_test::GetFeatureShaderContributions()) {
			for (const auto stage : { ShaderStage::kVertex, ShaderStage::kPixel, ShaderStage::kCompute }) {
				if ((contribution.stages & ShaderStageBit(stage)) == 0)
					continue;
				Require(std::ranges::any_of(a_rows, [&](const Row& row) {
					return row.owned && row.source.target == contribution.targetId && row.source.stage == stage;
				}),
					"Feature contribution has no gated row: " + contribution.contributor + " / " + std::string(GetShaderInjectionTarget(contribution.targetId)->name));
			}
		}
	}

	std::string FirstErrorLine(std::string_view a_error)
	{
		const auto error = a_error.find(": error ");
		if (error != a_error.npos) {
			const auto line = a_error.rfind('\n', error);
			a_error.remove_prefix(line == a_error.npos ? 0 : line + 1);
		}
		const auto start = a_error.find_first_not_of("\r\n");
		if (start == a_error.npos)
			return "no compiler diagnostic";
		a_error.remove_prefix(start);
		return std::string(a_error.substr(0, std::min(a_error.find_first_of("\r\n"), std::size_t{ 300 })));
	}

	using Contributions = std::span<const cs::engine::ShaderReplacementRegistration>;

	Contributions AllContributions(bool a_featuresOn)
	{
		return a_featuresOn ? Contributions(cs::shader_test::GetFeatureShaderContributions()) : Contributions{};
	}

	auto CompileStage(const cs::engine::ShaderFamilyDescriptor& a_descriptor, const std::filesystem::path& a_shaderRoot,
		Contributions a_contributions, cs::engine::GameRuntime a_runtime, const cs::engine::ShaderDefineOptions& a_options = {})
	{
		const auto family = cs::engine::BuildShaderFamilyCompilationDescriptor(a_descriptor);
		Require(family.has_value(), "unresolved");
		std::string error;
		const auto contributions = a_contributions;
		const auto request = cs::engine::BuildEffectiveShaderCompileRequest(
			*cs::engine::GetShaderInjectionTarget(a_descriptor.target), a_descriptor.stage, *family, contributions, a_runtime, &error);
		Require(request.has_value(), "invalid-compile-request: " + error);
		cs::engine::ShaderVariantCompilationRequest variant;
		variant.sourcePath = a_shaderRoot / request->sourcePath;
		variant.entryPoint = request->entryPoint;
		variant.profile = request->profile;
		variant.stage = a_descriptor.stage;
		variant.defines.assign(request->defines.begin(), request->defines.end());
		for (const auto& [name, value] : a_options)
			variant.defines.emplace_back(std::string(name), std::string(value));
		const auto recipe = cs::engine::BuildShaderVariantRecipe(variant, a_shaderRoot);
		auto compiled = cs::shader_test::Compile(recipe);
		Require(compiled.succeeded, "compile-error: " + FirstErrorLine(compiled.error));
		return compiled;
	}

	bool ContributesTo(const cs::engine::ShaderReplacementRegistration& a_contribution, const cs::engine::ShaderFamilyDescriptor& a_family)
	{
		return a_contribution.targetId == a_family.target && (a_contribution.stages & cs::engine::ShaderStageBit(a_family.stage)) != 0;
	}

	cs::engine::ShaderDefineOptions FullscreenDebugOptions(const cs::engine::ShaderReplacementRegistration& a_contribution, cs::engine::ShaderInjectionTarget a_target)
	{
		const auto* declaration = dynamic_cast<const cs::engine::ShaderDefineDeclaration*>(a_contribution.feature);
		return declaration ? declaration->GetShaderDefineOptions(a_target, true) : cs::engine::ShaderDefineOptions{};
	}

	auto ReflectSignature(const auto& a_bytecode, bool a_input)
	{
		winrt::com_ptr<ID3D11ShaderReflection> reflection;
		Require(SUCCEEDED(D3DReflect(a_bytecode.data(), a_bytecode.size(), IID_PPV_ARGS(reflection.put()))), "D3DReflect failed");
		D3D11_SHADER_DESC desc{};
		Require(SUCCEEDED(reflection->GetDesc(&desc)), "Signature description failed");
		std::vector<std::tuple<UINT, std::string, UINT, BYTE>> signature;
		for (UINT i = 0; i < (a_input ? desc.InputParameters : desc.OutputParameters); ++i) {
			D3D11_SIGNATURE_PARAMETER_DESC parameter{};
			Require(SUCCEEDED(a_input ? reflection->GetInputParameterDesc(i, &parameter) : reflection->GetOutputParameterDesc(i, &parameter)),
				"Signature parameter failed");
			if (a_input && parameter.SystemValueType == D3D_NAME_IS_FRONT_FACE)
				continue;
			signature.emplace_back(parameter.Register, parameter.SemanticName, parameter.SemanticIndex, parameter.Mask);
		}
		return signature;
	}

	// FXC reflects namespace-scoped buffers and members with qualified names.
	// Resolve b7 by its actual binding and enumerate members, as the substrate
	// ABI checker does. Never treat a missing name lookup as an unused field.
	bool UsesEyeField(const auto& a_bytecode, const char* a_name, UINT a_offset)
	{
		winrt::com_ptr<ID3D11ShaderReflection> reflection;
		Require(SUCCEEDED(D3DReflect(a_bytecode.data(), a_bytecode.size(), IID_PPV_ARGS(reflection.put()))), "Eye Prepass reflection failed");
		D3D11_SHADER_DESC shader{};
		Require(SUCCEEDED(reflection->GetDesc(&shader)), "Eye Prepass shader description failed");
		for (UINT i = 0; i < shader.BoundResources; ++i) {
			D3D11_SHADER_INPUT_BIND_DESC binding{};
			Require(SUCCEEDED(reflection->GetResourceBindingDesc(i, &binding)), "Eye Prepass binding reflection failed");
			if (binding.Type != D3D_SIT_CBUFFER || binding.BindPoint != 7)
				continue;
			auto* buffer = reflection->GetConstantBufferByName(binding.Name);
			D3D11_SHADER_BUFFER_DESC desc{};
			Require(SUCCEEDED(buffer->GetDesc(&desc)), "Eye Prepass b7 description failed");
			for (UINT j = 0; j < desc.Variables; ++j) {
				D3D11_SHADER_VARIABLE_DESC variable{};
				Require(SUCCEEDED(buffer->GetVariableByIndex(j)->GetDesc(&variable)), "Eye Prepass b7 member reflection failed");
				const auto name = std::string_view(variable.Name);
				if (name != a_name && !name.ends_with(std::string("::") + a_name))
					continue;
				Require(variable.StartOffset == a_offset && variable.Size == 4, std::string("Eye Prepass b7 layout mismatch: ") + a_name);
				return (variable.uFlags & D3D_SVF_USED) != 0;
			}
			throw std::runtime_error(std::string("Eye Prepass b7 member missing: ") + a_name);
		}
		// A shader with no b7 binding cannot consume any b7 field.
		return false;
	}

	void CheckEyeFields(const auto& a_bytecode, bool a_expected, std::uint32_t a_id, const char* a_variant)
	{
		const auto check = [&](const char* a_name, UINT a_offset) {
			const bool used = UsesEyeField(a_bytecode, a_name, a_offset);
			std::string detail = std::string(a_variant) + " Eye Prepass field " + a_name;
			detail += " id=" + std::to_string(a_id);
			detail += " expected=" + std::to_string(a_expected);
			detail += " used=" + std::to_string(used);
			Require(used == a_expected, detail);
		};
		check("EyeColorAbi", 240);
		check("EyeLightingAbi", 272);
		check("EyeReflectionStrength", 284);
		const bool materialExpected = std::string_view(a_variant) == "MSS";
		for (const auto& [name, offset] : { std::pair{ "EyeMaterialResponseAbi", 288U }, std::pair{ "EyeMaterialGlossScale", 292U },
				 std::pair{ "EyeMaterialReflectanceScale", 296U }, std::pair{ "EyeEmissiveFloor", 300U } })
			Require(UsesEyeField(a_bytecode, name, offset) == materialExpected,
				std::string(a_variant) + " Eye material response field " + name);
	}

	void CheckSemanticEyePrepass(const Table& a_table, const std::filesystem::path& a_root)
	{
		using namespace cs::engine;
		if (a_table.runtime != GameRuntime::kOG)
			return;
		for (const auto id : { 0x106U, 0x01000006U, 0x01000007U, 0x6U, 0x7U, 0x43U }) {
			const auto row = std::ranges::find_if(a_table.rows, [id](const Row& a_row) {
				return a_row.source.target == ShaderInjectionTarget::kDeferredPrepass &&
				       a_row.source.stage == ShaderStage::kPixel && a_row.source.descriptor == id;
			});
			Require(row != a_table.rows.end(), "Missing admitted Eye Prepass corpus row");
			const auto family = row->source.Family();
			const auto generic = CompileStage(family, a_root, AllContributions(true), a_table.runtime);
			const bool native = id == 0x43U;
			CheckEyeFields(generic.bytecode, native, id, "Generic/native");
			const ShaderDefineOptions ordinaryOptions{ { "F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE", "1" } };
			const auto ordinaryPayload = CompileStage(family, a_root, AllContributions(true), a_table.runtime, ordinaryOptions);
			const auto ordinarySignature = ReflectSignature(ordinaryPayload.bytecode, false);
			Require(std::ranges::any_of(ordinarySignature, [](const auto& a_parameter) {
				return std::get<0>(a_parameter) == 7 && std::get<1>(a_parameter) == "SV_Target" && std::get<2>(a_parameter) == 7 && std::get<3>(a_parameter) == 15;
			}),
				"Ordinary RT7 prototype output missing");
			Require(ordinarySignature == ReflectSignature(generic.bytecode, false), "Ordinary RT7 prototype changed graphics outputs");
			if (native)
				continue;
			ShaderDefineOptions options{ { "F4SRF_MSS_EYE_DRAW", "1" } };
			if (native_eye::UsesAdditionalAlphaMask(id))
				options.emplace_back("F4SRF_MSS_EYE_ADDITIONAL_ALPHA_MASK", "1");
			const auto semantic = CompileStage(family, a_root, AllContributions(true), a_table.runtime, options);
			CheckEyeFields(semantic.bytecode, true, id, "MSS");
			// Compile the opt-in RT7 B producer against actual admitted permutations.
			// Runtime registration is opt-in; this is an offline signature gate.
			options.emplace_back("F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE", "1");
			const auto payload = CompileStage(family, a_root, AllContributions(true), a_table.runtime, options);
			const auto payloadSignature = ReflectSignature(payload.bytecode, false);
			Require(std::ranges::any_of(payloadSignature, [](const auto& a_parameter) {
				return std::get<0>(a_parameter) == 7 && std::get<1>(a_parameter) == "SV_Target" && std::get<2>(a_parameter) == 7 && std::get<3>(a_parameter) == 15;
			}),
				"RT7 prototype output missing");
			Require(payloadSignature == ReflectSignature(semantic.bytecode, false), "RT7 prototype changed graphics outputs");
			Require(ReflectSignature(generic.bytecode, true) == ReflectSignature(semantic.bytecode, true) &&
						ReflectSignature(generic.bytecode, false) == ReflectSignature(semantic.bytecode, false),
				"MSS Eye changed native graphics signature: " + std::to_string(id));
		}
		std::printf("OG Eye Prepass: 5 admitted MSS variants and native 0x43 consumer checked\n");
	}

	// SHA-1 of the reflection-stripped DXBC, the table's identity.
	std::string StrippedIdentity(const auto& a_bytecode)
	{
		winrt::com_ptr<ID3DBlob> stripped;
		if (FAILED(D3DStripShader(a_bytecode.data(), a_bytecode.size(),
				D3DCOMPILER_STRIP_REFLECTION_DATA, stripped.put())))
			return "strip-error";
		return cs::sha1::Sha1ToHex(cs::sha1::Sha1Compute(stripped->GetBufferPointer(), stripped->GetBufferSize()));
	}

	bool HasFullscreenDebug(const cs::engine::ShaderFamilyDescriptor& a_family)
	{
		return std::ranges::any_of(cs::shader_test::GetFeatureShaderContributions(), [&](const auto& contribution) {
			return ContributesTo(contribution, a_family) && !FullscreenDebugOptions(contribution, a_family.target).empty();
		});
	}

	// Pairwise define coverage per target and stage bounds debug-view cost.
	std::vector<bool> SelectDebugRows(const std::vector<Row>& a_rows)
	{
		using Key = std::pair<cs::engine::ShaderInjectionTarget, cs::engine::ShaderStage>;
		std::map<Key, std::vector<std::size_t>> groups;
		std::vector<cs::engine::ShaderInjectionDefines> defines(a_rows.size());
		for (std::size_t index = 0; index < a_rows.size(); ++index) {
			const auto& row = a_rows[index];
			const auto family = row.source.Family();
			if (!row.contributed || !HasFullscreenDebug(family))
				continue;
			const auto descriptor = cs::engine::BuildShaderFamilyCompilationDescriptor(family);
			if (!descriptor)
				continue;
			defines[index] = descriptor->defines;
			groups[{ family.target, family.stage }].push_back(index);
		}
		std::vector<bool> selected(a_rows.size());
		for (const auto& [key, members] : groups) {
			std::set<std::string> names;
			for (const auto index : members)
				for (const auto& [name, value] : defines[index])
					names.insert(name);
			std::vector<std::vector<std::string>> states;
			for (const auto index : members) {
				auto& state = states.emplace_back();
				for (const auto& name : names) {
					const auto found = defines[index].find(name);
					state.push_back(name + "=" + (found == defines[index].end() ? std::string("<undefined>") : found->second));
				}
			}
			std::set<std::pair<std::string, std::string>> uncovered;
			for (const auto& state : states)
				for (std::size_t first = 0; first < state.size(); ++first)
					for (std::size_t second = first; second < state.size(); ++second)
						uncovered.emplace(state[first], state[second]);
			if (uncovered.empty())
				selected[members.front()] = true;
			while (!uncovered.empty()) {
				std::size_t best = 0;
				std::size_t bestCount = 0;
				for (std::size_t member = 0; member < members.size(); ++member) {
					std::size_t count = 0;
					const auto& state = states[member];
					for (std::size_t first = 0; first < state.size(); ++first)
						for (std::size_t second = first; second < state.size(); ++second)
							count += uncovered.contains({ state[first], state[second] });
					if (count > bestCount) {
						best = member;
						bestCount = count;
					}
				}
				selected[members[best]] = true;
				const auto& state = states[best];
				for (std::size_t first = 0; first < state.size(); ++first)
					for (std::size_t second = first; second < state.size(); ++second)
						uncovered.erase({ state[first], state[second] });
			}
		}
		return selected;
	}

	std::string Compile(const Row& a_row, const std::filesystem::path& a_shaderRoot, bool a_featuresOn, bool a_debugViews,
		cs::engine::GameRuntime a_runtime)
	{
		const auto family = a_row.source.Family();
		const auto compiled = CompileStage(family, a_shaderRoot, AllContributions(a_featuresOn), a_runtime);
		// Observed Effect decal IDs: verify the actual compiled output signature,
		// not merely the HLSL struct or the number of bound render targets.
		if (family.target == cs::engine::ShaderInjectionTarget::kEffect && family.stage == cs::engine::ShaderStage::kPixel &&
			(family.descriptor == 0x10000405U || family.descriptor == 0x10000425U)) {
			const auto outputs = ReflectSignature(compiled.bytecode, false);
			Require(outputs.size() == 1 && std::get<0>(outputs.front()) == 0 && std::get<1>(outputs.front()) == "SV_Target" && std::get<2>(outputs.front()) == 0 && std::get<3>(outputs.front()) == 0xFU, "Observed Effect decal must expose only RGBA SV_Target0");
		}
		if (a_featuresOn) {
			// One fullscreen debug view is selected at a time, beside every other feature.
			for (const auto& contribution : cs::shader_test::GetFeatureShaderContributions()) {
				if (!a_debugViews || !ContributesTo(contribution, family))
					continue;
				if (const auto options = FullscreenDebugOptions(contribution, family.target); !options.empty())
					CompileStage(family, a_shaderRoot, AllContributions(true), a_runtime, options);
			}
			if (family.stage != cs::engine::ShaderStage::kCompute &&
				std::ranges::any_of(cs::shader_test::GetFeatureShaderContributions(), [&](const auto& contribution) {
					return contribution.targetId == family.target && contribution.requiresGraphicsPair;
				})) {
				const bool isVertex = family.stage == cs::engine::ShaderStage::kVertex;
				auto paired = family;
				paired.stage = isVertex ? cs::engine::ShaderStage::kPixel : cs::engine::ShaderStage::kVertex;
				// Tessellated prepass variants use the native domain stage.
				if (cs::engine::BuildShaderFamilyCompilationDescriptor(family)->defines.contains("TESSELLATE_DISP_HEIGHT"))
					return {};
				const auto pairedCompiled = CompileStage(paired, a_shaderRoot, AllContributions(true), a_runtime);
				const auto outputs = ReflectSignature(isVertex ? compiled.bytecode : pairedCompiled.bytecode, false);
				for (const auto& input : ReflectSignature(isVertex ? pairedCompiled.bytecode : compiled.bytecode, true)) {
					Require(std::ranges::find(outputs, input) != outputs.end(),
						"Graphics pair signature mismatch: " + std::get<1>(input) + std::to_string(std::get<2>(input)) +
							" at register " + std::to_string(std::get<0>(input)));
				}
			}
			return {};
		}
		return StrippedIdentity(compiled.bytecode);
	}

	// Features load alone, so each must compile without others' includes.
	std::string CompileIsolated(const Row& a_row, const std::filesystem::path& a_shaderRoot, cs::engine::GameRuntime a_runtime)
	{
		const auto family = a_row.source.Family();
		for (const auto& contribution : cs::shader_test::GetFeatureShaderContributions()) {
			if (!ContributesTo(contribution, family))
				continue;
			try {
				CompileStage(family, a_shaderRoot, Contributions(&contribution, 1), a_runtime);
				if (const auto options = FullscreenDebugOptions(contribution, family.target); !options.empty())
					CompileStage(family, a_shaderRoot, Contributions(&contribution, 1), a_runtime, options);
			} catch (const std::exception& error) {
				return contribution.contributor + ": " + FirstErrorLine(error.what());
			}
		}
		return {};
	}
}

int main(int a_argc, char** a_argv)
{
	try {
		const std::string_view mode = a_argc == 4 ? a_argv[3] : "";
		Require(a_argc == 3 || (a_argc == 4 && (mode == "--features-on" || mode == "--features-isolated")),
			"Usage: StockShaderIdentityTests <shader-root> <identity-table> [--features-on|--features-isolated]");
		const bool isolated = mode == "--features-isolated";
		const bool featuresOn = a_argc == 4;
		cs::sha1::Sha1InitOnce();
		cs::sha256::Sha256InitOnce();
		auto table = ReadRows(a_argv[2]);
		CheckEyeCorpusCoverage(table);
		auto& rows = table.rows;
		const std::filesystem::path shaderRoot(a_argv[1]);
		if (featuresOn) {
			const auto abiError = VerifyShaderABI(shaderRoot);
			CHECK_MSG(abiError.empty(), "Shader ABI: " + abiError);
			if (!abiError.empty())
				return 1;
		}
		if (featuresOn && !isolated)
			CheckSemanticEyePrepass(table, shaderRoot);
		ResolveOwnership(rows, shaderRoot);
		const auto total = featuresOn ?
		                       static_cast<std::size_t>(std::ranges::count(rows, true, &Row::contributed)) :
		                       rows.size();
		CHECK_MSG(total != 0, "No contributor targets in the identity corpus");
		if (total == 0)
			return 1;
		const auto debugRows = featuresOn && !isolated ? SelectDebugRows(rows) : std::vector<bool>(rows.size());
		const auto start = std::chrono::steady_clock::now();
		ParallelFor(rows.size(), [&](std::size_t index) {
			if (!rows[index].owned || (featuresOn && !rows[index].contributed))
				return;
			try {
				rows[index].actual = isolated ? CompileIsolated(rows[index], shaderRoot, table.runtime) :
				                                Compile(rows[index], shaderRoot, featuresOn, debugRows[index], table.runtime);
			} catch (const std::exception& error) {
				rows[index].actual = "error: " + FirstErrorLine(error.what());
			}
		});
		const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		std::size_t failed = 0;
		std::size_t unowned = 0;
		std::map<std::tuple<std::string, std::string, std::string>, std::pair<const Row*, std::size_t>> featureFailures;
		std::map<std::string, std::pair<std::size_t, std::size_t>> targetResults;
		for (const auto& row : rows) {
			if (featuresOn && !row.contributed)
				continue;
			if (!row.owned) {
				++unowned;
				continue;
			}
			const bool passed = featuresOn ? row.actual.empty() : row.actual == row.source.expected;
			++(passed ? targetResults[row.source.targetName].first : targetResults[row.source.targetName].second);
			if (passed)
				continue;
			++failed;
			if (featuresOn) {
				auto& group = featureFailures[{ row.source.targetName, cs::engine::ProfileForStage(row.source.stage), row.actual }];
				group.first = group.first ? group.first : &row;
				++group.second;
			} else if (failed <= 50) {
				std::printf("%s %s %s 0x%08x ordinal=%u expected=%s actual=%s\n",
					row.source.targetName.c_str(), row.source.nativeName.c_str(), cs::engine::ProfileForStage(row.source.stage).c_str(), row.source.descriptor, row.source.ordinal, row.source.expected.c_str(), row.actual.c_str());
			}
		}
		for (const auto& [key, group] : featureFailures) {
			const auto& row = *group.first;
			std::printf("%s %s first=0x%08x ordinal=%u (%zu variants): %s\n",
				row.source.targetName.c_str(), cs::engine::ProfileForStage(row.source.stage).c_str(), row.source.descriptor, row.source.ordinal, group.second, row.actual.c_str());
		}
		if (!featuresOn && failed > 50)
			std::printf("... %zu additional failures omitted\n", failed - 50);
		for (const auto& [target, result] : targetResults)
			std::printf("  %s: %zu passed, %zu failed\n", target.c_str(), result.first, result.second);
		cs::shader_test::ReportCache();
		std::printf("%s: %zu passed, %zu failed, %zu unowned, %zu total; %.3fs wall time (%u threads)\n",
			isolated ? "Isolated feature shader corpus" : featuresOn ? "Feature-on shader corpus" :
																	   "Stock shader identity",
			total - failed - unowned, failed, unowned, total, seconds, ParallelThreadCount());
		return failed == 0 && cs::tests::failures == 0 ? 0 : 1;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "Stock shader identity: %s\n", error.what());
		return 1;
	}
}
