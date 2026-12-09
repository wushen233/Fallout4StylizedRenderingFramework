#ifndef F4SRF_CHARACTER_EYE_LIGHTING
#define F4SRF_CHARACTER_EYE_LIGHTING

// Preserve the existing Vanilla PBR class contract. No new class is reserved.
bool CharacterNativeEyeClass(float materialClass)
{
	return abs(materialClass * 255.0 - 254.0) < 0.25;
}

// x: direct lobe strength, y: Evaluate-local roughness. No shared material
// or reflection inputs are modified. Invalid or neutral settings are identity.
float2 CharacterEyeDirectControls(float materialClass, uint abi, float strength, float multiplier, float nativeRoughness)
{
	if (!CharacterNativeEyeClass(materialClass) || abi != 0x454C5431 ||
		!(strength >= 0.0 && strength <= 2.0) ||
		!(multiplier >= 0.25 && multiplier <= 4.0))
		return float2(1.0, nativeRoughness);
	return float2(strength, multiplier == 1.0 ? nativeRoughness : clamp(nativeRoughness * multiplier, 0.04, 1.0));
}

float3 CharacterEyeScaleDirect(float3 nativeLobe, float strength)
{
	return strength == 1.0 ? nativeLobe : nativeLobe * strength;
}

#endif
