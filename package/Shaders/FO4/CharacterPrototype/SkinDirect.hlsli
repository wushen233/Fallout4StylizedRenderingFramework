#ifndef FO4_CHARACTER_PROTOTYPE_SKIN_DIRECT
#define FO4_CHARACTER_PROTOTYPE_SKIN_DIRECT

struct CharacterSkinDirectSettings
{
	float threshold;
	float softness;
	float intensity;
	float shadowFloor;
	float3 lightTint;
	float3 shadowTint;
};

CharacterSkinDirectSettings CharacterSkinDirectPreset(uint mode)
{
	CharacterSkinDirectSettings settings;
	settings.threshold = mode == 3 ? 0.50 : 0.40;
	settings.softness = mode == 3 ? 0.01 : 0.20;
	settings.intensity = mode == 3 ? 1.35 : 1.0;
	settings.shadowFloor = mode == 3 ? 0.05 : 0.10;
	settings.lightTint = mode == 3 ? float3(1.0, 0.81, 0.58) : float3(1.0, 0.93, 0.83);
	settings.shadowTint = mode == 3 ? float3(0.54, 0.30, 0.63) : float3(0.86, 0.59, 0.75);
	return settings;
}

float3 CharacterSkinApplyDirect(float3 nativeDirect, float3 radiance, float nDotL, float nativeDiffuseWeight,
	CharacterSkinDirectSettings settings)
{
	if (!isfinite(nDotL) || nDotL <= 0.001 || !isfinite(nativeDiffuseWeight) || nativeDiffuseWeight < 0.0 ||
		!all(isfinite(nativeDirect)) || !all(isfinite(radiance)) || any(radiance < 0.0))
		return nativeDirect;
	if (!all(isfinite(float4(settings.threshold, settings.softness, settings.intensity, settings.shadowFloor))) ||
		settings.softness <= 0.0 || settings.intensity < 0.0 || settings.intensity > 4.0 ||
		!all(isfinite(settings.lightTint)) || !all(isfinite(settings.shadowTint)) ||
		any(settings.lightTint < 0.0) || any(settings.shadowTint < 0.0))
		return nativeDirect;
	const float ramp = smoothstep(settings.threshold - settings.softness, settings.threshold + settings.softness, nDotL);
	const float geometryWeight = nativeDiffuseWeight / max(0.025, nDotL);
	const float3 replacement = radiance * (geometryWeight * settings.intensity * lerp(saturate(settings.shadowFloor), 1.0, ramp)) * lerp(settings.shadowTint, settings.lightTint, ramp);
	const float3 result = lerp(nativeDirect, replacement, smoothstep(0.001, 0.05, nDotL));
	return all(isfinite(result)) ? result : nativeDirect;
}

// Strict selection requires a certified final marker.
float3 CharacterSkinSelectDirect(float3 nativeDirect, uint mode, bool writerCertified,
	bool faceOwnsDirect, float marker, float3 radiance, float nDotL, float nativeDiffuseWeight,
	CharacterSkinDirectSettings settings)
{
	if ((mode != 2 && mode != 3) || !writerCertified || faceOwnsDirect || marker != 1.0)
		return nativeDirect;
	return CharacterSkinApplyDirect(nativeDirect, radiance, nDotL, nativeDiffuseWeight, settings);
}

#endif
