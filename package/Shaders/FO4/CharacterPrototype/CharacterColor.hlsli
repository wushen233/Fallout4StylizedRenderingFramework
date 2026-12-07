#ifndef FO4_CHARACTER_PROTOTYPE_COLOR
#define FO4_CHARACTER_PROTOTYPE_COLOR

float3 CharacterMaterialColor(float3 nativeColor, float brightness, float saturation)
{
	if ((brightness == 1.0 && saturation == 1.0) || !isfinite(brightness) ||
		!isfinite(saturation) || brightness < 0.0 || saturation < 0.0 || saturation > 1.0)
		return nativeColor;
	const float3 scaled = nativeColor * brightness;
	return lerp(dot(scaled, float3(0.2126, 0.7152, 0.0722)), scaled, saturation);
}

float3 CharacterHairMaterialColor(float3 nativeColor, float brightness, float saturation, float3 tint)
{
	if ((brightness == 1.0 && saturation == 1.0 && all(tint == 1.0)) ||
		!(brightness >= 0.0 && brightness <= 2.0 && saturation >= 0.0 && saturation <= 1.0) ||
		!all(isfinite(nativeColor)) || any(nativeColor < 0.0) || !all(tint >= 0.0 && tint <= 1.0))
		return nativeColor;
	const float3 color = CharacterMaterialColor(nativeColor, brightness, saturation) * tint;
	return all(isfinite(color)) ? color : nativeColor;
}

float3 CharacterEyeMaterialColor(float3 nativeColor, uint abi, float brightness, float saturation, float3 tint)
{
	if (abi != 0x454D4331)
		return nativeColor;
	return CharacterHairMaterialColor(nativeColor, brightness, saturation, tint);
}

float3 CharacterLightingColor(float3 nativeLobe, float3 darkTint, float3 lightTint,
	float chromaticWeight, float scalarResponse)
{
	if (scalarResponse == 1.0 && all(darkTint == 1.0) && all(lightTint == 1.0))
		return nativeLobe;
	return nativeLobe * lerp(darkTint, lightTint, chromaticWeight) * scalarResponse;
}

float3 CharacterEncodeLutCoordinate(float3 linearColor)
{
	const float3 c = saturate(linearColor);
	return lerp(1.055 * pow(c, 1.0 / 2.4) - 0.055, 12.92 * c, c <= 0.0031308);
}

float3 CharacterMaterialShadowColor(float3 nativeColor, bool enabled, float weight,
	Texture2D<float4> lut, SamplerState linearClamp)
{
	if (!enabled || !isfinite(weight) || weight <= 0.0 || !all(isfinite(nativeColor)))
		return nativeColor;
	const float3 encoded = CharacterEncodeLutCoordinate(nativeColor);
	const float z = encoded.b * 31.0;
	const float slice = floor(z);
	const float2 uv = (float2(slice * 32.0, 0.0) + encoded.rg * 31.0 + 0.5) / float2(1024.0, 32.0);
	const float3 low = lut.SampleLevel(linearClamp, uv, 0).rgb;
	const float3 high = lut.SampleLevel(linearClamp, uv + float2((slice < 31.0 ? 32.0 : 0.0) / 1024.0, 0.0), 0).rgb;
	return lerp(nativeColor, lerp(low, high, z - slice), saturate(weight));
}

#endif
