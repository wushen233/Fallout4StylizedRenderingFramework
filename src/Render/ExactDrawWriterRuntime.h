#pragma once

#include "Render/ExactDrawWriterToken.h"

#include <d3d11.h>
#include <winrt/base.h>

namespace cs::engine::face_transport::exact_draw
{
	using RuntimeShaderRef = winrt::com_ptr<ID3D11PixelShader>;
	using RuntimeWriterScope = WriterTokenScope<RuntimeShaderRef>;
	using RuntimeWriterToken = WriterToken<RuntimeShaderRef>;

	// Future generated adapter entry. No executable call site references it yet.
	void ObserveExactDraw(void* a_context, std::uintptr_t a_originalTarget, std::uint32_t a_site, std::uint32_t a_method) noexcept;
	void ReadExactWriterEvidence(ID3D11DeviceContext* a_context, Site a_site, const RuntimeWriterToken& a_token) noexcept;
}
