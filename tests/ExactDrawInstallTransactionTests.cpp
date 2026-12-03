#include "Render/ExactDrawInstallTransaction.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif
#include <cassert>

namespace
{
	using namespace cs::engine::face_transport::exact_draw;
	constexpr std::uint64_t kBase = 0x140000000ULL;

	enum class Fault
	{
		kNone,
		kBefore,
		kPartial,
		kAfter,
		kCorrupt,
		kLeaseLost
	};

	struct MockBackend
	{
		std::array<PreparedSite, kSiteCount> prepared{};
		std::array<std::array<std::uint8_t, 9>, kSiteCount> windows{};
		std::array<std::size_t, 2 * kSiteCount> writeOrder{};
		std::size_t writes{};
		std::size_t reads{};
		std::size_t failWrite{};
		std::size_t failRead{};
		std::size_t failRollback{};
		std::size_t rejectRelay{};
		Fault fault{};
		bool lease = true;

		explicit MockBackend(RuntimeVersion a_version)
		{
			for (const auto& anchor : SelectAnchors(a_version)) {
				const auto index = static_cast<std::size_t>(anchor.site);
				prepared[index] = { anchor.site, anchor.addressId, anchor.functionRva, anchor.functionSize, kBase + 0x4000000 + 256 * index };
				windows[index] = anchor.bytes;
			}
		}

		bool LeaseHeld() const noexcept { return lease; }

		bool VerifyPreparedRelay(const PreparedSite& a_site) const noexcept
		{
			return static_cast<std::size_t>(a_site.site) + 1 != rejectRelay;
		}

		std::size_t Index(std::uint64_t a_address, std::size_t a_size) const noexcept
		{
			for (std::size_t i = 0; i < prepared.size(); ++i) {
				const auto& entry = prepared[i];
				for (const auto version : { kOG, kAE }) {
					const auto* anchor = SelectAnchor(version, entry.site);
					if (anchor && entry.functionRva == anchor->functionRva && a_address == kBase + anchor->functionRva + anchor->windowOffset && a_size == anchor->windowSize)
						return i;
				}
			}
			assert(false);
			return kSiteCount;
		}

		bool Read(std::uint64_t a_address, std::span<std::uint8_t> a_output) noexcept
		{
			assert(lease);
			if (++reads == failRead)
				return false;
			const auto index = Index(a_address, a_output.size());
			std::ranges::copy_n(windows[index].begin(), a_output.size(), a_output.begin());
			return true;
		}

		bool Write(std::uint64_t a_address, std::span<const std::uint8_t> a_bytes) noexcept
		{
			assert(lease && writes < writeOrder.size());
			const auto index = Index(a_address, a_bytes.size());
			writeOrder[writes++] = index;
			if (writes == failRollback)
				return false;
			auto& window = windows[index];
			if (writes == failWrite) {
				switch (fault) {
				case Fault::kBefore:
					return false;
				case Fault::kPartial:
					std::ranges::copy(a_bytes.first(3), window.begin());
					return false;
				case Fault::kAfter:
					std::ranges::copy(a_bytes, window.begin());
					return false;
				case Fault::kCorrupt:
					std::ranges::copy(a_bytes, window.begin());
					window[0] ^= 1;
					return true;
				case Fault::kLeaseLost:
					std::ranges::copy(a_bytes, window.begin());
					lease = false;
					return false;
				default:
					break;
				}
			}
			std::ranges::copy(a_bytes, window.begin());
			return true;
		}
	};

	InstallReport Install(RuntimeVersion a_version, MockBackend& a_backend)
	{
		return InstallExactDrawGroup(a_version, kBase, a_backend.prepared, a_backend);
	}

	void CheckRestored(RuntimeVersion a_version, const MockBackend& a_backend)
	{
		for (const auto& anchor : SelectAnchors(a_version))
			assert(std::ranges::equal(anchor.Window(), std::span<const std::uint8_t>(a_backend.windows[static_cast<std::size_t>(anchor.site)]).first(anchor.windowSize)));
	}

	void CheckRollback(RuntimeVersion a_version, const MockBackend& a_backend, const InstallReport& a_report, std::size_t a_attempted)
	{
		assert(a_report.result == InstallResult::kRolledBack);
		assert(a_report.attempted == a_attempted && a_report.restored == a_attempted);
		assert(a_backend.writes == 2 * a_attempted);
		for (std::size_t i = 0; i < a_attempted; ++i) {
			assert(a_backend.writeOrder[i] == i);
			assert(a_backend.writeOrder[a_attempted + i] == a_attempted - i - 1);
		}
		CheckRestored(a_version, a_backend);
	}

	void TestVersion(RuntimeVersion a_version)
	{
		MockBackend success(a_version);
		const auto installed = Install(a_version, success);
		assert(installed.result == InstallResult::kInstalled && installed.attempted == kSiteCount && installed.restored == 0);
		for (const auto& anchor : SelectAnchors(a_version)) {
			const auto index = static_cast<std::size_t>(anchor.site);
			const auto& prepared = success.prepared[index];
			const auto patch = BuildEndAlignedCallPatch(a_version, anchor.site, anchor.functionRva, anchor.functionSize, anchor.Window(),
				kBase + anchor.functionRva + anchor.windowOffset, prepared.relayAddress);
			assert(patch);
			const auto observed = std::span<const std::uint8_t>(success.windows[index]).first(anchor.windowSize);
			const auto expected = std::span<const std::uint8_t>(patch->bytes).first(patch->size);
			assert(std::ranges::equal(observed, expected));
		}
		// Already-patched windows are rejected without touching them.
		assert(Install(a_version, success).result == InstallResult::kRejected);
		assert(success.writes == kSiteCount);

		for (std::size_t i = 1; i <= kSiteCount; ++i) {
			MockBackend mismatch(a_version);
			mismatch.windows[i - 1][0] ^= 1;
			assert(Install(a_version, mismatch).result == InstallResult::kRejected && mismatch.writes == 0);

			MockBackend relay(a_version);
			relay.rejectRelay = i;
			assert(Install(a_version, relay).result == InstallResult::kRejected && relay.writes == 0);

			MockBackend readFailure(a_version);
			readFailure.failRead = i;
			assert(Install(a_version, readFailure).result == InstallResult::kRejected && readFailure.writes == 0);

			for (const auto fault : { Fault::kBefore, Fault::kPartial, Fault::kAfter, Fault::kCorrupt }) {
				MockBackend failure(a_version);
				failure.failWrite = i;
				failure.fault = fault;
				CheckRollback(a_version, failure, Install(a_version, failure), i);
			}

			MockBackend beforeWrite(a_version);
			beforeWrite.failRead = kSiteCount + 2 * i - 1;
			const auto before = Install(a_version, beforeWrite);
			if (i == 1) {
				assert(before.result == InstallResult::kRejected && beforeWrite.writes == 0);
			} else {
				CheckRollback(a_version, beforeWrite, before, i - 1);
			}

			MockBackend readback(a_version);
			readback.failRead = kSiteCount + 2 * i;
			CheckRollback(a_version, readback, Install(a_version, readback), i);

			MockBackend finalRead(a_version);
			finalRead.failRead = 3 * kSiteCount + i;
			CheckRollback(a_version, finalRead, Install(a_version, finalRead), kSiteCount);

			MockBackend rollbackFailure(a_version);
			rollbackFailure.failWrite = i;
			rollbackFailure.fault = Fault::kPartial;
			rollbackFailure.failRollback = i + 1;
			const auto fatal = Install(a_version, rollbackFailure);
			assert(fatal.result == InstallResult::kUnrecoverable && fatal.attempted == i && fatal.restored == i - 1);
			assert(rollbackFailure.writes == 2 * i);

			MockBackend rollbackRead(a_version);
			rollbackRead.failWrite = i;
			rollbackRead.fault = Fault::kPartial;
			rollbackRead.failRead = kSiteCount + 2 * i + 1;
			const auto unverified = Install(a_version, rollbackRead);
			assert(unverified.result == InstallResult::kUnrecoverable && unverified.attempted == i && unverified.restored == i - 1);
			CheckRestored(a_version, rollbackRead);

			MockBackend lostLease(a_version);
			lostLease.failWrite = i;
			lostLease.fault = Fault::kLeaseLost;
			const auto lost = Install(a_version, lostLease);
			assert(lost.result == InstallResult::kUnrecoverable && lost.attempted == i && lost.restored == 0);
			assert(lostLease.writes == i);
		}

		MockBackend invalid(a_version);
		invalid.prepared[1] = invalid.prepared[0];
		assert(Install(a_version, invalid).result == InstallResult::kRejected && invalid.writes == 0);
		MockBackend badId(a_version);
		++badId.prepared[0].addressId;
		assert(Install(a_version, badId).result == InstallResult::kRejected && badId.writes == 0);
		MockBackend badBounds(a_version);
		++badBounds.prepared[0].functionSize;
		assert(Install(a_version, badBounds).result == InstallResult::kRejected && badBounds.writes == 0);
		MockBackend badRva(a_version);
		++badRva.prepared[0].functionRva;
		assert(Install(a_version, badRva).result == InstallResult::kRejected && badRva.writes == 0);
		MockBackend outOfRange(a_version);
		outOfRange.prepared[0].relayAddress = UINT64_MAX;
		assert(Install(a_version, outOfRange).result == InstallResult::kRejected && outOfRange.writes == 0);
		MockBackend noLease(a_version);
		noLease.lease = false;
		assert(Install(a_version, noLease).result == InstallResult::kRejected && noLease.writes == 0);
		MockBackend missing(a_version);
		assert(InstallExactDrawGroup(a_version, kBase, std::span<const PreparedSite>(missing.prepared).first(6), missing).result == InstallResult::kRejected);
		assert(InstallExactDrawGroup(a_version, UINT64_MAX, missing.prepared, missing).result == InstallResult::kRejected);
		assert(missing.writes == 0);
	}
}

int main()
{
	TestVersion(kOG);
	TestVersion(kAE);
	MockBackend unsupported(kOG);
	assert(Install(RuntimeVersion{ 1, 10, 984, 0 }, unsupported).result == InstallResult::kRejected);
	assert(unsupported.writes == 0);
}
