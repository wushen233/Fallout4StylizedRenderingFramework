# V4-51 Native Eye Identity and Generic Prepass Routing

## Finding

The OG Stock shader corpus and live RDC evidence separate two concepts:

- The prepass `EYE` technique bit is a rendering permutation.
- Native eye material identity is `BSShaderMaterial::Feature::kEye`.

An exact stock female Eye draw and the Shinano Eye_ draw both use Generic
`DFPrepass` shaders with no `254 / 255` write. Forcing the `EYE` technique bit
would change native eye scroll, combined-instance, dismemberment and constant
buffer behavior. It is not a safe substitute for material identity.

## Stock corpus

The OG identity corpus contains 468 Deferred Prepass pixel variants. Ninety-six
carry the technique `kEye` bit, but only descriptor `0x00000043` passes the
legacy F4SRF Eye Color technique exclusions. The corpus therefore supports
using a separate native material identity for Generic Eye rather than widening
the technique gate.

## Identity transport

`PrepassDrawContext::IsNativeEyeMaterial()` resolves:

- `BSShaderMaterial::GetFeature() == kEye`, or
- the runtime `kEyeReflect` shader-property flag.

No Shape name, screen rectangle or ENMS declaration is used.

The result is carried draw-locally in the unused `z/w` words of
`SpecularParam2_row0`, immediately before `PrepassFeatureLane`. The shared
value is `(1, -1)` for a native Eye material and `(0, 0)` otherwise. All four
existing feature lane components remain owned by their current features.

This path uses the existing immediate SetupGeometry and command-buffer bake
hooks. It does not add a render target, MRT, fullscreen pass, resource or
per-frame readback.

## Eye Color

The existing `EYE`/`COMBINED` path and Class 254 producer remain unchanged.

A separate Generic Eye branch applies the existing 272-byte b7 Eye parameters
only when:

- the shader is a compatible OG Vanilla PBR prepass variant,
- `EyeColorAbi` requests the transform,
- the draw-local native Eye marker is `(1, -1)`.

The shared `CharacterEyeMaterialColor` neutral path remains exact. Generic
non-Eye materials receive a `(0, 0)` marker and retain their native albedo.

## Validation

The stock identity test checks the corpus totals and that only
`0x00000043` satisfies the legacy technique gate. A focused unit test covers
the native material-feature decision and marker constants. Full shader compile
matrix, WARP, runtime shader and package verification remain CI responsibilities.

## Pending

Runtime validation must confirm:

- stock female and male Eye receive the marker,
- Shinano Eye receives the marker,
- EyeWhite, lashes, Face and other adjacent materials do not,
- Native and Neutral remain exact,
- Brightness, Saturation and Tint affect Generic Eyes without changing Class
  254, Direct Specular, Environment Reflection, Depth, Alpha or Motion Vectors.

TRIEyeMovementFramework remains disabled until this baseline is accepted. Its
later compatibility audit must preserve native material classification while
suppressing only the native UV-motion flags that conflict with Morph-driven
movement.
