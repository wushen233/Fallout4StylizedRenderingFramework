#ifndef F4SRF_CHARACTER_EYE_LIGHTING
#define F4SRF_CHARACTER_EYE_LIGHTING

// Preserve the existing Vanilla PBR class contract. No new class is reserved.
bool CharacterNativeEyeClass(float materialClass)
{
	return abs(materialClass * 255.0 - 254.0) < 0.25;
}

// x: direct lobe strength, y: Evaluate-local roughness. No shared material
// or reflection inputs are modified. Invalid or neutral settings are identity.
// verifiedSemanticEye is supplied only by a qualified pixel-identity consumer.
// It is not inferred from a shader ID, a material class or a draw-level flag.
// A semantic Generic eye retains its original native class and BRDF inputs.
float2 CharacterEyeDirectControls(float materialClass, bool verifiedSemanticEye, uint abi, float strength, float multiplier, float nativeRoughness)
{
	const bool semanticGeneric = verifiedSemanticEye && abs(materialClass * 255.0 - 255.0) < 0.25;
	if ((!CharacterNativeEyeClass(materialClass) && !semanticGeneric) || abi != 0x454C5432 ||
		!(strength >= 0.0 && strength <= 2.0) ||
		!(multiplier >= 0.25 && multiplier <= 4.0))
		return float2(1.0, nativeRoughness);
	return float2(strength, multiplier == 1.0 ? nativeRoughness : clamp(nativeRoughness * multiplier, 0.04, 1.0));
}

float3 CharacterEyeScaleDirect(float3 nativeLobe, float strength)
{
	return strength == 1.0 ? nativeLobe : nativeLobe * strength;
}

// MRT2.z is the native square-root encoded environment amplitude. The
// observed Composite terms square it and multiply by 50. Attenuation only
// avoids increasing the native encoded range; 1 is an exact bypass.
// Call only inside an admitted opaque Eye Prepass permutation.
float CharacterEyeReflectionEncodedScale(float nativeEncoded, uint abi, float strength)
{
	if (abi != 0x454C5432 || !(strength >= 0.0 && strength <= 1.0) ||
		strength == 1.0 || !isfinite(nativeEncoded) || nativeEncoded < 0.0)
		return nativeEncoded;
	return nativeEncoded * sqrt(strength);
}

// Material input attenuation is not a final GGX lobe multiplier.
// Only call on the existing admitted MSS Eye Prepass permutation.
// Preserve native values on neutral or invalid inputs, including authored HDR.
float2 CharacterEyeMaterialInputs(float2 nativeInputs, uint abi, float glossScale, float reflectanceScale)
{
	if (abi != 0x454D5231 || !(glossScale >= 0.0 && glossScale <= 1.0) ||
		!(reflectanceScale >= 0.0 && reflectanceScale <= 1.0))
		return nativeInputs;
	float2 result = nativeInputs;
	if (glossScale != 1.0 && isfinite(nativeInputs.x) && nativeInputs.x >= 0.0)
		result.x = nativeInputs.x * glossScale;
	if (reflectanceScale != 1.0 && isfinite(nativeInputs.y) && nativeInputs.y >= 0.0)
		result.y = nativeInputs.y * reflectanceScale;
	return result;
}

// MRT4 RGB is a secondary/emissive contribution, not a final light floor.
// Do not reduce authored emission or write the alpha/AO lane.
float3 CharacterEyeEmissiveFloor(float3 nativeEmission, float3 linearAlbedo, uint abi, float floorStrength)
{
	if (abi != 0x454D5231 || !(floorStrength > 0.0 && floorStrength <= 1.0) ||
		!all(isfinite(nativeEmission)) || !all(isfinite(linearAlbedo)) || any(linearAlbedo < 0.0))
		return nativeEmission;
	return max(nativeEmission, linearAlbedo * floorStrength);
}

#endif
