#include "Log.h"
#include "PCH.h"
#include "Render/Engine.h"
#include "Render/ExactDrawCOMBoundary.h"
#include "Render/ExactDrawRuntimePreflight.h"
#include "Render/ExactDrawWriterRuntime.h"
#include "Render/ImmediateTerrainDraw.h"
#include "Render/PrepassExtraTargets.h"
#include "Render/ShaderInjection.h"

#include <atomic>
#include <d3d11_4.h>
#include <new>

namespace cs::engine::face_transport::exact_draw
{
	namespace
	{
		auto* L = cs::log::Get("cs.hooks.exactdraw");
		std::atomic_bool g_requested{ false };
		std::atomic_bool g_installed{ false };
		std::atomic_bool g_attempted{ false };

		struct Binding
		{
			COMDrawTargets originals;
			COMAnchorGroup anchors;
			ID3D11DeviceContext* context;
		};

		// One installation per process. Intentionally retained even on rollback
		// because callers may have fetched a thunk before the rollback CAS.
		std::atomic<const Binding*> g_binding{ nullptr };
		thread_local std::uint64_t t_entries = 0;
		thread_local std::array<std::uint64_t, 7> t_routeEntries{};

		struct Policy
		{
			static const COMDrawTargets& Targets() noexcept
			{
				return g_binding.load(std::memory_order_acquire)->originals;
			}

			template <class Draw>
			static void ForwardDraw(ID3D11DeviceContext* a_context, std::uintptr_t a_original, std::uintptr_t a_caller,
				Method a_method, Draw&& a_draw) noexcept
			{
				std::optional<ImmediateTerrainDraw> terrain;
				if (g_installed.load(std::memory_order_acquire) && HasPendingImmediateTerrainDraw()) {
					const auto* binding = g_binding.load(std::memory_order_acquire);
					if (a_context == binding->context && IsImmediateRoute(RuntimeWriterScope::CurrentRoute())) {
						const auto& anchors = binding->anchors;
						const auto site = ResolveCOMDrawSite(anchors.runtime, anchors.imageBase, anchors.imageSize, a_caller, a_method);
						terrain = TakeImmediateTerrainDraw(a_context, site, a_method);
					} else {
						InvalidateImmediateTerrainDraw();
					}
				}
				Observe(a_context, a_original, a_caller, a_method);
				if (!terrain && g_installed.load(std::memory_order_acquire)) {
					thread_local bool observingReceiver = false;
					const auto* binding = g_binding.load(std::memory_order_acquire);
					if (!observingReceiver && a_context == binding->context) {
						observingReceiver = true;
						ObserveFaceSdfLightingDrawBoundary(a_context, a_caller, static_cast<unsigned>(a_method));
						observingReceiver = false;
					}
				}
				{
					std::optional<skin_lighting::ScopedReceiverBindings> skin;
					if (!terrain && g_installed.load(std::memory_order_acquire) && !NativeSkinReceiverScopePresent())
						StageSkinLightingDraw(a_context, skin, &OwnsLiveDrawSlots);
					a_draw();
					if (skin)
						FinishSkinLightingDraw(skin->Bound());
				}
				if (terrain) {
					const bool executed = CompleteImmediateTerrainDraw(*terrain) && ExecuteColorInvalidation(terrain->request, a_draw);
					ReportImmediateTerrainDraw(executed);
				}
			}

			static bool OwnsLiveDrawSlots(ID3D11DeviceContext* a_context) noexcept
			{
				const auto* binding = g_binding.load(std::memory_order_acquire);
				if (!binding || binding->context != a_context || a_context != GetImmediateContext())
					return false;
				using Entry = COMDrawEntry<Policy>;
				const auto live = ReadCOMDrawTargets(a_context);
				if (live.table == binding->originals.table && live.indexed == &Entry::Indexed &&
					live.draw == &Entry::Draw && live.instanced == &Entry::Instanced)
					return true;
				g_installed.store(false, std::memory_order_release);
				return false;
			}

			static void Observe(ID3D11DeviceContext* a_context, std::uintptr_t a_original,
				std::uintptr_t a_caller, Method a_method) noexcept
			{
				if (!g_installed.load(std::memory_order_acquire))
					return;
				++t_entries;
				const auto* binding = g_binding.load(std::memory_order_acquire);
				if (a_context != binding->context)
					return;
				const auto route = RuntimeWriterScope::CurrentRoute();
				if (IsImmediateRoute(route))
					++t_routeEntries[static_cast<std::size_t>(route)];
				thread_local bool observing = false;
				if (observing) {
					RuntimeWriterScope::InvalidateCaptured();
					return;
				}
				observing = true;
				const auto& anchors = binding->anchors;
				ObserveCOMDraw(a_context, binding->context, a_original, anchors.runtime, anchors.imageBase, anchors.imageSize, a_caller, a_method);
				observing = false;
			}
		};

		bool QueryRange(std::uintptr_t a_address, std::size_t a_size, DWORD a_type, DWORD a_protection, MEMORY_BASIC_INFORMATION& a_info) noexcept
		{
			if (!a_address || VirtualQuery(reinterpret_cast<const void*>(a_address), &a_info, sizeof(a_info)) != sizeof(a_info))
				return false;
			const auto begin = reinterpret_cast<std::uintptr_t>(a_info.BaseAddress);
			return a_info.State == MEM_COMMIT && a_info.Type == a_type && a_info.Protect == a_protection &&
			       a_address >= begin && a_size <= a_info.RegionSize && a_address - begin <= a_info.RegionSize - a_size;
		}

		template <class T>
		bool SameAlias(ID3D11DeviceContext* a_context) noexcept
		{
			winrt::com_ptr<T> alias;
			return SUCCEEDED(a_context->QueryInterface(IID_PPV_ARGS(alias.put()))) &&
			       static_cast<ID3D11DeviceContext*>(alias.get()) == a_context;
		}

		bool IsNativeInlineTable(ID3D11DeviceContext* a_context, const COMDrawTargets& a_targets, HMODULE a_d3d11) noexcept
		{
			const auto context = reinterpret_cast<std::uintptr_t>(a_context);
			MEMORY_BASIC_INFORMATION object{}, table{};
			if (!a_targets.Valid() || context > UINTPTR_MAX - sizeof(void*) ||
				a_targets.table != context + sizeof(void*) || a_targets.table % alignof(void*) != 0 ||
				!QueryRange(context, sizeof(void*), MEM_PRIVATE, PAGE_READWRITE, object) ||
				!QueryRange(a_targets.table, 21 * sizeof(void*), MEM_PRIVATE, PAGE_READWRITE, table) ||
				object.AllocationBase != table.AllocationBase)
				return false;
			for (const auto target : { reinterpret_cast<std::uintptr_t>(a_targets.indexed), reinterpret_cast<std::uintptr_t>(a_targets.draw),
					 reinterpret_cast<std::uintptr_t>(a_targets.instanced) }) {
				MEMORY_BASIC_INFORMATION image{};
				if (!QueryRange(target, 1, MEM_IMAGE, PAGE_EXECUTE_READ, image) || image.AllocationBase != a_d3d11)
					return false;
			}
			return true;
		}
	}

	void RequestCOMDrawObservation() noexcept { g_requested.store(true, std::memory_order_release); }

	bool IsCOMDrawObservationPending() noexcept
	{
		return g_requested.load(std::memory_order_acquire) && !g_attempted.load(std::memory_order_acquire);
	}

	bool IsCOMDrawObservationInstalled() noexcept { return g_installed.load(std::memory_order_acquire); }

	// Called only within the existing bounded writer-shadow log budget.
	void LogCOMDrawObservationState() noexcept
	{
		if (!IsCOMDrawObservationInstalled())
			return;
		const auto* binding = g_binding.load(std::memory_order_acquire);
		const auto live = ReadCOMDrawTargets(binding->context);
		using Entry = COMDrawEntry<Policy>;
		const auto route = RuntimeWriterScope::CurrentRoute();
		L->info("Exact draw COM live: route={} same_context={} same_table={} indexed_slot={} draw_slot={} instanced_slot={} thread_entries={} route_entries={} coverage_verified=false",
			static_cast<unsigned>(route), GetImmediateContext() == binding->context, live.table == binding->originals.table,
			live.indexed == &Entry::Indexed, live.draw == &Entry::Draw, live.instanced == &Entry::Instanced,
			t_entries, t_routeEntries[static_cast<std::size_t>(route)]);
		if (live.table != binding->originals.table || live.indexed != &Entry::Indexed ||
			live.draw != &Entry::Draw || live.instanced != &Entry::Instanced) {
			g_installed.store(false, std::memory_order_release);
			L->warn("Exact draw COM ownership lost: original_indexed={} original_draw={} original_instanced={} observer_disabled=true retry=false",
				live.indexed == binding->originals.indexed, live.draw == binding->originals.draw, live.instanced == binding->originals.instanced);
		}
	}

	void InstallRequestedCOMDrawObservation(ID3D11Device* a_device, ID3D11DeviceContext* a_context)
	{
		if (!IsCOMDrawObservationPending() || g_attempted.exchange(true, std::memory_order_acq_rel))
			return;
		const auto reject = [](std::string_view a_reason) {
			L->warn("Exact draw COM install: installed=false reason={} coverage_verified=false", a_reason);
		};
		if (!a_device || !a_context || g_binding.load(std::memory_order_acquire))
			return reject("context_or_previous_attempt");
		const auto anchors = RevalidateCOMAnchorGroup();
		if (!anchors)
			return reject("anchor_group");
		PROCESS_MITIGATION_CONTROL_FLOW_GUARD_POLICY cfg{};
		if (!GetProcessMitigationPolicy(GetCurrentProcess(), ProcessControlFlowGuardPolicy, &cfg, sizeof(cfg)) || cfg.EnableControlFlowGuard)
			return reject("cfg_unknown_or_enabled");
		winrt::com_ptr<ID3D11DeviceContext> immediate;
		a_device->GetImmediateContext(immediate.put());
		winrt::com_ptr<ID3D11Device> contextDevice;
		a_context->GetDevice(contextDevice.put());
		if (immediate.get() != a_context || contextDevice.get() != a_device || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE ||
			!SameAlias<ID3D11DeviceContext1>(a_context) || !SameAlias<ID3D11DeviceContext2>(a_context) ||
			!SameAlias<ID3D11DeviceContext3>(a_context) || !SameAlias<ID3D11DeviceContext4>(a_context))
			return reject("context_alias_or_device");
		const auto originals = ReadCOMDrawTargets(a_context);
		const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
		if (!d3d11 || !IsNativeInlineTable(a_context, originals, d3d11))
			return reject("non_native_inline_table");
		// Pin both executable modules and retain this exact context for the
		// process lifetime. No executable-page writes or shadow-vtable sizing.
		HMODULE pinnedOriginal{}, pinnedSelf{};
		constexpr DWORD pinFlags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN;
		if (!GetModuleHandleExW(pinFlags, reinterpret_cast<LPCWSTR>(originals.indexed), &pinnedOriginal) || pinnedOriginal != d3d11)
			return reject("module_pin");
		if (!GetModuleHandleExW(pinFlags, reinterpret_cast<LPCWSTR>(&InstallRequestedCOMDrawObservation), &pinnedSelf))
			return reject("module_pin");
		const auto current = ReadCOMDrawTargets(a_context);
		if (current.table != originals.table || current.indexed != originals.indexed || current.draw != originals.draw ||
			current.instanced != originals.instanced || !IsNativeInlineTable(a_context, current, d3d11))
			return reject("table_changed");
		const auto* binding = new (std::nothrow) Binding{ originals, *anchors, a_context };
		if (!binding)
			return reject("binding_allocation");
		a_context->AddRef();
		g_binding.store(binding, std::memory_order_release);
		using Entry = COMDrawEntry<Policy>;
		const std::array patches{
			COMSlotPatch{ reinterpret_cast<void* volatile*>(originals.table + 12 * sizeof(void*)), reinterpret_cast<void*>(originals.indexed), reinterpret_cast<void*>(&Entry::Indexed) },
			COMSlotPatch{ reinterpret_cast<void* volatile*>(originals.table + 13 * sizeof(void*)), reinterpret_cast<void*>(originals.draw), reinterpret_cast<void*>(&Entry::Draw) },
			COMSlotPatch{ reinterpret_cast<void* volatile*>(originals.table + 20 * sizeof(void*)), reinterpret_cast<void*>(originals.instanced), reinterpret_cast<void*>(&Entry::Instanced) }
		};
		const auto result = InstallCOMSlots(patches);
		const bool installed = result == COMSlotInstallResult::kInstalled;
		g_installed.store(installed, std::memory_order_release);
		L->info("Exact draw COM install: installed={} result={} table={:#x} phase=first_prepass process_lifetime=true coverage_verified=false",
			installed, static_cast<unsigned>(result), originals.table);
	}
}
