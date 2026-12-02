#include "Check.h"
#include "FaceSdfLifecycle.h"
#include "FaceSdfPayloadReadback.h"

#include <array>
#include <atomic>
#include <iostream>
#include <ranges>
#include <thread>
#include <vector>

namespace
{
	struct Profile
	{
		std::string id;
		unsigned int raceFormId{};
		cs::features::face_sdf::DdsLoadState ddsState{ cs::features::face_sdf::DdsLoadState::kNotAttempted };
		bool srv{};
	};

	struct Snapshot
	{
		std::vector<Profile> values;
		bool raceResolutionComplete{};
		bool ddsLoadComplete{};
		bool d3dResourcesReady{};
		bool d3dInitializationFailed{};
	};

	using Store = cs::features::face_sdf::AtomicSnapshot<Snapshot>;
	using cs::features::face_sdf::DdsLoadResult;
	using cs::features::face_sdf::DdsLoadState;
	using cs::features::face_sdf::RaceResolution;
	struct TextureUpdate : DdsLoadResult
	{
		bool resourceReady{};
	};

	std::size_t ActiveCount(const Snapshot& a_snapshot, bool a_featureEnabled)
	{
		if (!a_featureEnabled)
			return 0;
		return static_cast<std::size_t>(std::ranges::count_if(a_snapshot.values, cs::features::face_sdf::IsActiveProfile<Profile>));
	}

	void InitializeStore(Store& a_store)
	{
		auto initial = std::make_shared<Snapshot>();
		initial->values = { { "race-a", 0, DdsLoadState::kNotAttempted, false },
			{ "race-b", 0, DdsLoadState::kNotAttempted, false } };
		a_store.Store(initial);
	}

	void ApplyRace(Store& a_store, std::vector<RaceResolution> a_updates)
	{
		a_store.Update([updates = std::move(a_updates)](Snapshot& a_next) mutable {
			cs::features::face_sdf::PublishRaceResolution(a_next, updates, [](Profile& a_profile, RaceResolution& a_update) {
				a_profile.raceFormId = a_update.formId;
			});
		});
	}

	void ApplyDds(Store& a_store, std::vector<DdsLoadResult> a_updates, bool a_resourcesReady = true, bool a_initializationFailed = false)
	{
		a_store.Update([updates = std::move(a_updates), a_resourcesReady, a_initializationFailed](Snapshot& a_next) mutable {
			cs::features::face_sdf::PublishDdsResults(a_next, updates, a_resourcesReady, a_initializationFailed, [](Profile& a_profile, DdsLoadResult& a_update) {
				a_profile.ddsState = a_update.state;
				a_profile.srv = a_update.state == DdsLoadState::kReady;
			});
		});
	}

	void TestBothCallbackOrders()
	{
		const std::vector races{ RaceResolution{ "race-a", 0x010001 }, RaceResolution{ "race-b", 0x010002 } };
		const std::vector textures{ DdsLoadResult{ "race-a", DdsLoadState::kReady }, DdsLoadResult{ "race-b", DdsLoadState::kReady } };
		for (const bool dataFirst : { true, false }) {
			Store store;
			InitializeStore(store);
			if (dataFirst) {
				ApplyRace(store, races);
				CHECK(ActiveCount(*store.Load(), true) == 0);
				ApplyDds(store, textures);
			} else {
				ApplyDds(store, textures);
				CHECK(ActiveCount(*store.Load(), true) == 0);
				ApplyRace(store, races);
			}
			const auto final = store.Load();
			CHECK(final->raceResolutionComplete);
			CHECK(final->ddsLoadComplete);
			CHECK(final->d3dResourcesReady);
			CHECK(ActiveCount(*final, true) == 2);
			CHECK(ActiveCount(*final, false) == 0);
		}
	}

	void TestIndependentFailuresAndPartialSuccess()
	{
		Store store;
		InitializeStore(store);
		ApplyDds(store, { { "race-a", DdsLoadState::kReady }, { "race-b", DdsLoadState::kOpenFailed } });
		ApplyRace(store, { { "race-a", 0x010001 }, { "race-b", 0 } });
		const auto snapshot = store.Load();
		CHECK(snapshot->values[0].raceFormId != 0);
		CHECK(snapshot->values[0].srv);
		CHECK(snapshot->values[1].raceFormId == 0);
		CHECK(snapshot->values[1].ddsState == DdsLoadState::kOpenFailed);
		CHECK(ActiveCount(*snapshot, true) == 1);

		Store raceFailure;
		InitializeStore(raceFailure);
		ApplyDds(raceFailure, { { "race-a", DdsLoadState::kReady }, { "race-b", DdsLoadState::kReady } });
		ApplyRace(raceFailure, { { "race-a", 0 }, { "race-b", 0 } });
		CHECK(ActiveCount(*raceFailure.Load(), true) == 0);

		Store ddsFailure;
		InitializeStore(ddsFailure);
		ApplyRace(ddsFailure, { { "race-a", 0x010001 }, { "race-b", 0x010002 } });
		ApplyDds(ddsFailure, { { "race-a", DdsLoadState::kIncompatible }, { "race-b", DdsLoadState::kSrvCreationFailed } });
		CHECK(ActiveCount(*ddsFailure.Load(), true) == 0);

		Store deviceFailure;
		InitializeStore(deviceFailure);
		ApplyDds(deviceFailure, { { "race-a", DdsLoadState::kDeviceUnavailable }, { "race-b", DdsLoadState::kDeviceUnavailable } }, false, true);
		ApplyRace(deviceFailure, { { "race-a", 0x010001 }, { "race-b", 0x010002 } });
		CHECK(deviceFailure.Load()->ddsLoadComplete);
		CHECK(!deviceFailure.Load()->d3dResourcesReady);
		CHECK(deviceFailure.Load()->d3dInitializationFailed);
		CHECK(ActiveCount(*deviceFailure.Load(), true) == 0);
	}

	void TestRepeatAndConcurrentPublication()
	{
		Store store;
		InitializeStore(store);
		std::atomic_bool start{ false };
		std::thread race([&] {
			while (!start.load(std::memory_order_acquire))
				std::this_thread::yield();
			ApplyRace(store, { { "race-a", 0x010001 }, { "race-b", 0x010002 } });
			ApplyRace(store, { { "race-a", 0x010001 }, { "race-b", 0x010002 } });
		});
		std::thread dds([&] {
			while (!start.load(std::memory_order_acquire))
				std::this_thread::yield();
			ApplyDds(store, { { "race-a", DdsLoadState::kReady }, { "race-b", DdsLoadState::kReady } });
			ApplyDds(store, { { "race-a", DdsLoadState::kReady }, { "race-b", DdsLoadState::kReady } });
		});
		start.store(true, std::memory_order_release);
		race.join();
		dds.join();
		const auto final = store.Load();
		CHECK(final->raceResolutionComplete);
		CHECK(final->ddsLoadComplete);
		CHECK(ActiveCount(*final, true) == 2);
		CHECK(ActiveCount(*final, false) == 0);
	}

	void TestProductionDdsUpdateExtension()
	{
		Store store;
		InitializeStore(store);
		std::vector<TextureUpdate> updates(1);
		updates[0].id = "race-a";
		updates[0].state = DdsLoadState::kReady;
		updates[0].resourceReady = true;
		store.Update([&](Snapshot& a_next) {
			cs::features::face_sdf::PublishDdsResults(a_next, updates, true, false, [](Profile& a_profile, TextureUpdate& a_update) {
				a_profile.ddsState = a_update.state;
				a_profile.srv = a_update.resourceReady;
			});
		});
		CHECK(store.Load()->values[0].srv);
		CHECK(store.Load()->values[0].ddsState == DdsLoadState::kReady);
	}
}

int main()
{
	cs::features::face_sdf::PayloadReadbackSchedule schedule;
	schedule.SetSelected(true);
	for (std::uint32_t frame = 0; frame < 29; ++frame) {
		CHECK(!schedule.ObserveAccepted(frame, 1));
		CHECK(!schedule.ObserveAccepted(frame, 1));
	}
	CHECK(schedule.ObserveAccepted(29, 1));
	schedule.ConsumeAttempt();
	for (std::uint32_t frame = 30; frame < 149; ++frame)
		CHECK(!schedule.ObserveAccepted(frame, 1));
	CHECK(schedule.ObserveAccepted(149, 1));
	schedule.ConsumeAttempt();
	CHECK(!schedule.ObserveAccepted(1000, 1));
	for (std::uint32_t frame = 1001; frame < 1029; ++frame)
		CHECK(!schedule.ObserveAccepted(frame, 1));
	CHECK(schedule.ObserveAccepted(1029, 1));
	schedule.ConsumeAttempt();
	schedule.SetSelected(false);
	CHECK(!schedule.ObserveAccepted(1030, 1));
	schedule.SetSelected(true);
	CHECK(schedule.sessionAttempts == 0 && schedule.processAttempts == 3);
	CHECK(!schedule.ObserveAccepted(1030, 2));
	schedule.processAttempts = decltype(schedule)::kProcessBudget;
	CHECK(!schedule.ObserveAccepted(1031, 2));
	// Two rows, each with padding. A nonzero B byte is not necessarily valid.
	const std::array<std::uint8_t, 24> rgba{
		255, 0, 0, 255, 255, 0, 255, 255, 99, 99, 99, 99,
		255, 200, 255, 255, 255, 9, 1, 255, 99, 99, 99, 99
	};
	const auto stats = cs::features::face_sdf::ReadPayloadPixels(rgba.data(), 2, 2, 12);
	CHECK(stats.has_value());
	if (stats) {
		CHECK(stats->pixels == 4 && stats->clearRed == 1);
		CHECK(stats->greenNonzero == 2 && stats->blueNonzero == 3 && stats->validMarker == 2);
		CHECK(stats->minValidGreen == 0 && stats->maxValidGreen == 200);
	}
	CHECK(!cs::features::face_sdf::ReadPayloadPixels(rgba.data(), 2, 2, 7));
	TestBothCallbackOrders();
	TestIndependentFailuresAndPartialSuccess();
	TestRepeatAndConcurrentPublication();
	TestProductionDdsUpdateExtension();
	if (cs::tests::failures != 0)
		return 1;
	std::cout << "Face SDF lifecycle tests passed\n";
	return 0;
}
