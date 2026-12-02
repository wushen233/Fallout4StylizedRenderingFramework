#pragma once

#include "Render/ExactDrawWriterToken.h"

#include <d3d11.h>
#include <winrt/base.h>

namespace cs::engine::face_transport::exact_draw
{
	using RuntimeShaderRef = winrt::com_ptr<ID3D11PixelShader>;
	using RuntimeWriterScope = WriterTokenScope<RuntimeShaderRef>;
	using RuntimeWriterToken = WriterToken<RuntimeShaderRef>;

	// Adapter entry. No production call site references it yet.
	void ObserveExactDraw(void* a_context, std::uintptr_t a_originalTarget, std::uint32_t a_site, std::uint32_t a_method) noexcept;
	// Caller must establish the live anchor group and binding lifetime before
	// invoking this bridge. Unknown or foreign draws cannot consume a token.
	void ObserveCOMDraw(ID3D11DeviceContext* a_context, ID3D11DeviceContext* a_boundContext, std::uintptr_t a_originalTarget,
		RuntimeVersion a_version, std::uintptr_t a_imageBase, std::size_t a_imageSize, std::uintptr_t a_caller, Method a_method) noexcept;
	void ReadExactWriterEvidence(ID3D11DeviceContext* a_context, Site a_site, const RuntimeWriterToken& a_token) noexcept;
}
