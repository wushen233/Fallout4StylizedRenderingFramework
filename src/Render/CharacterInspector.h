#pragma once
#include <cstdint>
#include <string_view>

struct ID3D11DeviceContext;
namespace RE
{
	class BSRenderPass;
}

namespace cs::engine::character_inspector
{
	void ObservePrepass(RE::BSRenderPass* a_pass, bool a_recorded, const void* a_record = nullptr) noexcept;
	void ObserveReplayCompletion(char* const* a_records, unsigned a_draws, bool a_overflow) noexcept;
	void ObserveSubmission(ID3D11DeviceContext* a_context, unsigned a_frame, unsigned a_ordinal, unsigned a_elementCount, unsigned a_start, int a_baseVertex, bool a_indexed) noexcept;
	void MarkImmediateCandidate(const void* a_rendererGeometry, unsigned a_frame, unsigned a_route) noexcept;
	void ArmCapture(std::uint64_t a_request);
	void CompleteCapture(std::uint64_t a_request, std::string_view a_error, std::string_view a_file) noexcept;
	void BeginCaptureFrame(std::uint64_t a_request) noexcept;
	void EndCaptureFrame(std::uint64_t a_request) noexcept;
	void NoteFaceReplay(bool a_matched) noexcept;
	void DrawSettings();
}
