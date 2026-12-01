#include "Render/ExactDrawAnchorContract.h"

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
	constexpr std::size_t kProbe = 576;
	constexpr std::size_t kAlternateProbe = 640;
	constexpr std::size_t kUnwind = 768;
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
			Append(code, { 0x4C, 0x8B, 0x59, 0x40 });  // mov r11,[rcx+64]
			Append(code, { 0x4C, 0x89, 0x19 });  // mov [rcx],r11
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

	void ExecuteCase(RuntimeVersion a_version, const Anchor& a_anchor, std::uint32_t a_input, bool a_passThrough)
	{
		auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
		assert(page);
		const auto base = reinterpret_cast<std::uintptr_t>(page);
		const auto original = BuildCaller(a_version, a_anchor, a_input, false, a_passThrough, base);
		const auto redirected = BuildCaller(a_version, a_anchor, a_input, true, a_passThrough, base);
		const auto probe = BuildEntryProbe(a_anchor.method, 1);
		const auto alternateProbe = BuildEntryProbe(a_anchor.method, 2);
		const auto relay = a_passThrough ? BuildPassThroughRelayPlan(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize, a_anchor.Window()) :
		                                  BuildRelayPlan(a_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize, a_anchor.Window(), base + kProbe);
		assert(relay);
		const auto write = [&](std::size_t a_offset, std::span<const std::uint8_t> a_bytes, std::size_t a_limit) {
			assert(a_offset + a_bytes.size() <= a_limit);
			std::memcpy(page + a_offset, a_bytes.data(), a_bytes.size());
		};
		write(kOriginal, original.code, kRedirected);
		write(kRedirected, redirected.code, kRelay);
		write(kRelay, std::span<const std::uint8_t>(relay->bytes).first(relay->size), kProbe);
		write(kProbe, probe, kAlternateProbe);
		write(kAlternateProbe, alternateProbe, kUnwind);

		// Version 1, prologue 7, three unwind codes, no frame register.
		// UWOP_ALLOC_SMALL 0x38, UWOP_PUSH_NONVOL R14, UWOP_PUSH_NONVOL RBP.
		constexpr std::array<std::uint8_t, 12> unwind{ 1, 7, 3, 0, 7, 0x62, 3, 0xE0, 1, 0x50, 0, 0 };
		write(kUnwind, unwind, kPageSize);
		RUNTIME_FUNCTION functions[2]{};
		functions[0].BeginAddress = static_cast<DWORD>(kOriginal);
		functions[0].EndAddress = static_cast<DWORD>(kOriginal + original.code.size());
		functions[0].UnwindData = static_cast<DWORD>(kUnwind);
		functions[1].BeginAddress = static_cast<DWORD>(kRedirected);
		functions[1].EndAddress = static_cast<DWORD>(kRedirected + redirected.code.size());
		functions[1].UnwindData = static_cast<DWORD>(kUnwind);

		DWORD oldProtection{};
		assert(VirtualProtect(page, kPageSize, PAGE_EXECUTE_READ, &oldProtection));
		assert(FlushInstructionCache(GetCurrentProcess(), page, kPageSize));
		assert(RtlAddFunctionTable(functions, 2, base));
		DWORD64 unwindBase{};
		assert(RtlLookupFunctionEntry(base + kOriginal + original.windowOffset, &unwindBase, nullptr) == &functions[0]);
		assert(unwindBase == base);
		assert(RtlLookupFunctionEntry(base + kRedirected + redirected.windowOffset, &unwindBase, nullptr) == &functions[1]);
		assert(unwindBase == base);

		std::array<std::uintptr_t, 21> table{};
		const auto slot = a_anchor.method == Method::kDrawIndexedInstanced ? 20u : 12u + (a_anchor.method == Method::kDraw ? 1u : 0u);
		table[slot] = base + kProbe;
		Capture reference{ table.data() };
		Capture observed{ table.data() };
		auto alternateTable = table;
		alternateTable[slot] = base + kAlternateProbe;
		reference.alternateVtable = alternateTable.data();
		observed.alternateVtable = alternateTable.data();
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
		if (a_passThrough)
			assert(reference.vtable == alternateTable.data() && observed.vtable == alternateTable.data());
		assert(reference.continuation == kContinuation && observed.continuation == kContinuation);
		assert(RtlDeleteFunctionTable(functions));
		assert(VirtualFree(page, 0, MEM_RELEASE));
	}
}

int main()
{
	// Values exercise normal arithmetic and 32-bit wraparound/overflow.
	for (const auto version : { kOG, kAE }) {
		for (const auto& anchor : SelectAnchors(version)) {
			for (const auto input : { 19u, 0x40000001u, 0xFFFFFFFFu }) {
				ExecuteCase(version, anchor, input, false);
				ExecuteCase(version, anchor, input, true);
			}
		}
	}
}
