#ifndef FO4_FACE_SDF_LIGHTING_MODEL
#define FO4_FACE_SDF_LIGHTING_MODEL

float3 FaceSdfTintReplacementSun(float3 sunColor, float3 shadowTint, float3 litTint, float response)
{
	if (all(shadowTint == 1.0) && all(litTint == 1.0))
		return sunColor;
	return sunColor * lerp(shadowTint, litTint, response);
}

// Only the primary direct diffuse lobe. The caller still applies native
// shadow-map/world-shadow/caustics/attenuation and adds the other lobes.
float3 FaceSdfComposeDirectDiffuse(float3 nativeDiffuse, float3 sunColor, bool valid, float factor,
	uint mode, float hybridWeight, float replacementContact, bool specialMaterial)
{
	if (!valid || !isfinite(factor) || mode > 2)
		return nativeDiffuse;
	factor = saturate(factor);
	if (mode == 0)
		return nativeDiffuse * factor;
	if (specialMaterial)
		return nativeDiffuse;
	if (!isfinite(hybridWeight) || !isfinite(replacementContact))
		return nativeDiffuse;
	const float weight = mode == 2 ? 1.0 : saturate(hybridWeight);
	if (weight <= 0.0)
		return nativeDiffuse;
	const float3 replacement = sunColor * (factor * saturate(replacementContact));
	if (weight >= 1.0)
		return replacement;
	return lerp(nativeDiffuse, replacement, weight);
}

#endif
