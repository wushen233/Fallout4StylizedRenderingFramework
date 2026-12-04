# Face SDF V4-10 progress

Face SDF uses the host LiveSettings draft and commit mechanism. Values are stored under features.FaceSDF.settings. Inline profiles remain owned by their existing profile discovery contract. Preview and Independent Cascade Bypass restore the requested state only. Receiver gates still decide admission. Force Fully Lit, Main Cascade Bypass and Directional Pass Debug have no schema keys.

Lit and Shadow Tint are stored as RGB sRGB triples. CPU conversion produces linear multipliers at offsets 64 and 80 of the direct consumer b8. The uploaded buffer is 128 bytes, with the original offsets preserved. After direct contrast, the clamped SDF response interpolates Shadow Tint and Lit Tint. Shadow Floor subsequently changes energy only. The replacement lobe multiplies sun color, Direct Intensity, the linear tint, the applied SDF factor and contact visibility. Existing downstream scene visibility and Hybrid native mixing remain. White tints preserve the previous calculation. Tint does not inject light when direct energy is zero.

Ambient Intensity, Ambient Normal Influence, IBL Influence and Ambient Color Influence are serialized and reset through the same schema. They are reserved until a receiver consumes them. DFComposite reconstructs LiveAmbient separately via FO4Ambient::Diffuse, and DiffuseAlbedo can reconstruct DALC and IBL with Skylighting scale and occluded chroma. RetireFaceTransportLighting clears the producer witnesses and matrix snapshots at the end of deferred lighting. There is no demonstrated Face publication available to that later composite path. No ambient setting is surfaced as an active effect. Ambient normal response also lacks a stable per-Face reference direction.

Local pinned MSVC tests passed for settings file round-trip, legacy defaults, malformed values, reset and inline profile preservation, plus sRGB conversion and WARP draw/readback for the shared direct model. The WARP test is a synthetic receiver, not full-game verification. The PR matrix covers production compilation and packaging. After it passes, change tint, preview and independent bypass on OG and restart normally to verify persistence, then verify that session diagnostics reset and compare white tints against the accepted baseline.
## R2 Composite ambient

Capture_3 EID 44239 is the 2D accumulator family, as shown by its embedded DFLight composite source and reflected t0/t3/t4/t5/t6 layout. Its SSGI normal is a derived resource at t29. Main directional mapping t0–t3 is not applicable. Its b12 has the native matrix prefix in source, but that alone cannot prove an exact Face identity.

ScreenSpaceGI::ComposeDiffuse has an explicit ambient-response overload. It clamps and subtracts the native reconstruction first, applies the original sqrt(AO) to the remaining color, and applies multi-bounce AO exactly once to the selected addback. Bounce remains separate. The reference DALC and constant-lobe DALC share the existing material and Skylighting scale. The low-direction endpoint is an approximation based on the DALC constant term, not an IBL average or an exact ambient buffer. The no-response overload remains the active caller path and supplies a compile-time neutral response.

The WARP test exercises the shared addback with synthetic fitted terms, including neutral, 0/0.5/1 intensity, DALC, low-direction reference, luminance-preserving neutral color, rejected receiver and separate native subtraction/AO. It does not simulate real RT6 publication or validate live IBL separation.

A runtime caller still needs an independently valid Composite snapshot. The current capture demonstrates simultaneous use of the accumulator and GBuffer resources, but does not demonstrate that the producer RT6 payload is unchanged at EID 44239 or that its viewport maps identically to the producer raster. Validate those directly or freeze a guarded snapshot at the lighting boundary and validate its exact frame, viewport and view at the composite draw. Existing writers and their lifetime have not been changed.

## V4-10-R6 runtime retest

The OG dev.2198 report showed zero Ambient CPU bindings while the Independent
Cascade receiver recorded 33,163 successful binds. The source had a dispatch
gap for a fullscreen Composite that reaches SetDirtyStates outside the geometry
Draw Route. R6 dispatches only the registered FaceSDF callback after a normal
graphics flush in the first DeferredComposite invocation. It keeps the existing
actual PS, snapshot, resource, raster and GPU matrix/pixel gates. A subsequent
flush restores the previous bindings before revalidation. The callback does
not mark a flush as a submitted draw. The verified pre-second-Composite
boundary retires the snapshot and restores binding overrides, with the
Composite post hook also covering function exit.

Tint uses the existing 0–1 sRGB settings and production b8 conversion. The
editor exposes RGB 0–255, a live color sample and per-tint reset. The current
DearModdingUI forwarding SDK does not expose the host color picker. WARP tests
upload the production b8 layout and invoke the real direct consumer function
with an admitted state for both Hybrid and Replace. The test exercises
non-neutral lit and shadow tint, zero direct response and native fallback.

For the OG retest, enable preview in Replace with SSGI and IBL active. Use
Ambient Intensity 0 and 1 at the same camera position. Check
`snapshot_created`, `composite_attempted` and `binding_success` for the same
publication in the log. Then test a strongly colored Lit Tint and a Shadow
Tint with a nonzero Shadow Floor. A CPU bind does not establish pixel
acceptance. Restart to check persistence and compare nearby non-Face geometry.

## V4-10-R7 Composite raster compatibility and compact controls

The R6 OG retest on dev.2197 passed Face SDF, Independent Cascade (43,986
successful CPU bindings), live Lit Tint, Shadow Tint across the direct-light
transition, and persistence across restart. Shadow Tint colors the replacement
direct lobe and needs nonzero direct light to contribute. R6 Ambient remained
inactive. The runtime log at lines 518–521 shows request, snapshot creation,
Composite attempt and raster rejection on publication 21616. The final logged
threshold reached 16,384 in each of those stages, with zero successful Ambient
bindings. These are sampled CPU event counters.

RenderDoc 1.47 D3D11 replay of capture_3 gave the following pass state.

| Event | Enabled viewports | Origin and extent | Depth range | Scissor |
| --- | ---: | --- | --- | --- |
| 42783 Directional Main | 1 | (0,0), 1920×1080 | 0.01–1 | Disabled |
| 43708 Independent Cascade | 1 | (0,0), 1920×1080 | 0.01–1 | Disabled |
| 44239 Composite | 1 | (0,0), 1920×1080 | 0–1 | Disabled |

The first 192 bytes of PS b12 were identical at all three events. Composite b2
VPOSOffset[0] was (1/1920, 1/1080, 1920, 1080). Composite RTV 536, depth 551,
t0/3/4/5/6 resources 618/624/621/757/760, canonical depth t17 resource 26758,
derived normal t29 resource 79 and Face payload 24543 were all 1920×1080,
mip 0, single slice and single sample. Composite and Main had depth testing
enabled with depth writes disabled. Independent Cascade used stencil with
depth testing disabled. The engine keeps each pass's native depth state.
The D3D11 viewport calculation applies MinDepth and MaxDepth to Z, and the
Face Receiver samples the source texture by SV_POSITION.xy and checks b2 on
the GPU. [D3D11 rasterizer viewport transform](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-rasterizer-stage-getting-started)

The Composite check accepts valid depth ranges independently when each viewport
covers the same zero-origin texture extent and the active scissor state matches.
Other passes retain strict raster identity. Rejections report the specific
mapping field and the captured state of both passes. WARP replays the depth
range difference and reads back the production Composite receiver response,
including wrong inverse extent, wrong matrix, missing payload, Non-Face,
SSGI off and neutral cases.

Tint uses DearModdingUI integer DragScalar. Drag to adjust and Ctrl-click to
type. The editor shows a swatch and keeps the existing sRGB settings and
per-tint reset. Modes and directional diagnostics wrap by measured host widths.
Detailed counters are available under Detailed diagnostics.

## V4-10-R8 Active render region

R7 OG reported publication and Composite attempts through the sampled count of
8,192, with zero successful Ambient CPU binds. The runtime rejection was
texture_extent: both viewports used (0,0), 1280×720 inside a 1920×1080 allocation.

FrameBuffer latches output and active render extents separately. CanonicalDepth
allocates from the source depth and uses the latched active extent for its valid
region. SSGI uses the same active extent for its work while keeping allocation
size. DFComposite samples t0/t3/t4/t5/t6 with SV_POSITION.xy times b2
VPOSOffset.xy. Its SSGI path loads NormalGloss and indirect data by integer
screen texel. SceneViewPosition uses the shared dynamic-resolution conversion
and canonical depth. The Face producer/consumer uses the upper-left scene texel
grid. Temporal upscaling consumes the rendered region separately.

The snapshot freezes allocation and active extent independently. The CPU
requires equal zero-origin integer viewports inside the allocation, matching
scissor and the current frame's latched render extent at freeze. The GPU checks
the real payload allocation, bounds the face-marker load to the active extent
and checks that native b2 addresses the allocation texel grid. Matching active
and allocation sizes remains supported. Unknown mappings fall back to native.

The existing capture_3 proves b2 for a native-size viewport. The scaled R7 log
proves viewport and allocation sizes but contains no raw b2. Allocation-reciprocal
b2 on the scaled target is therefore the coordinate contract enforced at draw
time, and its actual value in that runtime remains to be confirmed. If CPU binds
rise while pixels stay native, capture the scaled 2D accumulator draw with
PS b2, b8, b12, t66, t68 and the GBuffer/SSGI SRVs for verification.

CPU tests cover native and both reported scaled extents, a changed allocation,
extent mismatch, multiple viewports and scissor rejection. WARP uses the real
receiver and a larger allocated texture containing a stale off-region marker,
and exercises the ambient addback. Full ComposeDiffuse integration is exercised
by the shader compilation matrix, with pixel-level integration left to OG retest.

## V4-10-R9 / R10 Material 5

Capture Fallout4_OG_0.6.0.0_20261204_141553_capture_2.rdc, RenderDoc 1.47,
first Composite EID 39219, DFComposite.PS ResourceId 53766. The allocation
was 1920×1080 and the active region 1280×720. b2, b8, b12, t66 and t68 passed
the draw-time inspection. All 5,458 active Face markers were on material 5,
which the R8 shader explicitly excluded.

Material 5 skips the ordinary secondary/specular block but consumes
ComposeDiffuse. The subsequent SSS passes extract and scatter the first
Composite diffuse according to the existing skin mask and profile.
R10 leaves the lighting producer, skin classification and SSS pipeline intact.

Replay replaced only the captured first Composite PS. The replacements
used the R8 source, the captured define list and FXC Windows SDK 10.0.26100.0.
Experimental variants enabled material 5 and forced the four response
values independently. A is the original captured shader, B is all ones.
Their entire stored color target matched byte for byte at EID 39219 and
again after the post-SSS Composite EID 39446.

| Replay, first Composite | Bright Face (281,329) | Dark Face (236,319) | Changed Face / other texels |
| --- | --- | --- | --- |
| A / B | 1.5, .992188, .75 | .453125, .277344, .210938 | 0 / 0 |
| Intensity 0 | .875, .53125, .375 | .106445, .027344, .000313 | 5458 / 0 |
| Normal Influence 0 | .953125, .609375, .46875 | .173828, .09375, .074219 | 5458 / 0 |
| IBL Influence 0 | .96875, .625, .484375 | .183594, .104492, .083984 | 5458 / 0 |
| Color Influence 0 | 1.546875, .976562, .734375 | .492188, .273438, .1875 | 5458 / 0 |

The Non-Face sample (318,329) remained (.1875,.162109,.183594) in all
comparisons. At EID 39446 the Intensity 0 case still changed all Face
texels and 30 outside the Face marker. The first Composite changed zero
outside the marker. The later differences occur after SSS and the second
Composite, where neighborhood sampling can spread the diffuse change.

The fitted ambient RGB was approximately (.641,.469,.383) on the bright
sample and (.355,.266,.227) on the dark sample. Multi-bounce AO RGB was
approximately (.984,.977,.969) and (.977,.945,.922). Bounce RGB remained
below .0015 per channel in these samples. Diagnostic values were stored
through the R11G11B10 target and include its quantization.

This supports the focused shader change admitting material 5 under the
existing per-pixel and snapshot checks while retaining the material 1
exclusion. WARP covers Face and Non-Face material 5, neutral and material
1 fallback. The GPU comparison covers the real ComposeDiffuse and SSS
integration. Final visual acceptance remains an OG runtime test.

## V4-10 最终验收与冻结

2026-12-04，Owner 接受 OG 1.10.163 Deferred Face SDF 实验基线。
运行源码固定为 5e6dd2fc1d76d8a3491b83102be1264ee5658f9a，候选 v0.6.0-dev.2200。
后续文档提交不改变运行身份。[CI 47283045606](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47283045606)
与 [候选包](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47283045606/artifacts/15818190027)。
内层 ZIP SHA-256 为 67FDAF0CCC20CB6A13A9687B2264E78ECCB7DF56EE0945B084F158AAA002BAB8。

Owner 提供的独立日志核对记录 FO4CommunityShaders(20261204-072902).log
确认 Runtime Shader 2818/2818，Ambient 四阶段最后限频样本均为 8192。
这些是 CPU 事件计数。实机确认 Intensity 0/1/2、Normal、IBL、Color 单独及组合
调整有效，非 Face 未观察到明显异常，Face SDF 开关正常。此前通过的 Tint、
重启持久化及紧凑 UI 一并冻结。GPU 对照见上述 R10 EID 39219/39446。

保留数学与资源合同、Shape/材质/角色身份、Direct/Tint、Independent Cascade、
Composite Ambient、设置/UI 与 Native fallback。Ambient 近似重建原生累积环境光。
Shadow Tint 控制替换直接光过渡。Cascade Bypass 仍是实验诊断。
NG/AE 实机、Snapshot GPU 成本、整体性能和广泛场景稳定性尚待测量。
下一阶段见 [V4-11 技术研究](FACE-SDF-V4-11-ENDFIELD-RESEARCH.md)。
