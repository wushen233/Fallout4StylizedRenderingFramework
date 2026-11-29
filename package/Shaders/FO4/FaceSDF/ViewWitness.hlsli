#ifndef FO4_FACE_SDF_VIEW_WITNESS
#define FO4_FACE_SDF_VIEW_WITNESS

// Native b12 begins with row-major WorldToView, ViewToClip, WorldToClip in
// both Prepass stages and all supported DFLight variants. The raw snapshot
// is a GPU-ordered copy of the first matched Prepass VS b12.
ByteAddressBuffer FaceSdfViewSnapshot : register(t68);

bool FaceSdfViewMatrixMatches(float4x4 matrixValue, uint byteOffset)
{
	[unroll]
	for (uint row = 0; row < 4; ++row) {
		const float4 current = matrixValue[row];
		const float4 frozen = asfloat(FaceSdfViewSnapshot.Load4(byteOffset + row * 16));
		if (!all(isfinite(current)) || !all(isfinite(frozen)) || any(current != frozen))
			return false;
	}
	return true;
}

bool FaceSdfViewMatches(float4x4 worldToView, float4x4 viewToClip, float4x4 worldToClip)
{
	uint bytes;
	FaceSdfViewSnapshot.GetDimensions(bytes);
	if (bytes < 192)
		return false;
	return FaceSdfViewMatrixMatches(worldToView, 0) && FaceSdfViewMatrixMatches(viewToClip, 64) && FaceSdfViewMatrixMatches(worldToClip, 128);
}

#endif
