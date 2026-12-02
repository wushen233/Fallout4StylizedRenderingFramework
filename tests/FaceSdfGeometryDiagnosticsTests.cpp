#include "FaceSdfGeometryDiagnostics.h"

#ifdef NDEBUG
#	undef NDEBUG
#endif

#include <array>
#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>

using namespace cs::features::face_sdf;

int main()
{
	assert(ClassifyGeometrySelector(false, false, {}, "head") == GeometrySelectorResult::kRenderPassMissing);
	assert(ClassifyGeometrySelector(true, false, {}, "head") == GeometrySelectorResult::kGeometryMissing);
	assert(ClassifyGeometrySelector(true, true, {}, "head") == GeometrySelectorResult::kNameMissing);
	assert(ClassifyGeometrySelector(true, true, "Head", "head") == GeometrySelectorResult::kNameMismatch);
	assert(ClassifyGeometrySelector(true, true, "head", "head") == GeometrySelectorResult::kMatch);
	assert(!IsFaceDiagnosticCandidate(false, false));
	assert(IsFaceDiagnosticCandidate(true, false));
	assert(IsFaceDiagnosticCandidate(false, true));
	assert(ClassifyFaceProfileGeometry(false, false, true, true, "body", "head") == FaceProfileGeometryResult::kNotFaceCandidate);
	assert(ClassifyFaceProfileGeometry(true, false, true, true, "body", "head") == FaceProfileGeometryResult::kDescriptorIncompatible);
	assert(ClassifyFaceProfileGeometry(true, true, false, false, {}, "head") == FaceProfileGeometryResult::kRenderPassMissing);
	assert(ClassifyFaceProfileGeometry(true, true, true, false, {}, "head") == FaceProfileGeometryResult::kGeometryMissing);
	assert(ClassifyFaceProfileGeometry(true, true, true, true, {}, "head") == FaceProfileGeometryResult::kNameMissing);
	assert(ClassifyFaceProfileGeometry(true, true, true, true, "Head", "head") == FaceProfileGeometryResult::kNameMismatch);
	assert(ClassifyFaceProfileGeometry(true, true, true, true, "head", "head") == FaceProfileGeometryResult::kMatch);

	BoundedDiagnosticSampleSet<2> samples;
	assert(samples.Claim(1) == DiagnosticSampleClaim::kNew);
	assert(samples.Claim(1) == DiagnosticSampleClaim::kDuplicate);
	assert(samples.Claim(2) == DiagnosticSampleClaim::kNew);
	assert(samples.Claim(3) == DiagnosticSampleClaim::kFull);

	BoundedDiagnosticSampleSet<1> concurrent;
	std::array<DiagnosticSampleClaim, 8> claims{};
	std::vector<std::thread> workers;
	for (std::size_t i = 0; i < claims.size(); ++i) {
		workers.emplace_back([&, i] { claims[i] = concurrent.Claim(0x1234); });
	}
	for (auto& worker : workers)
		worker.join();
	std::size_t newlyClaimed = 0;
	for (const auto claim : claims)
		newlyClaimed += claim == DiagnosticSampleClaim::kNew;
	assert(newlyClaimed == 1);
}
