#ifndef FO4_FACE_SDF_STYLIZED_AMBIENT
#define FO4_FACE_SDF_STYLIZED_AMBIENT

struct FaceSdfAmbientResponse
{
	bool accepted;
	float intensity;
	float normalInfluence;
	float iblInfluence;
	float colorInfluence;
};

// The fitted native term is always the term removed from the accumulator.
// References include their material and probe scaling but not the SSGI AO.
float3 FaceSdfAmbientAddback(float3 fittedNativeAmbient, float3 fittedDalc,
	float3 fittedLowDirectional, FaceSdfAmbientResponse response)
{
	if (!response.accepted ||
		all(float4(response.intensity, response.normalInfluence, response.iblInfluence, response.colorInfluence) == 1.0))
		return fittedNativeAmbient;

	float3 ambient = lerp(fittedDalc, fittedNativeAmbient, response.iblInfluence);
	ambient = lerp(fittedLowDirectional, ambient, response.normalInfluence);
	const float luminance = dot(ambient, float3(0.2126, 0.7152, 0.0722));
	return response.intensity * lerp(luminance.xxx, ambient, response.colorInfluence);
}

#endif
