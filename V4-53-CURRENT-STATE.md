# V4-53 Eye Lighting

Base: dev.2285 / 3e9d23b0ef2b2b0486e86a26a02446d3331f9f38.
Accepted CI 48146889852, artifact 16211101337. R4 was preserved in its
original worktree and in the sibling r4-checkpoint folder, with binary
diff, index diff, status, HEAD and the untracked lifetime header.

## Implemented foundation

OG Harness accepts a standalone eyeLighting object with enabled,
specularStrength (0–2) and roughnessMultiplier (0.25–4). Defaults are
disabled and neutral values are 1. Reset Eye NPR clears the settings.
The versioned b7 extension starts at byte 272. Existing offsets remain
unchanged. Invalid values and mismatched ABI leave the baseline intact.

The consumer is the existing VanillaPBR GGX Evaluate for native Class
254. Strength scales the completed direct specular lobe without changing
F0 or albedo. Roughness changes only the Evaluate-local roughness, with
the existing legal clamp. Composite live environment still uses the
original shared Roughness function. Native Class 254 generation and
classification are unchanged.

## Remaining work

MSS declared vanilla eyes keep the generic class. The native Class 254
consumer does not qualify those eyes for lighting. Prepass auxA.xy carry
gloss/specular inputs and the downstream consumers reuse material data;
changing those channels alone does not provide independent direct and
environment controls. Declared-eye lighting requires a verified pixel
identity channel, including its format, overwrite behavior and readers.
Reflection strength, UI/persistence and authored-cube/live/SSR
qualification remain open. No candidate CI, runtime or negative draw
acceptance has been performed for this worktree.

## R1 pixel identity gate

Class 253 is rejected as a standalone MSS identity. DFPrepass writes
continuous blend alpha into auxA.w, including the value 253/255. The
terrain blending branch can write a continuous terrainBlendFactor there
as well. A numeric equality or tolerance test on that lane cannot prove
an authorized opaque producer. Decoding 253 as Generic could also change
a legitimate fractional value seen by an existing consumer. No class
reservation, write, or remap was enabled.

RT6 is the alternative evaluated in source. DFPrepass uses red for
parallax; green and blue are Face SDF factor/validity (or diagnostic
payload), and alpha carries blend opacity or opaque one. The existing
transport documentation also records R8 fallback and incomplete
writer coverage. No independent lane with a verified overwrite policy
was established. This review did not measure auxA formats or replay
coverage on the live runtime.

The native Class 254 GGX foundation remains independently useful. A
valid zero strength now returns zero before evaluating the specular
lobe, and nonzero strength multiplies the completed contribution.
MSS Lighting-only, Reflection, UI, FXC/WARP and game acceptance remain
open. No new shader transport or material-class change was deployed.

## GitHub handoff: native direct-control validation candidate

The native GGX parameter validation and final-lobe scaling are shared with a
WARP draw fixture. The fixture covers neutral, disabled/invalid ABI, strength
0/2, roughness endpoints, Generic/Class 253/Skin rejection and invalid floats.
It does not establish the full engine GGX output or final pixel attribution.
The b7 reflection field list and probe include offsets 272–287. The Vanilla
PBR page exposes session-only native Class 254 direct GGX controls, a lighting
neutral button and the combined Eye NPR reset. Disabled settings retain their
requested slider values but publish no lighting ABI. No persistent settings
or reflection control is added. MSS generic eye lighting remains blocked on a
verified pixel identity and overwrite contract. CI and live acceptance pending.

## R2 experimental environment amplitude (source candidate)

The prior OG capture in docs/FACE-SDF-V4-25-MATERIAL.md identifies MRT3
as the directional DFLight t2 input; DFPrepass auxA.xy carry gloss and
specular, while the distinct MRT2 material.z stores sqrt(matVal * 0.02).
DFComposite's material.z / prm.y / material.y (from .yz) is squared and
scaled by 50 in its environment terms. ISSSLRPrepass names the distinct
input SSRMaskR_CubeMapG_EnvMapScaleBTex and reads R for SSR admission.
SSGI Prepare reads gloss from GBufferAmbient (MRT3), not MRT2.z.
This is a bounded source/capture mapping, not a full live writer audit.

The existing exact Eye Prepass variants now multiply only MRT2.z by
sqrt(reflectionStrength), with a 0–1 attenuation range, exact neutral
bypass and invalid-input fallback. It changes the encoded environment
amplitude, not probe selection, SSR eligibility, Base RGB, MRT3 gloss,
specular or material class. The downstream weighted environment terms can
include authored cube, live cube, SSR or SSGI specular; their actual route
and contribution are unverified. This is not a universal reflection-off
switch and cannot remove baked texture highlights or direct specular.
No extra MRT, sampler, mask or render pass is added.

ELT2 (0x454C5432) uses the prior reserved b7 lane at 284; total size remains
288. Native GGX helper and ABI tests follow the version. Reflection-only
requests may use existing MSS draw authorization with Color disabled;
frame publication rejects inconsistent request/ABI state. Exact Record,
Slot, Fingerprint and native draw qualification remain unchanged. UI and
Harness share the session request/reset; readback of applied remains null.
WARP fixture adds eight encoded-amplitude cases including old ABI, neutral,
zero, fractional strength and invalid inputs. Full shader CI and live
GBuffer mapping/quantization, visible reflection and exclusion are pending.
The new control is experimental. Independent direct GGX on Generic MSS
eyes still needs reliable pixel identity. No Class 253/254 remap or RT6/7
semantic writer was added.

## R2 compiled consumer regression gate

The native direct-control/UI candidate 57d530a passed CI 48286589417
(Windows Release and Lint, candidate artifact 16279052109; artifact name
uses the PR merge checkout identity). Reflection source d58cdf7 initially
failed only on DFPrepass indentation, fixed in 4ed93da. The OG feature-on
stock corpus now explicitly compiles the five selector IDs 0x106,
0x01000006/7, 0x6/7 with the semantic options and checks actual DXBC
reflection for used EyeColorAbi, EyeLightingAbi and EyeReflectionStrength.
The corresponding ordinary PS must not read these fields; native 0x43 must.
The semantic PS must preserve the generic graphics signatures. This is a
compile/consumer regression gate, not a final GPU ownership proof.

The existing RT6 publication and RT7 skin coverage mechanisms still have
writer-coverage/decal qualification gaps (V4-24/V4-29). No new pixel marker
or class reservation is enabled. Generic direct GGX remains open.

## R2 reflection test correction

CI 48293945723 passed for 4ed93da (dev.2291, PR merge checkout
f6e0ec157cb2afa63ef2a8d2fea16626638be2c2, artifact 16281692372).
The later consumer gate in CI 48301394390 failed on 0x106 before checking
the other selector IDs. The new test used an unqualified buffer/member
lookup, unlike the existing substrate ABI checker which resolves the actual
binding and accepts namespace-qualified member names. The gate now uses b7
binding reflection and enumerates members, checks their offsets/sizes and
reports each missing/unused field separately. The positive and negative
consumer requirements and signature equality remain mandatory. This is a
suspected test lookup defect, not yet a confirmed cause of the CI failure.
No production shader, selector or ABI change was made. Live deployment is
held until the corrected consumer gate is verified.

## R3B offline reflection checkpoint — algorithm PASS, visible effect open

The corrected consumer gate passed CI 48312192194 (dev.2295, source
2b135b4, merge checkout d5e084b, artifact 16292545343). The live session
qualified reflection-only MSS bind/restore on declared Myrna and Moe and
preserved combined color response. Live numeric b7 consumption and final
shared-PS exclusion remain open.

A subsequent OG capture and offline replay identified EID 3591, pixel
(918,554), PS ResourceId::14612. Native MRT2 RGBA8 is (0,2,36,255), MRT3
RGBA8 is (103,36,0,255). The native material constant is (2,1,1,0.6) and
wetness x is 0; the native span selects 1, not zero. MRT2 Pixel History
identifies EID 3591 as the last reported valid writer. Native rebuild
matches all six targets. The algorithm-only literal ELT2 replay gives
MRT2.z codes 36/18/0 for strengths 1/0.25/0, with identical hashes for
MRT0/1/3/4/5 at the target event. This is a real UNORM encoding result,
not proof of live b7 consumption or final lighting independence.

Composite 536 and 540 samples are unchanged; EID 9755 consumes MRT2 and
outputs 540. The reported 200x120 eye ROI has zero changed pixels in
Composite 540 and final display RT35 for both attenuated cases. The
other eye sample retains its MRT2.z code 25. Whole-frame differences
are contaminated by shared PS resource replacement and do not qualify
production exclusion. No measurable environmental contribution change
was demonstrated in this sample; zero cube radiance, a branch or
quantization loss are not individually established. Preserve dev.2295
as the experimental attenuation baseline; defer positive visual and
runtime numeric acceptance. No forced reflection floor and no repeat
capture requested. Evidence files remain private/local.

## R4 generic direct-light consumer foundation

Separate an explicitly qualified semantic Generic eye boolean from the
native material class in the GGX direct-control helper. Retain the
original class for F0, Roughness, IsEligible and environment decisions.
The existing Evaluate entry delegates with false: no production pixel
identity source, no new class, no MRT format or writer changes. Tests
exercise a synthetic verified Generic identity with neutral, 0/2,
roughness endpoints, invalid ABI/parameters and conflicting Skin/253
class. This tests the control selection and scaling, not GPU ownership
or actual Generic GGX output. CI pending.

Next qualify a shared pixel identity transport for DFLight and
DFComposite. Prefer reusing an existing optional semantic sideband
only if resource lifetime, view and writer coverage (including missing
outputs, blend, terrain and decals) can be proven. Otherwise evaluate
a dedicated target with explicit overwrite requirements and measured
cost. A cleared sideband alone is not final-pixel identity. Do not
reserve Class 253/254 for Generic, or use a global draw-level flag
during deferred lighting. Keep unqualified consumers disabled.

## R4A RT7 candidate — compile/WARP only

The existing RT7 is R8 for SSS and experimental RG8 for skin coverage;
RT6 G/B are occupied by Face SDF. The candidate extends RT7 to RGBA8:
R native SSS, G existing skin coverage, B binary semantic Generic Eye,
A unchanged source blend alpha. Only the existing admitted MSS variant
can emit 1; ordinary Prepass writes 0. The isolated prototype option
F4SRF_MSS_PIXEL_IDENTITY_PROTOTYPE is compiled by the OG corpus test,
not registered or enabled at runtime. No allocation or consumer binding
is installed. No production shader cache option changes.

The receiver uses exact unfiltered Load, checked active/allocation
extents and an external publication certification gate. It does not
infer identity from Class 255. The WARP fixture exercises actual RGBA8
writes, occluded and discarded fragments, equal-depth overwrite,
nearer overwrite, fractional rejection, missing SRV and masked-B
stale-marker counterexample. The latter deliberately shows why a
positive marker cannot certify final ownership; the receiver returns
native only when the independent publication gate is false. Existing
Skin/Face contracts are not promoted to verified by this fixture.
CI pending. Raw render target growth relative to R8 is 5.93 MiB at
1080p (3.96 MiB relative to RG8), no new allocation in default builds.
Actual writer, blend, late-decal, view/lease, consumer-slot and
performance qualification remain open before runtime enablement.

## R4B opt-in runtime raw marker preview

R4 direct consumer foundation f0f74e6 passed CI 48385010307. R4A
1f14162 failed lint on a single test lambda continuation; fixed here.

OG-only F4SRF_OG_EYE_PIXEL_PREVIEW=1 requests the existing SSS RT7
experimental RGBA8 allocation and Prepass producer option. It is
mutually exclusive with F4SRF_OG_SKIN_COVERAGE (skin takes precedence).
Default and other runtimes keep the existing formats and shader
options. R8 fallback retains SSS; raw preview rejects fallback. SSS
must be enabled and operational. Existing admitted MSS Eye Color or
non-neutral Reflection requests are still required for the semantic
selector; direct-only does not request a marker at this stage.

Reuse the existing SSS CoverageDebug compute preview (B channel mode)
with a separate session-only view name "MSS Eye Raw RT7 B (not final
ownership)". The producer binding witness checks actual RT7 format,
define, target, sample mask and B write permission for one observed
unblended producer. The diagnostic publication also checks frame,
context and resource generation. It is not all-writer coverage or a
final-pixel association. No DFLight/Composite SRV binding, no new
consumer slot or authorization, and no generic direct activation.
Skin receiver publication is not invoked for the eye diagnostic.
This startup-only format experiment is intentionally isolated from
Skin Coverage until combined format/consumer support is qualified.
CI and live preview pending. Keep dev.2295 as the rollback candidate.

## R4C independent RT7 writer observation (diagnostic only)

CI 48398101868 rejected one continuation indent in the R4B preview;
the exact formatter output is applied in 47c35b9. The independent
RT7 probe samples OM binding, B write mask, blend/alpha-to-coverage,
sample mask and presence of an actual PS, without depending on an RT6
writing lease. Samples are bounded to 16 per route per prepass. Logs
separate immediate flush (after the semantic selector), command-buffer
submission and optional existing immediate COM observation. These are
observation points, not disjoint draw counts or full submission coverage.
A decal boundary is recorded separately. No additional COM hook is
requested. Native replay and other unobserved paths remain unqualified.
The OM candidate does not establish shader output signature, shader
identity, depth ownership or final pixel association. No consumer
binding or authorization is added. Default builds do not enter the
probe; the existing preview opt-in and RGBA8 allocation are required.
CI and live validation pending.

## R4D source-qualified RT7 writer roles

R4C cb2fb43 passed CI 48399441082 (Lint, Windows Release, tests,
OG/AE shader compilation and candidate packaging; release skipped).
The sampled OM candidate now rejects dynamic class instances and reports
ordinary-zero, semantic-one or unknown separately. Ordinary requires the
actual generic replacement PS, current engine shadow binding, Prepass
family and the RT7/SSS defines. Semantic requires the exact scoped MSS PS
acquired from its own variant with RT7/SSS/MSS defines, the corresponding
generic binding and admitted descriptor. Scope is cleared before restore;
this is not a global per-frame eye flag. Nested or untracked scopes may
lose diagnostic attribution rather than authorize lighting.
The stock OG corpus now explicitly requires RGBA SV_Target7 at register 7
for both the ordinary (including native 0x43) and admitted MSS variants.
This remains a compile-time gate, not actual runtime bytecode reflection.
OM and role candidates never prove complete writer coverage, B value,
final ownership or consumer qualification. No SRV or lighting authorization
added. CI and live validation pending; dev.2295 rollback unchanged.

## R4E actual PS signature and negative writer veto

R4D 563f164 passed CI 48503744295 (candidate artifact 16385012062).
For opt-in DFPrepass PS compilation, reflect the final successful
CreateShaderChild bytecode (also cache hit/recompile) and attach a
version-independent object-local private-data signature. The sampled
writer must now have RGBA float SV_Target7 at register 7, no interface
slots and valid metadata on its actual PS before a zero/one role is
counted. Native/untracked PS without metadata is unknown. Reflection is
not performed on the draw thread. Signature does not prove B value.
A per-prepass sticky diagnostic mask records coverage unproven, sample
budget, context, OM state, missing/rejected signature, unknown role,
decal and observed terrain replay boundaries. No sample can remove the
coverage-unproven bit. Raw preview remains available independently;
no new invalidation draw, production publication or consumer binding.
WARP tests cover actual PS metadata, wrong target, missing/malformed
metadata and sticky veto/reset. CI and live validation pending.

## R4F independent RT7 diagnostic publication and lighting lifetime

The optional eye path now uses a distinct Prepass epoch and frame/device/
context/generation key. At the first confirmed producer binding, capture
MRT3, depth, RT7 resource identity and raster mapping. Publication requires
raw-ready plus matching SRV identity, observed RTV unbinding and valid
producer witness. Retain the SRV only for this diagnostic lighting phase;
retire on new prepass, nested lighting, mismatch or lighting return.
Observe the known OG directional main descriptor 0x01200202 at injection
callback (not final Draw) up to four times per publication. Check actual
PS, MRT3->t2, depth->t3, raster and log writer veto. This is only a
candidate association; first producer witness and sampled callbacks do
not prove all views or final writers. Raw debug remains independent.
No new SRV slot, actual consumer binding, GGX authorization or Composite
qualification. Lifetime tests cover stale frame/generation/context/epoch,
nesting, invalid publication and retirement. R4E CI was still running
when this source candidate was prepared; both need verification.

## R4G diagnostic candidate fixes and live acceptance boundary

R4E 389e9df passed CI 48511293155. R4F 81c0144 passed Lint and
plugin Build, but test compilation failed under MSVC /WX: C4456 for
key/stale in FaceTransportViewWitnessTests.cpp. Commit ee97d08 renames
only those locals; no assertion was weakened. This is not a test pass.
Reserve 8 MSS-scope samples per route independently of 16 ordinary
samples, since eye draws may occur after the first 16 submissions.
The hint does not authorize identity; every sampled PS still passes
OM, signature and role checks. Publication alias check now compares
underlying output COM resources, even when the output view shape differs.
No runtime consumer binding or new HLSL lighting behavior is introduced.
Next gate is the bounded live diagnostic matrix below, not additional
speculative consumer plumbing while coverage is unproven.

## R5B-R1 live visibility closure and R6A capture-only candidate

Owner manually closed the pausing UI before changing view. Front/side/back,
opaque pillar hiding one eye, restored visibility and indoor -> DiamondCity
save transition all behaved as expected in the Raw B UI preview. Submitted
FO4CommunityShaders.log (dev.2306): 279 diagnostic publication rows,
278 published/raw-ready, one false at frame 22095 epoch 14016 on
DiamondCity load; next frame 22096 epoch 14017 has matching directional
candidate. F4SE confirms both co-save loads in the same process.
184/184 directional rows match PS/material/depth/raster (117 exact keys
also present in independently throttled publication logs). All 274 MSS
scope samples qualify as immediate one candidates; record one=0, no COM.
645 ordinary flush OM rejections; signatures of all 6459 OM candidates
pass. Veto counts 0x41=2, 0x43=112, 0x4b=165; 0x08 is an output-state
rejection, not demonstrated B contamination. Coverage remains unproven.

R6A splits the existing OM rejection into a per-route detail mask
(1 missing PS, 2 class instances, 4 wrong RTV, 8 sample mask,
0x10 alpha-to-coverage, 0x20 blend, 0x40 B write mask). No change in
candidate predicate or production veto. Separate count of eye-hint OM
rejects. The opt-in capture diagnostic is an isolated OG 1.10.163 source
candidate, not proven safe/compatible in RenderDoc yet. It requires both
F4SRF_OG_EYE_CAPTURE_DIAGNOSTIC=1 and F4SRF_OG_EYE_PIXEL_PREVIEW=1,
loaded RenderDoc API export, neutral enabled Eye Color and disabled Eye
Lighting, same immediate context/device, original native tail fingerprint
and executable image checks, all three tail targets owned by RenderDoc,
existing semantic pass/PS witnesses, current RGBA8 RT7/OM state and actual
both PS signature metadata. Default still rejects RenderDoc. Mixed or
unknown wrappers fail closed; no new hook, no Exact Draw policy change,
no production lighting authorization. Requires CI and isolated live
preflight/capture with rollback before any acceptance. If the wrapper
owner or signature metadata is rejected, collect the exact result rather
than weaken the gate or repeatedly capture invalid frames.

## R6B-LITE evidence and R6B WARP evaluator candidate

Raw EID 4197 RT7 bytes independently verified: 8,294,400 bytes, SHA256
b039a84bbefaa4100c2fb43c90b97d3ab27f3785cc58dd5f47e023a03c0477d1.
3757 exact B=255 texels in two components: 1343 (x819..863,y470..506),
2414 (x967..1034,y476..518). All four newly labeled eye points actually
lie in the first component. Right-screen component still lacks independent
Pixel History. Reported later mask: 3492 exact, 265 fractional, 0 added;
4296/4662 RT7 hashes identical, but MRT3 changes after 4197. Late blend
is a hypothesis, not yet localized to a fractional pixel/EID. Exact B=1
reader excludes fractions; does not certify surviving markers. EID 3569
precedes Eye Draw and changes R, not B, at reported edge point.
DXBC 4662 hash verified, unshadowed ambient directional family, no RT7 SRV.
Raw CB dumps and enumerated SRV list do not establish event constants or
register indices beyond independently verified reflection. Replay cannot
bind new SRVs with available local API. Older reflection literal experiment
is independent; not a runtime binding or GGX result.

R6B adds only a synthetic WARP evaluator test using shipped VanillaPBR and
CharacterReadSemanticEye. Actual b7 controls + RGBA8 SRV, positive nonzero
GGX, neutral/zero/double, roughness extremes and all 255 non-marker byte
codes, invalid certificate/ABI/resource/extent and wrong-class negatives.
No runtime DFLight change, no SRV reservation, no production authorization.
CI pending; not a captured-scene replay. Do not weaken full-writer veto.

## R6B-P — independent MSS Eye material response candidate

Reference study: owner-supplied ShaderEngine Custom v1.43 HachiToon package,
not included in the public engine tree. Observed eye prepass controls alter
native gloss and reflection channels and mix secondary emission toward albedo.
No third-party source or assets copied; shader-package licensing not established.
F4SRF independently exposes three distinct, default-neutral session controls:
MRT3.x gloss attenuation, MRT3.y reflectance-input attenuation, and MRT4.rgb
componentwise emissive floor from final linear albedo. The latter preserves
larger authored emission; it is not a guaranteed final brightness or ambient
light floor. No native material ID or MRT4 alpha/AO change. These controls
are not a final GGX lobe multiplier; F0 floor/Fresnel can leave specular.
Only existing admitted OG MSS opaque/cutout Eye variant reads new parameters.
No native Eye changes, no new role authorization, no Sclera claim, no new hook
or SRV, no RT7 consumer authorization. Existing Eye Lighting master enable
and Reset Eye NPR control session lifetime. Legacy four-argument setter calls
return new material inputs to neutral (compatibility/reset semantics). b7
preserves 288-byte prefix and appends 16-byte EMR1 extension. Selector checks
request vs published response parameters and permits material-only requests.
WARP helper and actual stock permutation reflection tests added. R6B GGX fixture
C4456 shadowing repaired (CI #248 failed before GPU execution). No live or
CI acceptance yet. Next validate material-only selection with Eye Color off,
neutral reset, one-at-a-time and combined controls, non-eye exclusions, and
emissive/SSGI/Bloom effects. Keep RT7 diagnostic path and all writer vetoes.

### R6B-P validation follow-up

CI #249 (48633227490) stopped at one SharedData.cpp clang-format
violation; ae50ccf matches the exact CI-formatted blob. Independent
audit found VerifySubstrateABI also requires a complete field inventory
and exact member count: add the four EMR1 members to that inventory,
not merely the existing stock permutation field-use check. Extend the
existing bounded MSS selector trace with requested material values.
No new runtime authorization or capture exception.

First live validation uses an ordinary non-RenderDoc session with RT7
preview disabled; existing capture diagnostics require Eye Lighting
disabled and are not authorized for non-neutral response settings.
Confirm Eye Color off, Eye Lighting on, individual material-only
requests and restore to neutral. Compare same-view ordinary images,
verify actual bound/restore logs, distinguish requested settings from
GPU readback. Emissive floor is a secondary material contribution;
bloom/SSGI interaction and final brightness are not yet certified.

### CI #251 — WARP fixture staging correction

CI 48634474375 passed lint and Windows Release plugin compilation, then
failed one of 18 unit tests (FaceTransportViewWitness). No assertion text
was present, so the precise failing assertion is not established. Source
inspection confirms the new GGX fixture pointed at package/Shaders even
though Common/BRDF.hlsli and Common/SharedData.hlsli are supplied by the
pinned shared submodule through ShaderStage. Use the merged shader root,
explicit staging dependency and directory checks. Preserve all numerical
assertions; make assertion failures non-interactive and print diagnostic
GGX values. CI unit invocation is verbose. No production rendering change.

## R6B-P live partial / R6B-A normal activation candidate

Owner reports dev.2314 color positive control works after legacy dynamic
opt-in, with Shinano_Eye explicit eye.eyeball identity and Bound/Restored
reported by the local executor. Owner screenshots show strong brightness
response with Emissive Floor 1, but Eye Color and Eye Lighting are both
on in that sample; gloss/reflectance reported visually ineffective.
Do not claim independent material-only binding or GPU MRT readback:
latest detailed log not available to reviewer at this point. No final
GGX consumer authorization. No asset changes requested.

Remove F4SRF_OG_EYE_DYNAMIC as a normal-use gate. Capability is restricted
 to the existing exact 1.10.163.0 supported runtime. Install the same
RestoreGeometry lifetime hook at startup on that runtime; only establish
immediate semantic witnesses when a live Eye request exists (or optional
observation is enabled). Existing command-buffer identity, actual record,
pixel permutation, shared data, native tail, device/context, bind and
restore gates remain unchanged. Defaults are off, session controls retain
reset behavior. Optional observation, RT7 preview and wrapped capture
remain diagnostic-only; no new environment variable or TOML key needed.
UI separates color request, lighting request and material response request;
GPU applied remains unverified. CI and normal-launch live acceptance pending.

## R6C-03 — authored reflection source and class diagnostics

CI #254 rerun passed at 6020fe1. Normal-launch candidate dev.2315,
merge checkout a8fb6d16fb76329e9e71f4e4bfacc76f11f018ca, artifact 16464799263.
Owner R6C-02 A/B/C/D asset testing retained texture artwork but did not
find a strong moving cube pattern. Owner subsequent same-view Live Off/On
screenshots show localized differences in iris highlight shapes, not just
overall brightness. This supports testing authored environment selection,
not proof of its source or Class 254. D uses original Type 16 NIF with
diagnostic high reflection BGSM; actual class still unknown.
Stop procedural highlight and MatCap development. Preserve existing Eye
Color and Emissive, RT7 diagnostic-only, no forced class change.

Add two existing Vanilla PBR fullscreen debug modes (append 7 and 8;
preserve 1–6). Mode 7 displays the class sample consumed by Composite
(254 green, 255 gray, 253 yellow, other blue); this is NOT semantic eye
identity or a producer witness. Mode 8 displays actual EnvironmentSample
branch selection (no sample black, authored/fallback green, live blue).
A sampled but black cube remains marked; selection does not prove a valid
texture or nonzero final contribution. Six existing debug exit sites use
their own class value. Both views compiled only in existing debug
permutations; no production reflection math, slots, ABI or hooks changed.
WARP palette tests exercise class buckets and all sampled/live combinations.
Next live: normal launch, D overlay, compare modes 7/8 and existing authored,
conditioned live and final environment views; then compare normal image
at Live On/Off and two camera angles. No environment variables required.
If class 254 is confirmed, test existing Eye Special Handling before
proposing any new source selector. If Generic, a separate qualified eye
identity contract remains required before an eye-only Composite override.
