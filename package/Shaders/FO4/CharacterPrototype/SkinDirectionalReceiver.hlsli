#ifndef FO4_CHARACTER_PROTOTYPE_SKIN_DIRECTIONAL_RECEIVER
#define FO4_CHARACTER_PROTOTYPE_SKIN_DIRECTIONAL_RECEIVER

#ifndef F4SRF_SKIN_REPLAY
Texture2D<float2> SkinFinalMarkers : register(t69);

cbuffer SkinDirectionalReceiver : register(b13)
{
	uint SkinReceiverAbi;
	uint SkinReceiverValid;
	uint SkinReceiverMode;
	uint SkinReceiverReserved;
	uint2 SkinAllocation;
	uint2 SkinActiveExtent;
	float4 SkinRamp;
	float4 SkinLightTint;
	float4 SkinShadowTint;
	uint4 HairPreviewHeader;
	float4 HairPreviewSettings;
	uint4 HairColorHeader;
	float4 HairLightTint;
	float4 HairSpecularTint;
	float4 HairColorSettings;
};

bool CharacterHairAuthorized(float2 position, float material)
{
	return HairPreviewHeader.x == 0x48414931 && material == 1.0 / 255.0 &&
	       all(position >= 0.0) && all(position < float2(SkinActiveExtent)) && all(SkinActiveExtent <= SkinAllocation);
}

float CharacterHairDirectionalSpecularExponent(float nativeExponent, float2 position, float material)
{
	if (HairColorHeader.x != 0x48434C31 || HairSpecularTint.w == 1.0 || !CharacterHairAuthorized(position, material))
		return nativeExponent;
	return CharacterHairSpecularWidthExponent(nativeExponent, HairSpecularTint.w);
}

float3 CharacterHairDirectionalSpecular(float3 nativeDirect, float2 position, float material)
{
	if (!CharacterHairAuthorized(position, material) || HairColorHeader.x != 0x48434C31 || HairColorHeader.w != 1)
		return nativeDirect;
	if (HairColorSettings.z == 1.0 && all(HairSpecularTint.rgb == 1.0))
		return nativeDirect;
	const float3 colored = nativeDirect * HairSpecularTint.rgb * HairColorSettings.z;
	return all(isfinite(colored)) ? colored : nativeDirect;
}

float3 CharacterHairDirectionalDiffuse(float3 nativeDirect, float2 position, float material, float nativeHairIntensity)
{
	const bool authorized = CharacterHairAuthorized(position, material);
	if (authorized && HairColorHeader.x == 0x48434C31 && isfinite(nativeHairIntensity) && (HairColorHeader.y == 1 || HairColorHeader.z == 1)) {
		const float weight = smoothstep(HairPreviewSettings.x - HairPreviewSettings.y,
			HairPreviewSettings.x + HairPreviewSettings.y, nativeHairIntensity);
		const float3 darkTint = HairColorHeader.y == 1 ? lerp(1.0, asfloat(HairPreviewHeader.yzw), HairColorSettings.x) : 1.0;
		const float3 lightTint = HairColorHeader.y == 1 ? lerp(1.0, HairLightTint.rgb, HairColorSettings.x) : 1.0;
		const float scalarWeight = HairPreviewSettings.w > 0.0 ?
		                               smoothstep(HairPreviewSettings.z - HairPreviewSettings.w, HairPreviewSettings.z + HairPreviewSettings.w, nativeHairIntensity) :
		                               weight;
		const float response = HairColorHeader.z == 1 ? lerp(HairColorSettings.y, 1.0, scalarWeight) : 1.0;
		const float3 colored = CharacterLightingColor(nativeDirect, darkTint, lightTint, weight, response);
		return all(isfinite(colored)) ? colored : nativeDirect;
	}
	if (HairColorHeader.x == 0x48434C31 && HairColorSettings.w == 0.0)
		return nativeDirect;
	return CharacterHairDiffuseRamp(nativeDirect, material, authorized, nativeHairIntensity,
		HairPreviewSettings.x, HairPreviewSettings.y, asfloat(HairPreviewHeader.yzw));
}
#endif

float3 CharacterSkinDirectionalDiffuse(float3 nativeDirect, float2 position, bool faceOwnsDirect, float material,
	float3 radiance, float nDotL, float nativeDiffuseWeight)
{
	if (faceOwnsDirect || !(abs(material * 255.0 - 5.0) < 0.25) || !all(isfinite(position)) || any(position < 0.0))
		return nativeDirect;

#ifdef F4SRF_SKIN_REPLAY
	const float marker = SkinReplayMarker(uint2(position));
	return CharacterSkinSelectDirect(nativeDirect, F4SRF_SKIN_REPLAY, true, false, marker,
		radiance, nDotL, nativeDiffuseWeight, CharacterSkinDirectPreset(F4SRF_SKIN_REPLAY));
#else
	if (SkinReceiverValid != 1 || (SkinReceiverAbi != 0x534B4431 && SkinReceiverAbi != 0x464D5031) || SkinReceiverMode < 2 || SkinReceiverMode > 3 || SkinReceiverReserved != 0 ||
		any(position >= float2(SkinActiveExtent)) || any(SkinActiveExtent > SkinAllocation))
		return nativeDirect;

	CharacterSkinDirectSettings settings;
	settings.threshold = SkinRamp.x;
	settings.softness = SkinRamp.y;
	settings.intensity = SkinRamp.z;
	settings.shadowFloor = SkinRamp.w;
	settings.lightTint = SkinLightTint.xyz;
	settings.shadowTint = SkinShadowTint.xyz;
	if (SkinReceiverAbi == 0x464D5031)
		return material == (5.0 / 255.0) ? CharacterSkinApplyDirect(nativeDirect, radiance, nDotL, nativeDiffuseWeight, settings) : nativeDirect;

	uint2 dimensions;
	SkinFinalMarkers.GetDimensions(dimensions.x, dimensions.y);
	if (any(dimensions != SkinAllocation))
		return nativeDirect;

	return CharacterSkinSelectDirect(nativeDirect, SkinReceiverMode, true, false,
		SkinFinalMarkers.Load(int3(uint2(position), 0)).g, radiance, nDotL, nativeDiffuseWeight, settings);
#endif
}

#endif
