#ifndef FO4_FACE_SDF_PREPASS
#define FO4_FACE_SDF_PREPASS

#if defined(BSDFPREPASS_VS_SOURCE) && defined(FACE_SDF) && FACE && SKINNED && !BLEND && !TESSELLATE_DISP_HEIGHT && !defined(FO4_TERRAIN_BLENDING)
cbuffer FaceSdfProfile : register(b8)
{
	float4 FaceSdfForward;
	float4 FaceSdfRight;
	float4 FaceSdfUp;
	float4 FaceSdfUvScaleBias;
	float4 FaceSdfParameters;  // x enabled, y softness, z strength
};
#endif

#if defined(BSDFPREPASS_PS_SOURCE) && defined(FACE_SDF) && FACE && SKINNED && !BLEND && !TESSELLATE_DISP_HEIGHT && !defined(FO4_TERRAIN_BLENDING)
SamplerState FaceSdfSampler : register(s6);

cbuffer FaceSdfProfile : register(b8)
{
	float4 FaceSdfForward;
	float4 FaceSdfRight;
	float4 FaceSdfUp;
	float4 FaceSdfUvScaleBias;
	float4 FaceSdfParameters;
};

Texture2D<float2> FaceSdfTexture : register(t67);

bool EvaluateFaceSdf(float2 uv, float3 forwardView, float3 rightView, float3 upView, float3 sunDirectionView, out float factor)
{
	factor = 1.0;
	if (FaceSdfParameters.x < 0.5 ||
		any(!isfinite(float4(forwardView, 1.0))) || any(!isfinite(float4(rightView, 1.0))) ||
		any(!isfinite(float4(upView, 1.0))) || any(!isfinite(float4(sunDirectionView, 1.0))))
		return false;

	const float forwardLength = length(forwardView);
	const float rightLength = length(rightView);
	const float upLength = length(upView);
	const float minAxisLength = min(forwardLength, min(rightLength, upLength));
	const float maxAxisLength = max(forwardLength, max(rightLength, upLength));
	if (!isfinite(minAxisLength) || minAxisLength < 1.0e-4 || maxAxisLength / minAxisLength > 1.05)
		return false;  // Reject collapsed or non-uniformly scaled skinning bases.
	if (abs(dot(forwardView, rightView) / (forwardLength * rightLength)) > 0.1 ||
		abs(dot(forwardView, upView) / (forwardLength * upLength)) > 0.1 ||
		abs(dot(rightView, upView) / (rightLength * upLength)) > 0.1)
		return false;
	if (dot(cross(rightView, forwardView), upView) / (rightLength * forwardLength * upLength) < 0.75)
		return false;  // Contract: cross(Right, Forward) = Up; reflected bases fail closed.

	forwardView *= rcp(forwardLength);
	rightView -= forwardView * dot(forwardView, rightView);
	const float orthogonalRightLength = dot(rightView, rightView);
	if (!isfinite(orthogonalRightLength) || orthogonalRightLength < 1.0e-8)
		return false;
	rightView *= rsqrt(orthogonalRightLength);
	upView -= forwardView * dot(forwardView, upView) + rightView * dot(rightView, upView);
	const float orthogonalUpLength = dot(upView, upView);
	if (!isfinite(orthogonalUpLength) || orthogonalUpLength < 1.0e-8)
		return false;
	upView *= rsqrt(orthogonalUpLength);
	if (dot(cross(rightView, forwardView), upView) < 0.75)
		return false;

	uint width, height;
	FaceSdfTexture.GetDimensions(width, height);
	if (width == 0 || height == 0)
		return false;
	const float lightLength = length(sunDirectionView);
	if (!isfinite(lightLength) || lightLength < 1.0e-4)
		return false;
	sunDirectionView *= rcp(lightLength);
	const float lightForward = dot(sunDirectionView, forwardView);
	const float lightRight = dot(sunDirectionView, rightView);
	const float projectedLength = length(float2(lightForward, lightRight));
	if (lightForward <= 0.05 || !isfinite(projectedLength) || projectedLength < 0.05)
		return false;  // Back-light and near-vertical light use native diffuse.

	const float2 sdf = FaceSdfTexture.Sample(FaceSdfSampler, uv * FaceSdfUvScaleBias.zw + FaceSdfUvScaleBias.xy);
	if (any(!isfinite(sdf)))
		return false;
	// R is the right-lit field, G the left-lit field; blend at the frontal axis.
	const float side = lightRight / projectedLength;
	const float signedDistance = lerp(sdf.y, sdf.x, saturate(0.5 + 0.5 * side));
	const float angle = atan2(abs(lightRight), lightForward);
	const float threshold = 0.5 + 0.25 * saturate(angle / 1.57079632679);
	const float softness = FaceSdfParameters.y;
	if (!isfinite(softness) || softness <= 0.001 || softness > 0.25)
		return false;
	const float visibility = smoothstep(threshold - softness, threshold + softness, signedDistance);
	factor = lerp(1.0, visibility, saturate(FaceSdfParameters.z));
	return isfinite(factor);
}
#endif

#endif
