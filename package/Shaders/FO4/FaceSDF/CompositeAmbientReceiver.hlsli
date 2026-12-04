#ifndef FO4_FACE_SDF_COMPOSITE_AMBIENT_RECEIVER
#define FO4_FACE_SDF_COMPOSITE_AMBIENT_RECEIVER

#ifndef FO4_FACE_SDF_VIEW_WITNESS
#	include "FO4/FaceSDF/ViewWitness.hlsli"
#endif

cbuffer FaceSdfConsumer : register(b8)
{
	float4 FaceSdfAmbientValues;
	uint FaceSdfAmbientValid;
	uint FaceSdfAmbientAbi;
	uint2 FaceSdfAmbientAllocation;
	uint2 FaceSdfAmbientActiveExtent;
};
Texture2D<float4> ParallaxShadowTexture : register(t66);

FaceSdfAmbientResponse FaceSdfCompositeAmbient(float2 pixel, float2 inverseExtent, float material,
	float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip)
{
	FaceSdfAmbientResponse response = { false, 1.0, 1.0, 1.0, 1.0 };
	// Skin (material 5) receives the first Composite's diffuse adjustment
	// before the native skin scattering path. Material 1 stays excluded.
	if (!ScreenSpaceGI::Enabled || FaceSdfAmbientValid != 1 || FaceSdfAmbientAbi != 0x46414332u ||
		!isfinite(material) || abs(material * 255.0 - 1.0) < 0.25 ||
		any(!isfinite(FaceSdfAmbientValues)) || any(FaceSdfAmbientValues < 0.0) ||
		any(FaceSdfAmbientValues > float4(2, 1, 1, 1)))
		return response;
	// The native Composite samples its allocation-sized inputs using
	// SV_POSITION.xy * VPOSOffset.xy. SSGI and Face use direct texel loads.
	// Bound accumulated UV error to an eighth of a texel across the allocation.
	uint width, height;
	ParallaxShadowTexture.GetDimensions(width, height);
	if (width == 0 || height == 0 || any(uint2(width, height) != FaceSdfAmbientAllocation) ||
		any(FaceSdfAmbientActiveExtent == 0) || any(FaceSdfAmbientActiveExtent > FaceSdfAmbientAllocation) ||
		any(!isfinite(inverseExtent)) || any(abs(inverseExtent * float2(width, height) - 1.0) * float2(width, height) > 0.125) ||
		any(!isfinite(pixel)) || any(pixel < 0.0) || any(pixel >= float2(FaceSdfAmbientActiveExtent)))
		return response;
	if (ParallaxShadowTexture.Load(int3(uint2(pixel), 0)).b != 1.0 ||
		!FaceSdfViewMatches(worldToView, viewToClip, worldToClip))
		return response;
	response.accepted = true;
	response.intensity = FaceSdfAmbientValues.x;
	response.normalInfluence = FaceSdfAmbientValues.y;
	response.iblInfluence = FaceSdfAmbientValues.z;
	response.colorInfluence = FaceSdfAmbientValues.w;
	return response;
}
#endif
