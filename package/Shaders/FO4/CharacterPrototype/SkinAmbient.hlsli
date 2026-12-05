#ifndef FO4_CHARACTER_PROTOTYPE_SKIN_AMBIENT
#define FO4_CHARACTER_PROTOTYPE_SKIN_AMBIENT

// Input is the independently reconstructed and fitted ambient addback,
// before the existing multi-bounce AO multiply.
float3 CharacterSkinAmbientAddback(float3 fittedAmbient, bool classPreview, bool faceOwnsAmbient,
	float intensity, float3 tint)
{
	if (!classPreview || faceOwnsAmbient || (intensity == 1.0 && all(tint == 1.0)) || !isfinite(intensity) || intensity < 0.0 || intensity > 2.0 ||
		!all(isfinite(tint)) || any(tint < 0.0) || any(tint > 1.0))
		return fittedAmbient;
	return fittedAmbient * intensity * tint;
}

#ifdef F4SRF_SKIN_COMPOSITE_AMBIENT
Buffer<uint4> SkinCompositeAmbientData : register(t70);
Texture2D<float4> HairAmbientLut : register(t71);

float4 CharacterSkinCompositeSettings(float2 pixel, float2 inverseExtent, float material, out float lutStrength)
{
	const float4 disabled = float4(1.0, 1.0, 1.0, -1.0);
	lutStrength = 0.0;
	uint count;
	SkinCompositeAmbientData.GetDimensions(count);
	const bool skin = material == 5.0 / 255.0;
	const bool hair = material == 1.0 / 255.0;
	if ((count != 3 && count != 4) || (!skin && !hair))
		return disabled;
	const uint4 header = SkinCompositeAmbientData.Load(0);
	const uint4 extent = SkinCompositeAmbientData.Load(1);
	const bool legacy = count == 3 && header.x == 0x53414D31 && skin && header.y == 1 && all(header.zw == 0);
	const bool current = count == 4 && header.x == 0x53414D32 && header.y <= 1 && header.z <= 1;
	if ((!legacy && !current) ||
		any(extent.zw == 0) || any(extent.zw > extent.xy) ||
		any(!isfinite(pixel)) || any(pixel < 0.0) || any(pixel >= float2(extent.zw)) ||
		any(!isfinite(inverseExtent)) ||
		any(abs(inverseExtent * float2(extent.xy) - 1.0) * float2(extent.xy) > 0.125))
		return disabled;
	const float weight = asfloat(header.w);
	if (current && hair && weight > 0.0 && weight <= 1.0)
		lutStrength = weight;
	return (skin ? header.y : header.z) == 1 ? asfloat(SkinCompositeAmbientData.Load(skin ? 2 : 3)) : disabled;
}

float4 CharacterSkinCompositeSettings(float2 pixel, float2 inverseExtent, float material)
{
	float unusedLut;
	return CharacterSkinCompositeSettings(pixel, inverseExtent, material, unusedLut);
}
#endif

#endif
