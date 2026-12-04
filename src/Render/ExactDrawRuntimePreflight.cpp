#include "Render/ExactDrawRuntimePreflight.h"

#include "Log.h"
#include "PCH.h"
#include "Render/ExactDrawAnchorContract.h"

#include <atomic>
#include <format>

namespace cs::engine::face_transport::exact_draw
{
	namespace
	{
		auto* L = cs::log::Get("cs.hooks.exactdraw");
		std::atomic_bool g_anchorsVerified{ false };

		bool Contains(std::uintptr_t a_begin, std::size_t a_size, std::uintptr_t a_address, std::size_t a_length) noexcept
		{
			return a_begin != 0 && a_address >= a_begin && a_length <= a_size &&
			       a_address - a_begin <= a_size - a_length;
		}

		template <class T>
		bool Read(std::uintptr_t a_address, T& a_value) noexcept
		{
			SIZE_T bytes{};
			return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a_address), &a_value, sizeof(T), &bytes) &&
			       bytes == sizeof(T);
		}

		// Use the same symbols already resolved by InstallDrawRoutes. Do not
		// resolve an additional numeric ID through IDDB's fatal missing-ID path.
		std::size_t ResolvedRouteOffset(Site a_site)
		{
			namespace ID = RE::ID::BSGraphics::Renderer;
			switch (a_site) {
			case Site::kTriShapeIndexed:
			case Site::kTriShapeNonIndexed:
				return ID::DrawTriShape.offset();
			case Site::kIndexedRoute:
				return ID::DrawTriShapeIndexed.offset();
			case Site::kLargeIndices:
				return ID::DrawTriShapeLargeIndices.offset();
			case Site::kInstanced:
				return ID::DrawInstancedTriShape.offset();
			case Site::kDynamic:
				return ID::DrawDynamicTriShape.offset();
			case Site::kParticle:
				return ID::DrawParticleShaderTriShape.offset();
			default:
				return 0;
			}
		}

		bool IsExecutableImageWindow(std::uintptr_t a_base, std::uintptr_t a_address, std::size_t a_size) noexcept
		{
			MEMORY_BASIC_INFORMATION info{};
			if (VirtualQuery(reinterpret_cast<const void*>(a_address), &info, sizeof(info)) != sizeof(info))
				return false;
			return reinterpret_cast<std::uintptr_t>(info.AllocationBase) == a_base &&
			       info.State == MEM_COMMIT && info.Type == MEM_IMAGE &&
			       info.Protect == PAGE_EXECUTE_READ &&
			       Contains(reinterpret_cast<std::uintptr_t>(info.BaseAddress), info.RegionSize, a_address, a_size);
		}

		// Capture only the exact OG unwind range observed at all three native sites.
		// This developer opt-in does not participate in any installation decision.
		void LogCommandBufferBody(const REX::FModuleSection& a_text, std::uintptr_t a_base,
			std::uintptr_t a_rva, const RUNTIME_FUNCTION& a_bounds)
		{
			wchar_t enabled[2]{};
			if (GetEnvironmentVariableW(L"F4SRF_OG_EXECUTOR_BODY", enabled, std::size(enabled)) != 1 || enabled[0] != L'1')
				return;
			constexpr std::uint32_t kBegin = 0x01D13A10;
			constexpr std::uint32_t kEnd = 0x01D1440A;
			if (a_rva != kBegin || a_bounds.BeginAddress != kBegin || a_bounds.EndAddress != kEnd ||
				!a_base || a_base > UINTPTR_MAX - kEnd) {
				L->warn("OG command buffer body: unexpected unwind range; skipped");
				return;
			}
			const auto address = a_base + kBegin;
			std::array<std::uint8_t, kEnd - kBegin> body{};
			if (!Contains(a_text.GetAddress(), a_text.GetSize(), address, body.size()) ||
				!IsExecutableImageWindow(a_base, address, body.size()) || !Read(address, body)) {
				L->warn("OG command buffer body: executable image read failed; skipped");
				return;
			}
			for (std::size_t offset = 0; offset < body.size(); offset += 64) {
				std::string hex;
				for (const auto byte : std::span{ body }.subspan(offset, std::min<std::size_t>(64, body.size() - offset)))
					hex += std::format("{:02x}", byte);
				L->info("OG command buffer body: rva={:#x} bytes={}", kBegin + offset, hex);
			}
		}

		void LogCommandBufferImage(const REX::FModuleSection& a_text, const REX::FModuleSection& a_pdata, std::uintptr_t a_base, std::string_view a_phase)
		{
			const auto rva = RE::ID::BSGraphics::Renderer::ProcessCommandBuffer.offset();
			constexpr std::array sites{ 0u, 0x919u, 0x96Fu };
			constexpr std::array names{ "entry", "DrawIndexed", "Draw" };
			for (std::size_t i = 0; i < sites.size(); ++i) {
				std::array<std::uint8_t, 16> bytes{};
				if (!a_base || rva > UINTPTR_MAX - a_base || sites[i] > UINTPTR_MAX - a_base - rva)
					return;
				const auto address = a_base + rva + sites[i];
				const bool inText = Contains(a_text.GetAddress(), a_text.GetSize(), address, bytes.size());
				const bool executableImage = inText && IsExecutableImageWindow(a_base, address, bytes.size());
				const bool readable = executableImage && Read(address, bytes);
				const char* readStatus = !inText ? "outside_text" : !executableImage ? "not_rx_image_window" :
				                                                !readable            ? "read_failed" :
				                                                                       "ok";

				DWORD64 imageBase{};
				RUNTIME_FUNCTION bounds{};
				const auto* function = readable ? RtlLookupFunctionEntry(address, &imageBase, nullptr) : nullptr;
				const bool hasBounds = function && imageBase == a_base &&
				                       Contains(a_pdata.GetAddress(), a_pdata.GetSize(), reinterpret_cast<std::uintptr_t>(function), sizeof(bounds)) &&
				                       Read(reinterpret_cast<std::uintptr_t>(function), bounds);
				std::string byteString;
				if (readable) {
					for (const auto byte : bytes)
						byteString += std::format("{:02x} ", byte);
				}
				L->info("OG command buffer image: phase={} runtime=1.10.163.0 base={:#x} address_id=673619 expected_rva=0x1d13a10 resolved_rva={:#x} site={} site_rva={:#x} read_status={} pdata={} begin={:#x} end={:#x} bytes={}",
					a_phase, a_base, rva, names[i], rva + sites[i], readStatus, hasBounds, bounds.BeginAddress, bounds.EndAddress,
					byteString);
				if (i == 0 && hasBounds && a_phase == "before_entry_detour")
					LogCommandBufferBody(a_text, a_base, rva, bounds);
			}
		}

		bool CheckFunctionBounds(const REX::FModuleSection& a_pdata, std::uintptr_t a_base, const Anchor& a_anchor) noexcept
		{
			DWORD64 imageBase{};
			const auto* function = RtlLookupFunctionEntry(a_base + a_anchor.CallRva(), &imageBase, nullptr);
			if (!function || imageBase != a_base ||
				!Contains(a_pdata.GetAddress(), a_pdata.GetSize(), reinterpret_cast<std::uintptr_t>(function), sizeof(RUNTIME_FUNCTION)))
				return false;
			RUNTIME_FUNCTION actual{};
			return Read(reinterpret_cast<std::uintptr_t>(function), actual) &&
			       actual.BeginAddress == a_anchor.functionRva &&
			       actual.EndAddress == a_anchor.functionRva + a_anchor.functionSize;
		}
	}

	void LogOGCommandBufferImage(std::string_view a_phase) noexcept
	{
		try {
			const auto module = REX::FModule::GetExecutingModule();
			const auto version = module.GetFileVersion();
			if (version[0] == 1 && version[1] == 10 && version[2] == 163 && version[3] == 0)
				LogCommandBufferImage(module.GetSection(".text"), module.GetSection(".pdata"), module.GetBaseAddress(), a_phase);
		} catch (...) {
			L->warn("OG command buffer image: phase={} read_status=exception", a_phase);
		}
	}

	void LogRuntimePreflight()
	{
		g_anchorsVerified.store(false, std::memory_order_release);
		const auto module = REX::FModule::GetExecutingModule();
		const auto version = module.GetFileVersion();
		const RuntimeVersion runtime{ version[0], version[1], version[2], version[3] };
		const auto anchors = SelectAnchors(runtime);
		if (anchors.empty()) {
			L->info("Exact draw preflight: runtime={} unsupported_version=true install_permitted=false", version.string());
			return;
		}
		const auto base = module.GetBaseAddress();
		const auto text = module.GetSection(".text");
		const auto pdata = module.GetSection(".pdata");
		std::size_t passed{};
		for (const auto& anchor : anchors) {
			const auto offset = ResolvedRouteOffset(anchor.site);
			const bool rvaMatches = offset == anchor.functionRva;
			const bool addressValid = base != 0 && base <= UINTPTR_MAX - anchor.ResumeRva();
			bool textMatches = false;
			bool boundsMatch = false;
			bool protectionMatches = false;
			bool bytesMatch = false;
			if (addressValid && rvaMatches) {
				const auto address = base + anchor.functionRva + anchor.windowOffset;
				textMatches = Contains(text.GetAddress(), text.GetSize(), base + anchor.functionRva, anchor.functionSize);
				if (textMatches) {
					boundsMatch = CheckFunctionBounds(pdata, base, anchor);
					protectionMatches = IsExecutableImageWindow(base, address, anchor.windowSize);
					if (protectionMatches) {
						std::array<std::uint8_t, 9> bytes{};
						SIZE_T read{};
						const bool readable = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), bytes.data(), anchor.windowSize, &read) != 0;
						const auto window = std::span<const std::uint8_t>(bytes).first(anchor.windowSize);
						bytesMatch = readable && read == anchor.windowSize && std::ranges::equal(window, anchor.Window());
					}
				}
			}
			const bool matches = rvaMatches && textMatches && boundsMatch && protectionMatches && bytesMatch;
			passed += matches ? 1 : 0;
			L->info("Exact draw preflight site: site={} method={} id={} expected_rva={:#x} resolved_rva={:#x} window={:#x} size={} rva={} text={} pdata={} rx_image={} bytes={} match={}",
				static_cast<unsigned>(anchor.site), static_cast<unsigned>(anchor.method), anchor.addressId, anchor.functionRva, offset,
				anchor.windowOffset, anchor.windowSize, rvaMatches, textMatches, boundsMatch, protectionMatches, bytesMatch, matches);
		}

		g_anchorsVerified.store(passed == anchors.size(), std::memory_order_release);

		PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dynamicCode{};
		PROCESS_MITIGATION_CONTROL_FLOW_GUARD_POLICY cfg{};
		PROCESS_MITIGATION_USER_SHADOW_STACK_POLICY shadowStack{};
		const auto process = GetCurrentProcess();
		const bool dynamicKnown = GetProcessMitigationPolicy(process, ProcessDynamicCodePolicy, &dynamicCode, sizeof(dynamicCode)) != 0;
		const bool cfgKnown = GetProcessMitigationPolicy(process, ProcessControlFlowGuardPolicy, &cfg, sizeof(cfg)) != 0;
		const bool shadowKnown = GetProcessMitigationPolicy(process, ProcessUserShadowStackPolicy, &shadowStack, sizeof(shadowStack)) != 0;
		L->info("Exact draw preflight: runtime={} matched={}/{} dynamic_known={} dynamic_flags={:#x} cfg_known={} cfg_flags={:#x} shadow_stack_known={} shadow_stack_flags={:#x} quiescence_verified=false install_permitted=false",
			version.string(), passed, anchors.size(), dynamicKnown, dynamicCode.Flags, cfgKnown, cfg.Flags, shadowKnown, shadowStack.Flags);
	}

	std::optional<COMAnchorGroup> RevalidateCOMAnchorGroup()
	{
		if (!g_anchorsVerified.load(std::memory_order_acquire))
			return std::nullopt;
		LogRuntimePreflight();
		if (!g_anchorsVerified.load(std::memory_order_acquire))
			return std::nullopt;
		const auto module = REX::FModule::GetExecutingModule();
		const auto version = module.GetFileVersion();
		const auto base = module.GetBaseAddress();
		IMAGE_DOS_HEADER dos{};
		IMAGE_NT_HEADERS64 nt{};
		if (!Read(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew <= 0 ||
			base > UINTPTR_MAX - static_cast<std::uintptr_t>(dos.e_lfanew) ||
			!Read(base + static_cast<std::uintptr_t>(dos.e_lfanew), nt) || nt.Signature != IMAGE_NT_SIGNATURE ||
			nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC || !nt.OptionalHeader.SizeOfImage)
			return std::nullopt;
		return COMAnchorGroup{ { version[0], version[1], version[2], version[3] }, base, nt.OptionalHeader.SizeOfImage };
	}
}
