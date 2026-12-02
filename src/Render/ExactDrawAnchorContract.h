#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace cs::engine::face_transport::exact_draw
{
	// Evidence-only contract. No runtime selection by broad OG/NG/AE family,
	// executable memory allocation, patching, or writer coverage promotion here.
	struct RuntimeVersion
	{
		std::uint16_t major;
		std::uint16_t minor;
		std::uint16_t patch;
		std::uint16_t build;
		constexpr bool operator==(const RuntimeVersion&) const = default;
	};

	inline constexpr RuntimeVersion kOG{ 1, 10, 163, 0 };
	inline constexpr RuntimeVersion kAE{ 1, 11, 240, 0 };

	enum class Site : std::uint8_t
	{
		kTriShapeIndexed,
		kTriShapeNonIndexed,
		kIndexedRoute,
		kLargeIndices,
		kInstanced,
		kDynamic,
		kParticle,
		kCount
	};

	enum class Method : std::uint8_t
	{
		kDrawIndexed,
		kDraw,
		kDrawIndexedInstanced
	};

	struct Anchor
	{
		Site site;
		Method method;
		std::uint32_t addressId;
		std::uint32_t functionRva;
		std::uint16_t functionSize;
		std::uint16_t windowOffset;
		std::uint8_t windowSize;
		std::uint8_t callOffset;
		std::uint8_t replaySize;
		std::array<std::uint8_t, 9> bytes;

		constexpr std::span<const std::uint8_t> Window() const noexcept { return { bytes.data(), windowSize }; }
		constexpr std::uint32_t CallRva() const noexcept { return functionRva + windowOffset + callOffset; }
		constexpr std::uint32_t ResumeRva() const noexcept { return functionRva + windowOffset + windowSize; }
	};

	// Candidate instruction windows verified against owner-supplied PE files.
	// See docs/material-01a/face-transport-02b/FACE-02D-E3-EXACT-DRAW-ANCHORS.md.
	inline constexpr std::array kOGAnchors{
		Anchor{ Site::kTriShapeIndexed, Method::kDrawIndexed, 763320, 0x1D0BFB0, 0x1A3, 0x134, 6, 3, 3, { 0x44, 0x8B, 0xC5, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kTriShapeNonIndexed, Method::kDraw, 763320, 0x1D0BFB0, 0x1A3, 0x182, 6, 3, 3, { 0x45, 0x33, 0xC0, 0xFF, 0x50, 0x68 } },
		Anchor{ Site::kIndexedRoute, Method::kDrawIndexed, 1533773, 0x1D0C160, 0x132, 0x11B, 6, 3, 3, { 0x44, 0x8B, 0xC5, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kLargeIndices, Method::kDrawIndexed, 815221, 0x1D0C2A0, 0x129, 0x110, 6, 3, 3, { 0x44, 0x8B, 0xC5, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kInstanced, Method::kDrawIndexedInstanced, 1240292, 0x1D0C3D0, 0x1DB, 0x1BE, 6, 0, 0, { 0xFF, 0x90, 0xA0, 0, 0, 0 } },
		Anchor{ Site::kDynamic, Method::kDrawIndexed, 891634, 0x1D0CAC0, 0x148, 0x12E, 7, 3, 3, { 0x44, 0x8B, 0xC5, 0x41, 0xFF, 0x52, 0x60 } },
		Anchor{ Site::kParticle, Method::kDrawIndexed, 611952, 0x1D0CC10, 0x23E, 0x21D, 6, 3, 3, { 0x45, 0x33, 0xC0, 0xFF, 0x50, 0x60 } }
	};

	inline constexpr std::array kAEAnchors{
		Anchor{ Site::kTriShapeIndexed, Method::kDrawIndexed, 2276846, 0x1818E80, 0x195, 0x135, 6, 3, 0, { 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kTriShapeNonIndexed, Method::kDraw, 2276846, 0x1818E80, 0x195, 0x176, 6, 3, 0, { 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x68 } },
		Anchor{ Site::kIndexedRoute, Method::kDrawIndexed, 2276847, 0x1819020, 0x132, 0x11B, 6, 3, 0, { 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kLargeIndices, Method::kDrawIndexed, 2276848, 0x1819160, 0x129, 0x110, 6, 3, 0, { 0x48, 0x8B, 0x01, 0xFF, 0x50, 0x60 } },
		Anchor{ Site::kInstanced, Method::kDrawIndexedInstanced, 2276849, 0x1819290, 0x1DB, 0x1BE, 6, 0, 0, { 0xFF, 0x90, 0xA0, 0, 0, 0 } },
		Anchor{ Site::kDynamic, Method::kDrawIndexed, 2276857, 0x1819860, 0x148, 0x12E, 7, 3, 3, { 0x8D, 0x14, 0x40, 0x41, 0xFF, 0x52, 0x60 } },
		Anchor{ Site::kParticle, Method::kDrawIndexed, 2276858, 0x18199B0, 0x23F, 0x21B, 9, 6, 6, { 0x43, 0x8D, 0x14, 0x76, 0x03, 0xD2, 0xFF, 0x50, 0x60 } }
	};

	constexpr std::span<const Anchor> SelectAnchors(RuntimeVersion a_version) noexcept
	{
		if (a_version == kOG)
			return kOGAnchors;
		if (a_version == kAE)
			return kAEAnchors;
		return {};
	}

	constexpr const Anchor* SelectAnchor(RuntimeVersion a_version, Site a_site) noexcept
	{
		for (const auto& anchor : SelectAnchors(a_version)) {
			if (anchor.site == a_site)
				return &anchor;
		}
		return nullptr;
	}

	constexpr bool HasExpectedCall(const Anchor& a_anchor) noexcept
	{
		if (a_anchor.windowSize < 5 || a_anchor.windowSize > a_anchor.bytes.size() ||
			a_anchor.callOffset >= a_anchor.windowSize || a_anchor.replaySize > a_anchor.callOffset)
			return false;
		const auto call = a_anchor.Window().subspan(a_anchor.callOffset);
		switch (a_anchor.method) {
		case Method::kDrawIndexed:
			return std::ranges::equal(call, std::array<std::uint8_t, 3>{ 0xFF, 0x50, 0x60 }) ||
			       std::ranges::equal(call, std::array<std::uint8_t, 4>{ 0x41, 0xFF, 0x52, 0x60 });
		case Method::kDraw:
			return std::ranges::equal(call, std::array<std::uint8_t, 3>{ 0xFF, 0x50, 0x68 });
		case Method::kDrawIndexedInstanced:
			return std::ranges::equal(call, std::array<std::uint8_t, 6>{ 0xFF, 0x90, 0xA0, 0, 0, 0 });
		}
		return false;
	}

	constexpr bool ValidTable(std::span<const Anchor> a_anchors) noexcept
	{
		if (a_anchors.size() != static_cast<std::size_t>(Site::kCount))
			return false;
		std::array<bool, static_cast<std::size_t>(Site::kCount)> seen{};
		for (const auto& anchor : a_anchors) {
			const auto index = static_cast<std::size_t>(anchor.site);
			if (index >= seen.size() || seen[index] || anchor.addressId == 0 || anchor.functionRva == 0 ||
				anchor.windowOffset + anchor.windowSize > anchor.functionSize || !HasExpectedCall(anchor))
				return false;
			seen[index] = true;
		}
		return true;
	}

	static_assert(ValidTable(kOGAnchors));
	static_assert(ValidTable(kAEAnchors));

	// The eventual resolver must independently establish these inputs from the
	// executing image, including exact version, address-library lookup, .pdata
	// bounds and readable executable bytes. Byte equality alone is not ownership.
	constexpr bool MatchesAnchor(RuntimeVersion a_version, Site a_site, std::uint32_t a_functionRva, std::uint16_t a_functionSize,
		std::span<const std::uint8_t> a_observed) noexcept
	{
		const auto* anchor = SelectAnchor(a_version, a_site);
		return anchor && anchor->functionRva == a_functionRva && anchor->functionSize == a_functionSize &&
		       std::ranges::equal(anchor->Window(), a_observed);
	}

	// Candidate COM entry provenance. The return address must be captured at the
	// direct COM entry, not in a helper or after a forwarding wrapper. The caller
	// must independently validate live image identity and anchor windows.
	// This does not establish hook ownership, Context identity or writer coverage.
	constexpr std::optional<Site> ResolveCOMDrawSite(RuntimeVersion a_version, std::uintptr_t a_imageBase, std::size_t a_imageSize,
		std::uintptr_t a_returnAddress, Method a_method) noexcept
	{
		if (!a_imageBase || !a_imageSize || a_returnAddress < a_imageBase)
			return std::nullopt;
		const auto rva = a_returnAddress - a_imageBase;
		if (rva >= a_imageSize)
			return std::nullopt;
		std::optional<Site> site;
		for (const auto& anchor : SelectAnchors(a_version)) {
			if (anchor.ResumeRva() != rva)
				continue;
			if (site || anchor.method != a_method)
				return std::nullopt;
			site = anchor.site;
		}
		return site;
	}

	struct RelayPlan
	{
		std::array<std::uint8_t, 20> bytes{};
		std::uint8_t size{};
	};

	// Data only: replay the verified argument prefix, then JMP [RIP+0] and an
	// eight-byte target. No scratch register, PUSH, extra CALL or stack change.
	// Preserve the caller frame and Win64 stack arguments. A CALL5 returns to
	// window+5; NOP padding must lead to the original window continuation.
	// This is NOT a live installer or proof of original COM target ownership.
	constexpr std::optional<RelayPlan> BuildRelayPlan(RuntimeVersion a_version, Site a_site, std::uint32_t a_functionRva,
		std::uint16_t a_functionSize, std::span<const std::uint8_t> a_observed, std::uint64_t a_thunk) noexcept
	{
		if (!a_thunk || !MatchesAnchor(a_version, a_site, a_functionRva, a_functionSize, a_observed))
			return std::nullopt;
		const auto* anchor = SelectAnchor(a_version, a_site);
		RelayPlan plan;
		const std::array<std::uint8_t, 6> jump{ 0xFF, 0x25, 0, 0, 0, 0 };
		if (anchor->replaySize + jump.size() + sizeof(a_thunk) > plan.bytes.size())
			return std::nullopt;
		for (std::size_t i = 0; i < anchor->replaySize; ++i)
			plan.bytes[plan.size++] = anchor->bytes[i];
		for (const auto byte : jump)
			plan.bytes[plan.size++] = byte;
		for (std::size_t i = 0; i < sizeof(a_thunk); ++i)
			plan.bytes[plan.size++] = static_cast<std::uint8_t>(a_thunk >> (i * 8));
		return plan;
	}

	// Data-only reference relay: execute the complete original prefix, then
	// tail-jump through the exact original memory operand (RAX or R10).
	// Unlike a fixed observer target, this preserves a previously loaded
	// vtable even when the object's current vtable is different.
	constexpr std::optional<RelayPlan> BuildPassThroughRelayPlan(RuntimeVersion a_version, Site a_site, std::uint32_t a_functionRva,
		std::uint16_t a_functionSize, std::span<const std::uint8_t> a_observed) noexcept
	{
		if (!MatchesAnchor(a_version, a_site, a_functionRva, a_functionSize, a_observed))
			return std::nullopt;
		const auto* anchor = SelectAnchor(a_version, a_site);
		RelayPlan plan;
		for (const auto byte : anchor->Window())
			plan.bytes[plan.size++] = byte;
		const auto modrm = anchor->callOffset + (anchor->bytes[anchor->callOffset] == 0x41 ? 2u : 1u);
		// FF /2 (CALL) becomes FF /4 (JMP); retain REX, base and displacement.
		plan.bytes[modrm] = static_cast<std::uint8_t>((plan.bytes[modrm] & 0xC7u) | 0x20u);
		return plan;
	}

	struct CallPatchPlan
	{
		std::array<std::uint8_t, 9> bytes{};
		std::uint8_t size{};
	};

	// Place CALL5 at the end, rather than the start, of the full window.
	// Its return address is then identical to the original call continuation.
	// This is a byte plan only: caller must prove range, ownership, quiescence,
	// executable allocation lifetime, and whole-group transactional installation.
	constexpr std::optional<CallPatchPlan> BuildEndAlignedCallPatch(RuntimeVersion a_version, Site a_site, std::uint32_t a_functionRva,
		std::uint16_t a_functionSize, std::span<const std::uint8_t> a_observed, std::uint64_t a_windowAddress, std::uint64_t a_relayAddress) noexcept
	{
		if (!a_windowAddress || !a_relayAddress || !MatchesAnchor(a_version, a_site, a_functionRva, a_functionSize, a_observed))
			return std::nullopt;
		const auto* anchor = SelectAnchor(a_version, a_site);
		if (a_windowAddress > UINT64_MAX - anchor->windowSize)
			return std::nullopt;
		const auto next = a_windowAddress + anchor->windowSize;
		if (a_relayAddress >= next) {
			if (a_relayAddress - next > 0x7FFFFFFFULL)
				return std::nullopt;
		} else if (next - a_relayAddress > 0x80000000ULL) {
			return std::nullopt;
		}
		CallPatchPlan plan;
		plan.size = anchor->windowSize;
		plan.bytes.fill(0x90);
		const auto call = plan.size - 5u;
		plan.bytes[call] = 0xE8;
		const auto displacement = static_cast<std::uint32_t>(a_relayAddress - next);
		for (std::size_t i = 0; i < 4; ++i)
			plan.bytes[call + 1 + i] = static_cast<std::uint8_t>(displacement >> (i * 8));
		return plan;
	}
}
