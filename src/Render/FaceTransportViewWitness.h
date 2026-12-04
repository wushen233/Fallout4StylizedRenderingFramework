#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <d3d11.h>
#include <d3d11_1.h>
#include <limits>
#include <string_view>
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
		UINT viewportCount = 0;
		UINT scissorCount = 0;

		[[nodiscard]] bool Matches(const RasterMapping& a_other) const noexcept
		{
			const bool viewportMatches = viewport.TopLeftX == a_other.viewport.TopLeftX && viewport.TopLeftY == a_other.viewport.TopLeftY && viewport.Width == a_other.viewport.Width && viewport.Height == a_other.viewport.Height && viewport.MinDepth == a_other.viewport.MinDepth && viewport.MaxDepth == a_other.viewport.MaxDepth;
			const bool scissorMatches = scissor.left == a_other.scissor.left && scissor.top == a_other.scissor.top && scissor.right == a_other.scissor.right && scissor.bottom == a_other.scissor.bottom;
			return valid && a_other.valid && viewportMatches && scissorEnabled == a_other.scissorEnabled && (!scissorEnabled || scissorMatches);
		}
	};

	// Composite samples the original lighting textures by SV_POSITION.xy.
	// Each pass still uses its own native viewport depth transform and tests.
	[[nodiscard]] inline std::string_view CompositeRasterMismatch(const RasterMapping& a_main,
		const RasterMapping& a_composite, UINT a_width, UINT a_height) noexcept
	{
		if (!a_main.valid || !a_composite.valid)
			return "invalid_viewport_or_scissor";
		const auto& main = a_main.viewport;
		const auto& composite = a_composite.viewport;
		if (main.TopLeftX != 0 || main.TopLeftY != 0 || composite.TopLeftX != 0 || composite.TopLeftY != 0)
			return "viewport_origin";
		if (main.Width != composite.Width || main.Height != composite.Height)
			return "viewport_extent";
		if (main.Width <= 0 || main.Height <= 0 || main.Width > static_cast<float>(a_width) ||
			main.Height > static_cast<float>(a_height) || std::floor(main.Width) != main.Width ||
			std::floor(main.Height) != main.Height)
			return "texture_extent";
		if (a_main.scissorEnabled != a_composite.scissorEnabled)
			return "scissor_enable";
		const auto& lhs = a_main.scissor;
		const auto& rhs = a_composite.scissor;
		if (a_main.scissorEnabled &&
			(lhs.left != rhs.left || lhs.top != rhs.top || lhs.right != rhs.right || lhs.bottom != rhs.bottom))
			return "scissor_rect";
		return {};
	}

	inline RasterMapping ReadRasterMapping(ID3D11DeviceContext* a_context) noexcept
	{
		RasterMapping result;
		if (!a_context)
			return result;
		UINT count = 0;
		a_context->RSGetViewports(&count, nullptr);
		result.viewportCount = count;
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
			result.scissorCount = count;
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
		bool target0IsAlbedo = false;
		bool exactDepth = false;
		bool exactPayloadSlot6 = false;
	};

	inline WriterScope ReadWriterScope(ID3D11DeviceContext* a_context, const ViewWitness& a_producer, ID3D11RenderTargetView* a_payload, UINT a_width, UINT a_height) noexcept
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
		const auto exactPayload = RenderTargetIdentity(a_payload, a_width, a_height);
		result.identitiesComplete = static_cast<bool>(payload);
		// Loose overlap remains diagnostic. Positional identities additionally
		// require distinct producer roles and the supported single subresource.
		bool distinctRoles = result.producerKnown;
		const std::array<const IUnknown*, 6> roles{
			a_producer.resources[0].get(), a_producer.resources[1].get(), a_producer.resources[2].get(),
			a_producer.resources[3].get(), a_producer.resources[4].get(), a_producer.producerMRT3.get()
		};
		for (std::size_t i = 0; i < roles.size(); ++i)
			for (std::size_t j = i + 1; j < roles.size(); ++j)
				if (!roles[i] || roles[i] == roles[j])
					distinctRoles = false;
		std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
		winrt::com_ptr<ID3D11DepthStencilView> depth;
		a_context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth.put());
		for (std::size_t i = 0; i < targets.size(); ++i) {
			if (!targets[i])
				continue;
			result.boundRTVs |= 1u << i;
			const auto resource = identity(targets[i]);
			if (distinctRoles && (i == 0 || i == 6)) {
				const auto exact = RenderTargetIdentity(targets[i], a_width, a_height);
				if (i == 0)
					result.target0IsAlbedo = exact && exact.get() == a_producer.resources[0].get();
				else
					result.exactPayloadSlot6 = exact && exactPayload && exact.get() == exactPayload.get() && exact.get() == a_producer.resources[4].get();
			}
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
			const auto exact = DepthIdentity(depth.get(), a_width, a_height);
			result.exactDepth = distinctRoles && exact && exact.get() == a_producer.resources[3].get();
		}
		return result;
	}

	// Read-only OM state at the observation boundary. No signature or draw
	// coverage claim is made by these fields, even with matching PS identity.
	struct WriterOMState
	{
		bool pixelMatches = false;
		bool independentBlend = false;
		bool alphaToCoverage = false;
		std::uint32_t sampleMask = 0;
		std::uint32_t writeMasks = 0;
		std::uint32_t blendSlots = 0;
		std::uint32_t logicSlots = 0;
		bool depthBound = false;
		bool depthEnabled = false;
		bool depthWriteEnabled = false;
		bool depthReadOnly = false;
		bool stencilEnabled = false;
		std::uint32_t stencilWriteMask = 0;
		std::uint32_t depthFunc = 0;
		std::uint32_t rt0SrcBlend = 0;
		std::uint32_t rt0DstBlend = 0;
		std::uint32_t rt0BlendOp = 0;
	};

	inline WriterOMState ReadWriterOMState(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS) noexcept
	{
		WriterOMState result;
		if (!a_context || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
			return result;
		winrt::com_ptr<ID3D11PixelShader> pixel;
		UINT classes = 0;
		a_context->PSGetShader(pixel.put(), nullptr, &classes);
		result.pixelMatches = a_expectedPS && pixel.get() == a_expectedPS && classes == 0;
		winrt::com_ptr<ID3D11BlendState> blend;
		a_context->OMGetBlendState(blend.put(), nullptr, &result.sampleMask);
		D3D11_BLEND_DESC desc{};
		if (blend)
			blend->GetDesc(&desc);
		else {
			desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
			desc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
			desc.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
			desc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
		}
		result.independentBlend = desc.IndependentBlendEnable != FALSE;
		result.alphaToCoverage = desc.AlphaToCoverageEnable != FALSE;
		result.rt0SrcBlend = static_cast<std::uint32_t>(desc.RenderTarget[0].SrcBlend);
		result.rt0DstBlend = static_cast<std::uint32_t>(desc.RenderTarget[0].DestBlend);
		result.rt0BlendOp = static_cast<std::uint32_t>(desc.RenderTarget[0].BlendOp);
		D3D11_BLEND_DESC1 desc1{};
		if (blend) {
			if (const auto extended = blend.try_as<ID3D11BlendState1>())
				extended->GetDesc1(&desc1);
		}
		for (UINT i = 0; i < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i) {
			const UINT slot = result.independentBlend ? i : 0u;
			result.writeMasks |= (static_cast<std::uint32_t>(desc.RenderTarget[slot].RenderTargetWriteMask) & 0xFu) << (4u * i);
			if (desc.RenderTarget[slot].BlendEnable)
				result.blendSlots |= 1u << i;
			if (desc1.RenderTarget[slot].LogicOpEnable)
				result.logicSlots |= 1u << i;
		}
		winrt::com_ptr<ID3D11DepthStencilView> dsv;
		a_context->OMGetRenderTargets(0, nullptr, dsv.put());
		result.depthBound = static_cast<bool>(dsv);
		if (dsv) {
			D3D11_DEPTH_STENCIL_VIEW_DESC view{};
			dsv->GetDesc(&view);
			result.depthReadOnly = (view.Flags & D3D11_DSV_READ_ONLY_DEPTH) != 0;
		}
		winrt::com_ptr<ID3D11DepthStencilState> depth;
		a_context->OMGetDepthStencilState(depth.put(), nullptr);
		D3D11_DEPTH_STENCIL_DESC depthDesc{};
		if (depth)
			depth->GetDesc(&depthDesc);
		else {
			depthDesc.DepthEnable = TRUE;
			depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
			depthDesc.DepthFunc = D3D11_COMPARISON_LESS;
			depthDesc.StencilWriteMask = D3D11_DEFAULT_STENCIL_WRITE_MASK;
		}
		result.depthEnabled = depthDesc.DepthEnable != FALSE;
		result.depthWriteEnabled = result.depthBound && result.depthEnabled && !result.depthReadOnly && depthDesc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
		result.stencilEnabled = depthDesc.StencilEnable != FALSE;
		result.stencilWriteMask = depthDesc.StencilWriteMask;
		result.depthFunc = static_cast<std::uint32_t>(depthDesc.DepthFunc);
		return result;
	}

	// Exact view objects retain the complete RTV subresource and format. The
	// resource identity checks additionally constrain each view to mip 0 and
	// to the same one-slice extent as the publication.
	struct AccumulationTargets
	{
		std::array<winrt::com_ptr<ID3D11RenderTargetView>, 2> views;
		RasterMapping raster;

		[[nodiscard]] bool Matches(const AccumulationTargets& a_other) const noexcept
		{
			return views[0] && views[1] && views[0].get() == a_other.views[0].get() &&
			       views[1].get() == a_other.views[1].get() && raster.Matches(a_other.raster);
		}
	};

	struct alignas(16) IndependentShadowConstants
	{
		std::uint32_t valid = 0;
		std::uint32_t preview = 0;
		std::uint32_t bypass = 0;
		std::uint32_t abi = 0x46535331u;
	};
	static_assert(sizeof(IndependentShadowConstants) == 16);
	static_assert(offsetof(IndependentShadowConstants, abi) == 12);

	// Use only around a verified native submission, outside the engine binding
	// cache. The cache sees the same bindings at entry and exit.
	class ScopedIndependentShadowBindings
	{
	public:
		enum class Status
		{
			kFailed,
			kDisabled,
			kBound
		};

		[[nodiscard]] Status GetStatus() const noexcept { return _status; }

		ScopedIndependentShadowBindings(ID3D11DeviceContext* a_context, ID3D11Buffer* a_constants,
			ID3D11ShaderResourceView* a_payload, ID3D11ShaderResourceView* a_matrix, bool a_admitted) noexcept
		{
			if (!a_context || !a_constants || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
				return;
			D3D11_BUFFER_DESC desc{};
			a_constants->GetDesc(&desc);
			if (desc.ByteWidth != sizeof(IndependentShadowConstants) || desc.Usage != D3D11_USAGE_DEFAULT ||
				!(desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER))
				return;
			auto extended = winrt::com_ptr<ID3D11DeviceContext1>{};
			if (FAILED(a_context->QueryInterface(IID_PPV_ARGS(extended.put()))))
				return;
			_context = std::move(extended);
			_context->PSGetConstantBuffers1(8, 1, _previousConstants.put(), &_firstConstant, &_constantCount);
			_context->PSGetShaderResources(66, 1, _previousPayload.put());
			_context->PSGetShaderResources(68, 1, _previousMatrix.put());

			if (a_constants == _previousConstants.get()) {
				_context = nullptr;
				return;
			}

			const IndependentShadowConstants disabled{};
			_context->UpdateSubresource(a_constants, 0, nullptr, &disabled, 0, 0);
			_context->PSSetConstantBuffers(8, 1, &a_constants);
			const bool active = a_admitted && a_payload && a_matrix;
			ID3D11ShaderResourceView* payload = active ? a_payload : nullptr;
			ID3D11ShaderResourceView* matrix = active ? a_matrix : nullptr;
			_context->PSSetShaderResources(66, 1, &payload);
			_context->PSSetShaderResources(68, 1, &matrix);
			winrt::com_ptr<ID3D11Buffer> verifiedConstants;
			winrt::com_ptr<ID3D11ShaderResourceView> verifiedPayload;
			winrt::com_ptr<ID3D11ShaderResourceView> verifiedMatrix;
			_context->PSGetConstantBuffers(8, 1, verifiedConstants.put());
			_context->PSGetShaderResources(66, 1, verifiedPayload.put());
			_context->PSGetShaderResources(68, 1, verifiedMatrix.put());
			if (verifiedConstants.get() != a_constants || verifiedPayload.get() != payload || verifiedMatrix.get() != matrix)
				return;
			if (!active) {
				_status = a_admitted ? Status::kFailed : Status::kDisabled;
				return;
			}
			_activeConstants.copy_from(a_constants);
			const IndependentShadowConstants enabled{ 1, 1, 1 };
			_context->UpdateSubresource(a_constants, 0, nullptr, &enabled, 0, 0);
			_status = Status::kBound;
		}

		ScopedIndependentShadowBindings(const ScopedIndependentShadowBindings&) = delete;
		ScopedIndependentShadowBindings& operator=(const ScopedIndependentShadowBindings&) = delete;

		~ScopedIndependentShadowBindings()
		{
			if (!_context)
				return;
			if (_activeConstants) {
				const IndependentShadowConstants disabled{};
				_context->UpdateSubresource(_activeConstants.get(), 0, nullptr, &disabled, 0, 0);
			}
			auto* constants = _previousConstants.get();
			auto* payload = _previousPayload.get();
			auto* matrix = _previousMatrix.get();
			_context->PSSetConstantBuffers1(8, 1, &constants, &_firstConstant, &_constantCount);
			_context->PSSetShaderResources(66, 1, &payload);
			_context->PSSetShaderResources(68, 1, &matrix);
		}

	private:
		Status _status = Status::kFailed;
		winrt::com_ptr<ID3D11Buffer> _activeConstants;
		winrt::com_ptr<ID3D11DeviceContext1> _context;
		winrt::com_ptr<ID3D11Buffer> _previousConstants;
		winrt::com_ptr<ID3D11ShaderResourceView> _previousPayload;
		winrt::com_ptr<ID3D11ShaderResourceView> _previousMatrix;
		UINT _firstConstant = 0;
		UINT _constantCount = 0;
	};

	struct AccumulationPublication
	{
		std::uint32_t frame = 0;
		std::uint64_t epoch = 0;
		std::uint64_t generation = 0;
		std::uint64_t publication = 0;
		bool operator==(const AccumulationPublication&) const = default;
	};

	class AccumulationWitness
	{
	public:
		const AccumulationTargets* Get(const AccumulationPublication& a_key) const noexcept { return !_ambiguous && _key.epoch && _key == a_key ? &_targets : nullptr; }
		void Reset() noexcept { *this = {}; }

		// Call only at a verified draw boundary. An incompatible observation
		// poisons this lifetime rather than replacing the original targets.
		void Observe(const AccumulationPublication& a_key, AccumulationTargets a_targets) noexcept
		{
			if (_ambiguous)
				return;
			if (!a_key.epoch || !a_key.generation || !a_key.publication || !a_targets.Matches(a_targets)) {
				_ambiguous = true;
				return;
			}
			if (!_key.epoch) {
				_key = a_key;
				_targets = std::move(a_targets);
			} else if (_key != a_key || !_targets.Matches(a_targets)) {
				_ambiguous = true;
			}
		}

		[[nodiscard]] bool Matches(const AccumulationPublication& a_key, const AccumulationTargets& a_targets) const noexcept
		{
			return !_ambiguous && _key.epoch && _key == a_key && _targets.Matches(a_targets);
		}

	private:
		AccumulationPublication _key;
		AccumulationTargets _targets;
		bool _ambiguous = false;
	};

	inline AccumulationTargets ReadAccumulationTargets(ID3D11DeviceContext* a_context, UINT a_width, UINT a_height) noexcept
	{
		if (!a_context)
			return {};
		std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> raw{};
		a_context->OMGetRenderTargets(static_cast<UINT>(raw.size()), raw.data(), nullptr);
		std::array<winrt::com_ptr<ID3D11RenderTargetView>, raw.size()> owned;
		for (std::size_t i = 0; i < raw.size(); ++i)
			owned[i].attach(raw[i]);
		for (std::size_t i = 2; i < owned.size(); ++i)
			if (owned[i])
				return {};
		const auto first = RenderTargetIdentity(owned[0].get(), a_width, a_height);
		const auto second = RenderTargetIdentity(owned[1].get(), a_width, a_height);
		if (!first || !second || first.get() == second.get())
			return {};
		return { { std::move(owned[0]), std::move(owned[1]) }, ReadRasterMapping(a_context) };
	}

	inline bool IsIndependentCascadeBlend(const D3D11_BLEND_DESC1& a_desc) noexcept
	{
		const auto& target = a_desc.RenderTarget[0];
		return !a_desc.AlphaToCoverageEnable && !a_desc.IndependentBlendEnable &&
		       target.BlendEnable && !target.LogicOpEnable &&
		       target.SrcBlend == D3D11_BLEND_DEST_COLOR && target.DestBlend == D3D11_BLEND_ZERO &&
		       target.BlendOp == D3D11_BLEND_OP_ADD &&
		       target.SrcBlendAlpha == D3D11_BLEND_ONE && target.DestBlendAlpha == D3D11_BLEND_ZERO &&
		       target.BlendOpAlpha == D3D11_BLEND_OP_ADD && target.RenderTargetWriteMask == D3D11_COLOR_WRITE_ENABLE_ALL;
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
