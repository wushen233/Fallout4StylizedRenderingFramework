#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <d3d11.h>
#include <limits>
#include <winrt/base.h>

namespace cs::engine::face_transport
{
	// A deliberately narrow resource witness: no arrays, multisampling or
	// nonzero mip levels. Typed RTV/DSV/SRV formats may differ; identity is the
	// underlying COM object plus the verified single-subresource range.
	using ResourceIdentity = winrt::com_ptr<IUnknown>;

	inline ResourceIdentity SingleTextureIdentity(ID3D11View* a_view, UINT a_width, UINT a_height) noexcept
	{
		if (!a_view || a_width == 0 || a_height == 0)
			return {};
		winrt::com_ptr<ID3D11Resource> resource;
		a_view->GetResource(resource.put());
		if (!resource)
			return {};
		const auto texture = resource.try_as<ID3D11Texture2D>();
		if (!texture)
			return {};
		D3D11_TEXTURE2D_DESC desc{};
		texture->GetDesc(&desc);
		if (desc.Width != a_width || desc.Height != a_height || desc.ArraySize != 1 || desc.MipLevels != 1 || desc.SampleDesc.Count != 1)
			return {};
		return resource.try_as<IUnknown>();
	}

	inline ResourceIdentity RenderTargetIdentity(ID3D11RenderTargetView* a_view, UINT a_width, UINT a_height) noexcept
	{
		if (!a_view)
			return {};
		D3D11_RENDER_TARGET_VIEW_DESC desc{};
		a_view->GetDesc(&desc);
		if (desc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || desc.Texture2D.MipSlice != 0)
			return {};
		return SingleTextureIdentity(a_view, a_width, a_height);
	}

	inline ResourceIdentity DepthIdentity(ID3D11DepthStencilView* a_view, UINT a_width, UINT a_height) noexcept
	{
		if (!a_view)
			return {};
		D3D11_DEPTH_STENCIL_VIEW_DESC desc{};
		a_view->GetDesc(&desc);
		if (desc.ViewDimension != D3D11_DSV_DIMENSION_TEXTURE2D || desc.Texture2D.MipSlice != 0)
			return {};
		return SingleTextureIdentity(a_view, a_width, a_height);
	}

	inline ResourceIdentity ShaderResourceIdentity(ID3D11ShaderResourceView* a_view, UINT a_width, UINT a_height) noexcept
	{
		if (!a_view)
			return {};
		D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
		a_view->GetDesc(&desc);
		if (desc.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || desc.Texture2D.MostDetailedMip != 0 ||
			(desc.Texture2D.MipLevels != 1 && desc.Texture2D.MipLevels != (std::numeric_limits<UINT>::max)()))
			return {};
		return SingleTextureIdentity(a_view, a_width, a_height);
	}

	struct RasterMapping
	{
		D3D11_VIEWPORT viewport{};
		D3D11_RECT scissor{};
		bool scissorEnabled = false;
		bool valid = false;

		[[nodiscard]] bool Matches(const RasterMapping& a_other) const noexcept
		{
			const bool viewportMatches = viewport.TopLeftX == a_other.viewport.TopLeftX && viewport.TopLeftY == a_other.viewport.TopLeftY && viewport.Width == a_other.viewport.Width && viewport.Height == a_other.viewport.Height && viewport.MinDepth == a_other.viewport.MinDepth && viewport.MaxDepth == a_other.viewport.MaxDepth;
			const bool scissorMatches = scissor.left == a_other.scissor.left && scissor.top == a_other.scissor.top && scissor.right == a_other.scissor.right && scissor.bottom == a_other.scissor.bottom;
			return valid && a_other.valid && viewportMatches && scissorEnabled == a_other.scissorEnabled && (!scissorEnabled || scissorMatches);
		}
	};

	inline RasterMapping ReadRasterMapping(ID3D11DeviceContext* a_context) noexcept
	{
		RasterMapping result;
		if (!a_context)
			return result;
		UINT count = 0;
		a_context->RSGetViewports(&count, nullptr);
		if (count != 1)
			return result;
		a_context->RSGetViewports(&count, &result.viewport);
		const auto& vp = result.viewport;
		if (count != 1 || !std::isfinite(vp.TopLeftX) || !std::isfinite(vp.TopLeftY) ||
			!std::isfinite(vp.Width) || !std::isfinite(vp.Height) || vp.Width <= 0 || vp.Height <= 0 ||
			!std::isfinite(vp.MinDepth) || !std::isfinite(vp.MaxDepth) || vp.MinDepth < 0 ||
			vp.MaxDepth > 1 || vp.MinDepth > vp.MaxDepth)
			return result;
		winrt::com_ptr<ID3D11RasterizerState> state;
		a_context->RSGetState(state.put());
		if (state) {
			D3D11_RASTERIZER_DESC desc{};
			state->GetDesc(&desc);
			result.scissorEnabled = desc.ScissorEnable != FALSE;
		}
		if (result.scissorEnabled) {
			count = 0;
			a_context->RSGetScissorRects(&count, nullptr);
			if (count != 1)
				return result;
			a_context->RSGetScissorRects(&count, &result.scissor);
			if (count != 1 || result.scissor.left >= result.scissor.right || result.scissor.top >= result.scissor.bottom)
				return result;
		}
		result.valid = true;
		return result;
	}

	struct ViewWitness
	{
		// DFPrepass SV_Target0/1/2 -> DFLight t0/1/2, plus depth t3 and RT6 t66.
		std::array<ResourceIdentity, 5> resources;
		winrt::com_ptr<ID3D11Buffer> perFrame;
		RasterMapping mapping;
		std::uint64_t epoch = 0;

		[[nodiscard]] bool Valid() const noexcept
		{
			if (epoch == 0 || !perFrame || !mapping.valid)
				return false;
			for (const auto& identity : resources)
				if (!identity)
					return false;
			return true;
		}

		[[nodiscard]] bool Matches(const ViewWitness& a_other) const noexcept
		{
			if (!Valid() || !a_other.Valid() || epoch != a_other.epoch ||
				perFrame.get() != a_other.perFrame.get() || !mapping.Matches(a_other.mapping))
				return false;
			for (std::size_t i = 0; i < resources.size(); ++i)
				if (resources[i].get() != a_other.resources[i].get())
					return false;
			return true;
		}
	};

	inline ViewWitness ReadProducerWitness(ID3D11DeviceContext* a_context, UINT a_width, UINT a_height, std::uint64_t a_epoch) noexcept
	{
		ViewWitness result;
		result.epoch = a_epoch;
		std::array<ID3D11RenderTargetView*, 7> targets{};
		winrt::com_ptr<ID3D11DepthStencilView> depth;
		a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.put());
		for (std::size_t i = 0; i < 3; ++i)
			result.resources[i] = RenderTargetIdentity(targets[i], a_width, a_height);
		result.resources[3] = DepthIdentity(depth.get(), a_width, a_height);
		result.resources[4] = RenderTargetIdentity(targets[6], a_width, a_height);
		for (auto* target : targets)
			if (target)
				target->Release();
		a_context->PSGetConstantBuffers(12, 1, result.perFrame.put());
		result.mapping = ReadRasterMapping(a_context);
		return result;
	}

	inline ViewWitness ReadConsumerWitness(ID3D11DeviceContext* a_context, UINT a_width, UINT a_height, std::uint64_t a_epoch) noexcept
	{
		ViewWitness result;
		result.epoch = a_epoch;
		std::array<ID3D11ShaderResourceView*, 4> inputs{};
		a_context->PSGetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
		for (std::size_t i = 0; i < inputs.size(); ++i) {
			result.resources[i] = ShaderResourceIdentity(inputs[i], a_width, a_height);
			if (inputs[i])
				inputs[i]->Release();
		}
		winrt::com_ptr<ID3D11ShaderResourceView> payload;
		a_context->PSGetShaderResources(66, 1, payload.put());
		result.resources[4] = ShaderResourceIdentity(payload.get(), a_width, a_height);
		a_context->PSGetConstantBuffers(12, 1, result.perFrame.put());
		result.mapping = ReadRasterMapping(a_context);
		return result;
	}
}
