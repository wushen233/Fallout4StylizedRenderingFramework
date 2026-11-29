#include "FO4/FO4ShaderData.hlsli"
#include "FO4/FaceSDF/TerrainColorCoverage.hlsli"

// The color replay samples an immutable object-depth copy. Reuse its
// coverage predicate but omit material tests, depth and stencil to obtain
// a conservative superset of the original color fragments.
Texture2D<float> TerrainBlendingMaskTexture : register(t55);

float4 main(float4 position : SV_Position) : SV_Target6
{
	const float depthSampled = TerrainBlendingMaskTexture[uint2(position.xy)].x;
	const float factor = TerrainReplayBlendFactor(depthSampled, position.z);
	if (!TerrainColorRampAccepts(factor))
		discard;
	return 0.0;
}
