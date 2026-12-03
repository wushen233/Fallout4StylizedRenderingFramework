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
	float3 fittedLowDirectional, FaceSdfAmbientResponse response, float3 albedo,
	float3 probeScale, float fitScale, float3 nativeIrradiance,
	float3 dalcIrradiance, float3 lowDirectionalIrradiance)
{
	if (!response.accepted ||
		all(float4(response.intensity, response.normalInfluence, response.iblInfluence, response.colorInfluence) == 1.0))
		return fittedNativeAmbient;

	if (fitScale <= 0.0 || max(fittedNativeAmbient.r, max(fittedNativeAmbient.g, fittedNativeAmbient.b)) <= 1.0e-6)
		return fittedNativeAmbient;
	float3 ambient = lerp(fittedDalc, fittedNativeAmbient, response.iblInfluence);
	ambient = lerp(fittedLowDirectional, ambient, response.normalInfluence);
	if (response.colorInfluence == 1.0)
		return response.intensity * ambient;
	float3 irradiance = lerp(dalcIrradiance, nativeIrradiance, response.iblInfluence);
	irradiance = lerp(lowDirectionalIrradiance, irradiance, response.normalInfluence);
	const float luminance = dot(irradiance, float3(0.2126, 0.7152, 0.0722));
	const float3 neutralLighting = luminance.xxx * albedo * probeScale * fitScale;
	return response.intensity * lerp(neutralLighting, ambient, response.colorInfluence);
}

#endif
