#ifndef FO4_ENVIRONMENT_DEBUG_HLSLI
#define FO4_ENVIRONMENT_DEBUG_HLSLI

namespace VanillaPBR
{
	// Show the class sampled by Composite, not a semantic Eye identity.
	float3 EnvironmentClassDebug(float materialClass)
	{
		const float id = materialClass * 255.0;
		if (abs(id - 254.0) < 0.25)
			return float3(0, 1, 0);
		if (abs(id - 255.0) < 0.25)
			return 0.25.xxx;
		if (abs(id - 253.0) < 0.25)
			return float3(1, 1, 0);
		return float3(0, 0, 1);
	}

	// Branch selection only: a selected texture can still sample black or
	// carry zero final reflection weight.
	float3 EnvironmentSourceDebug(bool sampled, bool live)
	{
		if (!sampled)
			return 0.0;
		return live ? float3(0, 0, 1) : float3(0, 1, 0);
	}
}

#endif
