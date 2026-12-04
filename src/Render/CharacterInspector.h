#pragma once

struct ID3D11DeviceContext;
namespace RE
{
	class BSRenderPass;
}

namespace cs::engine::character_inspector
{
	void ObservePrepass(RE::BSRenderPass* a_pass, bool a_recorded, const void* a_record = nullptr) noexcept;
	void ObserveSubmission(ID3D11DeviceContext* a_context, unsigned a_frame, unsigned a_ordinal, char* const* a_records) noexcept;
	void MarkImmediateCandidate(const void* a_rendererGeometry, unsigned a_frame, unsigned a_route) noexcept;
	void DrawSettings();
}
