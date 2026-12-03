#ifndef FO4_FACE_SDF_LIGHT_CONSUMER
#define FO4_FACE_SDF_LIGHT_CONSUMER

#include "FO4/FO4ShaderData.hlsli"
#include "FO4/FaceSDF/LightingModel.hlsli"
#include "FO4/FaceSDF/ViewWitness.hlsli"

cbuffer FaceSdfConsumer : register(b8)
{
	uint FaceSdfConsumerValid;
	uint FaceSdfLightingMode;  // 0 Multiply, 1 Hybrid, 2 Replace
	float FaceSdfHybridWeight;
	uint FaceSdfPreviewEnabled;
	float FaceSdfDirectIntensity;
	float FaceSdfShadowFloor;
	float FaceSdfNativeWrapWeight;
	float FaceSdfNativeFresnelWeight;
	float FaceSdfSpecularWeight;
	uint FaceSdfForceFullyLit;
	uint FaceSdfShadowMapBypass;
	uint FaceSdfLightingDebugMode;
	float FaceSdfDirectContrast;
	float4 FaceSdfLitTint;
	float4 FaceSdfShadowTint;
};

uint FaceSdfReadFactorStatus(float2 pixelPosition, float3 lightDirectionView, float3 sunDirectionView, float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip, out float factor)
{
	factor = 1.0;
	if (FaceSdfConsumerValid == 0)
		return 1;
	if (any(!isfinite(float4(lightDirectionView, 1.0))))
		return 2;
	const float lightLengthSq = dot(lightDirectionView, lightDirectionView);
	const float sunLengthSq = dot(sunDirectionView, sunDirectionView);
	if (!isfinite(lightLengthSq) || !isfinite(sunLengthSq) || lightLengthSq < 1.0e-8 || sunLengthSq < 1.0e-8)
		return 2;
	const float3 light = lightDirectionView * rsqrt(lightLengthSq);
	const float3 sun = sunDirectionView * rsqrt(sunLengthSq);
	if (dot(light, sun) < 0.9995)
		return 2;

	uint width, height;
	ExtendedMaterials::ParallaxShadowTexture.GetDimensions(width, height);
	if (width == 0 || height == 0)
		return 3;
	// A different viewport/extent must not sample a valid marker at the edge.
	if (any(!isfinite(pixelPosition)) || any(pixelPosition < 0.0) || any(pixelPosition >= float2(width, height)))
		return 3;
	const uint2 texel = (uint2)pixelPosition;
	const float4 payload = ExtendedMaterials::ParallaxShadowTexture.Load(int3(texel, 0));
	// Exact UNORM marker only; this is not a substitute for writer coverage.
	if (!all(isfinite(payload)) || payload.b != 1.0)
		return 4;
	// No CPU pointer comparison can establish the actual b12 contents.
	if (!FaceSdfViewMatches(worldToView, viewToClip, worldToClip))
		return 5;
	factor = saturate(payload.g);
	return 0;
}

struct FaceSdfPixelState
{
	bool applied;
	uint rejection;
	bool refine;
	float factor;
	float cascadeVisibility;
	float tintFactor;
};

FaceSdfPixelState FaceSdfReadPixelState(float2 pixelPosition, float3 lightDirectionView, float3 sunDirectionView,
	float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip, bool specialMaterial)
{
	FaceSdfPixelState state;
	state.factor = 1.0;
	state.cascadeVisibility = 1.0;
	state.tintFactor = 1.0;
	state.rejection = FaceSdfReadFactorStatus(pixelPosition, lightDirectionView, sunDirectionView, worldToView, viewToClip, worldToClip, state.factor);
	state.applied = state.rejection == 0 && FaceSdfLightingMode <= 2 &&
	                (FaceSdfLightingMode == 0 || (!specialMaterial && (FaceSdfLightingMode == 2 || FaceSdfHybridWeight > 0.0)));
	if (!state.applied && state.rejection == 0)
		state.rejection = specialMaterial && FaceSdfLightingMode != 0 ? 6 : 7;
	state.refine = state.applied && FaceSdfPreviewEnabled != 0 && FaceSdfLightingMode != 0;
	if (state.refine) {
		if (FaceSdfForceFullyLit != 0)
			state.factor = 1.0;
		else {
			if (FaceSdfDirectContrast != 1.0)
				state.factor = saturate((state.factor - 0.5) * FaceSdfDirectContrast + 0.5);
			state.tintFactor = state.factor;
			if (FaceSdfShadowFloor != 0.0)
				state.factor = lerp(FaceSdfShadowFloor, 1.0, state.factor);
		}
	}
	return state;
}

float FaceSdfAdjustCascade(inout FaceSdfPixelState state, float visibility)
{
	state.cascadeVisibility = visibility;
	return state.refine && FaceSdfShadowMapBypass != 0 ? 1.0 : visibility;
}

// Debug changes only the directional contribution, not the final composed frame.
void FaceSdfDebugDirectional(FaceSdfPixelState state, inout float3 diffuse, inout float3 specular)
{
	if (FaceSdfConsumerValid == 0 || FaceSdfPreviewEnabled == 0 || FaceSdfLightingDebugMode == 0)
		return;
	if (FaceSdfLightingDebugMode == 4) {
		diffuse = (float(state.rejection) / 7.0).xxx;
		specular = 0.0;
		return;
	}
	float value = 0.0;
	if (state.applied) {
		if (FaceSdfLightingDebugMode == 1)
			value = 1.0;
		else if (FaceSdfLightingDebugMode == 2)
			value = state.factor;
		else if (FaceSdfLightingDebugMode == 3)
			value = state.cascadeVisibility;
	}
	diffuse = value.xxx;
	specular = 0.0;
}

float3 FaceSdfApplyDirectDiffuse(float3 sunColor, float nativeBrdf, float3 pixelPosition, float rawDepth,
	FaceSdfPixelState state, bool specialMaterial, bool nativeFrontContactApplied)
{
	const float3 nativeDiffuse = sunColor * nativeBrdf;
	if (!state.applied)
		return nativeDiffuse;
	const float factor = state.factor;
	if (state.refine && FaceSdfDirectIntensity != 1.0)
		sunColor *= FaceSdfDirectIntensity;
	if (state.refine)
		sunColor = FaceSdfTintReplacementSun(sunColor, FaceSdfShadowTint.rgb, FaceSdfLitTint.rgb, state.tintFactor);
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
