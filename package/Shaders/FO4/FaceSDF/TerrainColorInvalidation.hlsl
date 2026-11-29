#include "FO4/FO4ShaderData.hlsli"
#include "FO4/Depth.hlsli"

// The color replay samples an immutable object-depth copy. Reuse its
// coverage predicate but omit material tests, depth and stencil to obtain
// a conservative superset of the original color fragments.
Texture2D<float> TerrainBlendingMaskTexture : register(t55);

float4 main(float4 position : SV_Position) : SV_Target6
{
	const float depthSampled = TerrainBlendingMaskTexture[uint2(position.xy)].x;
	const float depthSampledLinear = SharedData::GetScreenDepth(FO4Depth::ProjectionDepth(depthSampled));
	const float depthPixelLinear = SharedData::GetScreenDepth(FO4Depth::ProjectionDepth(position.z));
	float factor = saturate((depthSampledLinear - depthPixelLinear) / 10.0);
	if (position.z == depthSampled)
		factor = 1.0;
	if (!isfinite(factor) || factor < 1.0 / 255.0 || factor >= 1.0)
		discard;
	return 0.0;
}
