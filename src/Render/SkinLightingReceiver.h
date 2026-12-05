#pragma once

#include "Render/SubstrateSlots.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <d3d11_1.h>
#include <limits>
#include <utility>
#include <winrt/base.h>

namespace cs::engine::skin_lighting
{
	enum class SelectionPolicy : std::uint8_t
	{
		kStrictSkinMarker,
		kFinalMaterialClassPreview
	};
	inline constexpr std::uint32_t kMaterialPreviewAbi = 0x464D5031;
	inline constexpr std::uint32_t kReceiverAbi = 0x534B4431;

	inline constexpr std::uint32_t kHairPreviewAbi = 0x48414931;

	struct alignas(16) ReceiverConstants
	{
		std::uint32_t abi{}, valid{}, mode{}, reserved{};
		std::array<std::uint32_t, 4> extents{};
		std::array<float, 4> ramp{}, lightTint{}, shadowTint{};
		std::array<std::uint32_t, 4> hairHeader{};
		std::array<float, 4> hairSettings{};
		std::array<std::uint32_t, 4> hairColorHeader{};
		std::array<float, 4> hairLightTint{}, hairSpecularTint{}, hairColorSettings{};
	};

	static_assert(sizeof(ReceiverConstants) == 176 && alignof(ReceiverConstants) == 16);
	static_assert(offsetof(ReceiverConstants, extents) == 16);
	static_assert(offsetof(ReceiverConstants, ramp) == 32);
	static_assert(offsetof(ReceiverConstants, lightTint) == 48);
	static_assert(offsetof(ReceiverConstants, shadowTint) == 64);
	static_assert(offsetof(ReceiverConstants, hairHeader) == 80);
	static_assert(offsetof(ReceiverConstants, hairSettings) == 96);
	static_assert(offsetof(ReceiverConstants, hairColorHeader) == 112);

	enum class SurfaceWriter : std::uint8_t
	{
		kUnknown,
		kGeometryReplacement,
		kAttributeModification,
		kIdentityPreservingCopy,
		kStencilMetadata
	};

	// EQUAL admits only samples already matching the writable bits of the
	// reference. A passing REPLACE is therefore equivalent to KEEP on them.
	[[nodiscard]] constexpr bool StencilFacePreservesIdentity(const D3D11_DEPTH_STENCILOP_DESC& a_face,
		UINT8 a_readMask, UINT8 a_writeMask) noexcept
	{
		return a_writeMask == 0 ||
		       (a_face.StencilFailOp == D3D11_STENCIL_OP_KEEP &&
				   a_face.StencilDepthFailOp == D3D11_STENCIL_OP_KEEP &&
				   (a_face.StencilPassOp == D3D11_STENCIL_OP_KEEP ||
					   (a_face.StencilPassOp == D3D11_STENCIL_OP_REPLACE &&
						   a_face.StencilFunc == D3D11_COMPARISON_EQUAL &&
						   (a_writeMask & a_readMask) == a_writeMask)));
	}

	// Stencil metadata can change without replacing the underlying surface.
	// The lighting phase still needs its own proof that selection is preserved.
	enum class WriterDepthStencil : std::uint8_t
	{
		kUnobserved,
		kDepthWritable,
		kFrontStencilWritable,
		kBackStencilWritable,
		kPreserved,
		kCount
	};

	[[nodiscard]] constexpr WriterDepthStencil ClassifyWriterDepthStencil(
		const D3D11_DEPTH_STENCIL_DESC* a_state) noexcept
	{
		if (!a_state)
			return WriterDepthStencil::kUnobserved;
		const auto& state = *a_state;
		if (state.DepthEnable && state.DepthWriteMask != D3D11_DEPTH_WRITE_MASK_ZERO)
			return WriterDepthStencil::kDepthWritable;
		if (state.StencilEnable) {
			if (!StencilFacePreservesIdentity(state.FrontFace, state.StencilReadMask, state.StencilWriteMask))
				return WriterDepthStencil::kFrontStencilWritable;
			if (!StencilFacePreservesIdentity(state.BackFace, state.StencilReadMask, state.StencilWriteMask))
				return WriterDepthStencil::kBackStencilWritable;
		}
		return WriterDepthStencil::kPreserved;
	}

	struct LateWriterEvidence
	{
		SurfaceWriter family{};
		bool actualShaderMatches{};
		bool sameViewAndSurface{};
		bool outputsAccountedFor{};
		bool depthWritable{};
		bool stencilCanChange{};
		bool materialClassWritable{};
		bool markerWritable{};
	};

	[[nodiscard]] constexpr bool PreservesSkinIdentity(const LateWriterEvidence& a_writer) noexcept
	{
		return (a_writer.family == SurfaceWriter::kAttributeModification || a_writer.family == SurfaceWriter::kIdentityPreservingCopy ||
				   a_writer.family == SurfaceWriter::kStencilMetadata) &&
		       a_writer.actualShaderMatches && a_writer.sameViewAndSurface && a_writer.outputsAccountedFor &&
		       !a_writer.depthWritable && !a_writer.materialClassWritable && !a_writer.markerWritable;
	}

	[[nodiscard]] constexpr bool PreservesLightingExecution(const LateWriterEvidence& a_writer,
		bool a_stencilConsumersCertified) noexcept
	{
		return PreservesSkinIdentity(a_writer) &&
		       (!a_writer.stencilCanChange || a_stencilConsumersCertified);
	}

	enum class FinalAssociation : std::uint8_t
	{
		kUnobserved,
		kUnknownWriterCoverage,
		kSurfaceMismatch,
		kNativeExecutionUnverified,
		kEligible
	};

	[[nodiscard]] constexpr FinalAssociation CertifyFinalAssociation(bool a_writerCoverage,
		bool a_surfaceMatches, bool a_nativeExecutionPreserved) noexcept
	{
		if (!a_writerCoverage)
			return FinalAssociation::kUnknownWriterCoverage;
		if (!a_surfaceMatches)
			return FinalAssociation::kSurfaceMismatch;
		if (!a_nativeExecutionPreserved)
			return FinalAssociation::kNativeExecutionUnverified;
		return FinalAssociation::kEligible;
	}

	[[nodiscard]] constexpr ReceiverConstants AuthorizeReceiver(ReceiverConstants a_request,
		FinalAssociation a_association, std::array<std::uint32_t, 4> a_extents) noexcept
	{
		const bool activate = a_association == FinalAssociation::kEligible &&
		                      (a_request.mode == 2 || a_request.mode == 3) &&
		                      a_extents[2] && a_extents[3] &&
		                      a_extents[2] <= a_extents[0] && a_extents[3] <= a_extents[1];
		a_request.valid = activate;
		a_request.abi = activate ? kReceiverAbi : 0;
		a_request.extents = activate ? a_extents : std::array<std::uint32_t, 4>{};
		return a_request;
	}

	[[nodiscard]] constexpr ReceiverConstants AuthorizeMaterialPreview(ReceiverConstants a_request,
		bool a_passVerified, std::array<std::uint32_t, 4> a_extents) noexcept
	{
		auto values = AuthorizeReceiver(a_request,
			a_passVerified ? FinalAssociation::kEligible : FinalAssociation::kUnobserved, a_extents);
		values.abi = values.valid ? kMaterialPreviewAbi : 0;
		return values;
	}

	enum class BindingResult : std::uint8_t
	{
		kNotRequested,
		kPublicationUnavailable,
		kGenerationMismatch,
		kShaderMismatch,
		kObserverUnavailable,
		kMaterialMismatch,
		kDepthMismatch,
		kRasterMismatch,
		kAccumulationMismatch,
		kBlendMismatch,
		kB13Occupied,
		kT69Occupied,
		kAllocationFailed,
		kInvalidArguments,
		kInvalidBuffer,
		kInvalidSrv,
		kDeviceMismatch,
		kInvalidTexture,
		kClassInstance,
		kContext1Unavailable,
		kNestedBinding,
		kConstantReadbackMismatch,
		kMarkerReadbackMismatch,
		kOpened,
		kRepeatedFlush,
		kNestedRoute,
		kCount
	};

	// Use around an independently witnessed immediate native submission.
	// The caller retains the publication and owns an exclusive constants buffer.
	class ScopedReceiverBindings
	{
	public:
		ScopedReceiverBindings(ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedShader,
			ID3D11Buffer* a_constants, ID3D11ShaderResourceView* a_markers, const ReceiverConstants& a_values) noexcept
		{
			if (!a_context || !a_expectedShader || !a_constants || !a_markers ||
				a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
				return;
			D3D11_BUFFER_DESC buffer{};
			D3D11_SHADER_RESOURCE_VIEW_DESC view{};
			a_constants->GetDesc(&buffer);
			a_markers->GetDesc(&view);
			if (buffer.ByteWidth != sizeof(ReceiverConstants) || buffer.Usage != D3D11_USAGE_DEFAULT ||
				buffer.BindFlags != D3D11_BIND_CONSTANT_BUFFER) {
				_result = BindingResult::kInvalidBuffer;
				return;
			}
			if (view.Format != DXGI_FORMAT_R8G8_UNORM ||
				view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || view.Texture2D.MostDetailedMip != 0 ||
				(view.Texture2D.MipLevels != 1 && view.Texture2D.MipLevels != (std::numeric_limits<UINT>::max)())) {
				_result = BindingResult::kInvalidSrv;
				return;
			}
			winrt::com_ptr<ID3D11Device> contextDevice, constantsDevice, markersDevice;
			a_context->GetDevice(contextDevice.put());
			a_constants->GetDevice(constantsDevice.put());
			a_markers->GetDevice(markersDevice.put());
			if (!contextDevice || contextDevice.get() != constantsDevice.get() || contextDevice.get() != markersDevice.get()) {
				_result = BindingResult::kDeviceMismatch;
				return;
			}
			winrt::com_ptr<ID3D11Resource> resource;
			a_markers->GetResource(resource.put());
			const auto texture = resource.try_as<ID3D11Texture2D>();
			if (!texture) {
				_result = BindingResult::kInvalidTexture;
				return;
			}
			D3D11_TEXTURE2D_DESC textureDesc{};
			texture->GetDesc(&textureDesc);
			if (textureDesc.Format != DXGI_FORMAT_R8G8_UNORM || textureDesc.ArraySize != 1 ||
				textureDesc.MipLevels != 1 || textureDesc.SampleDesc.Count != 1 ||
				(a_values.valid && (textureDesc.Width != a_values.extents[0] || textureDesc.Height != a_values.extents[1]))) {
				_result = BindingResult::kInvalidTexture;
				return;
			}
			winrt::com_ptr<ID3D11PixelShader> actualShader;
			winrt::com_ptr<ID3D11ClassInstance> instance;
			UINT classCount = 1;
			a_context->PSGetShader(actualShader.put(), instance.put(), &classCount);
			if (classCount != 0 || instance) {
				_result = BindingResult::kClassInstance;
				return;
			}
			if (actualShader.get() != a_expectedShader) {
				_result = BindingResult::kShaderMismatch;
				return;
			}

			winrt::com_ptr<ID3D11DeviceContext1> context;
			if (FAILED(a_context->QueryInterface(IID_PPV_ARGS(context.put())))) {
				_result = BindingResult::kContext1Unavailable;
				return;
			}
			context->PSGetConstantBuffers1(render::kSkinDirectionalConstantsSlot, 1, _previousConstants.put(), &_first, &_count);
			context->PSGetShaderResources(render::kSkinFinalMarkersSlot, 1, _previousMarkers.put());
			if (_previousConstants.get() == a_constants) {
				_result = BindingResult::kNestedBinding;
				return;
			}

			_context = std::move(context);
			_constants.copy_from(a_constants);
			const ReceiverConstants disabled{};
			_context->UpdateSubresource(a_constants, 0, nullptr, &disabled, 0, 0);
			_context->PSSetConstantBuffers(render::kSkinDirectionalConstantsSlot, 1, &a_constants);
			_context->PSSetShaderResources(render::kSkinFinalMarkersSlot, 1, &a_markers);
			winrt::com_ptr<ID3D11Buffer> actualConstants;
			winrt::com_ptr<ID3D11ShaderResourceView> actualMarkers;
			_context->PSGetConstantBuffers(render::kSkinDirectionalConstantsSlot, 1, actualConstants.put());
			_context->PSGetShaderResources(render::kSkinFinalMarkersSlot, 1, actualMarkers.put());
			if (actualConstants.get() != a_constants) {
				_result = BindingResult::kConstantReadbackMismatch;
				return;
			}
			if (actualMarkers.get() != a_markers) {
				_result = BindingResult::kMarkerReadbackMismatch;
				return;
			}
			_context->UpdateSubresource(a_constants, 0, nullptr, &a_values, 0, 0);
			_previewMode = a_values.valid && a_values.abi == kMaterialPreviewAbi ? a_values.mode : 0;
			_hairPreviewAuthorized = a_values.hairHeader[0] == kHairPreviewAbi;
			_result = BindingResult::kOpened;
		}

		ScopedReceiverBindings(const ScopedReceiverBindings&) = delete;
		ScopedReceiverBindings& operator=(const ScopedReceiverBindings&) = delete;

		~ScopedReceiverBindings()
		{
			if (!_context)
				return;
			const ReceiverConstants disabled{};
			_context->UpdateSubresource(_constants.get(), 0, nullptr, &disabled, 0, 0);
			auto* constants = _previousConstants.get();
			auto* markers = _previousMarkers.get();
			_context->PSSetConstantBuffers1(render::kSkinDirectionalConstantsSlot, 1, &constants, &_first, &_count);
			_context->PSSetShaderResources(render::kSkinFinalMarkersSlot, 1, &markers);
		}

		[[nodiscard]] bool Bound() const noexcept { return _result == BindingResult::kOpened; }

		[[nodiscard]] BindingResult Result() const noexcept { return _result; }
		[[nodiscard]] unsigned PreviewMode() const noexcept { return _previewMode; }
		[[nodiscard]] bool HairPreviewAuthorized() const noexcept { return Bound() && _hairPreviewAuthorized; }
		[[nodiscard]] bool WillRestore() const noexcept { return static_cast<bool>(_context); }

	private:
		winrt::com_ptr<ID3D11DeviceContext1> _context;
		winrt::com_ptr<ID3D11Buffer> _constants;
		winrt::com_ptr<ID3D11Buffer> _previousConstants;
		winrt::com_ptr<ID3D11ShaderResourceView> _previousMarkers;
		UINT _first{}, _count{}, _previewMode{};
		bool _hairPreviewAuthorized{};
		BindingResult _result = BindingResult::kInvalidArguments;
	};
}
