#pragma once

#include "Settings/SettingsSchema.h"

namespace cs::features::face_transport_diagnostic
{
	struct Settings
	{
		bool EnableRGBA8Payload = false;
		bool EnableExactDrawObservation = false;
	};

	inline constexpr settings::Schema kSchema{
		std::tuple{
			settings::Field{ "EnableRGBA8Payload", "Enable the synthetic Face transport payload; restart required.", &Settings::EnableRGBA8Payload, {}, settings::ApplyTiming::kNextLaunch },
			settings::Field{ "EnableExactDrawObservation", "Experimental native COM draw observation (restart required). Requires RGBA8 payload; no lighting changes.", &Settings::EnableExactDrawObservation, {}, settings::ApplyTiming::kNextLaunch } }
	};
}
