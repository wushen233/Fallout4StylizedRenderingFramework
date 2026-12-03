#pragma once

#include "Render/ExactDrawAnchorContract.h"

#include <d3d11.h>
#include <intrin.h>

namespace cs::engine::face_transport::exact_draw
{
	// The ID3D11DeviceContext ABI prefix is stable across its derived interfaces.
	// These three slots are NOT evidence of the complete object vtable extent.
	using DrawIndexedTarget = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, INT);
	using DrawTarget = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
	using DrawIndexedInstancedTarget = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);

	struct COMDrawTargets
	{
		std::uintptr_t table{};
		DrawIndexedTarget indexed{};
		DrawTarget draw{};
		DrawIndexedInstancedTarget instanced{};

		bool Valid() const noexcept { return table && indexed && draw && instanced; }
	};

	// Point-in-time read only; caller owns a live Context reference. Does not
	// certify table ownership, target lifetime, or safe publication of a hook.
	inline COMDrawTargets ReadCOMDrawTargets(ID3D11DeviceContext* a_context) noexcept
	{
		if (!a_context)
			return {};
		const auto read = [](std::uintptr_t a_address, auto& a_out) noexcept {
			SIZE_T bytes{};
			return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(a_address), &a_out, sizeof(a_out), &bytes) && bytes == sizeof(a_out);
		};
		COMDrawTargets targets;
		if (!read(reinterpret_cast<std::uintptr_t>(a_context), targets.table) || !targets.table ||
			targets.table > UINTPTR_MAX - 21 * sizeof(std::uintptr_t))
			return {};
		if (!read(targets.table + 12 * sizeof(std::uintptr_t), targets.indexed) ||
			!read(targets.table + 13 * sizeof(std::uintptr_t), targets.draw) ||
			!read(targets.table + 20 * sizeof(std::uintptr_t), targets.instanced))
			return {};
		return targets.Valid() ? targets : COMDrawTargets{};
	}

	// The installer checks storage/lifetime before calling this data-only transaction.
	struct COMSlotPatch
	{
		void* volatile* slot{};
		void* original{};
		void* replacement{};
	};

	enum class COMSlotInstallResult
	{
		kInstalled,
		kRejected,
		kRolledBack,
		kRollbackConflict
	};

	inline COMSlotInstallResult InstallCOMSlots(const std::array<COMSlotPatch, 3>& a_slots) noexcept
	{
		for (std::size_t i = 0; i < a_slots.size(); ++i) {
			const auto& patch = a_slots[i];
			if (!patch.slot || !patch.original || !patch.replacement || patch.original == patch.replacement)
				return COMSlotInstallResult::kRejected;
			for (std::size_t j = 0; j < i; ++j)
				if (a_slots[j].slot == patch.slot)
					return COMSlotInstallResult::kRejected;
		}
		std::size_t installed = 0;
		for (const auto& patch : a_slots) {
			if (InterlockedCompareExchangePointer(patch.slot, patch.replacement, patch.original) != patch.original)
				break;
			++installed;
		}
		if (installed == a_slots.size())
			return COMSlotInstallResult::kInstalled;
		bool restored = true;
		while (installed != 0) {
			const auto& patch = a_slots[--installed];
			// Do not overwrite a third-party successor. The published originals
			// must remain alive even after rollback (a caller can cache a thunk).
			if (InterlockedCompareExchangePointer(patch.slot, patch.original, patch.replacement) != patch.replacement)
				restored = false;
		}
		return restored ? COMSlotInstallResult::kRolledBack : COMSlotInstallResult::kRollbackConflict;
	}

	// Direct entry thunk must capture the caller before invoking these helpers.
	// The original target is a typed, already captured predecessor, never a
	// fresh virtual dispatch after observation. The caller must guarantee it
	// remains callable; invalid/null targets must not be published as hooks.
	template <class Observer>
	void ForwardCOMDrawIndexed(DrawIndexedTarget a_original, ID3D11DeviceContext* a_context, std::uintptr_t a_caller,
		UINT a_count, UINT a_start, INT a_base, Observer&& a_observe) noexcept
	{
		a_observe(a_context, reinterpret_cast<std::uintptr_t>(a_original), a_caller, Method::kDrawIndexed);
		a_original(a_context, a_count, a_start, a_base);
	}

	template <class Observer>
	void ForwardCOMDraw(DrawTarget a_original, ID3D11DeviceContext* a_context, std::uintptr_t a_caller,
		UINT a_count, UINT a_start, Observer&& a_observe) noexcept
	{
		a_observe(a_context, reinterpret_cast<std::uintptr_t>(a_original), a_caller, Method::kDraw);
		a_original(a_context, a_count, a_start);
	}

	template <class Observer>
	void ForwardCOMDrawIndexedInstanced(DrawIndexedInstancedTarget a_original, ID3D11DeviceContext* a_context, std::uintptr_t a_caller,
		UINT a_count, UINT a_instances, UINT a_start, INT a_base, UINT a_startInstance, Observer&& a_observe) noexcept
	{
		a_observe(a_context, reinterpret_cast<std::uintptr_t>(a_original), a_caller, Method::kDrawIndexedInstanced);
		a_original(a_context, a_count, a_instances, a_start, a_base, a_startInstance);
	}

	// A policy supplies immutable, already-published predecessors. Installation
	// must guarantee these are nonnull and callable for every entry, including
	// unexpected Contexts. No lookup through the object's current vtable.
	// The noinline entry itself captures the native caller; a helper would
	// capture the wrong continuation. No installation is performed here.
	template <class Policy>
	struct COMDrawEntry
	{
		template <class Draw>
		static void Forward(ID3D11DeviceContext* a_context, std::uintptr_t a_original, std::uintptr_t a_caller,
			Method a_method, Draw&& a_draw) noexcept
		{
			if constexpr (requires { Policy::ForwardDraw(a_context, a_original, a_caller, a_method, a_draw); }) {
				Policy::ForwardDraw(a_context, a_original, a_caller, a_method, a_draw);
			} else {
				Policy::Observe(a_context, a_original, a_caller, a_method);
				a_draw();
			}
		}

		static __declspec(noinline) void STDMETHODCALLTYPE Indexed(ID3D11DeviceContext* a_context, UINT a_count, UINT a_start, INT a_base) noexcept
		{
			const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
			const auto original = Policy::Targets().indexed;
			Forward(a_context, reinterpret_cast<std::uintptr_t>(original), caller, Method::kDrawIndexed,
				[&]() noexcept { original(a_context, a_count, a_start, a_base); });
		}

		static __declspec(noinline) void STDMETHODCALLTYPE Draw(ID3D11DeviceContext* a_context, UINT a_count, UINT a_start) noexcept
		{
			const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
			const auto original = Policy::Targets().draw;
			Forward(a_context, reinterpret_cast<std::uintptr_t>(original), caller, Method::kDraw,
				[&]() noexcept { original(a_context, a_count, a_start); });
		}

		static __declspec(noinline) void STDMETHODCALLTYPE Instanced(ID3D11DeviceContext* a_context, UINT a_count, UINT a_instances,
			UINT a_start, INT a_base, UINT a_startInstance) noexcept
		{
			const auto caller = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
			const auto original = Policy::Targets().instanced;
			Forward(a_context, reinterpret_cast<std::uintptr_t>(original), caller, Method::kDrawIndexedInstanced,
				[&]() noexcept { original(a_context, a_count, a_instances, a_start, a_base, a_startInstance); });
		}
	};
}
