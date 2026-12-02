#pragma once

#include "Render/EffectDecalPreservationContract.h"

namespace cs::engine::face_transport
{
	// Per-object metadata derived from the final bytecode used by CreatePixelShader.
	// It survives as long as the shader object, not a native descriptor or pointer
	// table entry. Unknown includes absent or malformed metadata.
	enum class EffectPixelSignature : std::uint32_t
	{
		kUnknown = 0,
		kRejected = 1,
		kColorOnly = 2
	};

	inline constexpr GUID kEffectPixelSignatureKey{ 0x596daf61, 0x1f32, 0x46c4, { 0x91, 0x62, 0x0e, 0x79, 0xe7, 0xd5, 0xa3, 0x19 } };

	// Only the creator may attach metadata, before publication of the object.
	// A failed attachment never prevents ordinary shader creation.
	inline bool AttachEffectPixelSignature(ID3D11PixelShader* a_shader, const void* a_bytecode, std::size_t a_size) noexcept
	{
		if (!a_shader)
			return false;
		const auto signature = HasColorOnlyPixelSignature(a_bytecode, a_size) ? EffectPixelSignature::kColorOnly : EffectPixelSignature::kRejected;
		return SUCCEEDED(a_shader->SetPrivateData(kEffectPixelSignatureKey, sizeof(signature), &signature));
	}

	inline EffectPixelSignature ReadEffectPixelSignature(ID3D11PixelShader* a_shader) noexcept
	{
		if (!a_shader)
			return EffectPixelSignature::kUnknown;
		EffectPixelSignature signature = EffectPixelSignature::kUnknown;
		UINT size = sizeof(signature);
		if (FAILED(a_shader->GetPrivateData(kEffectPixelSignatureKey, &size, &signature)) || size != sizeof(signature))
			return EffectPixelSignature::kUnknown;
		if (signature != EffectPixelSignature::kRejected && signature != EffectPixelSignature::kColorOnly)
			return EffectPixelSignature::kUnknown;
		return signature;
	}
}
