#ifndef FO4_FACE_SDF_LIGHT_CONSUMER
#define FO4_FACE_SDF_LIGHT_CONSUMER

#include "FO4/FO4ShaderData.hlsli"
#include "FO4/FaceSDF/ViewWitness.hlsli"
#include "FO4/FaceSDF/LightingModel.hlsli"

cbuffer FaceSdfConsumer : register(b8)
{
	uint FaceSdfConsumerValid;
	uint FaceSdfLightingMode;  // 0 Multiply, 1 Hybrid, 2 Replace
	float FaceSdfHybridWeight;
	uint FaceSdfConsumerReserved;
};

bool FaceSdfTryReadFactor(float2 pixelPosition, float3 lightDirectionView, float3 sunDirectionView, float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip, out float factor)
{
	factor = 1.0;
	if (FaceSdfConsumerValid == 0 || any(!isfinite(float4(lightDirectionView, 1.0))))
		return false;
	const float lightLengthSq = dot(lightDirectionView, lightDirectionView);
	const float sunLengthSq = dot(sunDirectionView, sunDirectionView);
	if (!isfinite(lightLengthSq) || !isfinite(sunLengthSq) || lightLengthSq < 1.0e-8 || sunLengthSq < 1.0e-8)
		return false;
	const float3 light = lightDirectionView * rsqrt(lightLengthSq);
	const float3 sun = sunDirectionView * rsqrt(sunLengthSq);
	if (dot(light, sun) < 0.9995)
		return false;

	uint width, height;
	ExtendedMaterials::ParallaxShadowTexture.GetDimensions(width, height);
	if (width == 0 || height == 0)
		return false;
	// A different viewport/extent must not sample a valid marker at the edge.
	if (any(!isfinite(pixelPosition)) || any(pixelPosition < 0.0) || any(pixelPosition >= float2(width, height)))
		return false;
	const uint2 texel = (uint2)pixelPosition;
	const float4 payload = ExtendedMaterials::ParallaxShadowTexture.Load(int3(texel, 0));
	// Exact UNORM marker only; this is not a substitute for writer coverage.
	if (!all(isfinite(payload)) || payload.b != 1.0)
		return false;
	// No CPU pointer comparison can establish the actual b12 contents.
	if (!FaceSdfViewMatches(worldToView, viewToClip, worldToClip))
		return false;
	factor = saturate(payload.g);
	return true;
}

float3 FaceSdfApplyDirectDiffuse(float3 sunColor, float nativeBrdf, float3 pixelPosition, float rawDepth,
	float3 lightDirectionView, float3 sunDirectionView, float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip,
	bool specialMaterial, bool nativeFrontContactApplied)
{
	const float3 nativeDiffuse = sunColor * nativeBrdf;
	float factor;
	if (!FaceSdfTryReadFactor(pixelPosition.xy, lightDirectionView, sunDirectionView, worldToView, viewToClip, worldToClip, factor))
		return nativeDiffuse;
	float replacementContact = 1.0;
#if defined(SCREEN_SPACE_SHADOWS)
	// Native back-facing normals skip front contact shadow. A replacement
	// can introduce direct light there, so apply the missing visibility
	// only to the new lobe (not to native diffuse or native specular).
	if (FaceSdfLightingMode != 0 && FaceSdfLightingMode <= 2 && !specialMaterial &&
		!nativeFrontContactApplied && (FaceSdfLightingMode == 2 || FaceSdfHybridWeight > 0.0))
		replacementContact = FO4ScreenSpaceShadowVisibility(pixelPosition, rawDepth).x;
#endif
	return FaceSdfComposeDirectDiffuse(nativeDiffuse, sunColor, true, factor, FaceSdfLightingMode, FaceSdfHybridWeight, replacementContact, specialMaterial);
}

#endif
