# Directional Face SDF (FACE-01A)

This feature is experimental, disabled by default, and has no bundled profiles or textures. Enabling the feature alone does not opt any material into NPR.

## Profile contract

Each profile is an explicit compatibility opt-in. The feature currently requires:

- `id`: namespaced logical identifier, for example `avatars.shinano:face.default`.
- `race_plugin` and `race_local_form_id`: resolve to a `TESRace` after data load. The local ID is a hexadecimal string scoped to that plugin.
- `shape`: exact runtime geometry name. This selector is only used together with the explicit profile, resolved Race, Face material feature, and opaque skinned pass gates.
- `sdf_texture`: a relative `Data\\...` DDS path, one 2D texture and one array slice.
- `texture_encoding`: optional; defaults to `directional_distance_pair`. `angle_threshold_coverage` is a separate encoding and requires non-sRGB `R16G16B16A16_UNORM`.
- `forward`, `right`, `up`: author-verified, normalized model-space axes using this contract's handedness `cross(right, forward) = up`. For the inspected Shinano NIF, Outfit Studio's documented axes support the candidate `forward=[0,1,0]`, `right=[1,0,0]`, `up=[0,0,1]`; this remains a candidate pending author confirmation. No universal head forward axis is assumed; the plugin does not flip axes to make a profile pass validation.

Optional fields are `uv_scale_bias` (default `[0, 0, 1, 1]`), `softness` (default `0.03`, accepted range `(0.001, 0.25]`), and `strength` (default `1`, range `[0, 1]`).

### Texture encodings

- `directional_distance_pair`: `R8G8_UNORM` or `R16G16_FLOAT`; R/G are the R1 distance pair and are blended continuously across frontal light. This remains the default.
- `angle_threshold_coverage`: `R16G16B16A16_UNORM`; R is character-left threshold, G character-right threshold, B is UV coverage (`B < coverage_threshold` is invalid), and A is reserved. R/G and light azimuth use normalized 0–180° values. The consumer selects R for light from negative model X and G for positive X, adds optional normalized `angle_bias`, then evaluates `smoothstep(-softness, softness, threshold - azimuth)`. Backlight is supported by this encoding; a near-vertical light with no stable horizontal azimuth remains invalid. The sample is linear data and must never be sRGB.

The archived Endfield B4 reference describes a 2048×2048 authored Shinano texture with the `angle_threshold_coverage` channel contract and source NIF SHA-256 `92a88b14fe9777313b58f1f0af7d2a464ec34975f6a990e033a7fa7443d17854`. The DDS is absent from the exact B4 Git tree, reachable LFS objects, archived worktree files, and available CI/build artifacts; the formal archive excluded generated DDS and build output. The legacy texture is therefore not recoverable from the currently available archive. F4SRF supports the legacy encoding, including its separate Coverage channel, but the Shinano test adapter is **blocked** until the authored DDS is recovered. No synthetic replacement is included or approved as a substitute.

The proposed profile selector is `Avatars_Race.esp`, local RACE FormID `000001` (`ShinanoRace`), and static NIF Shape `head`; this local ID is carried from the prior xEdit readback reported during R2, while the raw MCP response is not persisted. The Shape selector is an exact runtime-name check; runtime preservation of the NIF name still needs an in-game eligible-draw count. The basis candidate is `Right=+X, Forward=+Y, Up=+Z`, matching the isolated NIF/Outfit Studio evidence and `cross(Right, Forward)=Up`. No installable profile package is being issued until the authored SDF is recovered.

```toml
[features.FaceSDF]
load = true
enabled = true

[[features.FaceSDF.profiles]]
id = "avatars.example:face.default"
race_plugin = "ExampleRace.esp"
race_local_form_id = "000800"
shape = "VerifiedFaceShape"
sdf_texture = "Data\\Textures\\F4SRF\\ExampleFaceSdf.dds"
texture_encoding = "directional_distance_pair"
forward = [0.0, 1.0, 0.0]
right = [1.0, 0.0, 0.0]
up = [0.0, 0.0, 1.0]
uv_scale_bias = [0.0, 0.0, 1.0, 1.0]
softness = 0.03
strength = 1.0
```

Malformed, ambiguous, unresolved, missing, unsupported, or incompatible profiles do not affect rendering. Invalid SDF samples, basis vectors, transport publication, view association, or directional-light association use native diffuse. SkinTint, blended, alpha-tested, landscape, instanced, combined, tessellated, and command-buffer prepass draws are not eligible in this slice. The accepted ARCH-01D evidence includes CommandBuffer lane bakes; the current FaceSDF binding is Immediate-only and does not associate those baked records with replay draws.

## Transport behavior

The Immediate prepass transforms the profile's model-space basis through the current draw's b10 skinning palette, interpolates it in view space, and validates the basis per pixel. It rejects nonuniform, reflected, nonfinite, and degenerate bases. The R1 directional-distance encoding blends its two distance channels around frontal light and moves the threshold continuously from 0.5 at frontal light to 0.75 near side light. The legacy angle-threshold encoding selects the matching left/right channel and compares the stored normalized 0–180° horizon with the light azimuth. Backlight is supported by the angle-threshold encoding; near-vertical light without stable horizontal azimuth is invalid. A valid prepass writes the factor to shared RT6.G and its per-pixel marker to RT6.B; invalid evaluation leaves both cleared to zero. RT6.R remains the existing Parallax payload and alpha remains owned by the existing prepass behavior. The factor would scale native direct diffuse only if the currently fail-closed lighting Consumer becomes eligible.

Shared RT6 resource publication is independent of the diagnostic telemetry callback. The accepted RenderDoc capture records EID 15570 writing RT6 ResourceId 22672 and EID 30032 binding that same resource as a DFLight read. This establishes a producer-to-later-reader resource binding in that capture; it does not prove CPU/GPU Face ownership, stable View identity, complete writer invalidation, or that the SDF factor affected final lighting. Those gates remain fail-closed, so lighting remains Native.

The feature exposes a `Producer Payload Debug` texture preview when the shared RGBA8 RT6 target is ready. It shows R/G/B (`R=Parallax`, `G=FaceSDF factor`, `B=valid marker`); it is a producer payload preview, not final lighting. If only the Parallax R8 fallback is available, the feature binds its Off constants and the debug view reports unavailable rather than mislabeling R8 as Face SDF. The consumer telemetry explicitly reports the unverified View/writer veto. RT6 G/B can be overwritten or left stale by unsupported writers, so the preview is diagnostic evidence only and must not be interpreted as a complete per-pixel validity guarantee.

When no enabled contributor requests the shared RGBA8 transport, RT6 returns to the original Parallax-only R8 format. FaceSDF requests RGBA8 dynamically only while it is enabled and has a loaded profile resource; loading the feature with it disabled does not by itself change RT6 format. The diagnostic feature's RGBA8 request remains separately controlled by its own setting.

## Shinano test adapter status

The previously generated mesh-derived fixture is not part of this adapter deliverable. It is not the authored Endfield B4 SDF and must not be used to claim legacy resource reuse or visual-quality acceptance. Do not generate or package another synthetic texture as a substitute. The remaining adapter work is to recover the legacy DDS and confirm its hash and dimensions before producing the local MO2 package and profile configuration.

The accepted RT6 captures predate FACE-01A and do not validate this SDF producer or consumer. The current implementation attaches profile state through the existing Immediate `SetupGeometry` callback. ARCH-01D observed Face CommandBuffer lane bakes, but no evidence maps them to the accepted replay Draw; it is unsafe to treat the bake-time Geometry/Actor as replay identity. CommandBuffer draws therefore remain Native, and the Shinano profile still needs a nonzero immediate-match/payload-bind count before its producer debug view is considered usable for that target. The lighting Consumer remains fail-closed pending verified View identity and complete writer invalidation.
