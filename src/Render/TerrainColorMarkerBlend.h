#pragma once

#include <d3d11.h>

namespace cs::engine::face_transport
{
	// Terrain's color ramp already rejects alpha < 1/255 and outputs zero G/B.
	// Preserve R's existing SRC_ALPHA / INV_SRC_ALPHA equation and A's mask.
	// This is a candidate for RGBA8 only, not a complete writer proof.
	inline D3D11_BLEND_DESC TerrainColorMarkerBlendDesc(D3D11_BLEND_DESC a_base) noexcept
	{
		a_base.RenderTarget[6].RenderTargetWriteMask |= D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		return a_base;
	}
}
