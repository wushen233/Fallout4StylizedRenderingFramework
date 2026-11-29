#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cs::features::face_sdf
{
	enum class GeometrySelectorResult
	{
		kRenderPassMissing,
		kGeometryMissing,
		kNameMissing,
		kNameMismatch,
		kMatch
	};

	[[nodiscard]] inline GeometrySelectorResult ClassifyGeometrySelector(
		bool a_hasRenderPass,
		bool a_hasGeometry,
		std::string_view a_geometryName,
		std::string_view a_selector) noexcept;

	enum class FaceProfileGeometryResult
	{
		kNotFaceCandidate,
		kDescriptorIncompatible,
		kRenderPassMissing,
		kGeometryMissing,
		kNameMissing,
		kNameMismatch,
		kMatch
	};

	[[nodiscard]] constexpr bool IsFaceDiagnosticCandidate(bool a_faceDescriptor, bool a_faceMaterial) noexcept
	{
		return a_faceDescriptor || a_faceMaterial;
	}

	[[nodiscard]] inline FaceProfileGeometryResult ClassifyFaceProfileGeometry(
		bool a_faceCandidate,
		bool a_descriptorCompatible,
		bool a_hasRenderPass,
		bool a_hasGeometry,
		std::string_view a_geometryName,
		std::string_view a_selector) noexcept
	{
		if (!a_faceCandidate)
			return FaceProfileGeometryResult::kNotFaceCandidate;
		const auto selectorResult = ClassifyGeometrySelector(a_hasRenderPass, a_hasGeometry, a_geometryName, a_selector);
		switch (selectorResult) {
		case GeometrySelectorResult::kRenderPassMissing:
			return FaceProfileGeometryResult::kRenderPassMissing;
		case GeometrySelectorResult::kGeometryMissing:
			return FaceProfileGeometryResult::kGeometryMissing;
		case GeometrySelectorResult::kNameMissing:
			return FaceProfileGeometryResult::kNameMissing;
		case GeometrySelectorResult::kNameMismatch:
		case GeometrySelectorResult::kMatch:
			break;
		}
		if (!a_descriptorCompatible)
			return FaceProfileGeometryResult::kDescriptorIncompatible;
		return selectorResult == GeometrySelectorResult::kMatch ? FaceProfileGeometryResult::kMatch :
		                                                          FaceProfileGeometryResult::kNameMismatch;
	}

	[[nodiscard]] inline GeometrySelectorResult ClassifyGeometrySelector(
		bool a_hasRenderPass,
		bool a_hasGeometry,
		std::string_view a_geometryName,
		std::string_view a_selector) noexcept
	{
		if (!a_hasRenderPass)
			return GeometrySelectorResult::kRenderPassMissing;
		if (!a_hasGeometry)
			return GeometrySelectorResult::kGeometryMissing;
		if (a_geometryName.empty())
			return GeometrySelectorResult::kNameMissing;
		return a_geometryName == a_selector ? GeometrySelectorResult::kMatch : GeometrySelectorResult::kNameMismatch;
	}

	enum class DiagnosticSampleClaim
	{
		kNew,
		kDuplicate,
		kFull
	};

	template <std::size_t Capacity>
	class BoundedDiagnosticSampleSet
	{
		static_assert(Capacity > 0);

	public:
		[[nodiscard]] DiagnosticSampleClaim Claim(std::uint64_t a_key) noexcept
		{
			if (a_key == 0)
				a_key = 1;
			for (auto& slot : _keys) {
				auto observed = slot.load(std::memory_order_relaxed);
				if (observed == a_key)
					return DiagnosticSampleClaim::kDuplicate;
				if (observed == 0 && slot.compare_exchange_strong(observed, a_key, std::memory_order_relaxed))
					return DiagnosticSampleClaim::kNew;
				if (observed == a_key)
					return DiagnosticSampleClaim::kDuplicate;
			}
			return DiagnosticSampleClaim::kFull;
		}

	private:
		std::array<std::atomic<std::uint64_t>, Capacity> _keys{};
	};
}
