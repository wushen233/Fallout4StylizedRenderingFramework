#pragma once

#include <string_view>

namespace cs::engine::face_transport
{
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
