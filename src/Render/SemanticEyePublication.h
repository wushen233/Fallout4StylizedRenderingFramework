#pragma once

#include <cstdint>
#include <limits>

namespace cs::engine::semantic_eye
{
	enum class PublicationPhase : std::uint8_t
	{
		kRetired,
		kWriting,
		kPublished,
		kLighting
	};

	struct PublicationKey
	{
		std::uint64_t epoch{}, generation{};
		std::uint32_t frame{};
		std::uintptr_t context{}, device{};

		[[nodiscard]] constexpr bool Valid() const noexcept
		{
			return epoch && generation && context && device;
		}

		constexpr bool operator==(const PublicationKey&) const noexcept = default;
	};

	// Diagnostic lifetime only. No API can authorize a lighting consumer.
	struct PublicationLifetime
	{
		PublicationPhase phase = PublicationPhase::kRetired;
		PublicationKey key;
		std::uint64_t epoch{};
		unsigned lightingDepth{};

		constexpr void Retire() noexcept
		{
			phase = PublicationPhase::kRetired;
			key = {};
		}

		constexpr void Begin(std::uint32_t a_frame, std::uintptr_t a_context, std::uintptr_t a_device) noexcept
		{
			const bool nested = phase == PublicationPhase::kWriting || lightingDepth != 0;
			Retire();
			if (nested || !a_context || !a_device || epoch == (std::numeric_limits<std::uint64_t>::max)())
				return;
			key = { ++epoch, 0, a_frame, a_context, a_device };
			phase = PublicationPhase::kWriting;
		}

		constexpr bool Publish(PublicationKey a_key, bool a_resourceValid) noexcept
		{
			if (phase != PublicationPhase::kWriting || !a_resourceValid || !a_key.Valid() ||
				a_key.epoch != key.epoch || a_key.frame != key.frame || a_key.context != key.context || a_key.device != key.device) {
				Retire();
				return false;
			}
			key = a_key;
			phase = PublicationPhase::kPublished;
			return true;
		}

		constexpr void EnterLighting() noexcept
		{
			++lightingDepth;
			if (lightingDepth == 1 && phase == PublicationPhase::kPublished)
				phase = PublicationPhase::kLighting;
			else
				Retire();
		}

		constexpr void LeaveLighting() noexcept
		{
			if (lightingDepth)
				--lightingDepth;
			Retire();
		}

		[[nodiscard]] constexpr bool MatchesLighting(PublicationKey a_current) const noexcept
		{
			return phase == PublicationPhase::kLighting && lightingDepth == 1 && key.Valid() && key == a_current;
		}
	};
}
