#include "../package/Shaders/FO4/FaceSDF/ViewWitness.hlsli"

cbuffer NativeMatrices : register(b12)
{
	row_major float4x4 WorldToView;
	row_major float4x4 ViewToClip;
	row_major float4x4 WorldToClip;
};

RWBuffer<uint> Result : register(u0);

[numthreads(1, 1, 1)] void main() {
	Result[0] = FaceSdfViewMatches(WorldToView, ViewToClip, WorldToClip) ? 1 : 0;
}

// Same receiver and RGB-only substitution as the captured shadow family.
#include "../package/Shaders/FO4/FaceSDF/ShadowReceiver.hlsli"

float4 ShadowTestVS(uint vertex : SV_VertexID) : SV_Position
{
	return float4(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
}

float4 ShadowTestPS(float4 position : SV_Position) : SV_Target0
{
	float4 value = float4(0.25, 0.5, 0.75, 0.375);
	if (FaceSdfAcceptIndependentCascade(position.xy, false, WorldToView, ViewToClip, WorldToClip))
		value.rgb = 1.0;
	return value;
}

#include "../package/Shaders/FO4/FaceSDF/StylizedAmbient.hlsli"

cbuffer TestComposite : register(b10)
{
	uint TestSsgiEnabled;
	float TestInverseWidth;
	float TestInverseHeight;
	float TestPixelOffset;
	float TestMaterial;
};
namespace ScreenSpaceGI
{
	static const bool Enabled = TestSsgiEnabled != 0;
}
#define ParallaxShadowTexture TestAmbientPayload
#define FaceSdfConsumer TestAmbientConsumer
#include "../package/Shaders/FO4/FaceSDF/CompositeAmbientReceiver.hlsli"
#undef FaceSdfConsumer
#undef ParallaxShadowTexture

float4 AmbientTestPS(float4 position : SV_Position) : SV_Target0
{
	const FaceSdfAmbientResponse response = FaceSdfCompositeAmbient(
		position.xy + float2(TestPixelOffset, 0), float2(TestInverseWidth, TestInverseHeight), TestMaterial, WorldToView, ViewToClip, WorldToClip);
	const float3 nativeAmbient = float3(0.25, 0.5, 0.75);
	return float4(FaceSdfAmbientAddback(nativeAmbient, nativeAmbient, nativeAmbient,
					  response, 1, 1, 1, nativeAmbient, nativeAmbient, nativeAmbient),
		0.375);
}

#define F4SRF_SKIN_COMPOSITE_AMBIENT 1
#include "../package/Shaders/FO4/CharacterPrototype/SkinAmbient.hlsli"
#undef F4SRF_SKIN_COMPOSITE_AMBIENT

float4 SkinAmbientPrototypePS(float4 position : SV_Position) : SV_Target0
{
	const float3 fittedAmbient = float3(0.25, 0.5, 0.75);
	const float3 directAndBounce = float3(0.125, 0.25, 0.375);
	const float3 addback = CharacterSkinAmbientAddback(fittedAmbient,
		TestMaterial == 5.0 / 255.0, TestPixelOffset != 0.0, TestInverseWidth, float3(1.0, 0.5, 1.0));
	return float4(directAndBounce + 0.5 * addback, 0.375);
}

// Isolated exercised receiver. Binding layout belongs to this fixture.
#include "../package/Shaders/FO4/CharacterPrototype/Direct.hlsli"
#include "../package/Shaders/FO4/CharacterPrototype/Ownership.hlsli"
Texture2D<uint> PrototypeOwners : register(t0);

cbuffer CharacterPrototypeFixture : register(b9)
{
	uint PrototypeMode;
	uint PrototypeToken;
	float PrototypeVisibility;
	float PrototypeGeometryWeight;
	float4 PrototypeSunDirection;
	float4 PrototypeRadiance;
	uint2 PrototypeActive;
	uint2 PrototypeAllocation;
	uint PrototypeProducedToken;
	float PrototypeProducerDepth;
	float PrototypeSampleOffset;
	uint PrototypeFaceOwner;
};

float4 CharacterPrototypeTestPS(float4 p : SV_Position) : SV_Target0
{
	// Native input is already evaluated and independent of the prototype.
	float3 nativeDirect = float3(0.125, 0.0625, 0.03125);
	const bool owns = CharacterPrototypeOwnsPixel(PrototypeOwners, p.xy + float2(PrototypeSampleOffset, 0),
						  PrototypeToken, PrototypeActive, PrototypeAllocation, PrototypeFaceOwner != 0) &&
	                  FaceSdfViewMatches(WorldToView, ViewToClip, WorldToClip);
	float3 unchanged = float3(0.125, 0.25, 0.375);
	return float4(unchanged + CharacterPrototypeSelectDirect(nativeDirect, PrototypeMode, owns,
								  float3(0, 0, 1), PrototypeSunDirection.xyz, PrototypeRadiance.rgb,
								  PrototypeGeometryWeight, PrototypeVisibility),
		0.5);
}

struct PrototypeOwnerOutput
{
	uint owner: SV_Target0;
	float depth: SV_Depth;
};

PrototypeOwnerOutput CharacterPrototypeOwnerPS()
{
	if (PrototypeMode == 3)
		discard;
	PrototypeOwnerOutput output;
	output.owner = PrototypeProducedToken;
	output.depth = PrototypeProducerDepth;
	return output;
}

#include "../package/Shaders/FO4/CharacterPrototype/SkinProducer.hlsli"

struct SkinProducerTestOutput
{
	float4 profile: SV_Target0;
	float depth: SV_Depth;
};

SkinProducerTestOutput SkinProducerTestPS()
{
	if (PrototypeMode == 3)
		discard;
	SkinProducerTestOutput output;
	output.profile = CharacterSkinProfileOutput(PrototypeVisibility, 1.0, PrototypeProducerDepth,
		CharacterSkinTechnique((PrototypeProducedToken & 8) != 0, (PrototypeProducedToken & 1) != 0, (PrototypeProducedToken & 16) != 0),
		(PrototypeProducedToken & 2) != 0, (PrototypeProducedToken & 4) != 0);
	output.depth = PrototypeProducerDepth;
	return output;
}

#include "../package/Shaders/FO4/CharacterPrototype/CharacterColor.hlsli"

#include "../package/Shaders/FO4/CharacterPrototype/EyeLighting.hlsli"
#include "../package/Shaders/FO4/CharacterPrototype/SemanticEyePixel.hlsli"
#include "EyeMatCapPrototype.hlsli"

SkinProducerTestOutput SemanticEyePayloadTestPS()
{
	if (PrototypeMode == 3)
		discard;
	SkinProducerTestOutput output;
	output.profile = CharacterPackSemanticEye(float4(PrototypeVisibility, PrototypeGeometryWeight, 0, 1), PrototypeProducedToken == 1);
	output.depth = PrototypeProducerDepth;
	return output;
}

Texture2D<float4> SemanticEyeFixturePayload : register(t75);

float4 SemanticEyeReceiverTestPS(float4 position : SV_Position) : SV_Target0
{
	const bool eye = CharacterReadSemanticEye(SemanticEyeFixturePayload, position.xy + float2(PrototypeSampleOffset, 0),
		PrototypeActive, PrototypeAllocation, PrototypeMode == 1 && PrototypeFaceOwner == 0);
	const float2 controls = CharacterEyeDirectControls(1.0, eye, 0x454C5432, 0.0, 4.0, 0.25);
	return float4(controls, CharacterEyeScaleDirect(float3(0.125, 0.125, 0.125), controls.x).x, 0.375);
}

float4 EyeDirectControlsTestPS(float4 position : SV_Position) : SV_Target0
{
	const float2 controls = CharacterEyeDirectControls(TestMaterial, TestPixelOffset == 1.0, TestSsgiEnabled, TestInverseWidth, TestInverseHeight, 0.25);
	const float3 scaled = CharacterEyeScaleDirect(float3(0.125, 0.25, 0.5), controls.x);
	return float4(controls, scaled.x, 0.375);
}

float4 EyeReflectionEncodedTestPS(float4 position : SV_Position) : SV_Target0
{
	const float encoded = CharacterEyeReflectionEncodedScale(0.25, TestSsgiEnabled, TestInverseWidth);
	return float4(encoded, encoded * encoded * 50.0, 0.5, 0.375);
}

float4 EyeMaterialResponseTestPS(float4 position : SV_Position) : SV_Target0
{
	const float2 inputs = CharacterEyeMaterialInputs(float2(0.5, 0.25), TestSsgiEnabled, TestInverseWidth, TestInverseHeight);
	const float3 emission = CharacterEyeEmissiveFloor(float3(0.125, 0.25, 0.5), float3(0.75, 0.5, 0.25), TestSsgiEnabled, TestPixelOffset);
	return float4(inputs, emission.x, emission.z);
}

#include "../package/Shaders/FO4/EnvironmentDebug.hlsli"

float4 EnvironmentDebugTestPS(float4 position : SV_Position) : SV_Target0
{
	const float3 color = TestSsgiEnabled == 7 ? VanillaPBR::EnvironmentClassDebug(TestMaterial) :
	                                            VanillaPBR::EnvironmentSourceDebug(TestInverseWidth != 0, TestInverseHeight != 0);
	return float4(color, 0.375);
}

Texture2D<float4> TestCharacterLut : register(t74);
SamplerState TestCharacterLutSampler : register(s7);

float4 CharacterColorTestPS(float4 position : SV_Position) : SV_Target0
{
	const float3 base = float3(0.25, 0.5, 0.21404114);
	if (TestSsgiEnabled == 2)
		return float4(CharacterMaterialColor(base, 2, 1), 0.375);
	if (TestSsgiEnabled == 3)
		return float4(CharacterLightingColor(base, float3(0.5, 1, 1), 1, 0, 0.5), 0.375);
	if (TestSsgiEnabled == 4)
		return float4(CharacterMaterialColor(base, 1, 0), 0.375);
	if (TestSsgiEnabled >= 9) {
		float2 uv;
		if (!EyeMatCapUV(float3(TestInverseWidth, TestInverseHeight, TestSsgiEnabled == 12 ? 0 : 1), uv))
			return float4(base, 0.375);
		const float3 highlight = TestCharacterLut.SampleLevel(TestCharacterLutSampler, uv, 0).rgb;
		const float strength = TestSsgiEnabled == 10 ? 0.0 : TestSsgiEnabled == 11 ? 1.0 :
		                                                                             0.5;
		const float3 tint = TestSsgiEnabled == 11 ? float3(0, 1, 1) : float3(1, 0.5, 0);
		const float3 response = EyeMatCapAddback(base, highlight, TestMaterial, TestPixelOffset, strength, tint);
		return float4(response, 0.375);
	}
	if (TestSsgiEnabled == 7 || TestSsgiEnabled == 8)
		return float4(CharacterEyeMaterialColor(base, TestSsgiEnabled == 7 ? 0x454D4331 : 0,
						  TestInverseWidth, TestInverseHeight, float3(TestMaterial, 1, 1)),
			0.375);
	if (TestSsgiEnabled == 6)
		return float4(CharacterHairMaterialColor(base, TestInverseWidth, TestInverseHeight,
						  float3(TestMaterial, 1, 1)),
			0.375);
	if (TestSsgiEnabled == 5) {
		const float3 coordinate = float3(TestMaterial, TestInverseHeight, TestPixelOffset);
		return float4(CharacterMaterialShadowColor(coordinate, true, TestInverseWidth,
						  TestCharacterLut, TestCharacterLutSampler),
			0.375);
	}
	return float4(CharacterMaterialShadowColor(base, TestSsgiEnabled != 0, TestInverseWidth,
					  TestCharacterLut, TestCharacterLutSampler),
		0.375);
}

#include "../package/Shaders/FO4/CharacterPrototype/HairDirect.hlsli"
#include "../package/Shaders/FO4/CharacterPrototype/SkinDirect.hlsli"
#include "../package/Shaders/FO4/CharacterPrototype/SkinDirectionalReceiver.hlsli"

float4 SkinDirectTestPS(float4 position : SV_Position) : SV_Target0
{
	const float3 native = float3(0.125, 0.25, 0.375);
	const float material = PrototypeToken >= 3 ? 1.0 / 255.0 : PrototypeToken == 2 ? 1.0 :
	                                                                                 5.0 / 255.0;
	const float3 skin = CharacterSkinDirectionalDiffuse(native, position.xy, PrototypeFaceOwner != 0, material,
		PrototypeRadiance.rgb, PrototypeVisibility, PrototypeGeometryWeight);
	if (PrototypeToken == 5) {
		const float exponent = CharacterHairDirectionalSpecularExponent(4.0, position.xy, material);
		return float4((exp2(log2(0.5) * exponent) * PrototypeRadiance.w).xxx, 0.5);
	}
	if (PrototypeToken == 4)
		return float4(CharacterHairDirectionalSpecular(native * PrototypeRadiance.w, position.xy, material), 0.5);
	return float4(CharacterHairDirectionalDiffuse(skin, position.xy, material, PrototypeGeometryWeight) * PrototypeRadiance.w, 0.5);
}

float4 HairRampPrototypePS(float4 position : SV_Position) : SV_Target0
{
	const float3 diffuse = float3(0.25, 0.5, 0.75);
	const float3 ramp = CharacterHairDiffuseRamp(diffuse, TestMaterial, TestSsgiEnabled != 0,
		TestInverseWidth, 0.5, 0.25, float3(0.5, 0.75, 1.0));
	return float4(ramp * TestInverseHeight, 0.375);
}

float4 SkinAmbientBindingTestPS(float4 position : SV_Position) : SV_Target0
{
	float lutStrength;
	const float4 settings = CharacterSkinCompositeSettings(position.xy + float2(TestPixelOffset, 0),
		float2(TestInverseWidth, TestInverseHeight), TestMaterial, lutStrength);
	if (TestSsgiEnabled == 3)
		return float4(lutStrength.xxx, 0.375);
	return float4(CharacterSkinAmbientAddback(float3(0.25, 0.5, 0.75), settings.w >= 0,
					  TestSsgiEnabled == 2, settings.w, settings.xyz),
		0.375);
}
