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

// Isolated exercised receiver. Binding layout belongs to this fixture.
#include "../package/Shaders/FO4/CharacterPrototype/Direct.hlsli"

cbuffer CharacterPrototypeFixture : register(b9)
{
	uint PrototypeMode;
	uint PrototypeMatches;
	float PrototypeVisibility;
	float PrototypeGeometryWeight;
	float4 PrototypeSunDirection;
	float4 PrototypeRadiance;
};

float4 CharacterPrototypeTestPS(float4 p : SV_Position) : SV_Target0
{
	// Native direct, other direct/indirect and alpha remain separately owned.
	float3 nativeDirect = 0.25 * PrototypeRadiance.rgb * PrototypeVisibility;
	float3 unchanged = float3(0.125, 0.25, 0.375);
	return float4(unchanged + CharacterPrototypeSelectDirect(nativeDirect, PrototypeMode, PrototypeMatches != 0,
								  float3(0, 0, 1), PrototypeSunDirection.xyz, PrototypeRadiance.rgb,
								  PrototypeGeometryWeight, PrototypeVisibility),
		0.5);
}
