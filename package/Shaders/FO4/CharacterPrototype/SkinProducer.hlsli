#ifndef FO4_CHARACTER_PROTOTYPE_SKIN_PRODUCER
#define FO4_CHARACTER_PROTOTYPE_SKIN_PRODUCER

// Native FACE permutations also carry EYE. An eye-only technique remains excluded.
bool CharacterSkinTechnique(bool face, bool skinTint, bool eye)
{
	return face || (skinTint && !eye);
}

// Candidate RT7 RG8 layout. R remains the native SSS profile.
// G reports positive opaque third-person skin, including Face.
float4 CharacterSkinProfileOutput(float profile, float alpha, float depth, bool skinTechnique,
	bool blended, bool otherTechnique)
{
	const bool skin = skinTechnique && !blended && !otherTechnique && depth > 0.01 && depth < 1.0;
	return float4(profile, skin ? 1.0 : 0.0, 0.0, alpha);
}

#endif
