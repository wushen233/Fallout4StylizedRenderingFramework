#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace cs::engine::character_inspector
{
	struct InstanceIdentity
	{
		std::uint64_t shape, property, material, renderer;
		friend constexpr bool operator==(const InstanceIdentity&, const InstanceIdentity&) = default;
	};

	[[nodiscard]] constexpr bool MatchesInventory(InstanceIdentity a_observed, InstanceIdentity a_snapshot) noexcept
	{
		return a_observed.shape && a_observed.property && a_observed.material && a_observed.renderer && a_observed == a_snapshot;
	}
	[[nodiscard]] constexpr bool RetainBakeTrace(bool a_capture, bool a_trace, bool a_active, bool a_expired, unsigned a_drops) noexcept
	{
		return a_capture && a_trace && a_active && !a_expired && a_drops == 0;
	}
	[[nodiscard]] constexpr bool SingleRecordReplay(bool a_record, bool a_terminated, unsigned a_draws, bool a_overflow) noexcept
	{
		return a_record && a_terminated && a_draws == 1 && !a_overflow;
	}

	enum class TraceRetention
	{
		kArmed,
		kRetained,
		kMissing,
		kContended,
		kExpired,
		kStopped,
		kNoRecord
	};

	[[nodiscard]] constexpr TraceRetention TraceRetentionReason(bool a_capture, bool a_trace, bool a_active, bool a_expired, unsigned a_drops, std::size_t a_records)
	{
		if (!a_capture)
			return TraceRetention::kArmed;
		if (!a_trace)
			return TraceRetention::kMissing;
		if (a_drops)
			return TraceRetention::kContended;
		if (a_expired)
			return TraceRetention::kExpired;
		if (!a_active)
			return TraceRetention::kStopped;
		return a_records ? TraceRetention::kRetained : TraceRetention::kNoRecord;
	}

	[[nodiscard]] constexpr const char* TraceRetentionName(TraceRetention a_reason)
	{
		switch (a_reason) {
		case TraceRetention::kArmed:
			return "armed";
		case TraceRetention::kRetained:
			return "retained";
		case TraceRetention::kMissing:
			return "no prior trace";
		case TraceRetention::kContended:
			return "trace callback contention";
		case TraceRetention::kExpired:
			return "trace deadline";
		case TraceRetention::kStopped:
			return "trace stopped";
		case TraceRetention::kNoRecord:
			return "no target bake";
		}
		return "unknown";
	}

	[[nodiscard]] constexpr bool InventoryFresh(unsigned a_snapshot, unsigned a_frame)
	{
		return a_snapshot != 0 && a_frame >= a_snapshot && a_frame - a_snapshot <= 120;
	}
	// Sampling budget for the capture lane only. Target trace never calls this lane.
	class CaptureReplayBudget
	{
	public:
		explicit constexpr CaptureReplayBudget(unsigned a_limit) : _limit(a_limit) {}
		bool Take(bool a_capturing) noexcept
		{
			if (!a_capturing || _used == _limit)
				return false;
			++_used;
			return true;
		}
		[[nodiscard]] unsigned Used() const noexcept { return _used; }
		void Reset() noexcept { _used = 0; }

	private:
		unsigned _limit;
		unsigned _used = 0;
	};

	[[nodiscard]] constexpr std::uint64_t RecordWatchBit(std::uintptr_t a_address)
	{
		return std::uint64_t{ 1 } << (((a_address >> 4) ^ (a_address >> 13)) & 63);
	}

	class RecordObservationLifetime
	{
	public:
		using TimePoint = std::chrono::steady_clock::time_point;
		void Arm(TimePoint a_now) noexcept
		{
			_waitEnd = a_now + std::chrono::seconds(90);
			_observedEnd.reset();
		}
		void Observe(TimePoint a_now) noexcept
		{
			if (!_observedEnd && a_now < _waitEnd)
				_observedEnd = a_now + std::chrono::minutes(15);
		}
		[[nodiscard]] bool Expired(TimePoint a_now) const noexcept
		{
			return a_now >= _observedEnd.value_or(_waitEnd);
		}
		[[nodiscard]] bool HasObservation() const noexcept { return _observedEnd.has_value(); }

	private:
		TimePoint _waitEnd{};
		std::optional<TimePoint> _observedEnd;
	};

	[[nodiscard]] constexpr bool ValidateCaptureEvidence(bool a_fingerprint, bool a_tuple, bool a_fresh, unsigned a_drops) noexcept
	{
		return a_fingerprint && a_tuple && a_fresh && a_drops == 0;
	}
}
