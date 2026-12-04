Texture2D<float4> FacePayload : register(t0);
RWTexture2D<float4> Preview : register(u0);

[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
	uint width, height;
	Preview.GetDimensions(width, height);
	if (id.x >= width || id.y >= height)
		return;
#if defined(F4SRF_SKIN_COVERAGE)
	const bool marked = FacePayload.Load(int3(id.xy, 0)).g == 1.0;
#else
	const bool marked = FacePayload.Load(int3(id.xy, 0)).b == 1.0;
#endif
	Preview[id.xy] = marked ? float4(0.08, 0.9, 0.56, 1.0) : float4(0.035, 0.035, 0.035, 1.0);
}
