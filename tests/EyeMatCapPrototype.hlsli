// Isolated model. A future producer must supply an independently verified iris mask.
bool EyeMatCapUV(float3 viewNormal, out float2 uv)
{
	uv = 0.5;
	const float lengthSquared = dot(viewNormal, viewNormal);
	if (!(lengthSquared > 0.0) || !isfinite(lengthSquared))
		return false;
	uv = viewNormal.xy * rsqrt(lengthSquared) * float2(0.5, -0.5) + 0.5;
	return true;
}

float3 EyeMatCapAddback(float3 nativeReflection, float3 authoredHighlight, float irisCoverage,
	float visibility, float strength, float3 tint)
{
	if (!(strength > 0.0 && strength <= 1.0) || !(irisCoverage > 0.0 && irisCoverage <= 1.0) ||
		!(visibility > 0.0 && visibility <= 1.0) || !all(tint >= 0.0 && tint <= 1.0))
		return nativeReflection;
	return nativeReflection + authoredHighlight * tint * (irisCoverage * visibility * strength);
}
