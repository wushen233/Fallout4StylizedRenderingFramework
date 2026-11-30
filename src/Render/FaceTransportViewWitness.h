#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <d3d11.h>
#include <d3d11_1.h>
#include <limits>
#include <utility>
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

	// Capture the actual GPU contents rather than retaining only a mutable CB
	// identity. A whole-buffer copy preserves GPU ordering and requires no
	// CPU readback. Only the first sixteen float4 registers are contractual.
	// This primitive does not assert view equality or enable lighting.
	class MatrixSnapshot
	{
	public:
		static constexpr UINT kPrefixBytes = 256;
		static constexpr UINT kPrefixConstants = kPrefixBytes / 16;

		void Reset() noexcept { _epoch = 0; }

		[[nodiscard]] bool Freeze(ID3D11DeviceContext* a_context, bool a_vertex, std::uint64_t a_epoch) noexcept
		{
			if (!a_context || a_epoch == 0 || _epoch != 0 || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
				return false;

			winrt::com_ptr<ID3D11Buffer> source;
			winrt::com_ptr<ID3D11DeviceContext1> extended;
			if (SUCCEEDED(a_context->QueryInterface(__uuidof(ID3D11DeviceContext1), extended.put_void()))) {
				UINT first = 0;
				UINT count = 0;
				if (a_vertex)
					extended->VSGetConstantBuffers1(12, 1, source.put(), &first, &count);
				else
					extended->PSGetConstantBuffers1(12, 1, source.put(), &first, &count);
				if (first != 0 || count < kPrefixConstants)
					return false;
			} else if (a_vertex) {
				a_context->VSGetConstantBuffers(12, 1, source.put());
			} else {
				a_context->PSGetConstantBuffers(12, 1, source.put());
			}
			if (!source)
				return false;
			D3D11_BUFFER_DESC desc{};
			source->GetDesc(&desc);
			if (desc.ByteWidth < kPrefixBytes || desc.ByteWidth > D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16 || desc.BindFlags != D3D11_BIND_CONSTANT_BUFFER || desc.MiscFlags != 0)
				return false;
			winrt::com_ptr<ID3D11Device> device;
			a_context->GetDevice(device.put());
			if (!device)
				return false;
			if (!_storage || _device.get() != device.get() || _size != desc.ByteWidth) {
				_storage = nullptr;
				_srv = nullptr;
				D3D11_BUFFER_DESC snapshotDesc{};
				snapshotDesc.ByteWidth = desc.ByteWidth;
				snapshotDesc.Usage = D3D11_USAGE_DEFAULT;
				snapshotDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
				snapshotDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
				if (FAILED(device->CreateBuffer(&snapshotDesc, nullptr, _storage.put())))
					return false;
				D3D11_SHADER_RESOURCE_VIEW_DESC view{};
				view.Format = DXGI_FORMAT_R32_TYPELESS;
				view.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
				view.BufferEx.NumElements = desc.ByteWidth / 4;
				view.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
				if (FAILED(device->CreateShaderResourceView(_storage.get(), &view, _srv.put()))) {
					_storage = nullptr;
					return false;
				}
				_device = std::move(device);
				_size = desc.ByteWidth;
			}
			a_context->CopyResource(_storage.get(), source.get());
			_epoch = a_epoch;
			return true;
		}

		[[nodiscard]] ID3D11Buffer* Get(std::uint64_t a_epoch) const noexcept
		{
			return a_epoch != 0 && _epoch == a_epoch ? _storage.get() : nullptr;
		}

		[[nodiscard]] ID3D11ShaderResourceView* View(std::uint64_t a_epoch) const noexcept
		{
			return Get(a_epoch) ? _srv.get() : nullptr;
		}

	private:
		winrt::com_ptr<ID3D11Buffer> _storage;
		winrt::com_ptr<ID3D11ShaderResourceView> _srv;
		winrt::com_ptr<ID3D11Device> _device;
		UINT _size = 0;
		std::uint64_t _epoch = 0;
	};

	enum class DirectionalResourceMapping : std::uint8_t
	{
		kUnknown,
		kOGMRT3
	};

	constexpr DirectionalResourceMapping SelectDirectionalResourceMapping(bool a_og, bool a_directional, bool a_shadowOnly) noexcept
	{
		return a_og && a_directional && !a_shadowOnly ? DirectionalResourceMapping::kOGMRT3 : DirectionalResourceMapping::kUnknown;
	}

	struct ViewWitness
	{
		// Legacy positional witness. Keep MRT3 separately for explicit mapping diagnostics.
		std::array<ResourceIdentity, 5> resources;
		ResourceIdentity producerMRT3;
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

		// Capture EID 11461 -> 21779 (OG dev.2057) observed MRT3 -> t2.
		// This candidate is diagnostic only, not a general engine mapping contract.
		[[nodiscard]] bool MatchesDirectionalMRT3Candidate(const ViewWitness& a_other) const noexcept
		{
			if (!Valid() || !a_other.Valid() || epoch != a_other.epoch ||
				perFrame.get() != a_other.perFrame.get() || !mapping.Matches(a_other.mapping) ||
				!producerMRT3 || producerMRT3.get() == resources[2].get() || producerMRT3.get() != a_other.resources[2].get())
				return false;
			for (const std::size_t i : { 0u, 1u, 3u, 4u })
				if (resources[i].get() != a_other.resources[i].get())
					return false;
			return true;
		}

		[[nodiscard]] bool MatchesDirectional(const ViewWitness& a_other, DirectionalResourceMapping a_mapping) const noexcept
		{
			return a_mapping == DirectionalResourceMapping::kOGMRT3 && MatchesDirectionalMRT3Candidate(a_other);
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

	// Diagnostic only: bound outputs, not a claim that pixels were written.
	struct WriterScope
	{
		std::uint32_t boundRTVs = 0;
		std::uint32_t overlappingRTVs = 0;
		bool producerKnown = false;
		bool depthBound = false;
		bool depthOverlap = false;
		bool payloadBound = false;
		bool identitiesComplete = true;
	};

	inline WriterScope ReadWriterScope(ID3D11DeviceContext* a_context, const ViewWitness& a_producer, ID3D11RenderTargetView* a_payload) noexcept
	{
		WriterScope result;
		if (!a_context || !a_payload) {
			result.identitiesComplete = false;
			return result;
		}
		result.producerKnown = a_producer.Valid() && static_cast<bool>(a_producer.producerMRT3);
		const auto identity = [](ID3D11View* a_view) noexcept -> ResourceIdentity {
			if (!a_view)
				return {};
			winrt::com_ptr<ID3D11Resource> resource;
			a_view->GetResource(resource.put());
			return resource ? resource.try_as<IUnknown>() : ResourceIdentity{};
		};
		const auto payload = identity(a_payload);
		result.identitiesComplete = static_cast<bool>(payload);
		std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
		winrt::com_ptr<ID3D11DepthStencilView> depth;
		a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.put());
		for (std::size_t i = 0; i < targets.size(); ++i) {
			if (!targets[i])
				continue;
			result.boundRTVs |= 1u << i;
			const auto resource = identity(targets[i]);
			targets[i]->Release();
			if (!resource) {
				result.identitiesComplete = false;
				continue;
			}
			if (payload && resource.get() == payload.get())
				result.payloadBound = true;
			if (result.producerKnown) {
				bool overlap = resource.get() == a_producer.producerMRT3.get();
				for (const auto& producerResource : a_producer.resources)
					overlap = overlap || resource.get() == producerResource.get();
				if (overlap)
					result.overlappingRTVs |= 1u << i;
			}
		}
		result.depthBound = static_cast<bool>(depth);
		if (depth) {
			const auto resource = identity(depth.get());
			result.identitiesComplete = result.identitiesComplete && static_cast<bool>(resource);
			result.depthOverlap = result.producerKnown && resource && resource.get() == a_producer.resources[3].get();
		}
		return result;
	}

	inline ViewWitness ReadProducerWitness(ID3D11DeviceContext* a_context, UINT a_width, UINT a_height, std::uint64_t a_epoch) noexcept
	{
		ViewWitness result;
		result.epoch = a_epoch;
		std::array<ID3D11RenderTargetView*, 7> targets{};
		winrt::com_ptr<ID3D11DepthStencilView> depth;
		a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.put());
		for (std::size_t i = 0; i < 3; ++i)
			result.resources[i] = RenderTargetIdentity(targets[i], a_width, a_height);
		result.producerMRT3 = RenderTargetIdentity(targets[3], a_width, a_height);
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
