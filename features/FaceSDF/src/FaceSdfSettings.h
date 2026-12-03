#pragma once

#include "FaceSdfContract.h"
#include "Settings/SettingsSchema.h"

namespace cs::features::face_sdf
{
	struct Settings
	{
		bool experimentalPreview = false;
		LightingMode lightingMode = LightingMode::kMultiply;
		float hybridWeight = 0.8f;
		float strengthScale = 1.0f;
		float softnessScale = 1.0f;
		float thresholdBiasDegrees = 0.0f;
		bool swapSides = false;
		float directIntensity = 1.0f;
		float shadowFloor = 0.0f;
		float nativeWrapWeight = 1.0f;
		float nativeFresnelWeight = 1.0f;
		float specularWeight = 1.0f;
		float directContrast = 1.0f;
		bool independentCascadeBypass = false;
		settings::Float3 litTint = { 1, 1, 1 };
		settings::Float3 shadowTint = { 1, 1, 1 };
		float ambientIntensity = 1.0f;
		float ambientNormalInfluence = 1.0f;
		float iblInfluence = 1.0f;
		float ambientColorInfluence = 1.0f;
	};

	inline constexpr settings::Schema kLightingSettingsSchema{
		std::tuple{
			settings::Field{ "ExperimentalPreview", "Experimental lighting preview", &Settings::experimentalPreview },
			settings::Field{ "LightingMode", "Lighting mode", &Settings::lightingMode, settings::Range<LightingMode>{ LightingMode::kMultiply, LightingMode::kReplace } },
			settings::Field{ "HybridWeight", "Native to SDF diffuse blend", &Settings::hybridWeight, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "StrengthScale", "SDF strength multiplier", &Settings::strengthScale, settings::Range<float>{ 0.0f, 2.0f } },
			settings::Field{ "SoftnessScale", "Edge softness multiplier", &Settings::softnessScale, settings::Range<float>{ 0.25f, 4.0f } },
			settings::Field{ "ThresholdBiasDegrees", "Threshold bias (degrees)", &Settings::thresholdBiasDegrees, settings::Range<float>{ -45.0f, 45.0f } },
			settings::Field{ "SwapSides", "Swap left/right threshold channels", &Settings::swapSides },
			settings::Field{ "DirectIntensity", "Direct light intensity", &Settings::directIntensity, settings::Range<float>{ 0.0f, 2.0f } },
			settings::Field{ "ShadowFloor", "SDF shadow floor", &Settings::shadowFloor, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "NativeWrapWeight", "Native wrap / transmission weight", &Settings::nativeWrapWeight, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "NativeFresnelWeight", "Native Fresnel diffuse weight", &Settings::nativeFresnelWeight, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "SpecularWeight", "Direct specular weight", &Settings::specularWeight, settings::Range<float>{ 0.0f, 2.0f } },
			settings::Field{ "DirectContrast", "SDF direct contrast", &Settings::directContrast, settings::Range<float>{ 1.0f, 4.0f } },
			settings::Field{ "IndependentCascadeBypass", "Independent cascade shadow bypass (diagnostic)", &Settings::independentCascadeBypass },
			settings::FloatArrayField{ "LitTint", "Lit tint (sRGB)", &Settings::litTint },
			settings::FloatArrayField{ "ShadowTint", "Shadow tint (sRGB)", &Settings::shadowTint },
			settings::Field{ "AmbientIntensity", "Ambient intensity", &Settings::ambientIntensity, settings::Range<float>{ 0.0f, 2.0f } },
			settings::Field{ "AmbientNormalInfluence", "Ambient normal influence", &Settings::ambientNormalInfluence, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "IblInfluence", "IBL influence", &Settings::iblInfluence, settings::Range<float>{ 0.0f, 1.0f } },
			settings::Field{ "AmbientColorInfluence", "Ambient color influence", &Settings::ambientColorInfluence, settings::Range<float>{ 0.0f, 1.0f } } }
	};

	inline void NormalizeLightingSettings(Settings& a_settings) noexcept
	{
		for (auto* tint : { &a_settings.litTint, &a_settings.shadowTint })
			for (auto& channel : *tint)
				channel = std::isfinite(channel) ? std::clamp(channel, 0.0f, 1.0f) : 1.0f;
	}

	inline void ApplyLightingSettings(const Settings& a_settings, VisualCalibration& a_visual) noexcept
	{
		a_visual.lightingMode = a_settings.lightingMode;
		a_visual.hybridWeight = a_settings.hybridWeight;
		a_visual.strengthScale = a_settings.strengthScale;
		a_visual.softnessScale = a_settings.softnessScale;
		a_visual.thresholdBiasDegrees = a_settings.thresholdBiasDegrees;
		a_visual.swapSides = a_settings.swapSides;
		a_visual.directIntensity = a_settings.directIntensity;
		a_visual.shadowFloor = a_settings.shadowFloor;
		a_visual.nativeWrapWeight = a_settings.nativeWrapWeight;
		a_visual.nativeFresnelWeight = a_settings.nativeFresnelWeight;
		a_visual.specularWeight = a_settings.specularWeight;
		a_visual.directContrast = a_settings.directContrast;
		a_visual.independentCascadeBypass = a_settings.independentCascadeBypass;
		a_visual.litTint = a_settings.litTint;
		a_visual.shadowTint = a_settings.shadowTint;
		a_visual.ambientResponse = { a_settings.ambientIntensity, a_settings.ambientNormalInfluence, a_settings.iblInfluence, a_settings.ambientColorInfluence };
	}
}
