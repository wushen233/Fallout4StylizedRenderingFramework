#ifndef FO4_TERRAIN_COLOR_COVERAGE
#define FO4_TERRAIN_COLOR_COVERAGE

#include "FO4/Depth.hlsli"

// Caller provides the same immutable object depth and rasterized pixel depth.
float TerrainReplayBlendFactor(float objectDepth, float pixelDepth)
{
	const float objectLinear = SharedData::GetScreenDepth(FO4Depth::ProjectionDepth(objectDepth));
	const float pixelLinear = SharedData::GetScreenDepth(FO4Depth::ProjectionDepth(pixelDepth));
	return pixelDepth == objectDepth ? 1.0 : saturate((objectLinear - pixelLinear) / 10.0);
}

bool TerrainColorRampAccepts(float factor)
{
	return !(factor < 1.0 / 255.0 || factor >= 1.0);
}

#endif
