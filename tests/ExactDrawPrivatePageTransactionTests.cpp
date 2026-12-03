#include "Render/ExactDrawInstallTransaction.h"
#include "Render/ExactDrawObserverAdapter.h"

#include <Windows.h>
#include <cstring>

#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

namespace
{
	using namespace cs::engine::face_transport::exact_draw;

	// Private, never-published test allocation. No engine image, game thread
	// suspension, or production lease is represented by this fixture.
	constexpr std::size_t kPage = 0x1000;
	constexpr std::size_t kReservation = 0x2000000;
	constexpr std::size_t kRelayPage = 0x1F00000;
	constexpr std::size_t kRelayStride = 0x100;
	constexpr std::size_t kUnwindOffset = 0xC0;

	enum class Fault
	{
		kNone,
		kBeforeProtect,
		kAfterProtect,
		kPartialCopy,
		kRestore,
		kFlush
	};

	void Observe(void*, std::uintptr_t, std::uint32_t, std::uint32_t) noexcept {}

	struct PageState
	{
		std::uint8_t* address{};
		bool temporaryWritable{};
	};

	class PrivateBackend
	{
	public:
		explicit PrivateBackend(RuntimeVersion a_version) : _version(a_version)
		{
			SYSTEM_INFO info{};
			GetSystemInfo(&info);
			assert(info.dwPageSize == kPage);
			_base = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kReservation, MEM_RESERVE, PAGE_NOACCESS));
			assert(_base);
			assert(SelectAnchors(_version).size() == kSiteCount);
			for (const auto& anchor : SelectAnchors(_version)) {
				const auto index = static_cast<std::size_t>(anchor.site);
				auto* address = _base + anchor.functionRva + anchor.windowOffset;
				const auto pageRva = (anchor.functionRva + anchor.windowOffset) & ~(kPage - 1);
				auto* page = _base + pageRva;
				assert(address + anchor.windowSize <= page + kPage);
				auto* state = FindPage(page);
				if (!state) {
					assert(_pageCount < _pages.size());
					assert(VirtualAlloc(page, kPage, MEM_COMMIT, PAGE_READWRITE) == page);
					state = &_pages[_pageCount++];
					state->address = page;
					std::memset(page, 0xCC, kPage);
				}
				std::memcpy(address, anchor.Window().data(), anchor.windowSize);
				auto* relay = _base + kRelayPage + index * kRelayStride;
				prepared[index] = { anchor.site, anchor.addressId, anchor.functionRva, anchor.functionSize, reinterpret_cast<std::uintptr_t>(relay) };
			}
			for (std::size_t i = 0; i < _pageCount; ++i) {
				DWORD old{};
				assert(VirtualProtect(_pages[i].address, kPage, PAGE_EXECUTE_READ, &old));
				assert(old == PAGE_READWRITE);
			}
			assert(VirtualAlloc(_base + kRelayPage, kPage, MEM_COMMIT, PAGE_READWRITE) == _base + kRelayPage);
			for (const auto& anchor : SelectAnchors(_version)) {
				const auto index = static_cast<std::size_t>(anchor.site);
				auto* relay = _base + kRelayPage + index * kRelayStride;
				const auto plan = BuildPlan(anchor);
				assert(plan);
				assert(plan->size <= kUnwindOffset);
				std::memcpy(relay, plan->bytes.data(), plan->size);
				std::memcpy(relay + kUnwindOffset, plan->unwind.data(), plan->unwind.size());
				_functions[index].BeginAddress = static_cast<DWORD>(kRelayPage + index * kRelayStride);
				_functions[index].EndAddress = _functions[index].BeginAddress + plan->size;
				_functions[index].UnwindData = _functions[index].BeginAddress + static_cast<DWORD>(kUnwindOffset);
			}
			DWORD old{};
			assert(VirtualProtect(_base + kRelayPage, kPage, PAGE_EXECUTE_READ, &old));
			assert(old == PAGE_READWRITE);
			assert(FlushInstructionCache(GetCurrentProcess(), _base + kRelayPage, kPage));
			assert(RtlAddFunctionTable(_functions.data(), static_cast<DWORD>(_functions.size()), Base()));
		}

		~PrivateBackend()
		{
			// The synthetic allocation is never executed or exposed to other
			// threads, even in an unrecoverable transaction test.
			assert(RtlDeleteFunctionTable(_functions.data()));
			assert(VirtualFree(_base, 0, MEM_RELEASE));
		}

		PrivateBackend(const PrivateBackend&) = delete;
		PrivateBackend& operator=(const PrivateBackend&) = delete;

		std::uint64_t Base() const noexcept { return reinterpret_cast<std::uintptr_t>(_base); }
		bool LeaseHeld() const noexcept { return true; }

		std::optional<ObserverAdapterPlan> BuildPlan(const Anchor& a_anchor) const noexcept
		{
			return BuildObserverAdapterPlan(_version, a_anchor.site, a_anchor.functionRva, a_anchor.functionSize,
				a_anchor.Window(), reinterpret_cast<std::uintptr_t>(&Observe));
		}

		bool VerifyPreparedRelay(const PreparedSite& a_site) noexcept
		{
			const auto* anchor = SelectAnchor(_version, a_site.site);
			if (!anchor)
				return false;
			const auto index = static_cast<std::size_t>(a_site.site);
			auto* relay = _base + kRelayPage + index * kRelayStride;
			if (a_site.relayAddress != reinterpret_cast<std::uintptr_t>(relay) || !HasProtection(relay, PAGE_EXECUTE_READ))
				return false;
			const auto plan = BuildPlan(*anchor);
			if (!plan)
				return false;
			if (std::memcmp(relay, plan->bytes.data(), plan->size) != 0 || std::memcmp(relay + kUnwindOffset, plan->unwind.data(), plan->unwind.size()) != 0)
				return false;
			DWORD64 imageBase{};
			const auto* entry = RtlLookupFunctionEntry(a_site.relayAddress + plan->observerReturnOffset, &imageBase, nullptr);
			return entry == &_functions[index] && imageBase == Base();
		}

		bool Read(std::uint64_t a_address, std::span<std::uint8_t> a_output) noexcept
		{
			auto* page = WindowPage(a_address, a_output.size());
			if (!page || !HasProtection(page->address, page->temporaryWritable ? PAGE_READWRITE : PAGE_EXECUTE_READ))
				return false;
			std::memcpy(a_output.data(), reinterpret_cast<const void*>(a_address), a_output.size());
			return true;
		}

		bool Write(std::uint64_t a_address, std::span<const std::uint8_t> a_bytes) noexcept
		{
			auto* page = WindowPage(a_address, a_bytes.size());
			if (!page)
				return false;
			const auto call = ++writes;
			const auto injected = call == failAt || call == failAgain ? fault : Fault::kNone;
			// Accept temporary RW only if this fixture owns the earlier
			// protection transition. The baseline is always the original RX.
			const DWORD expected = page->temporaryWritable ? PAGE_READWRITE : PAGE_EXECUTE_READ;
			if (!HasProtection(page->address, expected) || injected == Fault::kBeforeProtect)
				return false;
			if (!page->temporaryWritable) {
				DWORD old{};
				if (!VirtualProtect(page->address, kPage, PAGE_READWRITE, &old))
					return false;
				page->temporaryWritable = true;
				if (old != PAGE_EXECUTE_READ)
					return false;
			}
			if (injected == Fault::kAfterProtect)
				return false;
			auto* destination = reinterpret_cast<void*>(a_address);
			if (injected == Fault::kPartialCopy) {
				std::memcpy(destination, a_bytes.data(), 3);
			} else {
				std::memcpy(destination, a_bytes.data(), a_bytes.size());
			}
			if (injected == Fault::kRestore)
				return false;
			DWORD old{};
			if (!VirtualProtect(page->address, kPage, PAGE_EXECUTE_READ, &old))
				return false;
			page->temporaryWritable = false;
			const bool correct = old == PAGE_READWRITE && HasProtection(page->address, PAGE_EXECUTE_READ);
			if (injected == Fault::kFlush)
				return false;
			const bool flushed = FlushInstructionCache(GetCurrentProcess(), page->address, kPage) != 0;
			return correct && flushed && injected != Fault::kPartialCopy;
		}

		bool AllExecutable() const noexcept
		{
			for (std::size_t i = 0; i < _pageCount; ++i) {
				if (_pages[i].temporaryWritable || !HasProtection(_pages[i].address, PAGE_EXECUTE_READ))
					return false;
			}
			return HasProtection(_base + kRelayPage, PAGE_EXECUTE_READ);
		}

		std::array<PreparedSite, kSiteCount> prepared{};
		std::size_t writes{};
		std::size_t failAt{};
		std::size_t failAgain{};
		Fault fault{};

	private:
		PageState* FindPage(std::uint8_t* a_address) noexcept
		{
			for (std::size_t i = 0; i < _pageCount; ++i) {
				if (_pages[i].address == a_address)
					return &_pages[i];
			}
			return nullptr;
		}

		PageState* WindowPage(std::uint64_t a_address, std::size_t a_size) noexcept
		{
			for (const auto& anchor : SelectAnchors(_version)) {
				if (a_address == Base() + anchor.functionRva + anchor.windowOffset && a_size == anchor.windowSize) {
					const auto offset = (anchor.functionRva + anchor.windowOffset) & ~(kPage - 1);
					return FindPage(_base + offset);
				}
			}
			return nullptr;
		}

		bool HasProtection(const void* a_address, DWORD a_expected) const noexcept
		{
			MEMORY_BASIC_INFORMATION info{};
			return VirtualQuery(a_address, &info, sizeof(info)) == sizeof(info) &&
			       info.AllocationBase == _base && info.State == MEM_COMMIT && info.Type == MEM_PRIVATE && info.Protect == a_expected;
		}

		RuntimeVersion _version;
		std::uint8_t* _base{};
		std::array<PageState, kSiteCount> _pages{};
		std::size_t _pageCount{};
		std::array<RUNTIME_FUNCTION, kSiteCount> _functions{};
	};

	InstallReport Install(RuntimeVersion a_version, PrivateBackend& a_backend)
	{
		return InstallExactDrawGroup(a_version, a_backend.Base(), a_backend.prepared, a_backend);
	}

	void CheckWindows(RuntimeVersion a_version, PrivateBackend& a_backend, bool a_installed)
	{
		assert(a_backend.AllExecutable());
		for (const auto& anchor : SelectAnchors(a_version)) {
			const auto index = static_cast<std::size_t>(anchor.site);
			const auto address = a_backend.Base() + anchor.functionRva + anchor.windowOffset;
			std::array<std::uint8_t, 9> actual{};
			const auto observed = std::span<std::uint8_t>(actual).first(anchor.windowSize);
			assert(a_backend.Read(address, observed));
			if (a_installed) {
				const auto patch = BuildEndAlignedCallPatch(a_version, anchor.site, anchor.functionRva, anchor.functionSize,
					anchor.Window(), address, a_backend.prepared[index].relayAddress);
				assert(patch);
				const auto expected = std::span<const std::uint8_t>(patch->bytes).first(patch->size);
				assert(std::ranges::equal(observed, expected));
			} else {
				assert(std::ranges::equal(observed, anchor.Window()));
			}
		}
	}

	void TestVersion(RuntimeVersion a_version)
	{
		{
			PrivateBackend backend(a_version);
			CheckWindows(a_version, backend, false);
			const auto result = Install(a_version, backend);
			assert(result.result == InstallResult::kInstalled && result.attempted == kSiteCount);
			CheckWindows(a_version, backend, true);
			assert(Install(a_version, backend).result == InstallResult::kRejected && backend.writes == kSiteCount);
		}
		for (std::size_t i = 1; i <= kSiteCount; ++i) {
			for (const auto fault : { Fault::kBeforeProtect, Fault::kAfterProtect, Fault::kPartialCopy, Fault::kRestore, Fault::kFlush }) {
				PrivateBackend backend(a_version);
				backend.failAt = i;
				backend.fault = fault;
				const auto result = Install(a_version, backend);
				assert(result.result == InstallResult::kRolledBack && result.attempted == i && result.restored == i);
				assert(backend.writes == 2 * i);
				CheckWindows(a_version, backend, false);
			}
		}
		{
			PrivateBackend backend(a_version);
			backend.failAt = 1;
			backend.failAgain = 2;
			backend.fault = Fault::kRestore;
			const auto result = Install(a_version, backend);
			assert(result.result == InstallResult::kUnrecoverable && result.restored == 0);
			assert(!backend.AllExecutable());
		}
		{
			PrivateBackend backend(a_version);
			backend.prepared[0].relayAddress += 1;
			assert(Install(a_version, backend).result == InstallResult::kRejected);
			assert(backend.writes == 0);
			CheckWindows(a_version, backend, false);
		}
	}
}

int main()
{
	TestVersion(kOG);
	TestVersion(kAE);
}
