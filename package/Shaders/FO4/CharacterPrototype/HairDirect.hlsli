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

float CharacterHairSpecularWidthExponent(float nativeExponent, float width)
{
	if (width == 1.0 || !(width >= 0.5 && width <= 2.0) || !(nativeExponent > 0.0) || !isfinite(nativeExponent))
		return nativeExponent;
	const float exponent = nativeExponent / width;
	return isfinite(exponent) ? exponent : nativeExponent;
}

#endif
