# Directional Face SDF (FACE-01A)

This feature is experimental and disabled by default. Enabling the feature alone does not opt any material into NPR. Explicit profiles can be embedded in the main configuration or installed independently by an adapter package.

## Independent profile packages

Place adapter TOML files under:

```text
Data/F4SE/Plugins/FO4CommunityShaders/FaceSDF/Profiles/*.toml
```

Each file uses one or more `[[profiles]]` entries with the same contract as inline profiles below. The loader sorts filenames deterministically (case-insensitive, then ordinal), permits at most 32 files, 256 KiB per file, 16 entries per file, and 128 accepted profiles in total. Files and individual entries that cannot be read or parsed are skipped with a warning; valid files continue loading. Duplicate profile IDs or duplicate race/plugin/local-form/shape selectors reject every conflicting definition, independent of file order. Profile TOML is read only during feature configuration and never rewritten by the main settings normalizer.

The main `FO4CommunityShaders.toml` only needs to control feature activation:

```toml
[features.FaceSDF]
load = true
enabled = true
```

The main configuration still accepts inline `[[features.FaceSDF.profiles]]` entries. The `profiles` key is explicitly preserved through settings normalization and enabled/load saves; unrelated unknown keys remain subject to normal cleanup. Independent files take part in the same parser, selector conflict checks, Race resolution and texture loading as inline definitions.

The menu summary reports profile discovery/parsing, resolved Races, ready textures, and active profiles. If no usable profile is available, the feature stays on native rendering and reports the current readiness state.

## Profile contract

Each profile is an explicit compatibility opt-in. The feature currently requires:

- `id`: namespaced logical identifier, for example `avatars.shinano:face.default`.
- `race_plugin` and `race_local_form_id`: resolve to a `TESRace` after data load. The local ID is a hexadecimal string scoped to that plugin.
- `shape`: exact runtime geometry name. This selector is only used together with the explicit profile, resolved Race, Face material feature, and opaque skinned pass gates.
- `sdf_texture`: a relative `Data\\...` DDS path, one 2D texture and one array slice.
- `texture_encoding`: optional; defaults to `directional_distance_pair`. `angle_threshold_coverage` is a separate encoding and requires non-sRGB `R16G16B16A16_UNORM`.
- Texture pixels use the same top-origin row layout as the game's diffuse image: source NIF UV `(U,V)` maps to image row `y = V * height`. The shader samples the interpolated UV without a V flip. Blender bake inputs must therefore use `(U, 1-V)` before saving the image.
- `forward`, `right`, `up`: author-verified, normalized model-space axes using this contract's handedness `cross(right, forward) = up`. For the inspected Shinano NIF, Outfit Studio's documented axes support the candidate `forward=[0,1,0]`, `right=[1,0,0]`, `up=[0,0,1]`; this remains a candidate pending author confirmation. No universal head forward axis is assumed; the plugin does not flip axes to make a profile pass validation.

Optional fields are `uv_scale_bias` (default `[0, 0, 1, 1]`), `softness` (default `0.03`, accepted range `(0.001, 0.25]`), and `strength` (default `1`, range `[0, 1]`).

### Texture encodings

- `directional_distance_pair`: `R8G8_UNORM` or `R16G16_FLOAT`; R/G are the R1 distance pair and are blended continuously across frontal light. This remains the default.
- `angle_threshold_coverage`: `R16G16B16A16_UNORM`; R is character-left threshold, G character-right threshold, B is UV coverage (`B < coverage_threshold` is invalid), and A is reserved. R/G and light azimuth use normalized 0–180° values. The consumer selects R for light from negative model X and G for positive X, adds optional normalized `angle_bias`, then evaluates `smoothstep(-softness, softness, threshold - azimuth)`. Backlight is supported by this encoding; a near-vertical light with no stable horizontal azimuth remains invalid. The sample is linear data and must never be sRGB.

The archived Endfield B4 reference describes a 2048×2048 authored Shinano texture with the `angle_threshold_coverage` channel contract and source NIF SHA-256 `92a88b14fe9777313b58f1f0af7d2a464ec34975f6a990e033a7fa7443d17854`. The legacy DDS is absent from the exact B4 Git tree, reachable LFS objects, archived worktree files, and available CI/build artifacts. F4SRF supports the legacy encoding, including its separate Coverage channel. R3 provides a separately generated, reconstructed test-only adapter; it is not a recovered legacy texture and is not art-approved.

The local R3 test adapter uses `Avatars_Race.esp`, local RACE FormID `000001` (`ShinanoRace`) and static NIF Shape `head`; the runtime shape-name match and actual payload bind still require bounded in-game telemetry. Its reconstructed texture is explicitly test-only and is not the missing authored legacy DDS. The basis candidate is `Right=+X, Forward=+Y, Up=+Z`, matching the isolated NIF/Outfit Studio evidence and `cross(Right, Forward)=Up`. The adapter package remains outside the public repository because it contains a privately derived Shinano texture.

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

Malformed, ambiguous, unresolved, missing, unsupported, or incompatible profiles do not affect rendering. Invalid SDF samples, basis vectors, transport publication, view association, or directional-light association use native diffuse. SkinTint, blended, alpha-tested, landscape, instanced, combined, and tessellated draws remain ineligible. Immediate `SetupGeometry` draws are selected in scope. CommandBuffer prepass records are selected at `BSShader::BuildCommandBuffer`; the returned record address receives a bounded generation-tagged profile association, and Replay rebuilds a per-thread draw schedule from the engine's record list. Only records containing exactly one draw can receive a profile. Multi-draw, malformed, unassociated, over-capacity, or catalog-generation-mismatched records keep Native rendering. No Actor or Geometry pointer is retained across Bake/Replay. Runtime proof that the same record address reaches Replay, and that the Shinano payload binds on its actual route, remains pending.

## Transport behavior

The Immediate prepass transforms the profile's model-space basis through the current draw's b10 skinning palette, interpolates it in view space, and validates the basis per pixel. It rejects nonuniform, reflected, nonfinite, and degenerate bases. The R1 directional-distance encoding blends its two distance channels around frontal light and moves the threshold continuously from 0.5 at frontal light to 0.75 near side light. The legacy angle-threshold encoding selects the matching left/right channel and compares the stored normalized 0–180° horizon with the light azimuth. Backlight is supported by the angle-threshold encoding; near-vertical light without stable horizontal azimuth is invalid. A valid prepass writes the factor to shared RT6.G and its per-pixel marker to RT6.B; invalid evaluation leaves both cleared to zero. RT6.R remains the existing Parallax payload and alpha remains owned by the existing prepass behavior. The factor would scale native direct diffuse only if the currently fail-closed lighting Consumer becomes eligible.

Shared RT6 resource publication is independent of the diagnostic telemetry callback. The accepted RenderDoc capture records EID 15570 writing RT6 ResourceId 22672 and EID 30032 binding that same resource as a DFLight read. This establishes a producer-to-later-reader resource binding in that capture; it does not prove CPU/GPU Face ownership, stable View identity, complete writer invalidation, or that the SDF factor affected final lighting. Those gates remain fail-closed, so lighting remains Native.

The feature exposes a `Producer Payload Debug` texture preview when the shared RGBA8 RT6 target is ready. It shows R/G/B (`R=Parallax`, `G=FaceSDF factor`, `B=valid marker`); it is a producer payload preview, not final lighting. If only the Parallax R8 fallback is available, the feature binds its Off constants and the debug view reports unavailable rather than mislabeling R8 as Face SDF. The consumer telemetry explicitly reports the unverified View/writer veto. RT6 G/B can be overwritten or left stale by unsupported writers, so the preview is diagnostic evidence only and must not be interpreted as a complete per-pixel validity guarantee.

When no enabled contributor requests the shared RGBA8 transport, RT6 returns to the original Parallax-only R8 format. FaceSDF requests RGBA8 dynamically only while it is enabled and has a loaded profile resource; loading the feature with it disabled does not by itself change RT6 format. The diagnostic feature's RGBA8 request remains separately controlled by its own setting.

## Shinano test adapter status

The R3 local adapter is a reconstructed mesh-derived resource, not the authored Endfield B4 SDF and not a visual-quality acceptance. Its local MO2 package contains the 2048x2048 linear `R16G16B16A16_UNORM` DDS, the complete profile TOML, and the standard mod-root `Data\\Textures\\F4SRF` path. It must remain local and test-only.

The accepted RT6 captures predate FACE-01A and do not validate this SDF producer or consumer. The implementation uses the existing Prepass `SetupGeometry` callback for Immediate draws and the existing CommandBuffer creator/builder plus `ProcessCommandBuffer`/Draw anchors for Replay association. The engine interpreter consumes a null-terminated record list; its `+0x04` resource-slot count is not treated as a draw count. Replay schedule order follows the record list, with one ordinal per interpreted record. Telemetry reports Bake matches/rejections, Replay matched/unassociated records, and payload-bind counts. The bounded registry keys associations by record address, header fingerprint, catalog generation, and profile ID hash. A later non-Face or conflicting publication invalidates a known address; the registry does not evict and reuse keys, so capacity exhaustion fails closed for new associations. Runtime still must confirm record-address continuity and actual payload binds for Shinano. The lighting Consumer remains fail-closed pending verified View identity and complete writer invalidation.


### FACE-01B-R1 binding hotfix

The draw-route scope now retains VS captures until the engine draw returns. Face profiles create immutable constant buffers at D3D11 initialization and explicitly bind neutral CB/SRV state for unmatched or disabled draws. Bounded runtime summaries (samples 120, 600, 1800) and one callback-time binding readback per route are emitted without a manual telemetry dump. Neither a binding readback nor a replay schedule proves GPU pixel output. The record-address/header/ordinal association remains experimental pending real OG replay evidence; the production directional lighting consumer stays fail-closed. The Shinano adapter is unchanged.


### FACE-02B — pass lifetime and resource witness (partial Consumer integration)

A dev.2042 runtime capture reported a matched 13,104-index Face Draw (EID 19024) and Directional DFLight (EID 41645) using the same RT6 subresource. Three reported pixel samples retained (1,1,1,1), (1,1,1,1), and (1,0,1,1) at the reader. This is single-capture evidence, not a general writer or view guarantee. No private capture or texture is included here.

The shared transport now gives each prepass its own monotonic pass epoch, leases a successfully published payload to one deferred-light invocation, and retires the lease and witness references at the lighting boundary. Matched PS draws capture actual MRT0/1/2, depth, RT6, b12 identity and raster mapping. Directional DFLight compares its corresponding SRVs and raster mapping; only single-mip/slice non-MSAA textures are supported by this witness. A mutable b12 buffer identity does **not** establish equality of the matrix contents. Terrain replay explicitly vetoes the current pass until complete non-blended per-pixel G/B invalidation is established. The shader rejects out-of-bounds positions and requires the exact validity marker. The view-matrix and global writer proof flags intentionally remain false. No final lighting is enabled by this intermediate commit.

### FACE-02B/C — GPU matrix snapshot and partial terrain invalidation

The first matched Face draw now records ordered GPU copies of the VS and PS b12 buffers. The snapshot accepts immediate-context, whole-prefix bindings only (at least 256 bytes starting at constant 0), stores a reusable default buffer and retires its epoch with the pass. WARP tests exercise actual GPU copy contents after updating the original buffer, and confirm that a mutable buffer identity by itself still matches. The production path does not map or wait for GPU readback. The copied matrices are not yet compared by the producer/consumer shaders; later matched draws and actual pixel mapping still require a proof before activation.

Terrain Data now writes zero G/B without blending and preserves R/A; Opaque inherits the G/B write mask. Color remains R-only because its alpha blending cannot safely invalidate the marker. The unsupported-writer veto remains mandatory, including stock replay fallback. This is partial invalidation, not full Terrain compatibility or a guarantee for native writers.

### FACE-02B-R2 — GPU-side matrix witness

The first eligible VS callback freezes the native b12 contents into an ordered raw SRV copy (t68). The matched VS compares its actual WorldToView, ViewToClip and WorldToClip against the snapshot; mismatched axes are neutralized. The PS verifies the same three actual matrices before producing a valid marker. DFLight independently compares its actual matrices against the same pass-scoped snapshot before using a factor. No CPU readback or pointer-equality shortcut is used for matrix values. The first 192 bytes of the native b12 layouts are the explicit comparison contract. Missing or retired snapshots fail closed. The existing resource/raster, shared-light and writer veto remain in force; the Consumer is still disabled. Full GPU execution and multi-view coverage require validation beyond the WARP copy/binding test and shader compilation.

### FACE-02C — isolated terrain color invalidation candidate

The Color replay retains its exact original R-channel blend. For a Color draw on the existing exact command-buffer Draw/DrawIndexed call site, a draw-local request schedules an additional conservative G/B-only invalidation draw after the ordinary draw. A minimal pixel shader uses the same immutable object-depth copy and the Color ramp predicate; depth/stencil tests and writes are disabled, and all other MRT channels plus RT6 R/A have write masks zero. Original PS, OM blend and depth/stencil state are restored. This is a conservative candidate: it can invalidate extra covered pixels, cannot yet certify immediate routes or all native writers, and is not a complete writer proof. The existing pass veto remains unchanged. The Face SDF binding callback now checks the actual profile-using shader variant before writing b8, avoiding conflict with TerrainBlendingDraw.

Color replay and invalidation now use one shared terrain depth/ramp predicate. The new WARP fixture exercises the actual OM isolation helper with a controlled partial-coverage shader, reads back RT6 and an unrelated MRT, and checks R/A preservation, G/B clearing, out-of-coverage preservation, rejection of a wrong target, and PS/blend/depth-stencil state restoration. It does not assert the actual engine's replay coverage or measure runtime performance; the global writer veto remains.

### FACE-02B/C — regression execution closure

The initial isolated Color invalidation fixture passed on WARP (13/13 unit tests in CI run 46303407753). Runtime shader coverage still failed because the new utility HLSL had not been added to the runtime shader inventory. The utility is now listed with its production defines. The matrix fixture additionally dispatches the production ViewWitness.hlsli in a test-only compute harness, checking three matching row-major matrices, mutations in each matrix, an unrelated trailing value, non-finite input, and missing or retired SRVs. These are targeted execution tests; actual engine draw ordering, complete writer coverage and final lighting remain unverified. The Consumer veto is unchanged.

### Visual calibration V1 (session only)

On dev.2172 with the owner-corrected local DDS, the owner reports correct left/right illumination. The log FO4CommunityShaders(20261203-042516).log records a matched Shinano_Head, all seven binding checks true, and four positive readbacks (5198, 5217, 5195, 5601 exact markers; all G 0..255). This is an experimental visual baseline, not proof of all directions or production writer coverage. The local DDS and its correction script are not in this repository. Do not swap a corrected resource again.

The controls scale authored strength (0..2, effective strength clamped to 0..1), scale authored softness (0.25..4, effective value clamped to the accepted range), add threshold bias in degrees (-45..45, angle encoding only), and optionally swap left/right channel interpretation. A reset restores the authored values. Defaults are neutral; no TOML writes or association generation changes. Only eligible matched immediate-context PS callbacks update changed profile CB bytes. VS/PS retain the same resource identity, and basis, UV, coverage, encoding, light and matrix checks are unchanged. The feature remains multiplicative direct diffuse, not an NPR replacement of native NdotL. Production consumer gates are unchanged.

The failed previous DDS session started with FaceSDF disabled at DataLoaded, and the bake observer requires IsEnabled at record creation; late enabling can miss existing records. This is not proof that an RG swap prevented DDS use. V1 decouples bake association capture from Enabled once resources are ready; actual draw bindings and Consumer still require Enabled. Existing records baked before resource readiness are not recovered. Keep Enabled true at startup for the visual baseline until a disabled-startup test passes.

### Lighting Integration V2 — experimental primary diffuse replacement

V2 extends the session-only preview (default mode Multiply). It does not certify transport or admit additional frames. The matched pixel must pass the existing exact marker, finite factor, directional light, resource extent and GPU matrix checks. Only the primary directional diffuse lobe is affected; other material branches, ambient/IBL, native specular and the native rim/transmission/wrap terms are not replaced. Special material 1 retains the old behavior in Multiply and returns native direct diffuse in Hybrid/Replace. The runtime consumer still only admits the reviewed resource mapping (OG); compile coverage is not AE runtime acceptance.

- Multiply: native direct diffuse times the existing SDF factor, preserving operand order.
- Hybrid: interpolate native direct diffuse toward sun color times the SDF factor, with explicit 0..1 weight; 0 returns native exactly.
- Replace: use sun color times SDF factor directly, without dividing by native NdotL or BRDF. A fully lit pixel may recover light even when the native lobe is zero.
- Profile strength remains shadow contrast (factor interpolates 1 and visibility); effective strength zero emits no valid marker, returning native in all modes. In Replace the factor is not a replacement weight; use Hybrid to control the amount of native detail.
- Native shadow-map visibility, SHADOW_ONLY passes, world shadow, water caustics and attenuation remain outside the new primary lobe. When a native normal would skip front screen-space contact visibility, Hybrid/Replace apply that missing visibility to the replacement lobe only. Legacy deferred-directional family has no native contact multiplier, so the replacement uses front visibility when screen-space shadows are compiled. This is not proof that all native self-shadow bias/occlusion paths behave correctly.
- Mode and weight use existing b8 padding; b8/t66/t68 and RT6 encoding unchanged. The CPU upload cache updates only changed values on the admitted immediate context; invalid admission binds the original off buffer. Production mode remains Multiply, and the existing production view/writer gates are unchanged.
- The 8 modified DFLight expression sites cover the legacy deferred directional, DIRSPLITS1/2/3, and unshadowed directional paths already using the SDF factor. Non-face/no-feature compilation reduces the macro to the original primary expression; no local light or SHADOW_ONLY change intended.
- Added CPU admission/default/clamp tests and WARP execution of the actual shared HLSL model with synthetic RGB light, native dark/zero input, invalid marker/mode/NaN, blend endpoints, missing contact, full/partial external visibility and special-material fallback. WARP test is not full native render or proof of actual GPU marker provenance.
- Owner visual validation: with the corrected DDS, compare Multiply / Hybrid weight 0, 0.5, 1 / Replace at fixed camera and sun; test frontal and side sun, zero strength, full building shadow, hair cast shadow, local lights, non-face geometry, and preview off. Residual native rim/wrap/transmission and ambient can still shape the face; tune them separately only after this baseline is accepted.

This candidate is based on Visual Calibration V1 (9e3f798). No DDS, NIF, user config or production gate is modified.

### Lighting Refinement V3 — experimental diagnostics

The session-only controls add neutral-default direct replacement intensity, SDF shadow floor, native back/forward wrap and transmission weight, native Fresnel diffuse weight, and direct specular weight. Refinement requires an actually admitted Hybrid (nonzero blend) or Replace pixel and excludes the existing special material. Multiply retains its previous behavior. Force fully lit overrides only the applied SDF factor, not other visibility terms. Cascade bypass is diagnostic only: it replaces cascade visibility before contact, parallax and world-shadow multipliers, so it cannot distinguish self shadow from external cast shadow and must not be used as a production default. Other soft-shadow sources can still contribute. All controls reset with visual calibration and do not write TOML.

Directional pass debug modes report applied consumer validity, adjusted SDF factor, or pre-bypass cascade visibility (unshadowed passes report 1). This is an additive directional contribution, not a final-frame mask; inspect the corresponding render target in RenderDoc for exact values. Invalid pixels are black, including ordinary non-face geometry. Debug cannot establish ownership of rejected pixels, and a rejected CPU pass does not publish debug output. The original producer debug remains independent. No writer coverage, view identity, publication or production veto is relaxed.
