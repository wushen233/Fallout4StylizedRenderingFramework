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
