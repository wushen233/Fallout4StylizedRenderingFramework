#include "Render/ExactDrawAnchorContract.h"
#include "Render/ExactDrawCOMBoundary.h"
#include "Render/ExactDrawObserverAdapter.h"

#include <Windows.h>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

namespace
{
	using namespace cs::engine::face_transport::exact_draw;

	// All generated instructions execute in a private test page, against a
	// synthetic context and synthetic vtable. No game process is involved.
	struct Capture
	{
		const std::uintptr_t* vtable{};
		std::uintptr_t entryRsp{};
		std::uintptr_t returnAddress{};
		std::array<std::uint8_t, 5> flags{};
		std::uint32_t continuation{};
		std::uint32_t calls{};
		Method method{};
		std::array<std::uint32_t, 5> args{};
		const std::uintptr_t* alternateVtable{};
		std::uint32_t targetMarker{};
		std::uint32_t observations{};
		std::uintptr_t observedTarget{};
		std::uint32_t observedSite{};
		std::uint32_t observedMethod{};
		std::uintptr_t* loadedTable{};
		std::uintptr_t* currentTable{};
		const std::uintptr_t* poisonTable{};
	};

	static_assert(sizeof(void*) == 8);
	static_assert(offsetof(Capture, entryRsp) == 8);
	static_assert(offsetof(Capture, returnAddress) == 16);
	static_assert(offsetof(Capture, flags) == 24);
	static_assert(offsetof(Capture, continuation) == 32);
	static_assert(offsetof(Capture, alternateVtable) == 64);
	static_assert(offsetof(Capture, targetMarker) == 72);

	void CaptureDraw(Capture* a_capture, std::uint32_t a_count, std::uint32_t a_start) noexcept
	{
		++a_capture->calls;
		a_capture->method = Method::kDraw;
		a_capture->args = { a_count, a_start, 0, 0, 0 };
	}

	void CaptureIndexed(Capture* a_capture, std::uint32_t a_count, std::uint32_t a_start, std::int32_t a_base) noexcept
	{
		++a_capture->calls;
		a_capture->method = Method::kDrawIndexed;
		a_capture->args = { a_count, a_start, static_cast<std::uint32_t>(a_base), 0, 0 };
	}

	void CaptureInstanced(Capture* a_capture, std::uint32_t a_count, std::uint32_t a_instances, std::uint32_t a_start, std::int32_t a_base, std::uint32_t a_firstInstance) noexcept
	{
		++a_capture->calls;
		a_capture->method = Method::kDrawIndexedInstanced;
		a_capture->args = { a_count, a_instances, a_start, static_cast<std::uint32_t>(a_base), a_firstInstance };
	}

	void Observe(Capture* a_capture, std::uintptr_t a_target, std::uint32_t a_site, std::uint32_t a_method) noexcept
	{
		++a_capture->observations;
		a_capture->observedTarget = a_target;
		a_capture->observedSite = a_site;
		a_capture->observedMethod = a_method;
		const auto method = static_cast<Method>(a_method);
		const auto slot = method == Method::kDrawIndexedInstanced ? 20u : 12u + (method == Method::kDraw ? 1u : 0u);
		// Deliberately poison BOTH previously valid slots and the current
		// object's vtable. Original target must have been captured by value.
		a_capture->loadedTable[slot] = a_capture->poisonTable[slot];
		a_capture->currentTable[slot] = a_capture->poisonTable[slot];
		a_capture->vtable = a_capture->poisonTable;
	}

	std::uintptr_t CaptureTarget(Method a_method)
	{
		switch (a_method) {
		case Method::kDraw:
			return reinterpret_cast<std::uintptr_t>(&CaptureDraw);
		case Method::kDrawIndexed:
			return reinterpret_cast<std::uintptr_t>(&CaptureIndexed);
		case Method::kDrawIndexedInstanced:
			return reinterpret_cast<std::uintptr_t>(&CaptureInstanced);
		}
		std::abort();
	}

	struct COMEntryPolicy
	{
		inline static COMDrawTargets targets{};
		inline static std::uintptr_t caller{};
		inline static std::uintptr_t originalTarget{};
		inline static Method method{};
		inline static unsigned observations{};
		inline static Capture* expectedContext{};

		static COMDrawTargets Targets() noexcept { return targets; }
		static void Observe(ID3D11DeviceContext* a_context, std::uintptr_t a_target, std::uintptr_t a_caller, Method a_method) noexcept
		{
			assert(reinterpret_cast<Capture*>(a_context) == expectedContext);
			caller = a_caller;
			originalTarget = a_target;
			method = a_method;
			++observations;
			// Poison the current table after the entry captured its predecessor.
			expectedContext->vtable = expectedContext->poisonTable;
		}
	};

	using Bytes = std::vector<std::uint8_t>;

	void Append(Bytes& a_bytes, std::initializer_list<std::uint8_t> a_instructions)
	{
		a_bytes.insert(a_bytes.end(), a_instructions.begin(), a_instructions.end());
	}

	void Append32(Bytes& a_bytes, std::uint32_t a_value)
	{
		for (unsigned i = 0; i < 4; ++i)
			a_bytes.push_back(static_cast<std::uint8_t>(a_value >> (8 * i)));
	}

	void Append64(Bytes& a_bytes, std::uint64_t a_value)
	{
		for (unsigned i = 0; i < 8; ++i)
			a_bytes.push_back(static_cast<std::uint8_t>(a_value >> (8 * i)));
	}

	// Capture entry state without a stack frame or changing arithmetic flags.
	// Tail jump to the real typed C++ capture, preserving the six-argument ABI.
	Bytes BuildEntryProbe(Method a_method, std::uint32_t a_marker)
	{
		Bytes code{
			0x48, 0x89, 0x61, 0x08,  // mov [rcx+8],rsp
			0x4C, 0x8B, 0x1C, 0x24,  // mov r11,[rsp]
			0x4C, 0x89, 0x59, 0x10   // mov [rcx+16],r11
		};
		Append(code, { 0xC7, 0x41, 0x48 });
		Append32(code, a_marker);
		// OF, CF, ZF, SF, PF; AF is undefined after XOR and not compared.
		constexpr std::array<std::uint8_t, 5> conditions{ 0x90, 0x92, 0x94, 0x98, 0x9A };
		for (std::size_t i = 0; i < conditions.size(); ++i)
			Append(code, { 0x0F, conditions[i], 0x41, static_cast<std::uint8_t>(24 + i) });
		Append(code, { 0xFF, 0x25, 0, 0, 0, 0 });
		Append64(code, CaptureTarget(a_method));
		return code;
	}

	constexpr std::size_t kOriginal = 0;
	constexpr std::size_t kRedirected = 256;
	constexpr std::size_t kRelay = 512;
	constexpr std::size_t kProbe = 768;
	constexpr std::size_t kAlternateProbe = 832;
	constexpr std::size_t kPoisonProbe = 896;
	constexpr std::size_t kUnwind = 1024;
	constexpr std::size_t kAdapterUnwind = 1040;
	constexpr std::size_t kPageSize = 4096;
	constexpr std::uint32_t kContinuation = 0x12345678;
	constexpr std::uint32_t kCount = 17;
	constexpr std::uint32_t kStart = 71;
	constexpr std::uint32_t kFourth = 0xFFFFFFF9u;
	constexpr std::uint32_t kFifth = 0xFFFFFFD5u;
	constexpr std::uint32_t kSixth = 0x13579BDFu;
	constexpr std::uint32_t kEbp = 101;

	struct Caller
	{
		Bytes code;
		std::size_t windowOffset{};
	};

	Caller BuildCaller(RuntimeVersion a_version, const Anchor& a_anchor, std::uint32_t a_input, bool a_redirected, bool a_passThrough, std::uintptr_t a_base)
	{
		Caller caller;
		auto& code = caller.code;
		// Seven-byte prologue, described by the registered UNWIND_INFO.
		// Save RBP/R14; allocate shadow space and both stack arguments.
		Append(code, { 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x38 });
		// Save context outside shadow space and stack args.
		Append(code, { 0x48, 0x89, 0x4C, 0x24, 0x30 });
		Append(code, { 0xBD });  // mov ebp,imm32
		Append32(code, kEbp);
		Append(code, { 0x41, 0xBE });  // mov r14d,imm32
		Append32(code, a_input);
		Append(code, { 0xBA });  // mov edx,imm32
		Append32(code, kCount);
		Append(code, { 0x41, 0xB8 });  // mov r8d,imm32
		Append32(code, kStart);
		Append(code, { 0x41, 0xB9 });  // mov r9d,imm32
		Append32(code, kFourth);
		Append(code, { 0xC7, 0x44, 0x24, 0x20 });  // arg 5 at caller rsp+32
		Append32(code, kFifth);
		Append(code, { 0xC7, 0x44, 0x24, 0x28 });  // arg 6 at caller rsp+40
		Append32(code, kSixth);
		Append(code, { 0x4C, 0x8B, 0x11 });  // mov r10,[rcx]
		if (a_version == kAE && a_anchor.site == Site::kDynamic) {
			Append(code, { 0xB8 });  // mov eax,imm32: live LEA input
			Append32(code, a_input);
		} else {
			Append(code, { 0x49, 0x8B, 0xC2 });  // mov rax,r10
		}
		if (a_passThrough) {
			// Simulate a different current vtable after the engine loaded RAX/R10.
			Append(code, { 0x4C, 0x8B, 0x59, 0x40 });
			Append(code, { 0x4C, 0x89, 0x19 });
		}
		Append(code, { 0x44, 0x39, 0xC2 });  // cmp edx,r8d: seed nonzero CF
		caller.windowOffset = code.size();
		if (a_redirected && a_passThrough) {
			const auto patch = BuildEndAlignedCallPatch(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize,
				a_anchor.Window(), a_base + kRedirected + caller.windowOffset, a_base + kRelay);
			assert(patch);
			code.insert(code.end(), patch->bytes.begin(), patch->bytes.begin() + patch->size);
		} else if (a_redirected) {
			Append(code, { 0xE8 });
			const auto next = kRedirected + code.size() + sizeof(std::uint32_t);
			assert(kRelay > next);
			Append32(code, static_cast<std::uint32_t>(kRelay - next));
			code.insert(code.end(), a_anchor.windowSize - 5, 0x90);
		} else {
			code.insert(code.end(), a_anchor.Window().begin(), a_anchor.Window().end());
		}
		// Both calls must resume through the original continuation. The legacy
		// byte test uses CALL5 first; the pass-through case puts CALL5 last.
		// RCX is volatile across the typed capture; recover it from our frame.
		Append(code, { 0x48, 0x8B, 0x4C, 0x24, 0x30 });
		Append(code, { 0xC7, 0x41, 0x20 });
		Append32(code, kContinuation);
		Append(code, { 0x48, 0x83, 0xC4, 0x38, 0x41, 0x5E, 0x5D, 0xC3 });
		return caller;
	}

	std::array<std::uint32_t, 5> ExpectedArguments(RuntimeVersion a_version, const Anchor& a_anchor, std::uint32_t a_input)
	{
		auto count = kCount;
		auto start = kStart;
		if (a_anchor.method == Method::kDrawIndexedInstanced)
			return { count, start, kFourth, kFifth, kSixth };
		if (a_version == kOG) {
			switch (a_anchor.site) {
			case Site::kTriShapeIndexed:
			case Site::kIndexedRoute:
			case Site::kLargeIndices:
			case Site::kDynamic:
				start = kEbp;
				break;
			case Site::kTriShapeNonIndexed:
			case Site::kParticle:
				start = 0;
				break;
			default:
				break;
			}
		} else if (a_anchor.site == Site::kDynamic) {
			count = a_input * 3u;
		} else if (a_anchor.site == Site::kParticle) {
			count = a_input * 6u;
		}
		if (a_anchor.method == Method::kDraw)
			return { count, start, 0, 0, 0 };
		return { count, start, kFourth, 0, 0 };
	}

	void ExecuteCase(RuntimeVersion a_version, const Anchor& a_anchor, std::uint32_t a_input, bool a_passThrough, bool a_observe = false)
	{
		auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
		assert(page);
		const auto base = reinterpret_cast<std::uintptr_t>(page);
		const auto original = BuildCaller(a_version, a_anchor, a_input, false, a_passThrough, base);
		const auto redirected = BuildCaller(a_version, a_anchor, a_input, true, a_passThrough, base);
		const auto probe = BuildEntryProbe(a_anchor.method, 1);
		const auto alternateProbe = BuildEntryProbe(a_anchor.method, 2);
		auto relay = BuildRelayPlan(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize, a_anchor.Window(), base + kProbe);
		if (a_passThrough)
			relay = BuildPassThroughRelayPlan(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize, a_anchor.Window());
		assert(relay);
		assert(!a_observe || a_passThrough);
		const auto adapter = BuildObserverAdapterPlan(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize,
			a_anchor.Window(), reinterpret_cast<std::uintptr_t>(&Observe));
		assert(adapter);
		const auto poisonProbe = BuildEntryProbe(a_anchor.method, 3);
		const auto write = [&](std::size_t a_offset, std::span<const std::uint8_t> a_bytes, std::size_t a_limit) {
			assert(a_offset + a_bytes.size() <= a_limit);
			std::memcpy(page + a_offset, a_bytes.data(), a_bytes.size());
		};
		write(kOriginal, original.code, kRedirected);
		write(kRedirected, redirected.code, kRelay);
		if (a_observe)
			write(kRelay, std::span<const std::uint8_t>(adapter->bytes).first(adapter->size), kProbe);
		else
			write(kRelay, std::span<const std::uint8_t>(relay->bytes).first(relay->size), kProbe);
		write(kProbe, probe, kAlternateProbe);
		write(kAlternateProbe, alternateProbe, kPoisonProbe);
		write(kPoisonProbe, poisonProbe, kUnwind);
		write(kAdapterUnwind, adapter->unwind, kPageSize);

		// Version 1, prologue 7, three unwind codes, no frame register.
		// UWOP_ALLOC_SMALL 0x38, UWOP_PUSH_NONVOL R14, UWOP_PUSH_NONVOL RBP.
		constexpr std::array<std::uint8_t, 12> unwind{ 1, 7, 3, 0, 7, 0x62, 3, 0xE0, 1, 0x50, 0, 0 };
		write(kUnwind, unwind, kPageSize);
		RUNTIME_FUNCTION functions[3]{};
		functions[0].BeginAddress = static_cast<DWORD>(kOriginal);
		functions[0].EndAddress = static_cast<DWORD>(kOriginal + original.code.size());
		functions[0].UnwindData = static_cast<DWORD>(kUnwind);
		functions[1].BeginAddress = static_cast<DWORD>(kRedirected);
		functions[1].EndAddress = static_cast<DWORD>(kRedirected + redirected.code.size());
		functions[1].UnwindData = static_cast<DWORD>(kUnwind);
		functions[2].BeginAddress = static_cast<DWORD>(kRelay);
		functions[2].EndAddress = static_cast<DWORD>(kRelay + adapter->size);
		functions[2].UnwindData = static_cast<DWORD>(kAdapterUnwind);

		DWORD oldProtection{};
		assert(VirtualProtect(page, kPageSize, PAGE_EXECUTE_READ, &oldProtection));
		assert(FlushInstructionCache(GetCurrentProcess(), page, kPageSize));
		assert(RtlAddFunctionTable(functions, a_observe ? 3 : 2, base));
		DWORD64 unwindBase{};
		assert(RtlLookupFunctionEntry(base + kOriginal + original.windowOffset, &unwindBase, nullptr) == &functions[0]);
		assert(unwindBase == base);
		assert(RtlLookupFunctionEntry(base + kRedirected + redirected.windowOffset, &unwindBase, nullptr) == &functions[1]);
		assert(unwindBase == base);

		if (a_observe) {
			const auto pc = base + kRelay + adapter->observerReturnOffset;
			assert(RtlLookupFunctionEntry(pc, &unwindBase, nullptr) == &functions[2]);
			assert(unwindBase == base);
			// Exercise the actual OS unwinder on an artificial body frame.
			alignas(16) std::array<DWORD64, 32> stack{};
			constexpr DWORD64 savedRbp = 0x123456789ABCULL;
			const auto returnAddress = base + kRedirected + redirected.windowOffset + a_anchor.windowSize;
			stack[19] = savedRbp;
			stack[20] = returnAddress;
			CONTEXT context{};
			context.ContextFlags = CONTEXT_FULL;
			context.Rsp = reinterpret_cast<DWORD64>(&stack[7]);
			context.Rbp = context.Rsp;
			context.Rip = pc;
			PVOID handlerData{};
			DWORD64 establisherFrame{};
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, pc, &functions[2], &context, &handlerData, &establisherFrame, nullptr);
			assert(context.Rip == returnAddress);
			assert(context.Rsp == reinterpret_cast<DWORD64>(&stack[21]));
			assert(context.Rbp == savedRbp);
		}

		std::array<std::uintptr_t, 21> table{};
		const auto slot = a_anchor.method == Method::kDrawIndexedInstanced ? 20u : 12u + (a_anchor.method == Method::kDraw ? 1u : 0u);
		table[slot] = base + kProbe;
		Capture reference{ table.data() };
		Capture observed{ table.data() };
		auto alternateTable = table;
		alternateTable[slot] = base + kAlternateProbe;
		reference.alternateVtable = alternateTable.data();
		observed.alternateVtable = alternateTable.data();
		auto poisonTable = table;
		poisonTable[slot] = base + kPoisonProbe;
		observed.loadedTable = table.data();
		observed.currentTable = alternateTable.data();
		observed.poisonTable = poisonTable.data();
		using Entry = void (*)(Capture*);
		reinterpret_cast<Entry>(base + kOriginal)(&reference);
		reinterpret_cast<Entry>(base + kRedirected)(&observed);
		assert(reference.calls == 1 && observed.calls == 1);
		assert(reference.method == a_anchor.method && observed.method == a_anchor.method);
		assert(reference.args == ExpectedArguments(a_version, a_anchor, a_input));
		assert(observed.args == reference.args);
		assert(observed.flags == reference.flags);
		assert((reference.entryRsp & 15u) == 8 && (observed.entryRsp & 15u) == 8);
		assert(reference.returnAddress == base + kOriginal + original.windowOffset + a_anchor.windowSize);
		const auto returnOffset = a_passThrough ? a_anchor.windowSize : 5u;
		assert(observed.returnAddress == base + kRedirected + redirected.windowOffset + returnOffset);
		// Only the four AE MOV RAX,[RCX] windows should read the alternate table.
		const auto expectedMarker = a_passThrough && a_anchor.bytes[0] == 0x48 ? 2u : 1u;
		assert(reference.targetMarker == expectedMarker && observed.targetMarker == expectedMarker);
		assert(reference.observations == 0);
		if (a_observe) {
			assert(observed.observations == 1);
			assert(observed.observedTarget == base + (expectedMarker == 2 ? kAlternateProbe : kProbe));
			assert(observed.observedSite == static_cast<std::uint32_t>(a_anchor.site));
			assert(observed.observedMethod == static_cast<std::uint32_t>(a_anchor.method));
			assert(observed.vtable == poisonTable.data());
			assert(table[slot] == poisonTable[slot] && alternateTable[slot] == poisonTable[slot]);
		} else {
			assert(observed.observations == 0);
			if (a_passThrough)
				assert(reference.vtable == alternateTable.data() && observed.vtable == alternateTable.data());
		}
		assert(reference.continuation == kContinuation && observed.continuation == kContinuation);
		// Exercise the actual unpatched engine CALL instruction against a
		// private table whose slot points at the compiler-generated COM entry.
		// Unlike the generated adapter, no original flags contract is asserted
		// beyond the normal Win64 ABI at this public COM boundary.
		if (!a_passThrough && !a_observe) {
			using Thunk = COMDrawEntry<COMEntryPolicy>;
			auto privateTable = table;
			COMEntryPolicy::targets = { reinterpret_cast<std::uintptr_t>(table.data()),
				reinterpret_cast<DrawIndexedTarget>(base + kProbe),
				reinterpret_cast<DrawTarget>(base + kProbe),
				reinterpret_cast<DrawIndexedInstancedTarget>(base + kProbe) };
			COMEntryPolicy::caller = 0;
			COMEntryPolicy::originalTarget = 0;
			COMEntryPolicy::observations = 0;
			Capture direct{ privateTable.data() };
			direct.poisonTable = poisonTable.data();
			COMEntryPolicy::expectedContext = &direct;
			switch (a_anchor.method) {
			case Method::kDrawIndexed:
				privateTable[slot] = reinterpret_cast<std::uintptr_t>(&Thunk::Indexed);
				break;
			case Method::kDraw:
				privateTable[slot] = reinterpret_cast<std::uintptr_t>(&Thunk::Draw);
				break;
			case Method::kDrawIndexedInstanced:
				privateTable[slot] = reinterpret_cast<std::uintptr_t>(&Thunk::Instanced);
				break;
			}
			reinterpret_cast<Entry>(base + kOriginal)(&direct);
			const auto expectedCaller = base + kOriginal + original.windowOffset + a_anchor.windowSize;
			assert(COMEntryPolicy::caller == expectedCaller);
			assert(COMEntryPolicy::originalTarget == base + kProbe);
			assert(COMEntryPolicy::method == a_anchor.method && COMEntryPolicy::observations == 1);
			assert(direct.calls == 1 && direct.args == reference.args && direct.method == reference.method);
			assert(direct.targetMarker == 1 && direct.vtable == poisonTable.data());
			assert(direct.continuation == kContinuation && (direct.entryRsp & 15u) == 8);
			// Synthetic image base maps this fixture continuation to the real
			// runtime-specific RVA. This is not live-image validation.
			const auto syntheticBase = expectedCaller - a_anchor.ResumeRva();
			assert(ResolveCOMDrawSite(a_version, syntheticBase, 0x4000000, COMEntryPolicy::caller, a_anchor.method) == a_anchor.site);
			COMEntryPolicy::expectedContext = nullptr;
			COMEntryPolicy::targets = {};
		}
		assert(RtlDeleteFunctionTable(functions));
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}
}

int main()
{
	// Private data-only transaction: successful group and a foreign second
	// slot must restore the first without clobbering the foreign value.
	std::array<void*, 3> slots{ reinterpret_cast<void*>(1), reinterpret_cast<void*>(2), reinterpret_cast<void*>(3) };
	const std::array patches{
		COMSlotPatch{ &slots[0], reinterpret_cast<void*>(1), reinterpret_cast<void*>(4) },
		COMSlotPatch{ &slots[1], reinterpret_cast<void*>(2), reinterpret_cast<void*>(5) },
		COMSlotPatch{ &slots[2], reinterpret_cast<void*>(3), reinterpret_cast<void*>(6) }
	};
	slots[1] = reinterpret_cast<void*>(7);
	assert(InstallCOMSlots(patches) == COMSlotInstallResult::kRolledBack);
	assert(slots[0] == reinterpret_cast<void*>(1) && slots[1] == reinterpret_cast<void*>(7) && slots[2] == reinterpret_cast<void*>(3));
	slots[1] = reinterpret_cast<void*>(2);
	assert(InstallCOMSlots(patches) == COMSlotInstallResult::kInstalled);
	assert(slots[0] == reinterpret_cast<void*>(4) && slots[1] == reinterpret_cast<void*>(5) && slots[2] == reinterpret_cast<void*>(6));
	// Values exercise normal arithmetic and 32-bit wraparound/overflow.
	for (const auto version : { kOG, kAE }) {
		for (const auto& anchor : SelectAnchors(version)) {
			for (const auto input : { 19u, 0x40000001u, 0xFFFFFFFFu }) {
				ExecuteCase(version, anchor, input, false);
				ExecuteCase(version, anchor, input, true);
				ExecuteCase(version, anchor, input, true, true);
			}
		}
	}
}
