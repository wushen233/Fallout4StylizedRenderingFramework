#pragma once

#include <string_view>

namespace cs::engine::face_transport
{
	enum class FaceReceiverFamily
	{
		kUnsupported,
		kDirectionalMain,
		kIndependentCascade,
		kAmbientDiffuse
	};

	constexpr FaceReceiverFamily ClassifyFaceReceiver(bool a_directional, bool a_shadowOnly,
		bool a_pureCascadeFamily, bool a_ambientFamily, bool a_ambientDefine, bool a_blendSplit) noexcept
	{
		if (a_ambientFamily)
			return !a_directional && !a_shadowOnly && !a_blendSplit ? FaceReceiverFamily::kAmbientDiffuse : FaceReceiverFamily::kUnsupported;
		if (!a_directional)
			return FaceReceiverFamily::kUnsupported;
		if (a_shadowOnly)
			return a_pureCascadeFamily && !a_ambientDefine && !a_blendSplit ? FaceReceiverFamily::kIndependentCascade : FaceReceiverFamily::kUnsupported;
		return !a_pureCascadeFamily ? FaceReceiverFamily::kDirectionalMain : FaceReceiverFamily::kUnsupported;
	}

	// Match the HLSL b8/t68 declarations in both graphics stages. Terrain
	// replay owns b8 separately, even if a define happens to have value zero.
	template <class Defines>
	bool HasFaceSdfProfileInputs(const Defines& a_defines)
	{
		const auto has = [&](std::string_view a_name) {
			const auto it = a_defines.find(a_name);
			return it != a_defines.end() && it->second != "0";
		};
		return has("FACE_SDF") && has("FACE") && has("SKINNED") && !has("BLEND") && !has("LANDSCAPE") &&
		       !has("TESSELLATE_DISP_HEIGHT") && !a_defines.contains("FO4_TERRAIN_BLENDING");
	}
}
