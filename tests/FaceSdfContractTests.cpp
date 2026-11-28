#include "FaceSdfContract.h"

#include <array>
#include <cassert>
#include <limits>

int main()
{
	using namespace cs::features::face_sdf;
	assert(IsFacePassDescriptorCompatible(0x8000105Eu, true));    // Reviewed Face+Eye descriptor.
	assert(!IsFacePassDescriptorCompatible(0x8000105Eu, false));  // Eye material is not Face role.
	assert(!IsFacePassDescriptorCompatible(0x8000105Eu | cs::engine::prepass_technique::kSkinTint, true));

	EligibilityFacts eligible{
		.featureEnabled = true,
		.explicitProfileMatched = true,
		.faceDescriptor = true,
		.skinTintDescriptor = false,
		.opaquePass = true,
		.immediateDraw = true,
		.actorOwnershipResolved = true,
		.sdfResourceReady = true,
		.sharedTargetReady = true
	};
	assert(IsEligible(eligible));
	auto skinTint = eligible;
	skinTint.skinTintDescriptor = true;
	assert(!IsEligible(skinTint));
	auto noOptIn = eligible;
	noOptIn.explicitProfileMatched = false;
	assert(!IsEligible(noOptIn));
	auto commandBuffer = eligible;
	commandBuffer.immediateDraw = false;
	assert(!IsEligible(commandBuffer));

	constexpr Float3 forward{ 0.0f, 1.0f, 0.0f };
	constexpr Float3 right{ 1.0f, 0.0f, 0.0f };
	constexpr Float3 up{ 0.0f, 0.0f, 1.0f };
	assert(IsValidBasis(forward, right, up));
	assert(!IsValidBasis(forward, Float3{ -1.0f, 0.0f, 0.0f }, up));
	assert(IsValidSdfTextureFormat(49));
	assert(IsValidSdfTextureFormat(34));
	assert(!IsValidSdfTextureFormat(28));

	const auto front = EvaluateDirectionalSdf({ 0.65f, 0.65f }, 1.0f, 0.0f, 0.03f);
	const auto quarter = EvaluateDirectionalSdf({ 0.65f, 0.65f }, 1.0f, 1.0f, 0.03f);
	const auto side = EvaluateDirectionalSdf({ 0.65f, 0.65f }, 0.1f, 1.0f, 0.03f);
	assert(front.valid && front.factor > 0.99f);
	assert(quarter.valid && quarter.factor > 0.95f);
	assert(side.valid && side.factor < 0.01f);
	const auto rightLit = EvaluateDirectionalSdf({ 0.8f, 0.2f }, 0.70710678f, 0.70710678f, 0.03f);
	const auto leftLit = EvaluateDirectionalSdf({ 0.8f, 0.2f }, 0.70710678f, -0.70710678f, 0.03f);
	assert(rightLit.valid && leftLit.valid && rightLit.factor > 0.99f && leftLit.factor < 0.01f);
	float previousFactor = 1.0f;
	for (const auto angle : { 0.0f, 15.0f, 30.0f, 45.0f, 60.0f, 80.0f }) {
		const auto radians = angle * 0.017453292519943295f;
		const auto result = EvaluateDirectionalSdf({ 0.65f, 0.65f }, std::cos(radians), std::sin(radians), 0.03f);
		assert(result.valid);
		assert(result.factor <= previousFactor + 0.001f);
		previousFactor = result.factor;
	}
	assert(!EvaluateDirectionalSdf({ 0.5f, 0.5f }, 0.0f, 1.0f, 0.03f).valid);  // Near-profile/side view veto.
	const auto frontBoundary = EvaluateDirectionalSdf({ 0.49f, 0.51f }, 1.0f, -0.001f, 0.03f);
	const auto frontBoundaryOtherSide = EvaluateDirectionalSdf({ 0.49f, 0.51f }, 1.0f, 0.001f, 0.03f);
	assert(frontBoundary.valid && frontBoundaryOtherSide.valid);
	assert(std::abs(frontBoundary.factor - frontBoundaryOtherSide.factor) < 0.01f);
	assert(!EvaluateDirectionalSdf({ 0.0f, 1.0f }, -1.0f, 0.0f, 0.03f).valid);  // Back light.
	assert(!EvaluateDirectionalSdf({ 0.0f, 1.0f }, 0.0f, 0.0f, 0.03f).valid);   // Vertical light.
	assert(!EvaluateDirectionalSdf({ 0.0f, 0.0f }, 1.0f, 0.0f, 0.0f).valid);
	assert(!EvaluateDirectionalSdf({ std::numeric_limits<float>::quiet_NaN(), 0.0f }, 1.0f, 0.0f, 0.03f).valid);
	assert(IsAcceptableDrawBasis(forward, right, up));
	assert(!IsAcceptableDrawBasis(forward, Float3{ 2.0f, 0.0f, 0.0f }, up));   // Nonuniform scale.
	assert(!IsAcceptableDrawBasis(forward, Float3{ -1.0f, 0.0f, 0.0f }, up));  // Reflection.
	assert(!IsAcceptableDrawBasis(forward, Float3{ 0.0f, 0.0f, 0.0f }, up));   // Degenerate.

	constexpr std::array<Float3, 3> identityRows{
		Float3{ 1.0f, 0.0f, 0.0f },
		Float3{ 0.0f, 1.0f, 0.0f },
		Float3{ 0.0f, 0.0f, 1.0f }
	};
	assert(MatchesDirectionalLight({ 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, identityRows));
	constexpr std::array<Float3, 3> quarterTurnRows{
		Float3{ 0.0f, -1.0f, 0.0f },
		Float3{ 1.0f, 0.0f, 0.0f },
		Float3{ 0.0f, 0.0f, 1.0f }
	};
	assert(MatchesDirectionalLight({ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, quarterTurnRows));
	assert(!MatchesDirectionalLight({ 1.0f, 0.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, quarterTurnRows));
	assert(!MatchesDirectionalLight({ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, quarterTurnRows,
		std::numeric_limits<float>::quiet_NaN()));
}
