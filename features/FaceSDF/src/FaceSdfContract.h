#pragma once

#include <cstddef>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "Render/PrepassTechnique.h"

namespace cs::features::face_sdf
{
	using Float2 = std::array<float, 2>;
	using Float3 = std::array<float, 3>;
	using Float4 = std::array<float, 4>;

	enum class TextureEncoding : std::uint32_t
	{
		kDirectionalDistancePair = 0,
		kAngleThresholdCoverage = 1
	};
	struct SdfEvaluation
	{
		float factor = 1.0f;
		bool valid = false;
	};

	enum class LightingMode : std::uint32_t
	{
		kMultiply = 0,
		kHybrid = 1,
		kReplace = 2
	};

	enum class LightingDebugMode : std::uint32_t
	{
		kOff = 0,
		kConsumerValidity = 1,
		kAppliedFactor = 2,
		kShadowMapVisibility = 3,
		kRejectionReason = 4
	};

	// Session-wide calibration relative to each immutable authored profile.
	// Do not rotate the basis or the actual directional light vector.
	struct VisualCalibration
	{
		float strengthScale = 1.0f;
		float softnessScale = 1.0f;
		float thresholdBiasDegrees = 0.0f;
		bool swapSides = false;
		LightingMode lightingMode = LightingMode::kMultiply;
		float hybridWeight = 0.8f;
		float directContrast = 1.0f;
		std::array<float, 3> litTint{ 1, 1, 1 };
		std::array<float, 3> shadowTint{ 1, 1, 1 };
		float directIntensity = 1.0f;
		float shadowFloor = 0.0f;
		float nativeWrapWeight = 1.0f;
		float nativeFresnelWeight = 1.0f;
		float specularWeight = 1.0f;
		bool forceFullyLit = false;
		bool shadowMapBypass = false;
		bool independentCascadeBypass = false;
		std::array<float, 4> ambientResponse{ 1, 1, 1, 1 };
		LightingDebugMode lightingDebug = LightingDebugMode::kOff;
	};

	template <std::size_t N>
	std::array<float, N> CalibrateDrawConstants(const std::array<float, N>& a_base, const VisualCalibration& a_calibration) noexcept
	{
		static_assert(N >= 24);
		if (!std::isfinite(a_calibration.strengthScale) || !std::isfinite(a_calibration.softnessScale) ||
			!std::isfinite(a_calibration.thresholdBiasDegrees))
			return a_base;
		auto result = a_base;
		if (a_calibration.softnessScale != 1.0f)
			result[17] = std::clamp(a_base[17] * std::clamp(a_calibration.softnessScale, 0.25f, 4.0f), 0.00101f, 0.25f);
		result[18] = std::clamp(a_base[18] * std::clamp(a_calibration.strengthScale, 0.0f, 2.0f), 0.0f, 1.0f);
		if (a_base[19] >= 0.5f)
			result[21] = std::clamp(a_base[21] + std::clamp(a_calibration.thresholdBiasDegrees, -45.0f, 45.0f) / 180.0f, -0.25f, 0.25f);
		result[22] = a_calibration.swapSides ? 1.0f : 0.0f;
		return result;
	}

	// b8 is 64-byte aligned by the engine buffer helper. HLSL uses the first
	// 96 bytes; padding is deterministic for the upload cache.
	struct alignas(16) LightingConstants
	{
		std::uint32_t valid = 0;
		std::uint32_t mode = 0;
		float hybridWeight = 0.0f;
		std::uint32_t preview = 0;
		float directIntensity = 1.0f;
		float shadowFloor = 0.0f;
		float nativeWrapWeight = 1.0f;
		float nativeFresnelWeight = 1.0f;
		float specularWeight = 1.0f;
		std::uint32_t forceFullyLit = 0;
		std::uint32_t shadowMapBypass = 0;
		std::uint32_t debugMode = 0;
		float directContrast = 1.0f;
		std::uint32_t padding[3]{};
		std::array<float, 4> litTint{ 1, 1, 1, 0 };
		std::array<float, 4> shadowTint{ 1, 1, 1, 0 };
		std::uint32_t tailPadding[8]{};

		bool operator==(const LightingConstants&) const = default;
	};
	static_assert(sizeof(LightingConstants) == 128);
	static_assert(offsetof(LightingConstants, preview) == 12);
	static_assert(offsetof(LightingConstants, directIntensity) == 16);
	static_assert(offsetof(LightingConstants, specularWeight) == 32);
	static_assert(offsetof(LightingConstants, debugMode) == 44);
	static_assert(offsetof(LightingConstants, directContrast) == 48);

	static_assert(offsetof(LightingConstants, litTint) == 64);
	static_assert(offsetof(LightingConstants, shadowTint) == 80);

	inline LightingConstants MakeLightingConstants(bool a_valid, bool a_preview, const VisualCalibration& a_visual) noexcept
	{
		if (!a_valid)
			return {};
		LightingConstants result{ .valid = 1 };
		// Production remains Multiply; non-default modes require opt-in preview.
		if (!a_preview)
			return result;
		const auto mode = static_cast<std::uint32_t>(a_visual.lightingMode);
		if (mode > static_cast<std::uint32_t>(LightingMode::kReplace) || !std::isfinite(a_visual.hybridWeight))
			return {};
		const auto debugMode = static_cast<std::uint32_t>(a_visual.lightingDebug);
		if (debugMode > static_cast<std::uint32_t>(LightingDebugMode::kRejectionReason) ||
			!std::isfinite(a_visual.directIntensity) || !std::isfinite(a_visual.directContrast) || !std::isfinite(a_visual.shadowFloor) ||
			!std::isfinite(a_visual.nativeWrapWeight) || !std::isfinite(a_visual.nativeFresnelWeight) ||
			!std::isfinite(a_visual.specularWeight))
			return {};
		const auto linearize = [](float a_channel) noexcept {
			const float s = std::clamp(a_channel, 0.0f, 1.0f);
			return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
		};
		for (std::size_t i = 0; i < 3; ++i) {
			if (!std::isfinite(a_visual.litTint[i]) || !std::isfinite(a_visual.shadowTint[i]))
				return {};
			result.litTint[i] = linearize(a_visual.litTint[i]);
			result.shadowTint[i] = linearize(a_visual.shadowTint[i]);
		}
		result.mode = mode;
		result.preview = 1;
		result.directContrast = std::clamp(a_visual.directContrast, 1.0f, 4.0f);
		result.directIntensity = std::clamp(a_visual.directIntensity, 0.0f, 2.0f);
		result.shadowFloor = std::clamp(a_visual.shadowFloor, 0.0f, 1.0f);
		result.nativeWrapWeight = std::clamp(a_visual.nativeWrapWeight, 0.0f, 1.0f);
		result.nativeFresnelWeight = std::clamp(a_visual.nativeFresnelWeight, 0.0f, 1.0f);
		result.specularWeight = std::clamp(a_visual.specularWeight, 0.0f, 2.0f);
		result.forceFullyLit = a_visual.forceFullyLit ? 1u : 0u;
		result.shadowMapBypass = a_visual.shadowMapBypass ? 1u : 0u;
		result.debugMode = debugMode;
		if (a_visual.lightingMode == LightingMode::kHybrid)
			result.hybridWeight = std::clamp(a_visual.hybridWeight, 0.0f, 1.0f);
		return result;
	}

	struct EligibilityFacts
	{
		bool featureEnabled = false;
		bool explicitProfileMatched = false;
		bool faceDescriptor = false;
		bool skinTintDescriptor = false;
		bool opaquePass = false;
		bool immediateDraw = false;
		bool actorOwnershipResolved = false;
		bool sdfResourceReady = false;
		bool sharedTargetReady = false;
	};

	constexpr bool IsEligible(const EligibilityFacts& a_facts) noexcept
	{
		return a_facts.featureEnabled && a_facts.explicitProfileMatched &&
		       a_facts.faceDescriptor && !a_facts.skinTintDescriptor && a_facts.opaquePass &&
		       a_facts.immediateDraw && a_facts.actorOwnershipResolved &&
		       a_facts.sdfResourceReady && a_facts.sharedTargetReady;
	}

	constexpr bool IsFacePassDescriptorCompatible(std::uint32_t a_descriptor, bool a_faceMaterial) noexcept
	{
		using namespace cs::engine::prepass_technique;
		constexpr std::uint32_t required = kFace | kSkinned | kTexture | kNormals | kBinormalTangent;
		constexpr std::uint32_t forbidden = kSkinTint | kBlend | kAlphaTest | kLandscape | kGrass | kLodLandscape |
		                                    kLodObjectInstanced | kInstanced | kCombined | kTessellateDispHeight |
		                                    kTessellateDispNormals | kDismemberment | kDismembermentMeatCuff |
		                                    kPipboyScreen | kMenuScreen;
		return a_faceMaterial && (a_descriptor & required) == required && (a_descriptor & forbidden) == 0;
	}

	inline bool IsFinite(const Float3& a_value) noexcept
	{
		return std::ranges::all_of(a_value, [](float a_component) { return std::isfinite(a_component); });
	}

	inline float Dot(const Float3& a_lhs, const Float3& a_rhs) noexcept
	{
		return a_lhs[0] * a_rhs[0] + a_lhs[1] * a_rhs[1] + a_lhs[2] * a_rhs[2];
	}

	inline Float3 Cross(const Float3& a_lhs, const Float3& a_rhs) noexcept
	{
		return {
			a_lhs[1] * a_rhs[2] - a_lhs[2] * a_rhs[1],
			a_lhs[2] * a_rhs[0] - a_lhs[0] * a_rhs[2],
			a_lhs[0] * a_rhs[1] - a_lhs[1] * a_rhs[0]
		};
	}

	inline bool IsValidBasis(
		const Float3& a_forward,
		const Float3& a_right,
		const Float3& a_up,
		float a_tolerance = 0.01f) noexcept
	{
		if (!IsFinite(a_forward) || !IsFinite(a_right) || !IsFinite(a_up))
			return false;
		constexpr float kUnitTolerance = 0.02f;
		const auto unitLength = [](const Float3& a_axis) {
			return std::abs(Dot(a_axis, a_axis) - 1.0f) <= kUnitTolerance;
		};
		if (!unitLength(a_forward) || !unitLength(a_right) || !unitLength(a_up))
			return false;
		if (std::abs(Dot(a_forward, a_right)) > a_tolerance ||
			std::abs(Dot(a_forward, a_up)) > a_tolerance ||
			std::abs(Dot(a_right, a_up)) > a_tolerance)
			return false;
		const auto handedness = Dot(Cross(a_right, a_forward), a_up);
		return std::isfinite(handedness) && handedness >= 1.0f - a_tolerance;
	}

	inline bool IsAcceptableViewBasis(
		const Float3& a_forward,
		const Float3& a_right,
		const Float3& a_up,
		float a_viewDeterminant) noexcept
	{
		if (!IsFinite(a_forward) || !IsFinite(a_right) || !IsFinite(a_up) || !std::isfinite(a_viewDeterminant) ||
			std::abs(a_viewDeterminant) < 1.0e-4f)
			return false;
		const auto f = std::sqrt(Dot(a_forward, a_forward));
		const auto r = std::sqrt(Dot(a_right, a_right));
		const auto u = std::sqrt(Dot(a_up, a_up));
		const auto minimum = std::min({ f, r, u });
		const auto maximum = std::max({ f, r, u });
		if (!std::isfinite(minimum) || minimum < 1.0e-4f || maximum / minimum > 1.05f)
			return false;
		if (std::abs(Dot(a_forward, a_right) / (f * r)) > 0.1f ||
			std::abs(Dot(a_forward, a_up) / (f * u)) > 0.1f ||
			std::abs(Dot(a_right, a_up) / (r * u)) > 0.1f)
			return false;
		const auto viewParity = a_viewDeterminant < 0.0f ? -1.0f : 1.0f;
		const auto handedness = Dot(Cross(a_right, a_forward), a_up) / (r * f * u) * viewParity;
		return std::isfinite(handedness) && handedness >= 0.75f;
	}

	inline bool IsAcceptableDrawBasis(const Float3& a_forward, const Float3& a_right, const Float3& a_up) noexcept
	{
		return IsAcceptableViewBasis(a_forward, a_right, a_up, 1.0f);
	}

	inline bool IsValidSdfTextureFormat(unsigned int a_dxgiFormat) noexcept
	{
		// R8G8_UNORM, R16G16_FLOAT, and R16G16B16A16_UNORM. None is sRGB.
		return a_dxgiFormat == 49u || a_dxgiFormat == 34u || a_dxgiFormat == 11u;
	}

	inline bool IsTextureFormatCompatible(TextureEncoding a_encoding, unsigned int a_dxgiFormat) noexcept
	{
		return a_encoding == TextureEncoding::kAngleThresholdCoverage ? a_dxgiFormat == 11u :
		                                                                a_encoding == TextureEncoding::kDirectionalDistancePair && (a_dxgiFormat == 49u || a_dxgiFormat == 34u);
	}

	inline bool IsCoverageThresholdValid(float a_value) noexcept
	{
		return std::isfinite(a_value) && a_value >= 0.0f && a_value <= 1.0f;
	}

	inline float Smoothstep(float a_edge0, float a_edge1, float a_value) noexcept
	{
		const auto t = std::clamp((a_value - a_edge0) / (a_edge1 - a_edge0), 0.0f, 1.0f);
		return t * t * (3.0f - 2.0f * t);
	}

	inline SdfEvaluation EvaluateDirectionalSdf(Float2 a_rg, float a_lightForward, float a_lightRight, float a_softness) noexcept
	{
		if (!std::isfinite(a_rg[0]) || !std::isfinite(a_rg[1]) ||
			!std::isfinite(a_lightForward) || !std::isfinite(a_lightRight) ||
			!std::isfinite(a_softness) || a_softness <= 0.0f || a_softness > 0.25f || a_lightForward <= 0.05f)
			return {};
		const auto projectedLengthSq = a_lightForward * a_lightForward + a_lightRight * a_lightRight;
		if (!std::isfinite(projectedLengthSq) || projectedLengthSq < 0.0025f)
			return {};
		const auto projectedLength = std::sqrt(projectedLengthSq);
		const auto side = a_lightRight / projectedLength;
		const auto rightWeight = std::clamp(0.5f + 0.5f * side, 0.0f, 1.0f);
		const auto distance = a_rg[1] + (a_rg[0] - a_rg[1]) * rightWeight;
		constexpr float kHalfPi = 1.5707963267948966f;
		const auto angle = std::atan2(std::abs(a_lightRight), a_lightForward);
		const auto threshold = 0.5f + 0.25f * std::clamp(angle / kHalfPi, 0.0f, 1.0f);
		return { .factor = Smoothstep(threshold - a_softness, threshold + a_softness, distance), .valid = true };
	}

	inline SdfEvaluation EvaluateAngleThresholdCoverage(
		Float4 a_rgba, float a_lightForward, float a_lightRight, float a_softness, float a_coverageThreshold = 0.5f,
		float a_angleBias = 0.0f) noexcept
	{
		if (!std::ranges::all_of(a_rgba, [](float a_value) { return std::isfinite(a_value); }) ||
			!std::isfinite(a_lightForward) || !std::isfinite(a_lightRight) ||
			!std::isfinite(a_softness) || !IsCoverageThresholdValid(a_coverageThreshold) || !std::isfinite(a_angleBias) ||
			a_softness < 0.0f || a_softness > 0.25f || a_angleBias < -0.25f || a_angleBias > 0.25f ||
			a_rgba[2] < a_coverageThreshold)
			return {};
		const auto projectedLengthSq = a_lightForward * a_lightForward + a_lightRight * a_lightRight;
		if (!std::isfinite(projectedLengthSq) || projectedLengthSq < 0.0025f)
			return {};
		constexpr float kPi = 3.1415926535897932f;
		const auto azimuth = std::atan2(std::abs(a_lightRight), a_lightForward) / kPi;
		const auto threshold = std::clamp((a_lightRight < 0.0f ? a_rgba[0] : a_rgba[1]) + a_angleBias, 0.0f, 1.0f);
		const auto delta = threshold - azimuth;
		const auto factor = a_softness > 0.0f ? Smoothstep(-a_softness, a_softness, delta) : (delta >= 0.0f ? 1.0f : 0.0f);
		return { .factor = factor, .valid = std::isfinite(factor) };
	}

	inline bool MatchesDirectionalLight(
		const Float3& a_publishedWorldDirection,
		const Float3& a_consumerViewDirection,
		const std::array<Float3, 3>& a_worldToViewRows,
		float a_minDot = 0.999f) noexcept
	{
		if (!IsFinite(a_publishedWorldDirection) || !IsFinite(a_consumerViewDirection) ||
			!IsFinite(a_worldToViewRows[0]) || !IsFinite(a_worldToViewRows[1]) || !IsFinite(a_worldToViewRows[2]) ||
			!std::isfinite(a_minDot) || a_minDot < -1.0f || a_minDot > 1.0f)
			return false;
		const auto lengthSq = Dot(a_publishedWorldDirection, a_publishedWorldDirection);
		const auto consumerLengthSq = Dot(a_consumerViewDirection, a_consumerViewDirection);
		if (lengthSq < 1.0e-8f || consumerLengthSq < 1.0e-8f)
			return false;
		const Float3 worldDirection{
			a_publishedWorldDirection[0] / std::sqrt(lengthSq),
			a_publishedWorldDirection[1] / std::sqrt(lengthSq),
			a_publishedWorldDirection[2] / std::sqrt(lengthSq)
		};
		const Float3 viewDirection{
			a_consumerViewDirection[0] / std::sqrt(consumerLengthSq),
			a_consumerViewDirection[1] / std::sqrt(consumerLengthSq),
			a_consumerViewDirection[2] / std::sqrt(consumerLengthSq)
		};
		Float3 transformed{
			Dot(a_worldToViewRows[0], worldDirection),
			Dot(a_worldToViewRows[1], worldDirection),
			Dot(a_worldToViewRows[2], worldDirection)
		};
		const auto transformedLengthSq = Dot(transformed, transformed);
		if (!std::isfinite(transformedLengthSq) || transformedLengthSq < 1.0e-8f)
			return false;
		for (auto& value : transformed)
			value /= std::sqrt(transformedLengthSq);
		return Dot(transformed, viewDirection) >= a_minDot;
	}
}
