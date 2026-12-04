from pathlib import Path
import argparse
import subprocess

parser = argparse.ArgumentParser(description="Compile three V4-13 replay-only DFLight variants.")
parser.add_argument("--fxc", required=True)
parser.add_argument("--shader-stage", type=Path, required=True, help="Staged Shader root containing shared includes")
parser.add_argument("--output", type=Path, required=True)
args = parser.parse_args()
root = Path(__file__).resolve().parents[2]
shaders = root / "package/Shaders"
source = (shaders / "DFLight.hlsl").read_text()
core = (shaders / "FO4/CharacterPrototype/Direct.hlsli").read_text()
defines = (Path(__file__).parent / "v4-13-directional-defines.hlsli").read_text()
start = source.index("#\t\tdefine FO4_DS2_SHADOW_RAW_TAP")
end = source.index("output.diffuse += float4(finalDiffuse * shadow", start)
needle = ("FO4_FACE_SDF_DIRECT_DIFFUSE(LightColor_row0.xyz, brdfShadowMix, "
          "input.position.xyz, depth, LightVector.xyz, isMaterial1, NdotL_raw >= 0.0)")
assert needle in source[start:end]
# The rectangle is a replay probe only, with no runtime ownership semantics.
replacement = (
    "((all(input.position.xy >= float2(0,0)) && all(input.position.xy < float2(24,24)) "
    "&& !faceSdfPixel.applied && !isMaterial1 && NdotL_pos > 0.001) ? "
    "CharacterPrototypeSelectDirect(LightColor_row0.xyz * brdfShadowMix, V4_MODE, true, "
    "normalView, LightVector.xyz, LightColor_row0.xyz, brdfShadowMix / NdotL_pos, 1.0) : "
    + needle + ")"
)
modified = source[:start] + source[start:end].replace(needle, replacement) + source[end:]
args.output.mkdir(parents=True, exist_ok=True)
for mode in range(3):
    dest = args.output / f"probe-{mode}.hlsl"
    body = source if mode == 0 else f"#define V4_MODE {mode}\n{core}\n{modified}"
    dest.write_text(f"{defines}\n{body}", encoding="utf-8")
    subprocess.run([args.fxc, "/nologo", "/T", "ps_5_0", "/E", "main", "/Od", "/I",
                    str(shaders), "/I", str(args.shader_stage), "/Fo",
                    str(dest.with_suffix(".cso")), str(dest)], check=True)
