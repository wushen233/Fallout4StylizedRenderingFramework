// Isolated model. A future producer must supply an independently verified iris mask.
float2 EyeMatCapUV(float3 viewNormal)
{
	return normalize(viewNormal).xy * float2(0.5, -0.5) + 0.5;
}

float3 EyeMatCapAddback(float3 nativeReflection, float3 authoredHighlight, float irisCoverage,
	float visibility, float strength, float3 tint)
{
	if (!(strength > 0.0 && strength <= 1.0) || !(irisCoverage > 0.0 && irisCoverage <= 1.0) ||
		!(visibility > 0.0 && visibility <= 1.0) || !all(tint >= 0.0 && tint <= 1.0))
		return nativeReflection;
	return nativeReflection + authoredHighlight * tint * (irisCoverage * visibility * strength);
}
