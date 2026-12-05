#ifndef FO4_SSGI_CONSUMER
#define FO4_SSGI_CONSUMER

#include "Common/Color.hlsli"
#include "Common/Shading.hlsli"
#include "Common/Spherical Harmonics/SphericalHarmonics.hlsli"
#include "FO4/AmbientConsumer.hlsli"
#include "FO4/FO4ShaderData.hlsli"
#include "FO4/FaceSDF/StylizedAmbient.hlsli"
#include "FO4/ScreenSpaceGI/Contracts.hlsli"
#ifdef F4SRF_SKIN_COMPOSITE_AMBIENT
#	include "FO4/CharacterPrototype/SkinAmbient.hlsli"
#	include "FO4/CharacterPrototype/CharacterColor.hlsli"
#	include "FO4/LinearSampler.hlsli"
#endif

namespace ScreenSpaceGI
{
	Texture2D<float> OcclusionTexture : register(t26);
	Texture2D<float4> BounceLumaTexture : register(t27);
	Texture2D<float2> BounceChromaTexture : register(t28);
	Texture2D<float4> NormalTexture : register(t29);
	Texture2D<float4> SpecularTexture : register(t38);

	// FO4: the unoccluded fraction alone, without the vertex AO division.
	float Visibility(float2 screenPosition)
	{
		[branch] if (!Enabled) return 1.0;
		return 1 - OcclusionTexture.Load(int3(int2(screenPosition), 0));
	}

	// Upstream d330bf12d DeferredCompositeCS.hlsl:46-56,123-180.
	float3 ComposeDiffuse(float2 screenPosition, float3 viewPosition, float3x3 viewToWorld,
		float3 albedo, float3 diffuseColor, float vertexAOStore, FaceSdfAmbientResponse response
#ifdef F4SRF_SKIN_COMPOSITE_AMBIENT
		,
		float4 skinAmbient, float hairLutStrength
#endif
	)
	{
		[branch] if (!Enabled) return diffuseColor;
		int3 texel = int3(int2(screenPosition), 0);
		float3 normalVS = GBuffer::DecodeNormal(NormalTexture.Load(texel).xy);
		float3 normalWS = normalize(mul(viewToWorld, normalVS));
		float ssgiAo = 1 - OcclusionTexture.Load(texel);
		// FO4: the native emissive attachment alpha supplies upstream Masks2.x.
		float vertexAO = 1.0 - vertexAOStore;
		ssgiAo = saturate(ssgiAo / max(vertexAO, EPSILON_DIVISION));
		float4 ssgiIlYSh = BounceLumaTexture.Load(texel);
		float ssgiIlY = SphericalHarmonics::SHHallucinateZH3Irradiance(ssgiIlYSh, normalWS);
		float2 ssgiIlCoCg = BounceChromaTexture.Load(texel);
		float3 ssgiIl = max(0, Color::YCoCgToRGB(float3(ssgiIlY, ssgiIlCoCg)));
		// FO4: native HDR/albedo are linear; convert once at the upstream colour boundary.
		float3 linAlbedo = albedo;
		float3 multiBounceSSGIAo = MultiBounceAO(linAlbedo, ssgiAo);
		// FO4: native diffuse folds in powered DALC without an upstream Masks.z channel.
		float3 dalcReference, lowDirectionalReference, nativeIrradiance, dalcIrradiance, lowDirectionalIrradiance, probeScale;
		float3 directionalAmbientColor = FO4Ambient::DiffuseAlbedo(viewPosition, normalWS, albedo, vertexAO, dalcReference, lowDirectionalReference,
			nativeIrradiance, dalcIrradiance, lowDirectionalIrradiance, probeScale);
		float maxScale = 1.0;
		if (directionalAmbientColor.x > 0.0)
			maxScale = min(maxScale, diffuseColor.x / directionalAmbientColor.x);
		if (directionalAmbientColor.y > 0.0)
			maxScale = min(maxScale, diffuseColor.y / directionalAmbientColor.y);
		if (directionalAmbientColor.z > 0.0)
			maxScale = min(maxScale, diffuseColor.z / directionalAmbientColor.z);
		directionalAmbientColor *= maxScale;
		diffuseColor = max(0.0, diffuseColor - directionalAmbientColor);
		diffuseColor *= sqrt(multiBounceSSGIAo);
		float3 addback = FaceSdfAmbientAddback(directionalAmbientColor, dalcReference * maxScale, lowDirectionalReference * maxScale, response,
			albedo, probeScale, maxScale, nativeIrradiance, dalcIrradiance, lowDirectionalIrradiance);
#ifdef F4SRF_SKIN_COMPOSITE_AMBIENT
		[branch] if (!response.accepted && hairLutStrength > 0.0 && maxScale > 0.0 &&
					 all(isfinite(albedo)) && all(albedo >= 0.0) && all(albedo <= 1.0) && any(directionalAmbientColor > 0.0))
		{
			const float3 transformed = CharacterMaterialShadowColor(albedo, true, 1.0, HairAmbientLut, LinearSampler);
			if (any(transformed != albedo)) {
				float3 lutDalc, lutLow, lutNative, lutDalcIrradiance, lutLowIrradiance, lutProbeScale;
				const float3 lutAmbient = FO4Ambient::DiffuseAlbedo(viewPosition, normalWS, transformed, vertexAO,
					lutDalc, lutLow, lutNative, lutDalcIrradiance, lutLowIrradiance, lutProbeScale);
				const float3 candidate = lutAmbient * maxScale;
				if (all(isfinite(candidate)) && all(candidate >= 0.0))
					addback = lerp(addback, candidate, hairLutStrength);
			}
		}
		addback = CharacterSkinAmbientAddback(addback, skinAmbient.w >= 0.0, response.accepted, skinAmbient.w, skinAmbient.xyz);
#endif
		diffuseColor += addback * multiBounceSSGIAo;
		diffuseColor += ssgiIl * linAlbedo;
		return diffuseColor;
	}

	float3 ComposeDiffuse(float2 screenPosition, float3 viewPosition, float3x3 viewToWorld,
		float3 albedo, float3 diffuseColor, float vertexAOStore)
	{
		const FaceSdfAmbientResponse nativeResponse = { false, 1.0, 1.0, 1.0, 1.0 };
		return ComposeDiffuse(screenPosition, viewPosition, viewToWorld, albedo, diffuseColor, vertexAOStore, nativeResponse
#ifdef F4SRF_SKIN_COMPOSITE_AMBIENT
			,
			float4(1.0, 1.0, 1.0, -1.0), 0.0
#endif
		);
	}

	// Upstream d330bf12d DeferredCompositeCS.hlsl:58-76,273-289.
	float3 ComposeSpecular(float2 screenPosition, float3x3 viewToWorld,
		float3 viewVS, float3 irradiance, float glossiness, float vertexAOStore)
	{
		[branch] if (!Enabled) return irradiance;
		int3 texel = int3(int2(screenPosition), 0);
		float3 normalVS = GBuffer::DecodeNormal(NormalTexture.Load(texel).xy);
		float3 normalWS = normalize(mul(viewToWorld, normalVS));
		float3 viewWS = normalize(mul(viewToWorld, viewVS));
		float roughness = 1.0 - glossiness;
		sh2 lobe = SphericalHarmonics::FauxSpecularLobe(normalWS, viewWS, roughness);
		float ao = saturate((1.0 - OcclusionTexture.Load(texel)) / max(1.0 - vertexAOStore, EPSILON_DIVISION));
		ao = SpecularOcclusion(saturate(dot(normalWS, viewWS)), roughness * roughness, ao);
		float ilY = SphericalHarmonics::FuncProductIntegral(BounceLumaTexture.Load(texel), lobe);
		float2 ilCoCg = BounceChromaTexture.Load(texel);
		float3 il = max(0, Color::YCoCgToRGB(float3(ilY, ilCoCg / Math::PI)));
		float4 hq = SpecularTexture.Load(texel);
		ao *= 1.0 - hq.a;
		il += hq.rgb;
		irradiance *= ao;
		il = Color::RGBToYCoCg(il);
		if (il.x > 0.0)
			il = max(0, Color::YCoCgToRGB(float3(il.x, lerp(il.yz, Color::RGBToYCoCg(irradiance).yz, 0.5))));
		else
			il = 0;
		return irradiance + il;
	}
}
#endif
