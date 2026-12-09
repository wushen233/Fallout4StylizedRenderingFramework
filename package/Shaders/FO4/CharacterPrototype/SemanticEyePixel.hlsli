#ifndef FO4_CHARACTER_SEMANTIC_EYE_PIXEL
#define FO4_CHARACTER_SEMANTIC_EYE_PIXEL

// Experimental RT7 RGBA8 layout. Preserve native SSS R, skin coverage G,
// and source blend alpha A. B is a binary semantic Generic Eye candidate.
// No runtime format allocation or binding is authorized by this helper.
float4 CharacterPackSemanticEye(float4 nativeProfile, bool admittedEye)
{
	nativeProfile.b = admittedEye ? 1.0 : 0.0;
	return nativeProfile;
}

// An exact marker is necessary, never sufficient. The caller must certify
// format, publication, view and all final writers, including late writers.
// Load (not filtered Sample) avoids interpolation between material roles.
bool CharacterReadSemanticEye(Texture2D<float4> payload, float2 pixel,
	uint2 activeExtent, uint2 allocation, bool publicationCertified)
{
	if (!publicationCertified || any(activeExtent == 0) || any(activeExtent > allocation) ||
		any(!isfinite(pixel)) || any(pixel < 0) || any(pixel >= float2(activeExtent)))
		return false;
	uint width, height;
	payload.GetDimensions(width, height);
	return all(uint2(width, height) == allocation) && payload.Load(int3(uint2(pixel), 0)).b == 1.0;
}

#endif
