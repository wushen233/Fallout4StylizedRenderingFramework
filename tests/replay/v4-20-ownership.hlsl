#pragma warning(disable: 3577)
#include "../../package/Shaders/FO4/CharacterPrototype/Ownership.hlsli"

Texture2D<uint> CaptureEvidence : register(t0);
Texture2D<uint> CapturedOwners : register(t1);
RWTexture2D<uint> Output : register(u0);

static const uint2 Allocation = uint2(1920, 1080);
static const uint2 Active = uint2(1280, 720);
static const uint DiagnosticToken = 1;

[numthreads(16, 16, 1)] void Produce(uint3 coord : SV_DispatchThreadID) {
	if (any(coord.xy >= Allocation))
		return;
	const uint evidence = CaptureEvidence.Load(int3(coord.xy, 0));
	Output[coord.xy] = all(coord.xy < Active) && evidence == 3 ? DiagnosticToken : 0;
}

	[numthreads(16, 16, 1)] void Consume(uint3 coord : SV_DispatchThreadID)
{
	if (any(coord.xy >= Allocation))
		return;
	const bool face = (CaptureEvidence.Load(int3(coord.xy, 0)) & 4) != 0;
	Output[coord.xy] = CharacterPrototypeOwnsPixel(CapturedOwners, float2(coord.xy), DiagnosticToken, Active, Allocation, face);
}
