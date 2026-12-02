#pragma once

#include "Render/ExactDrawAnchorContract.h"

#include <initializer_list>

namespace cs::engine::face_transport::exact_draw
{
	// Experimental data-only adapter. It must not be installed by render code.
	// Observer ABI: void(context, originalTarget, uint32_t site, uint32_t method)
	// noexcept. The observer may not change GPU state or destroy the context or
	// original target. No promise about non-ABI volatile registers or XMM inputs.
	struct ObserverAdapterPlan
	{
		std::array<std::uint8_t, 160> bytes{};
		std::array<std::uint8_t, 12> unwind{};
		std::uint8_t size{};
		std::uint8_t observerReturnOffset{};
		std::uint8_t epilogueOffset{};
	};

	constexpr std::optional<ObserverAdapterPlan> BuildObserverAdapterPlan(RuntimeVersion a_version, Site a_site, std::uint32_t a_functionRva,
		std::uint16_t a_functionSize, std::span<const std::uint8_t> a_observed, std::uint64_t a_observer) noexcept
	{
		if (!a_observer || !MatchesAnchor(a_version, a_site, a_functionRva, a_functionSize, a_observed))
			return std::nullopt;
		const auto* anchor = SelectAnchor(a_version, a_site);
		ObserverAdapterPlan plan;
		const auto emit = [&](std::initializer_list<std::uint8_t> a_bytes) {
			for (const auto byte : a_bytes)
				plan.bytes[plan.size++] = byte;
		};
		// Replay the ENTIRE prefix, including AE's in-window vtable load.
		for (const auto byte : anchor->Window().first(anchor->callOffset))
			plan.bytes[plan.size++] = byte;
		// Capture the exact original memory operand before invoking observer.
		if (anchor->method == Method::kDrawIndexedInstanced) {
			emit({ 0x4C, 0x8B, 0x98, 0xA0, 0, 0, 0 });  // mov r11,[rax+0xa0]
		} else if (anchor->bytes[anchor->callOffset] == 0x41) {
			emit({ 0x4D, 0x8B, 0x5A, 0x60 });  // mov r11,[r10+0x60]
		} else {
			emit({ 0x4C, 0x8B, 0x58, static_cast<std::uint8_t>(anchor->method == Method::kDraw ? 0x68 : 0x60) });
		}
		// Save arithmetic flags in AH/AL (LAHF / SETO); RAX is volatile and
		// the original target is already captured in R11.
		emit({ 0x9F, 0x0F, 0x90, 0xC0 });
		emit({ 0x55 });  // push rbp
		const auto pushEnd = plan.size;
		emit({ 0x48, 0x83, 0xEC, 0x60 });  // sub rsp,0x60
		const auto allocEnd = plan.size;
		emit({ 0x48, 0x8B, 0xEC });  // mov rbp,rsp
		const auto frameEnd = plan.size;
		// UNWIND_INFO v1: SET_FPREG RBP, ALLOC_SMALL 0x60, PUSH_NONVOL RBP.
		plan.unwind = { 1, frameEnd, 3, 5, frameEnd, 0x03, allocEnd, 0xB2, pushEnd, 0x50, 0, 0 };
		// Separate observer shadow space [rsp, rsp+0x20). Preserve integer
		// argument registers and saved flags in the private adapter frame.
		emit({ 0x48, 0x89, 0x4C, 0x24, 0x20 });
		emit({ 0x48, 0x89, 0x54, 0x24, 0x28 });
		emit({ 0x4C, 0x89, 0x44, 0x24, 0x30 });
		emit({ 0x4C, 0x89, 0x4C, 0x24, 0x38 });
		emit({ 0x89, 0x44, 0x24, 0x40 });
		// Store target in original caller's first home slot (entry rsp+8).
		// This belongs to the called function until it returns. The original
		// stack arguments at entry rsp+40 and +48 remain untouched.
		emit({ 0x4C, 0x89, 0x5C, 0x24, 0x70 });
		emit({ 0x49, 0x8B, 0xD3 });  // mov rdx,r11
		emit({ 0x41, 0xB8, static_cast<std::uint8_t>(a_site), 0, 0, 0 });
		emit({ 0x41, 0xB9, static_cast<std::uint8_t>(anchor->method), 0, 0, 0 });
		emit({ 0x48, 0xB8 });
		for (std::size_t i = 0; i < sizeof(a_observer); ++i)
			plan.bytes[plan.size++] = static_cast<std::uint8_t>(a_observer >> (i * 8));
		emit({ 0xFF, 0xD0 });  // call rax
		plan.observerReturnOffset = plan.size;
		emit({ 0x48, 0x8B, 0x4C, 0x24, 0x20 });
		emit({ 0x48, 0x8B, 0x54, 0x24, 0x28 });
		emit({ 0x4C, 0x8B, 0x44, 0x24, 0x30 });
		emit({ 0x4C, 0x8B, 0x4C, 0x24, 0x38 });
		emit({ 0x4C, 0x8D, 0x5C, 0x24, 0x70 });  // lea r11,[rsp+0x70]
		emit({ 0x8B, 0x44, 0x24, 0x40 });
		emit({ 0x04, 0x7F, 0x9E });  // add al,0x7f; sahf
		plan.epilogueOffset = plan.size;
		// Windows x64 frame-register epilogue. LEA/POP/JMP preserve arithmetic
		// flags. The indirect JMP uses ModRM.mod=00, not a register JMP.
		emit({ 0x48, 0x8D, 0x65, 0x60, 0x5D, 0x41, 0xFF, 0x23 });
		return plan;
	}
}
