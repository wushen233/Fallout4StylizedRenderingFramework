#ifndef FO4_CHARACTER_PROTOTYPE_DIRECT
#define FO4_CHARACTER_PROTOTYPE_DIRECT

// All RGB is linear in the caller's existing lighting/exposure space.
// Both vectors point away from the shaded surface and are normalized.
float3 CharacterPrototypeRamp(float3 normalVS, float3 toSunVS, float3 sunRadiance,
	float geometryWeight, float sunVisibility)
{
	const float lambert = saturate(dot(normalVS, toSunVS));
	const float ramp = smoothstep(0.2, 0.6, lambert);
	return sunRadiance * (ramp * geometryWeight * sunVisibility);
}

float3 CharacterPrototypeSelectDirect(float3 nativeDirect, uint mode, bool ownsDirect,
	float3 normalVS, float3 toSunVS, float3 sunRadiance, float geometryWeight, float sunVisibility)
{
	// Native and the neutral control both forward the original contribution
	// exactly; the experiment replaces the selected direct lobe in-place.
	if (mode != 2 || !ownsDirect)
		return nativeDirect;
	return CharacterPrototypeRamp(normalVS, toSunVS, sunRadiance, geometryWeight, sunVisibility);
}

#endif
