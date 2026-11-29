#ifndef FO4_FACE_SDF_LIGHT_CONSUMER
#define FO4_FACE_SDF_LIGHT_CONSUMER

#include "FO4/FO4ShaderData.hlsli"
#include "FO4/FaceSDF/ViewWitness.hlsli"

cbuffer FaceSdfConsumer : register(b8)
{
	uint FaceSdfConsumerValid;
	uint3 FaceSdfConsumerReserved;
};

float FaceSdfDirectDiffuseFactor(float2 pixelPosition, float3 lightDirectionView, float3 sunDirectionView, float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip)
{
	if (FaceSdfConsumerValid == 0 || any(!isfinite(float4(lightDirectionView, 1.0))))
		return 1.0;
	const float lightLengthSq = dot(lightDirectionView, lightDirectionView);
	const float sunLengthSq = dot(sunDirectionView, sunDirectionView);
	if (!isfinite(lightLengthSq) || !isfinite(sunLengthSq) || lightLengthSq < 1.0e-8 || sunLengthSq < 1.0e-8)
		return 1.0;
	const float3 light = lightDirectionView * rsqrt(lightLengthSq);
	const float3 sun = sunDirectionView * rsqrt(sunLengthSq);
	if (dot(light, sun) < 0.9995)
		return 1.0;

	uint width, height;
	ExtendedMaterials::ParallaxShadowTexture.GetDimensions(width, height);
	if (width == 0 || height == 0)
		return 1.0;
	// A different viewport/extent must not sample a valid marker at the edge.
	if (any(!isfinite(pixelPosition)) || any(pixelPosition < 0.0) || any(pixelPosition >= float2(width, height)))
		return 1.0;
	const uint2 texel = (uint2)pixelPosition;
	const float4 payload = ExtendedMaterials::ParallaxShadowTexture.Load(int3(texel, 0));
	// Exact UNORM marker only; this is not a substitute for writer coverage.
	if (!all(isfinite(payload)) || payload.b != 1.0)
		return 1.0;
	// No CPU pointer comparison can establish the actual b12 contents.
	if (!FaceSdfViewMatches(worldToView, viewToClip, worldToClip))
		return 1.0;
	return saturate(payload.g);
}

#endif
