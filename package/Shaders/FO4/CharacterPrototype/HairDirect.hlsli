#ifndef FO4_CHARACTER_PROTOTYPE_HAIR_DIRECT
#define FO4_CHARACTER_PROTOTYPE_HAIR_DIRECT

// Shape only the native diffuse response. Preserve the anisotropic lobes
// and external visibility in the caller.
float3 CharacterHairDiffuseRamp(float3 nativeDiffuse, float material, bool enabled,
	float nativeHairIntensity, float threshold, float halfWidth, float3 tint)
{
	if (!enabled || material != 1.0 / 255.0 || !isfinite(nativeHairIntensity) ||
		!isfinite(threshold) || !isfinite(halfWidth) || halfWidth <= 0.0 ||
		!all(isfinite(tint)) || any(tint < 0.0) || any(tint > 1.0))
		return nativeDiffuse;
	const float weight = smoothstep(threshold - halfWidth, threshold + halfWidth, nativeHairIntensity);
	return CharacterLightingColor(nativeDiffuse, tint, 1.0, weight, 1.0);
}

#endif
