#pragma once

#include <array>
#include <d3d11.h>
#include <winrt/base.h>

namespace cs::engine::face_transport
{
	// A single native draw is duplicated only at its exact context call site.
	// All borrowed resources live through the enclosing terrain replay.
	struct ColorInvalidationRequest
	{
		ID3D11DeviceContext* context = nullptr;
		ID3D11RenderTargetView* target = nullptr;
		ID3D11PixelShader* shader = nullptr;
		ID3D11BlendState* blend = nullptr;
		ID3D11DepthStencilState* depth = nullptr;
		ID3D11ShaderResourceView* objectDepth = nullptr;
		ID3D11Buffer* colorConstants = nullptr;
	};

	inline D3D11_BLEND_DESC ColorInvalidationBlendDesc() noexcept
	{
		D3D11_BLEND_DESC desc{};
		desc.IndependentBlendEnable = TRUE;
		for (auto& target : desc.RenderTarget) {
			target.SrcBlend = D3D11_BLEND_ONE;
			target.DestBlend = D3D11_BLEND_ZERO;
			target.BlendOp = D3D11_BLEND_OP_ADD;
			target.SrcBlendAlpha = D3D11_BLEND_ONE;
			target.DestBlendAlpha = D3D11_BLEND_ZERO;
			target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		}
		desc.RenderTarget[6].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		return desc;
	}

	inline D3D11_DEPTH_STENCIL_DESC ColorInvalidationDepthDesc() noexcept
	{
		D3D11_DEPTH_STENCIL_DESC desc{};
		desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		desc.DepthFunc = D3D11_COMPARISON_ALWAYS;
		desc.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_ALWAYS };
		desc.BackFace = desc.FrontFace;
		return desc;
	}

	template <class Draw>
	bool ExecuteColorInvalidation(const ColorInvalidationRequest& a_request, Draw&& a_draw) noexcept
	{
		auto* context = a_request.context;
		if (!context || !a_request.target || !a_request.shader || !a_request.blend || !a_request.depth || !a_request.objectDepth || !a_request.colorConstants)
			return false;
		std::array<ID3D11RenderTargetView*, 7> targets{};
		context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
		const bool targetMatches = targets[6] == a_request.target;
		for (auto* target : targets)
			if (target)
				target->Release();
		if (!targetMatches)
			return false;
		winrt::com_ptr<ID3D11Buffer> constants;
		winrt::com_ptr<ID3D11ShaderResourceView> objectDepth;
		context->PSGetConstantBuffers(8, 1, constants.put());
		context->PSGetShaderResources(55, 1, objectDepth.put());
		if (constants.get() != a_request.colorConstants || objectDepth.get() != a_request.objectDepth)
			return false;

		winrt::com_ptr<ID3D11PixelShader> previousShader;
		UINT classes = 0;
		context->PSGetShader(previousShader.put(), nullptr, &classes);
		if (!previousShader || classes != 0)
			return false;
		winrt::com_ptr<ID3D11BlendState> previousBlend;
		float blendFactor[4]{};
		UINT sampleMask = 0;
		context->OMGetBlendState(previousBlend.put(), blendFactor, &sampleMask);
		winrt::com_ptr<ID3D11DepthStencilState> previousDepth;
		UINT stencilRef = 0;
		context->OMGetDepthStencilState(previousDepth.put(), &stencilRef);

		// Same geometry/raster mapping, conservative depth/stencil superset.
		// The isolated PS has no UAV side effects. Other MRTs, R/A and depth
		// are read-only. The ordinary draw has already completed.
		context->PSSetShader(a_request.shader, nullptr, 0);
		context->OMSetBlendState(a_request.blend, blendFactor, sampleMask);
		context->OMSetDepthStencilState(a_request.depth, 0);
		a_draw();
		context->OMSetDepthStencilState(previousDepth.get(), stencilRef);
		context->OMSetBlendState(previousBlend.get(), blendFactor, sampleMask);
		context->PSSetShader(previousShader.get(), nullptr, 0);
		return true;
	}
}
