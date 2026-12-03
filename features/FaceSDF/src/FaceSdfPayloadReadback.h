#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace cs::features::face_sdf
{
	// Schedule by distinct accepted frame, not publication callback count.
	// A long absence or new resource restarts warm-up, not the process budget.
	struct PayloadReadbackSchedule
	{
		static constexpr unsigned kSessionBudget = 6;
		static constexpr unsigned kProcessBudget = 18;
		unsigned processAttempts{};
		unsigned sessionAttempts{};
		unsigned acceptedFrames{};
		unsigned nextSample = 30;
		std::uint32_t lastFrame{};
		std::uint64_t generation{};
		bool selected{};
		bool seen{};

		void SetSelected(bool a_selected) noexcept
		{
			if (selected == a_selected)
				return;
			selected = a_selected;
			sessionAttempts = 0;
			acceptedFrames = 0;
			nextSample = 30;
			seen = false;
		}

		bool ObserveAccepted(std::uint32_t a_frame, std::uint64_t a_generation) noexcept
		{
			if (!selected || !a_generation || sessionAttempts >= kSessionBudget || processAttempts >= kProcessBudget)
				return false;
			if (!seen || generation != a_generation || a_frame < lastFrame || a_frame - lastFrame > 120) {
				seen = true;
				generation = a_generation;
				acceptedFrames = 0;
				nextSample = 30;
			} else if (a_frame == lastFrame) {
				return false;
			}
			lastFrame = a_frame;
			++acceptedFrames;
			return acceptedFrames >= nextSample;
		}

		void ConsumeAttempt() noexcept
		{
			++sessionAttempts;
			++processAttempts;
			nextSample = acceptedFrames + (sessionAttempts == 1 ? 120u : sessionAttempts == 2 ? 300u :
																								600u);
		}
	};

	struct PayloadPixelStats
	{
		std::uint64_t pixels = 0;
		std::uint64_t clearRed = 0;
		std::uint64_t greenNonzero = 0;
		std::uint64_t blueNonzero = 0;
		std::uint64_t validMarker = 0;
		unsigned minValidGreen = 255;
		unsigned maxValidGreen = 0;
	};

	// Only mapped single-sample R8G8B8A8_UNORM staging textures; respect RowPitch.
	// Exact B=255 mirrors LightConsumer's B==1.0 test, but does not establish
	// writer coverage, view identity or Consumer eligibility.
	inline std::optional<PayloadPixelStats> ReadPayloadPixels(const void* a_data, std::uint32_t a_width, std::uint32_t a_height, std::size_t a_pitch) noexcept
	{
		if (!a_data || !a_width || !a_height || a_width > 4096 || a_height > 4096 || a_pitch < static_cast<std::size_t>(a_width) * 4)
			return std::nullopt;
		PayloadPixelStats stats;
		const auto* data = static_cast<const std::uint8_t*>(a_data);
		for (std::uint32_t y = 0; y < a_height; ++y) {
			const auto* row = data + static_cast<std::size_t>(y) * a_pitch;
			for (std::uint32_t x = 0; x < a_width; ++x) {
				const auto* pixel = row + x * 4;
				++stats.pixels;
				stats.clearRed += pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 0 && pixel[3] == 255 ? 1 : 0;
				stats.greenNonzero += pixel[1] != 0 ? 1 : 0;
				stats.blueNonzero += pixel[2] != 0 ? 1 : 0;
				if (pixel[2] == 255) {
					++stats.validMarker;
					stats.minValidGreen = (std::min)(stats.minValidGreen, static_cast<unsigned>(pixel[1]));
					stats.maxValidGreen = (std::max)(stats.maxValidGreen, static_cast<unsigned>(pixel[1]));
				}
			}
		}
		return stats;
	}
}
