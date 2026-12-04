"""Build the replay-only Native, Neutral, soft and hard class-5 DFLight shaders."""
import argparse
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--fxc", required=True)
parser.add_argument("--shader-stage", type=Path, required=True)
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()

shaders = Path(__file__).resolve().parents[2] / "package/Shaders"
source = (shaders / "DFLight.hlsl").read_text()
core = (shaders / "FO4/CharacterPrototype/Direct.hlsli").read_text()
defines = Path(__file__).with_name("v4-13-directional-defines.hlsli").read_text()
start = source.index("#\t\tdefine FO4_DS2_SHADOW_RAW_TAP")
end = source.index("output.diffuse += float4(finalDiffuse * shadow", start)
original = ("FO4_FACE_SDF_DIRECT_DIFFUSE(LightColor_row0.xyz, brdfShadowMix, "
            "input.position.xyz, depth, LightVector.xyz, isMaterial1, NdotL_raw >= 0.0)")
assert source[start:end].count(original) == 3
replacement = (
    "V26SkinDiffuse(" + original + ", "
    "abs(g_tGbufferMaterial.Load(int3(int2(input.position.xy), 0)).w * 255.0 - 5.0) < 0.25 "
    "&& depth > 0.01 && depth < 1.0 && !faceSdfPixel.applied && !isMaterial1, "
    "normalView, LightVector.xyz, LightColor_row0.xyz, NdotL_pos, brdfShadowMix)"
)
model = """
float3 V26SkinDiffuse(float3 nativeDirect, bool eligible, float3 normalVS, float3 toSunVS,
    float3 radiance, float nDotL, float nativeDiffuseWeight)
{
    if (!eligible || !isfinite(nDotL) || !isfinite(nativeDiffuseWeight) ||
        !all(isfinite(nativeDirect)) || !all(isfinite(radiance)) || nDotL <= 0.001)
        return nativeDirect;
#if V26_MODE == 1
    return CharacterPrototypeSelectDirect(nativeDirect, 1u, eligible,
        normalVS, toSunVS, radiance, nativeDiffuseWeight / nDotL, 1.0);
#else
    const float geometryWeight = max(0.0, nativeDiffuseWeight) / max(0.025, nDotL);
#if V26_MODE == 2
    const float ramp = smoothstep(0.20, 0.60, nDotL);
    const float intensity = 1.0;
    const float floor = 0.10;
    const float3 shadowTint = float3(0.86, 0.59, 0.75);
    const float3 lightTint = float3(1.0, 0.93, 0.83);
#else
    const float ramp = smoothstep(0.49, 0.51, nDotL);
    const float intensity = 1.35;
    const float floor = 0.05;
    const float3 shadowTint = float3(0.54, 0.30, 0.63);
    const float3 lightTint = float3(1.0, 0.81, 0.58);
#endif
    const float3 stylized = radiance * (geometryWeight * intensity * lerp(floor, 1.0, ramp))
        * lerp(shadowTint, lightTint, ramp);
    if (!all(isfinite(stylized)))
        return nativeDirect;
    return lerp(nativeDirect, stylized, smoothstep(0.001, 0.05, nDotL));
#endif
}
"""
modified = source[:start] + source[start:end].replace(original, replacement) + source[end:]
args.output.mkdir(parents=True, exist_ok=True)
for mode, name in enumerate(("native", "neutral", "soft", "hard")):
    path = args.output / f"{name}.hlsl"
    body = source if mode == 0 else f"#define V26_MODE {mode}\n{core}\n{model}\n{modified}"
    path.write_text(f"{defines}\n{body}", encoding="utf-8")
    subprocess.run([args.fxc, "/nologo", "/T", "ps_5_0", "/E", "main", "/Od",
                    "/I", str(shaders), "/I", str(args.shader_stage),
                    "/Fo", str(path.with_suffix(".cso")), str(path)], check=True)
