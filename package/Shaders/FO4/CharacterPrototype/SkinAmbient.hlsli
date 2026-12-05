#ifndef FO4_CHARACTER_PROTOTYPE_SKIN_AMBIENT
#define FO4_CHARACTER_PROTOTYPE_SKIN_AMBIENT

// Input is the independently reconstructed and fitted ambient addback,
// before the existing multi-bounce AO multiply.
float3 CharacterSkinAmbientAddback(float3 fittedAmbient, bool classPreview, bool faceOwnsAmbient,
	float intensity, float3 tint)
{
	if (!classPreview || faceOwnsAmbient || !isfinite(intensity) || intensity < 0.0 || intensity > 2.0 ||
		!all(isfinite(tint)) || any(tint < 0.0) || any(tint > 1.0))
		return fittedAmbient;
	return fittedAmbient * intensity * tint;
}

#endif
