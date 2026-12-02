#pragma once

#include <d3d11_1.h>
#include <winrt/base.h>

namespace cs::engine::face_transport
{
	enum class OutputStateWitness : unsigned char
	{
		kInvalidInput,
		kPixelShaderMismatch,
		kTargetMismatch,
		kUnsupportedTarget,
		kSampleMask,
		kAlphaToCoverage,
		kWriteMask,
		kBlendEnabled,
		kLogicOp,
		kCandidate
	};

	// This intentionally narrow contract rejects all blending, including
	// mathematically equivalent overwrite blends. It certifies only the
	// observed PS/RT6 binding and OM state, never pixel ownership or coverage.
	[[nodiscard]] inline OutputStateWitness ReadOutputStateWitness(
		ID3D11DeviceContext* a_context, ID3D11PixelShader* a_expectedPS, ID3D11RenderTargetView* a_expectedRTV) noexcept
	{
		if (!a_context || !a_expectedPS || !a_expectedRTV || a_context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE)
			return OutputStateWitness::kInvalidInput;

		winrt::com_ptr<ID3D11PixelShader> actualPS;
		UINT classes = 0;
		a_context->PSGetShader(actualPS.put(), nullptr, &classes);
		if (actualPS.get() != a_expectedPS || classes != 0)
			return OutputStateWitness::kPixelShaderMismatch;

		ID3D11RenderTargetView* targets[7]{};
		a_context->OMGetRenderTargets(7, targets, nullptr);
		const bool targetMatches = targets[6] == a_expectedRTV;
		for (auto* target : targets)
			if (target)
				target->Release();
		if (!targetMatches)
			return OutputStateWitness::kTargetMismatch;

		D3D11_RENDER_TARGET_VIEW_DESC viewDesc{};
		a_expectedRTV->GetDesc(&viewDesc);
		winrt::com_ptr<ID3D11Resource> resource;
		a_expectedRTV->GetResource(resource.put());
		if (!resource)
			return OutputStateWitness::kUnsupportedTarget;
		const auto texture = resource.try_as<ID3D11Texture2D>();
		if (!texture || viewDesc.Format != DXGI_FORMAT_R8G8B8A8_UNORM || viewDesc.ViewDimension != D3D11_RTV_DIMENSION_TEXTURE2D || viewDesc.Texture2D.MipSlice != 0)
			return OutputStateWitness::kUnsupportedTarget;
		D3D11_TEXTURE2D_DESC textureDesc{};
		texture->GetDesc(&textureDesc);
		if (textureDesc.SampleDesc.Count != 1 || textureDesc.ArraySize != 1 || textureDesc.MipLevels != 1)
			return OutputStateWitness::kUnsupportedTarget;

		winrt::com_ptr<ID3D11BlendState> blend;
		UINT sampleMask = 0;
		a_context->OMGetBlendState(blend.put(), nullptr, &sampleMask);
		if ((sampleMask & 1u) == 0)
			return OutputStateWitness::kSampleMask;
		// Null is D3D11's default: no blend, all channels writable.
		if (!blend)
			return OutputStateWitness::kCandidate;

		D3D11_BLEND_DESC desc{};
		blend->GetDesc(&desc);
		if (desc.AlphaToCoverageEnable)
			return OutputStateWitness::kAlphaToCoverage;
		const UINT slot = desc.IndependentBlendEnable ? 6u : 0u;
		const auto& target = desc.RenderTarget[slot];
		constexpr UINT markerMask = D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
		if ((target.RenderTargetWriteMask & markerMask) != markerMask)
			return OutputStateWitness::kWriteMask;
		if (target.BlendEnable)
			return OutputStateWitness::kBlendEnabled;

		// GetDesc alone omits the D3D11.1 logic operation.
		if (const auto extended = blend.try_as<ID3D11BlendState1>()) {
			D3D11_BLEND_DESC1 desc1{};
			extended->GetDesc1(&desc1);
			if (desc1.RenderTarget[slot].LogicOpEnable)
				return OutputStateWitness::kLogicOp;
		}
		return OutputStateWitness::kCandidate;
	}
}
