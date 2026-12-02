#pragma once

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace cs::features::face_sdf
{
	enum class DdsLoadState
	{
		kNotAttempted,
		kReady,
		kOpenFailed,
		kIncompatible,
		kSrvCreationFailed,
		kDeviceUnavailable
	};

	enum class FaceSdfMatchResult
	{
		kMatch,
		kNotFaceCandidate,
		kRenderPassMissing,
		kGeometryMissing,
		kShapeNameMissing,
		kShapeMismatch,
		kMaterialMismatch,
		kOwnershipUnresolved,
		kRaceMismatch
	};

	struct RaceResolution
	{
		std::string id;
		unsigned int formId{};
	};

	struct DdsLoadResult
	{
		std::string id;
		DdsLoadState state{ DdsLoadState::kNotAttempted };
	};

	template <class TProfile, class TUpdate, class TApply>
	void ApplyProfileUpdates(std::vector<TProfile>& a_profiles, std::vector<TUpdate>& a_updates, TApply&& a_apply)
	{
		for (auto& profile : a_profiles) {
			const auto found = std::ranges::find(a_updates, profile.id, &TUpdate::id);
			if (found != a_updates.end())
				a_apply(profile, *found);
		}
	}

	template <class TSnapshot, class TApply>
	void PublishRaceResolution(TSnapshot& a_snapshot, std::vector<RaceResolution>& a_updates, TApply&& a_apply)
	{
		ApplyProfileUpdates(a_snapshot.values, a_updates, std::forward<TApply>(a_apply));
		a_snapshot.raceResolutionComplete = true;
	}

	template <class TSnapshot, class TUpdate, class TApply>
	void PublishDdsResults(
		TSnapshot& a_snapshot,
		std::vector<TUpdate>& a_updates,
		bool a_resourcesReady,
		bool a_initializationFailed,
		TApply&& a_apply)
	{
		ApplyProfileUpdates(a_snapshot.values, a_updates, std::forward<TApply>(a_apply));
		a_snapshot.ddsLoadComplete = true;
		a_snapshot.d3dResourcesReady = a_resourcesReady;
		a_snapshot.d3dInitializationFailed = a_initializationFailed;
	}

	// Readers hold an immutable snapshot. Writers serialize copy/modify/publish so independent
	// lifecycle callbacks cannot overwrite each other's updates from an older snapshot.
	template <class TSnapshot>
	class AtomicSnapshot
	{
	public:
		[[nodiscard]] std::shared_ptr<const TSnapshot> Load() const noexcept
		{
			return _value.load(std::memory_order_acquire);
		}

		void Store(std::shared_ptr<const TSnapshot> a_snapshot) noexcept
		{
			std::scoped_lock lock(_writerMutex);
			_value.store(std::move(a_snapshot), std::memory_order_release);
		}

		template <class TUpdate>
		void Update(TUpdate&& a_update)
		{
			std::scoped_lock lock(_writerMutex);
			const auto current = _value.load(std::memory_order_acquire);
			auto next = current ? std::make_shared<TSnapshot>(*current) : std::make_shared<TSnapshot>();
			std::forward<TUpdate>(a_update)(*next);
			_value.store(std::shared_ptr<const TSnapshot>(std::move(next)), std::memory_order_release);
		}

	private:
		mutable std::mutex _writerMutex;
		std::atomic<std::shared_ptr<const TSnapshot>> _value;
	};

	template <class TProfile>
	[[nodiscard]] bool IsActiveProfile(const TProfile& a_profile) noexcept
	{
		return a_profile.raceFormId != 0 && a_profile.ddsState == DdsLoadState::kReady && static_cast<bool>(a_profile.srv);
	}
}
