#pragma once

#include "Render/FaceTransportViewWitness.h"

#include <d3d11shader.h>
#include <d3dcompiler.h>

namespace cs::engine::face_transport
{
	// A narrow candidate, never a production coverage proof. Reflection must
	// describe the bytecode of the very PS bound at the final draw boundary.
	inline bool HasColorOnlyPixelSignature(const void* a_bytecode, std::size_t a_size) noexcept
	{
		if (!a_bytecode || a_size == 0)
			return false;
		winrt::com_ptr<ID3D11ShaderReflection> reflection;
		if (FAILED(D3DReflect(a_bytecode, a_size, IID_PPV_ARGS(reflection.put()))))
			return false;
		D3D11_SHADER_DESC desc{};
		if (FAILED(reflection->GetDesc(&desc)) || desc.OutputParameters != 1 || reflection->GetNumInterfaceSlots() != 0)
			return false;
		D3D11_SIGNATURE_PARAMETER_DESC output{};
		if (FAILED(reflection->GetOutputParameterDesc(0, &output)) || output.SystemValueType != D3D_NAME_TARGET ||
			output.Register != 0 || output.SemanticIndex != 0 || output.Mask != 0xFu || output.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32)
			return false;
		// Reject UAVs and any resource types not explicitly known to be read-only.
		for (UINT i = 0; i < desc.BoundResources; ++i) {
			D3D11_SHADER_INPUT_BIND_DESC binding{};
			if (FAILED(reflection->GetResourceBindingDesc(i, &binding)))
				return false;
			switch (binding.Type) {
			case D3D_SIT_CBUFFER:
			case D3D_SIT_TBUFFER:
			case D3D_SIT_TEXTURE:
			case D3D_SIT_SAMPLER:
			case D3D_SIT_STRUCTURED:
			case D3D_SIT_BYTEADDRESS:
				break;
			default:
				return false;
			}
		}
		return true;
	}

	// OM/signature component of the preservation contract, not a decision.
	// This accepts the two observed blend equations, not two shader IDs.
	inline bool IsEffectDecalOMCandidate(
		bool a_colorOnlySignature, const WriterScope& a_scope, const WriterOMState& a_om) noexcept
	{
		return a_colorOnlySignature &&
		       a_scope.producerKnown && a_scope.identitiesComplete && a_scope.payloadBound &&
		       a_scope.target0IsAlbedo && a_scope.exactDepth && a_scope.exactPayloadSlot6 &&
		       (a_scope.overlappingRTVs & 1u) != 0 && a_scope.depthBound && a_scope.depthOverlap &&
		       a_om.pixelMatches && a_om.depthBound && a_om.depthEnabled && !a_om.depthWriteEnabled &&
		       a_om.depthFunc == D3D11_COMPARISON_LESS_EQUAL && !a_om.stencilEnabled &&
		       !a_om.independentBlend && !a_om.alphaToCoverage && a_om.logicSlots == 0 &&
		       a_om.sampleMask == 0xFFFFFFFFu && a_om.writeMasks == 0x77777777u && a_om.blendSlots == 0xFFu &&
		       a_om.rt0SrcBlend == D3D11_BLEND_SRC_ALPHA && a_om.rt0BlendOp == D3D11_BLEND_OP_ADD &&
		       (a_om.rt0DstBlend == D3D11_BLEND_INV_SRC_ALPHA || a_om.rt0DstBlend == D3D11_BLEND_ONE);
	}

	// Exact submission and absence of other-stage effects are independent
	// requirements. Neither component alone permits clearing a writer veto.
	inline bool IsEffectDecalPreservationCandidate(
		bool a_exactDraw, bool a_colorOnlySignature, bool a_noOtherStageSideEffects,
		const WriterScope& a_scope, const WriterOMState& a_om) noexcept
	{
		return a_exactDraw && a_noOtherStageSideEffects && IsEffectDecalOMCandidate(a_colorOnlySignature, a_scope, a_om);
	}
}
