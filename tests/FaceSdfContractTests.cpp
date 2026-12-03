#include "FaceSdfContract.h"
#include "Render/FaceSdfShaderBindingContract.h"

#include <array>
#include <cassert>
#include <limits>
#include <map>
#include <string>

int main()
{
	using namespace cs::features::face_sdf;
	using cs::engine::face_transport::ClassifyFaceReceiver;
	using cs::engine::face_transport::FaceReceiverFamily;
	using cs::engine::face_transport::HasFaceSdfProfileInputs;
	static_assert(ClassifyFaceReceiver(true, false, false, false, true, false) == FaceReceiverFamily::kDirectionalMain);
	static_assert(ClassifyFaceReceiver(true, true, true, false, false, false) == FaceReceiverFamily::kIndependentCascade);
	static_assert(ClassifyFaceReceiver(true, true, true, false, true, false) == FaceReceiverFamily::kUnsupported);
	static_assert(ClassifyFaceReceiver(true, true, false, false, false, true) == FaceReceiverFamily::kUnsupported);
	static_assert(ClassifyFaceReceiver(false, false, false, true, false, false) == FaceReceiverFamily::kAmbientDiffuse);
	static_assert(ClassifyFaceReceiver(false, false, false, false, false, false) == FaceReceiverFamily::kUnsupported);
	std::map<std::string, std::string, std::less<>> defines{ { "FACE_SDF", "1" }, { "FACE", "1" }, { "SKINNED", "1" }, { "BLEND", "0" } };
	assert(HasFaceSdfProfileInputs(defines));
	defines["FO4_TERRAIN_BLENDING"] = "0";
	assert(!HasFaceSdfProfileInputs(defines));
	defines.erase("FO4_TERRAIN_BLENDING");
	defines["FACE"] = "0";
	assert(!HasFaceSdfProfileInputs(defines));
	defines["FACE"] = "1";
	defines.erase("SKINNED");
	assert(!HasFaceSdfProfileInputs(defines));
	assert(IsFacePassDescriptorCompatible(0x8000105Eu, true));    // Reviewed Face+Eye descriptor.
	assert(!IsFacePassDescriptorCompatible(0x8000105Eu, false));  // Eye material is not Face role.
	assert(!IsFacePassDescriptorCompatible(0x8000105Eu | cs::engine::prepass_technique::kSkinTint, true));

	// Calibration changes only the PS lanes, never basis, UV, encoding or coverage.
	std::array<float, 32> base{};
	base[0] = 1.0f;
	base[12] = 0.25f;
	base[16] = 1.0f;
	base[17] = 0.03f;
	base[18] = 0.8f;
	base[19] = 1.0f;
	base[20] = 0.5f;
	assert(CalibrateDrawConstants(base, {}) == base);
	const auto calibrated = CalibrateDrawConstants(base, { 0.5f, 2.0f, 18.0f, true });
	assert(calibrated[17] == 0.06f && calibrated[18] == 0.4f);
	assert(std::abs(calibrated[21] - 0.1f) < 0.00001f && calibrated[22] == 1.0f);
	for (std::size_t i = 0; i < base.size(); ++i) {
		if (i != 17 && i != 18 && i != 21 && i != 22)
			assert(base[i] == calibrated[i]);
	}
	const auto native = CalibrateDrawConstants(base, { 0.0f, 1.0f, 0.0f, false });
	assert(native[18] == 0.0f);
	assert(CalibrateDrawConstants(base, { std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.0f, false }) == base);
	base[19] = 0.0f;
	assert(CalibrateDrawConstants(base, { 1.0f, 1.0f, 45.0f, false })[21] == base[21]);

	VisualCalibration lightingVisual;
	assert(MakeLightingConstants(false, true, lightingVisual).valid == 0);
	const auto multiply = MakeLightingConstants(true, true, lightingVisual);
	assert(multiply.valid == 1 && multiply.mode == 0 && multiply.hybridWeight == 0.0f);
	lightingVisual.lightingMode = LightingMode::kHybrid;
	lightingVisual.hybridWeight = 0.35f;
	const auto hybrid = MakeLightingConstants(true, true, lightingVisual);
	assert(hybrid.valid == 1 && hybrid.mode == 1 && hybrid.hybridWeight == 0.35f);
	assert(MakeLightingConstants(true, false, lightingVisual).preview == 0);
	assert(multiply.preview == 1 && multiply.directIntensity == 1.0f && multiply.shadowFloor == 0.0f);
	assert(multiply.nativeWrapWeight == 1.0f && multiply.nativeFresnelWeight == 1.0f && multiply.specularWeight == 1.0f);
	assert(multiply.forceFullyLit == 0 && multiply.shadowMapBypass == 0 && multiply.debugMode == 0);
	lightingVisual.directIntensity = 3.0f;
	lightingVisual.shadowFloor = -1.0f;
	lightingVisual.nativeWrapWeight = 0.4f;
	lightingVisual.nativeFresnelWeight = 0.2f;
	lightingVisual.specularWeight = 0.5f;
	lightingVisual.forceFullyLit = true;
	lightingVisual.shadowMapBypass = true;
	lightingVisual.lightingDebug = LightingDebugMode::kShadowMapVisibility;
	lightingVisual.litTint = { 0.5f, 1.0f, 0.0f };
	const auto tinted = MakeLightingConstants(true, true, lightingVisual);
	assert(std::abs(tinted.litTint[0] - 0.21404114f) < 0.000001f);
	assert(tinted.litTint[1] == 1.0f && tinted.litTint[2] == 0.0f);
	assert(MakeLightingConstants(true, false, lightingVisual).litTint[0] == 1.0f);
	lightingVisual.shadowTint[0] = std::numeric_limits<float>::quiet_NaN();
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);
	lightingVisual.shadowTint[0] = 1.0f;
	const auto refined = MakeLightingConstants(true, true, lightingVisual);
	assert(refined.directIntensity == 2.0f && refined.shadowFloor == 0.0f);
	assert(refined.nativeWrapWeight == 0.4f && refined.nativeFresnelWeight == 0.2f && refined.specularWeight == 0.5f);
	assert(refined.forceFullyLit == 1 && refined.shadowMapBypass == 1 && refined.debugMode == 3);
	const auto production = MakeLightingConstants(true, false, lightingVisual);
	assert(production.preview == 0 && production.mode == 0 && production.directIntensity == 1.0f);
	assert(production.forceFullyLit == 0 && production.shadowMapBypass == 0 && production.debugMode == 0);
	lightingVisual.directContrast = 8.0f;
	assert(MakeLightingConstants(true, true, lightingVisual).directContrast == 4.0f);
	assert(MakeLightingConstants(true, false, lightingVisual).directContrast == 1.0f);
	lightingVisual.directContrast = std::numeric_limits<float>::infinity();
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);
	lightingVisual.directContrast = 1.0f;
	lightingVisual.lightingDebug = LightingDebugMode::kRejectionReason;
	assert(MakeLightingConstants(true, true, lightingVisual).debugMode == 4);
	assert(MakeLightingConstants(true, false, lightingVisual).debugMode == 0);
	lightingVisual.specularWeight = std::numeric_limits<float>::quiet_NaN();
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);
	lightingVisual.specularWeight = 1.0f;
	lightingVisual.lightingDebug = static_cast<LightingDebugMode>(99);
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);
	lightingVisual.lightingDebug = LightingDebugMode::kOff;
	lightingVisual.hybridWeight = 2.0f;
	assert(MakeLightingConstants(true, true, lightingVisual).hybridWeight == 1.0f);
	lightingVisual.lightingMode = LightingMode::kReplace;
	assert(MakeLightingConstants(true, true, lightingVisual).mode == 2);
	lightingVisual.lightingMode = static_cast<LightingMode>(99);
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);
	lightingVisual.lightingMode = LightingMode::kHybrid;
	lightingVisual.hybridWeight = std::numeric_limits<float>::quiet_NaN();
	assert(MakeLightingConstants(true, true, lightingVisual).valid == 0);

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
	assert(IsValidSdfTextureFormat(11));
	assert(IsTextureFormatCompatible(TextureEncoding::kAngleThresholdCoverage, 11));
	assert(!IsTextureFormatCompatible(TextureEncoding::kAngleThresholdCoverage, 49));
	assert(IsTextureFormatCompatible(TextureEncoding::kDirectionalDistancePair, 49));
	assert(!IsValidSdfTextureFormat(28));
	assert(IsCoverageThresholdValid(0.5f));
	assert(!IsCoverageThresholdValid(-0.01f));
	assert(!IsCoverageThresholdValid(std::numeric_limits<float>::quiet_NaN()));

	const auto thresholdFront = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 1.0f, 1.0f }, 1.0f, 0.0f, 0.01f);
	const auto thresholdSide = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 1.0f, 1.0f }, 0.0f, 1.0f, 0.01f);
	const auto thresholdBack = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 1.0f, 1.0f }, -1.0f, 0.0f, 0.01f);
	const auto thresholdOutside = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 0.0f, 1.0f }, 1.0f, 0.0f, 0.01f);
	assert(thresholdFront.valid && thresholdFront.factor > 0.99f);
	assert(thresholdSide.valid && thresholdSide.factor < 0.01f);
	assert(thresholdBack.valid && thresholdBack.factor < 0.01f);
	assert(!thresholdOutside.valid);
	const auto customCoverageAccepted = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 0.35f, 1.0f }, 1.0f, 0.0f, 0.01f, 0.3f);
	const auto customCoverageRejected = EvaluateAngleThresholdCoverage({ 0.40f, 0.40f, 0.35f, 1.0f }, 1.0f, 0.0f, 0.01f, 0.4f);
	assert(customCoverageAccepted.valid && !customCoverageRejected.valid);
	assert(!EvaluateAngleThresholdCoverage({ 0.4f, 0.4f, 0.35f, 1.0f }, 1.0f, 0.0f, 0.01f,
		std::numeric_limits<float>::quiet_NaN())
			.valid);
	const auto thresholdLeft = EvaluateAngleThresholdCoverage({ 0.8f, 0.2f, 1.0f, 1.0f }, 0.70710678f, -0.70710678f, 0.001f);
	const auto thresholdRight = EvaluateAngleThresholdCoverage({ 0.8f, 0.2f, 1.0f, 1.0f }, 0.70710678f, 0.70710678f, 0.001f);
	assert(thresholdLeft.valid && thresholdRight.valid && thresholdLeft.factor > 0.99f && thresholdRight.factor < 0.01f);
	const auto legacyFrontLit = EvaluateAngleThresholdCoverage({ 0.30f, 0.30f, 1.0f, 1.0f }, 1.0f, 0.0f, 0.005f);
	const auto legacyBackDark = EvaluateAngleThresholdCoverage({ 0.99f, 0.99f, 1.0f, 1.0f }, -1.0f, 0.0f, 0.005f);
	const auto legacyCoverageVeto = EvaluateAngleThresholdCoverage({ 0.99f, 0.99f, 0.49f, 1.0f }, 1.0f, 0.0f, 0.005f);
	assert(legacyFrontLit.valid && legacyFrontLit.factor > 0.99f);
	assert(legacyBackDark.valid && legacyBackDark.factor < 0.01f);
	assert(!legacyCoverageVeto.valid);
	float previousLegacyFactor = 1.0f;
	for (const auto angle : { 0.0f, 20.0f, 40.0f, 50.0f, 60.0f, 80.0f }) {
		const auto radians = angle * 0.017453292519943295f;
		const auto result = EvaluateAngleThresholdCoverage(
			{ 0.35f, 0.35f, 1.0f, 1.0f }, std::cos(radians), std::sin(radians), 0.02f);
		assert(result.valid);
		assert(result.factor <= previousLegacyFactor + 0.001f);
		previousLegacyFactor = result.factor;
	}
	assert(!EvaluateAngleThresholdCoverage({ 0.4f, 0.4f, 1.0f, 1.0f }, 0.0f, 0.0f, 0.01f).valid);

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
	assert(IsAcceptableViewBasis(forward, right, Float3{ 0.0f, 0.0f, -1.0f }, -1.0f));
	assert(!IsAcceptableViewBasis(forward, right, Float3{ 0.0f, 0.0f, -1.0f }, 1.0f));
	assert(!IsAcceptableViewBasis(forward, right, up, -1.0f));  // A reflected skinned basis remains invalid.
	assert(!IsAcceptableViewBasis(forward, right, up, 0.0f));
	assert(!IsAcceptableViewBasis(forward, right, up, std::numeric_limits<float>::quiet_NaN()));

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
