#pragma once

#include <cstddef>
#include <cstdint>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <winrt/base.h>

namespace cs::engine::semantic_eye
{
	enum class PixelSignature : std::uint32_t
	{
		kUnknown,
		kRejected,
		kTarget7RGBA
	};

	inline constexpr GUID kPixelSignatureKey{ 0xd9ef426a, 0x0f1c, 0x4b83, { 0x8a, 0x7d, 0xb4, 0x32, 0x9c, 0x62, 0x41, 0xe5 } };

	// Signature evidence only: does not prove the B value or final ownership.
	inline bool HasTarget7RGBA(const void* a_bytecode, std::size_t a_size) noexcept
	{
		if (!a_bytecode || !a_size)
			return false;
		winrt::com_ptr<ID3D11ShaderReflection> reflection;
		if (FAILED(D3DReflect(a_bytecode, a_size, IID_PPV_ARGS(reflection.put()))))
			return false;
		D3D11_SHADER_DESC desc{};
		if (FAILED(reflection->GetDesc(&desc)) || reflection->GetNumInterfaceSlots() != 0)
			return false;
		for (UINT i = 0; i < desc.OutputParameters; ++i) {
			D3D11_SIGNATURE_PARAMETER_DESC output{};
			if (FAILED(reflection->GetOutputParameterDesc(i, &output)))
				return false;
			if (output.SystemValueType == D3D_NAME_TARGET && output.Register == 7 && output.SemanticIndex == 7 &&
				output.Mask == 0xFu && output.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32)
				return true;
		}
		return false;
	}

	// Attach only to the actual shader created from these final bytes.
	inline bool AttachPixelSignature(ID3D11PixelShader* a_shader, const void* a_bytecode, std::size_t a_size) noexcept
	{
		if (!a_shader)
			return false;
		const auto signature = HasTarget7RGBA(a_bytecode, a_size) ? PixelSignature::kTarget7RGBA : PixelSignature::kRejected;
		return SUCCEEDED(a_shader->SetPrivateData(kPixelSignatureKey, sizeof(signature), &signature));
	}

	inline PixelSignature ReadPixelSignature(ID3D11PixelShader* a_shader) noexcept
	{
		if (!a_shader)
			return PixelSignature::kUnknown;
		PixelSignature signature{};
		UINT size = sizeof(signature);
		if (FAILED(a_shader->GetPrivateData(kPixelSignatureKey, &size, &signature)) || size != sizeof(signature))
			return PixelSignature::kUnknown;
		if (signature != PixelSignature::kTarget7RGBA && signature != PixelSignature::kRejected)
			return PixelSignature::kUnknown;
		return signature;
	}

	// Negative-only detail for the existing output-state veto. Multiple bits
	// may be set for one sampled submission.
	enum class OutputReject : std::uint32_t
	{
		kMissingPS = 1u << 0,
		kClassInstance = 1u << 1,
		kRTV = 1u << 2,
		kSampleMask = 1u << 3,
		kAlphaToCoverage = 1u << 4,
		kBlend = 1u << 5,
		kBlueMask = 1u << 6
	};

	[[nodiscard]] constexpr std::uint32_t OutputRejectMask(bool a_ps, bool a_classFree, bool a_rtv,
		bool a_sample, bool a_alphaFree, bool a_blendFree, bool a_blue) noexcept
	{
		return (a_ps ? 0u : static_cast<std::uint32_t>(OutputReject::kMissingPS)) |
		       (a_classFree ? 0u : static_cast<std::uint32_t>(OutputReject::kClassInstance)) |
		       (a_rtv ? 0u : static_cast<std::uint32_t>(OutputReject::kRTV)) |
		       (a_sample ? 0u : static_cast<std::uint32_t>(OutputReject::kSampleMask)) |
		       (a_alphaFree ? 0u : static_cast<std::uint32_t>(OutputReject::kAlphaToCoverage)) |
		       (a_blendFree ? 0u : static_cast<std::uint32_t>(OutputReject::kBlend)) |
		       (a_blue ? 0u : static_cast<std::uint32_t>(OutputReject::kBlueMask));
	}

	// Do not accept mixed native/wrapper tails or an arbitrary third-party hook.
	[[nodiscard]] constexpr bool TailOwnerMatches(bool a_captureDiagnostic, bool a_systemD3D11, bool a_renderDoc) noexcept
	{
		return a_captureDiagnostic ? a_renderDoc && !a_systemD3D11 : a_systemD3D11 && !a_renderDoc;
	}

	// Negative-only diagnostics. The coverage bit cannot be removed by samples.
	enum class WriterVeto : std::uint32_t
	{
		kCoverageUnproven = 1u << 0,
		kSampleBudget = 1u << 1,
		kContext = 1u << 2,
		kOutputState = 1u << 3,
		kSignature = 1u << 4,
		kRole = 1u << 5,
		kDecal = 1u << 6,
		kTerrainReplay = 1u << 7
	};

	struct WriterVetoState
	{
		std::uint32_t mask = static_cast<std::uint32_t>(WriterVeto::kCoverageUnproven);

		constexpr void Reject(WriterVeto a_reason) noexcept
		{
			mask |= static_cast<std::uint32_t>(a_reason);
		}

		[[nodiscard]] constexpr bool Has(WriterVeto a_reason) const noexcept
		{
			return (mask & static_cast<std::uint32_t>(a_reason)) != 0;
		}
	};
}
