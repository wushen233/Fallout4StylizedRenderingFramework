# V4-44 Skin Ambient, profiling and Hair foundation

The accepted Direct baseline stays at dev.174. Its CI 47510680564 passed.

## Upstream reuse audit

| Path | Decision |
| --- | --- |
| SSS | Preserve first Composite sequencing and downstream blur. No new SSS pass. |
| DALC/IBL, Skylighting, SSGI | Reuse the existing Composite fit, residual subtraction, AO and bounce. Add optional intensity and tint only to the fitted ambient addback. Direct replacement can change the fit input, so numeric independence is not assumed. |
| Dynamic Cubemaps, Vanilla PBR, Extended Materials, Screen Space Shadows | Preserve existing reflection, Eye special handling, roughness, material and visibility paths. |
| DFLight native Hair and Character Lighting | Preserve native lobes and dynamic lighting. The Class 1 test prototype tints the low end of the native hair intensity ramp without replacing its BRDF. |
| FrameProfiler | Export a bounded window from the existing engine-frame boundary and timestamp-query results. Composite self time and total instrumented time are separate from wall-clock frame interval. A sample without a new Composite result flags timings unavailable. |
| New transport | An independent 48-byte typed SRV on Composite t70, scoped to the injected first Composite shader. Actual resources, frame, producer generation and raster are checked. Face b8 and payload remain independent. |

The ambient receiver uses the exact t3 texel to select Material Class 5. An accepted Face Ambient response takes precedence. With SSGI disabled the original early return applies. Native R8 and the strict inhibition remain. The current typed buffer ABI is 0x53414D31, with allocation and active extent in the second row, tint and intensity in the third row. Local FXC reflection confirms t70 and the unchanged Face cbuffer at b8.

## Hair and Strict identity boundary

DFPrepass opaque Hair writes Class 1 and projects the hair material vector into the tangent, bitangent and normal basis before writing Material RGB. This is a shading vector, not a full tangent basis. Blend uses a different alpha/coverage contract. In the native Directional branch the diffuse response is capped by albedo alpha and uses the first shifted lobe plus NdotL; specular is computed separately from the second shifted lobe. The dev.159 target has 9046 Class 1 texels, including (790,417), (797,461), (821,478), and (775,549) around the character's head. They establish class membership, not precise Hair ownership. WARP exercises independent tint, native/neutral identity, non-target fallback and zero external visibility. The Hair shader stays isolated.

The root-level instanced PS 25275 in the dev.167 capture is an RGB attribute writer with RT7 absent and Material A prevented by the write mask. This is not a safe geometry replacement anchor. The unresolved Strict path still needs a target variant that binds the real RT7 and writes its marker in the same accepted fragment, including depth, stencil, alpha discard and equal-depth replacement. Reusing the sampled instanced route as a second draw would not prove that contract. Strict remains Native.

## V4-44 dev.178 runtime and performance follow-up

Candidate identity: branch `feature/v4-12-hybrid`, HEAD
`98b29fb4463d03433dcb4f81def6184acaa609bf`, parent
`43ea7d1698f5c2cec5fff0596dda6f6014591fbd`, Draft PR [#16](https://github.com/wushen233/Fallout4StylizedRenderingFramework/pull/16).
CI [47514049625](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47514049625)
passed Lint, Windows Release, unit tests, runtime shader compilation, OG/AE
shader identity, and package verification. Candidate
`FO4CommunityShaders-v0.6.1-dev.178.zip` SHA-256:
`E025F563005F9779D70604C61C299A613473FBC89A2DC0D5D65339C7D327DC88`.

Two isolated runs used the `F4SRF-V4-44R` MO2 profile and its test save on OG
1.10.163.0. The second startup log identifies this build and reports 2797
shader variants, 2797 cache hits, and zero failures. SSGI was enabled; SR/FG,
RenderDoc, CPU callstacks, and frame annotations were disabled for performance
measurements. Both Skin experiment opt-ins were active. Therefore the initial
Native/ambient-off window is an RG8-experiment Native baseline; **the requested
all-experiments-off R8 baseline was not measured**.

| Window | Mode / ambient | Samples | Frame interval mean / p50 / p95 / p99 (ms) | Profiled CPU / GPU mean (ms) | Composite CPU / GPU mean (ms) |
| --- | --- | ---: | --- | --- | --- |
| Baseline 1 | Native, ambient off, RG8 experiment active | 300 | 14.201 / 14.129 / 16.462 / n/a | 1.194 / 4.659 | 0.197 / 1.473 |
| Baseline 2 | Native, ambient off, RG8 experiment active | 300 | 14.446 / 14.422 / 15.753 / 17.164 | 1.152 / 4.582 | 0.207 / 1.456 |
| Neutral preview | Material Class 5 preview, neutral | 300 | 14.608 / 14.584 / 15.860 / 17.062 | 1.150 / 4.519 | 0.206 / 1.441 |
| Soft direct | Material Class 5 preview | 300 | 14.456 / 14.423 / 15.708 / 17.042 | 1.147 / 4.558 | 0.202 / 1.453 |
| Soft + ambient | Material Class 5 preview, ambient on at identity | 300 | 13.552 / 13.666 / 14.519 / 15.111 | 1.181 / 4.531 | 0.249 / 1.459 |

Each retained window had 300/300 valid FrameProfiler timings. Profiled CPU/GPU
totals are not whole-frame time; Composite is a separately measured self-time.
The approximate 1000/mean-interval FPS ranged from 68.5 to 73.8 across these
short windows, too much spread to claim an incremental feature cost. Hard
direct and ambient-only requests were also exercised in the first run, with
364 receiver-open and 365 ambient-binding counter deltas respectively, but
their raw timing windows were not retained. Receiver CPU cost, isolated
Directional GPU time, R8-vs-RG8 incremental cost, and VRAM delta remain
unmeasured. Retained raw data is local under
`build/v4-44/profile-*.json` and ignored by Git.

The combined Soft+Ambient window recorded 365 successful receiver opens and
365 ambient CPU binds. A previous dev.178 session reported 38,856 ambient CPU
binds. These are CPU scope/binding observations, not proof that a GPU pixel
passed the receiver or that Ambient changed final stored pixels. No new live
RenderDoc capture was taken because RenderDoc was inactive in the test profile.
The requested t70/b8/Face-exclusion GPU readback and same-frame direct/ambient
pixel comparison remain open.

Strict Skin remains fail-closed: the runtime repeatedly reported
`decal_boundary_unverified`, with `writerVerified=false`; no Strict Skin NPR
activation is claimed. Hair remains an isolated Class 1 replay/WARP prototype,
not exact Hair identity or live integration.

Two runs ended in Addictol reports with the same OG fault:
`Fallout4.exe+0x1DC55BD`, `bhkCharProxyController::GetWorldImpl`, on a Havok
job thread. The probable stack contains no F4SRF frame, which is insufficient
to assign or exclude causality. Further launches in this same test scene were
stopped. Reports remain local as
`crash-2026-12-05-19-47-35.log` and
`crash-2026-12-05-19-56-39.log`. Resume with a controlled stable scene and
collect the GPU capture separately from profiling.
