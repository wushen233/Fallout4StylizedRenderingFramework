#pragma once

#include "Render/ExactDrawAnchorContract.h"

namespace cs::engine::face_transport::exact_draw
{
	inline constexpr std::size_t kSiteCount = static_cast<std::size_t>(Site::kCount);

	struct PreparedSite
	{
		Site site{};
		std::uint32_t addressId{};
		std::uint32_t functionRva{};
		std::uint16_t functionSize{};
		std::uint64_t relayAddress{};
	};

	enum class InstallResult : std::uint8_t
	{
		// No patch write attempted.
		kRejected,
		// All windows verified. Not writer coverage proof.
		kInstalled,
		// Every attempted write restored and verified.
		kRolledBack,
		// Do not resume execution or release relay storage.
		kUnrecoverable
	};

	struct InstallReport
	{
		InstallResult result = InstallResult::kRejected;
		std::size_t attempted{};
		std::size_t restored{};
	};

	struct PlannedSite
	{
		const Anchor* anchor{};
		std::uint64_t address{};
		CallPatchPlan patch{};
	};

	// Contract only, not a production memory writer. Backend operations are
	// noexcept and serialized under one externally established exclusive lease.
	// LeaseHeld must mean all threads that could execute or mutate these windows
	// are excluded, not merely that the installer owns a mutex. It must remain
	// held until the caller has handled the result.
	// VerifyPreparedRelay must validate executable bytes, ownership, lifetime,
	// unwind registration and applicable process mitigations. A boolean alone
	// is not evidence of any of those properties.
	// Read fills the entire requested span or returns false. Write may partially
	// modify bytes even on failure; true additionally certifies restoration of
	// original page protections and successful instruction-cache synchronization.
	// Rollback uses the SAME exclusive lease and backend guarantees.
	template <class Backend>
	InstallReport InstallExactDrawGroup(RuntimeVersion a_version, std::uint64_t a_imageBase, std::span<const PreparedSite> a_prepared, Backend& a_backend) noexcept
	{
		InstallReport report;
		if (!a_imageBase || a_prepared.size() != kSiteCount || !a_backend.LeaseHeld() || SelectAnchors(a_version).empty())
			return report;
		std::array<PlannedSite, kSiteCount> planned{};
		for (const auto& prepared : a_prepared) {
			const auto index = static_cast<std::size_t>(prepared.site);
			const auto* anchor = SelectAnchor(a_version, prepared.site);
			if (!anchor || index >= planned.size() || planned[index].anchor ||
				prepared.addressId != anchor->addressId || prepared.functionRva != anchor->functionRva ||
				prepared.functionSize != anchor->functionSize || a_imageBase > UINT64_MAX - anchor->ResumeRva())
				return report;
			const auto address = a_imageBase + anchor->functionRva + anchor->windowOffset;
			if (!prepared.relayAddress || !a_backend.LeaseHeld() || !a_backend.VerifyPreparedRelay(prepared))
				return report;
			const auto patch = BuildEndAlignedCallPatch(a_version, prepared.site, prepared.functionRva,
				prepared.functionSize, anchor->Window(), address, prepared.relayAddress);
			if (!patch)
				return report;
			planned[index] = { anchor, address, *patch };
		}
		const auto matches = [&](const PlannedSite& a_site, std::span<const std::uint8_t> a_expected) noexcept {
			std::array<std::uint8_t, 9> actual{};
			const auto window = std::span<std::uint8_t>(actual).first(a_expected.size());
			return a_backend.LeaseHeld() && a_backend.Read(a_site.address, window) && std::ranges::equal(window, a_expected);
		};
		const auto patchBytes = [](const PlannedSite& a_site) noexcept {
			return std::span<const std::uint8_t>(a_site.patch.bytes).first(a_site.patch.size);
		};
		// Validate ALL original windows before the first write.
		for (const auto& site : planned) {
			if (!site.anchor || !matches(site, site.anchor->Window()))
				return report;
		}
		const auto rollback = [&]() noexcept {
			bool complete = true;
			// Include the failed write itself: the backend may have written a
			// prefix before returning false. Never touch a non-attempted site.
			for (auto i = report.attempted; i > 0; --i) {
				const auto& site = planned[i - 1];
				if (!a_backend.LeaseHeld()) {
					complete = false;
					break;
				}
				const auto original = site.anchor->Window();
				const bool written = a_backend.Write(site.address, original);
				const bool verified = matches(site, original);
				if (written && verified)
					++report.restored;
				else
					complete = false;
			}
			// Verify the entire attempted prefix again before declaring recovery.
			for (std::size_t i = 0; i < report.attempted; ++i) {
				if (!matches(planned[i], planned[i].anchor->Window()))
					complete = false;
			}
			if (complete && a_backend.LeaseHeld())
				report.result = InstallResult::kRolledBack;
			else
				report.result = InstallResult::kUnrecoverable;
			return report;
		};
		for (const auto& site : planned) {
			// Revalidate just before writing. A lost lease is not a recoverable
			// install failure: no further writes are safe in that case.
			if (!matches(site, site.anchor->Window()) || !a_backend.LeaseHeld()) {
				if (!report.attempted)
					return report;
				return rollback();
			}
			++report.attempted;
			const bool written = a_backend.Write(site.address, patchBytes(site));
			const bool verified = matches(site, patchBytes(site));
			if (!written || !verified)
				return rollback();
		}
		for (const auto& site : planned) {
			if (!matches(site, patchBytes(site)))
				return rollback();
		}
		if (!a_backend.LeaseHeld())
			return rollback();
		report.result = InstallResult::kInstalled;
		return report;
	}
}
