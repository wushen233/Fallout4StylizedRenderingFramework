#ifndef FO4_CHARACTER_PROTOTYPE_OWNERSHIP
#define FO4_CHARACTER_PROTOTYPE_OWNERSHIP

// The producer writes a nonzero publication-local token only for the winning
// admitted fragment. A winning non-target fragment must write zero.
bool CharacterPrototypeOwnsPixel(Texture2D<uint> owners, float2 pixel, uint token,
	uint2 activeExtent, uint2 allocation, bool faceOwnsDirect)
{
	if (token == 0 || faceOwnsDirect || any(activeExtent == 0) || any(activeExtent > allocation) ||
		any(!isfinite(pixel)) || any(pixel < 0) || any(pixel >= float2(activeExtent)))
		return false;
	uint width, height;
	owners.GetDimensions(width, height);
	return all(uint2(width, height) == allocation) && owners.Load(int3(uint2(pixel), 0)) == token;
}

#endif
