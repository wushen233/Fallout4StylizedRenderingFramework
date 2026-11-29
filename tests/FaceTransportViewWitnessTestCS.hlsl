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
