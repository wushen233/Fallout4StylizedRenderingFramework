#ifndef FO4_FACE_SDF_SHADOW_RECEIVER
#define FO4_FACE_SDF_SHADOW_RECEIVER

#ifndef FO4_FACE_SDF_VIEW_WITNESS
#	include "FO4/FaceSDF/ViewWitness.hlsli"
#endif

cbuffer FaceSdfShadowReceiver : register(b8)
{
	uint FaceSdfShadowReceiverValid;
	uint FaceSdfShadowPreviewEnabled;
	uint FaceSdfIndependentCascadeBypass;
	uint FaceSdfShadowReceiverAbi;
};

Texture2D<float4> FaceSdfShadowPayload : register(t66);

bool FaceSdfAcceptIndependentCascade(float2 position, bool specialMaterial,
	float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip)
{
	if (FaceSdfShadowReceiverAbi != 0x46535331u || FaceSdfShadowReceiverValid != 1 || FaceSdfShadowPreviewEnabled != 1 ||
		FaceSdfIndependentCascadeBypass != 1 || specialMaterial)
		return false;

	uint width, height;
	FaceSdfShadowPayload.GetDimensions(width, height);
	if (any(!isfinite(position)) || any(position < 0.0) || any(position >= float2(width, height)))
		return false;

	const float4 payload = FaceSdfShadowPayload.Load(int3(uint2(position), 0));
	return all(isfinite(payload)) && payload.b == 1.0 &&
	       FaceSdfViewMatches(worldToView, viewToClip, worldToClip);
}

#endif
