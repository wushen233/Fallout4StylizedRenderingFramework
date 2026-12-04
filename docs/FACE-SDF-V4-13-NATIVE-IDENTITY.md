# V4-13 Native Character Identity and Hybrid Runtime

## Decision

Continue the isolated route C and preserve the frozen R10 runtime. No certified
ordinary opaque actor draw is available to enable the Session-only game receiver.
This change supplies an isolated GPU producer/consumer and reproducible replay.
Route B remains evidence-only. The installed game, PR #13 and PR #15 were left
outside the experiment. OG is the first runtime target; NG/AE remain Native.

## A. Native identity evidence

Read the FO4 NIF block type/size/string tables against the installed TES5Edit
format definitions. In the loose shinano_cloth.nif with SHA-256
3ab27f0720f26c08f40cc1ccc090067ed98749876808f3f030f938d32587cb8f, block 504
is Cloth_sweater.0012, a BSSubIndexTriShape with 16,417 vertices and 27,030
triangles. Its skin reference is 505, shader 507 is BSLightingShaderProperty
and the alpha-property reference is -1. Shader 507 names
Materials/shinano_alt/Armor/defa.bgsm. The adjacent BGSM is version 2, alpha
1, alpha test enabled (reference 128), depth test/write enabled; blend
tuple is (0,6,7), which TES5Edit labels Unknown. Absence of NiAlphaProperty
does not override the BGSM alpha-test flag. This is unsuitable for the
ordinary opaque gate without a different eligible material and runtime proof.

The recorded MO2 selected profile is 开发. The sole loose provider found for
these exact two paths, shinano_alt_p, is disabled in that profile and in the
other enumerated profiles. This is disk configuration evidence, not an
in-process VFS winner or deployment check. No new matched capture exists.
Actual Actor reference, equipped Armor/ArmorAddon, VFS winner, final bound
shader classification and adjacent Shape identity remain unknown.
Do not enable the Asset or convert its material as part of this work.

## B/C. Ownership and regression

The source audit found existing RT6 Parallax/Face ownership and RT7 SSS
profile allocations in SubstrateSlots.h, and PrepassExtraTargets rejects
occupied/invalid slots. No spare color channel or MRT is presumed available.
Existing immediate and command-buffer routing identifies candidate draws
before shaded pixels are known. A robust GPU token requires target writes
and mandatory zero writes from every later winning non-target writer,
including depth, cutout and native variants. A draw match alone cannot
make the publication safe. No production RT, RT6/RT7 layout, UAV, snapshot
or render hook was added.

The WARP experiment uses a **2×1 R32_UINT ownership render target**, a separate
depth target, and a consumer with a 1×1 active viewport. CPU Matches and
Valid drive publication-local token 17. The GPU checks the exact token,
active bounds, real allocation and matrix witness before a single-term
replacement. A depth-occluded non-target leaves the front token intact.
A nearer replacement material clears it. A stale second mark outside the
active extent stays Native. Missing/size-mismatched resources, different
matrix, Face ownership, frame/view/generation/extent mismatch and invalid
light parameters all return the independently supplied Native term.
Native and Neutral match exactly in the fixture. The existing Face witness
is reused as a matrix comparison in the fixture only; it grants no RT6 or
RT7 use. No in-game Native/Neutral/NPR UI is enabled.

A possible single-sample R32_UINT allocation would cost 7.91 MiB at 1080p
before overhead. That is a design estimate, not an allocation or a forecast.
Existing GBuffer identities or stencil lanes need writer and consumer
coverage review before reuse. Alternatives include an independent token
with a producer scope where the complete writer set is known, or a
read-only isolated reference pass with explicit native depth equivalence.

## D/E. Capture / replay evidence

The prior Route B witness EID 14749 has native skin streams, CB9/CB10 and
prepass targets. It has no asserted association with Cloth_sweater.0012.
DFLight EID 42783 is a fullscreen consumer, not a native Forward geometry
submission. There is no proof of paired suppression and replacement for a
selected geometry draw. Depth/Stencil/Raster/Blend and signatures must be
checked again at the actual selected boundary.

Use tests/replay/v4-13-compile.py with FXC 10.0.26100.0 and a staged Shader
root from the same checkout. It compiles project DFLight with the archived
captured macro list and /Od. Set F4SRF_REPLAY_RDC to the original capture_3
and F4SRF_REPLAY_OUT to the output directory, then run v4-13-replay.py in
RenderDoc 1.47 Python. The analysis checks the actual PS and two RTVs before
comparing decoded locations as packed R11G11B10 words. The 24×24 rectangle
is isolated replay instrumentation. No proprietary shader bytes are tracked.

| Comparison at EID 42783 | Diffuse changed | Specular changed | Scope |
| --- | ---: | ---: | --- |
| Captured PS vs unmodified rebuilt Stock | 26367 | 29 | historical/recompile difference |
| Unmodified rebuilt Stock vs rebuilt Neutral | 0 | 0 | same-source/flags, exact target match |
| Rebuilt Neutral vs rebuilt NPR | 486 | 0 | all changes inside probe |

The 26367/29 drift reproduces without any experimental wrapper. The
remaining cause within historical source/compiler/flags was not isolated.
Exact same-build replay identity does not certify game-wide identity.

## F. Endfield research update

829 reads MetallicGloss t17 at material UV with global mip bias. Alpha is
inverted before feeding a later Spec Ramp coordinate. DiffRamp t6 has
two distinct LOD0 reads at y=.5, one with a clamped/remapped scalar and one
whose x derives from a normal/basis dot mapped from signed to [0,1]. The
second read uses a channel-derived scalar. t22 Spec Ramp has separate
coordinates and mixes its response with an existing specular term.
The first t6 read feeds both color and downstream channel-derived terms;
these instructions do not prove the authored row semantics.

829 Shadow LUT t21 samples adjacent columns separated by 1/32 and blends
by the fractional part of a coordinate scaled by 31. 180 uses the same
two-fetch LUT pattern but selects U or mirrored U for its own t18 SDF
lightmap and samples a separate t19 mask before the face response.
These are separable Profile capabilities: lighting evaluation, authored
lookup addressing, material gates and SDF-specific selection. Use an
original Ramp and separate material parameters. Pack host mappings export
sun chromaticity plus peak, RGB SH for ambient and distinct exposure.
Actual host normalization, irradiance volume fallback and point weights
remain unverified. No underlying asset or shader is incorporated.

## Stability, cost and concentrated acceptance

NVIDIA nvwgf2umx.dll+3D1B6F0 Execute Access Violation is open and unattributed.
Normal gameplay, RenderDoc capture/replay, and Streamline upscaling/frame
generation are separate test contexts. The engine D3D11 capture covers the
draws at issue; Temporal D3D12 is a downstream target. Keep temporary
SRV/RTV alias transitions explicit, unbind resources before writes, and
restore views, slots and state below the capture boundary. Latch allocation
and active extent separately before temporal reads. Changes to driver
settings or R10 are outside this experiment. There are zero new runtime
allocations, Draws or shader permutations from the isolated prototype.
Runtime CPU/GPU frame cost is unmeasured.

For the next session, choose one already-equipped known ordinary opaque
Shape with an adjacent control. Provide its actor reference/FormID and
Armor/ArmorAddon, and inspect the actual MO2 winner for mesh and material.
Capture one Engine D3D11 frame showing the two Shapes and depth overlap.
Include Prepass, actual IA/skin, Shadow, Lighting, Motion and any Forward
submission. The capture must correlate the Shape to draw identity, depth
ordering and the target pixel; if it cannot, add narrow draw attribution
diagnostics before opening the renderer path. Only after proving that
contract should the Owner test Native/Neutral/NPR and same-scene performance.

## ARCHIVED ENDFIELD / ENMS REUSE REPORT

Read-only sources were the archived main [f83edb7e](https://github.com/wushen233/Fallout4CommunityShaders-Endfield/tree/f83edb7ec7927ef3ccc434fd1aee3ab9d951c10c) and the B4 review [f99822de](https://github.com/wushen233/Fallout4CommunityShaders-Endfield/tree/f99822ded1f21587ec12bfd35c1578b6e808cf22). The local source archive's bundle and worktree manifest also preserve B1 1054517e, B2 c1265a97, B3 2a3eaf7f, local B4 c7cd5a2f (parent of the review snapshot), and declaration probe a6663fa4. The source archive excludes raw logs, captures, and build outputs. Current ARCH-01 crossover references are indexed in docs/rebuild/README.md. The older foundation audit in the local archive records OG build 1902 log samples showing Player classification for five Shinano eye parts, including blended brow and highlight. This is historical report evidence only.

| Disposition | Historical source and evidence | V4-13 consequence |
| --- | --- | --- |
| Reuse declaration semantics | EndfieldMaterialDeclaration.h and ReadEnmsMaterialRole in Endfield.cpp read a shape-local NiStringExtraData named ENMS.Profile. C++ matched face.face and seven eye subroles. | EnmsMaterialDeclaration.h preserves those spellings and adds cloth.cloth for the opaque Route C fixture. Runtime NIF discovery remains gated. |
| Retain offline validation reference | tools/enms_validate.py, tests/test_enms_validate.py and docs/enms describe face, eye, hair, skin, cloth, leather, metal and outline, external resource validation and shared templates. | The original 19 tests passed in an isolated export. Offline schema support grants neither runtime admission nor a GPU encoding. |
| Adapt actor and equipment resolution | Endfield.cpp classifies FindReferenceFor3D results as Unknown, Player, NPC or NonActor; MatchesEquipmentProfile requires a full diffuse path and checks techniques, decals and LOD. | Preserve classification as diagnostic evidence. A reused texture can match several actors and materials. Authorization requires the exact actor reference, shape and material instance in the active publication. Old equipment eligibility permits clipping, which exceeds the current plain opaque scope. |
| Adapt recording and diagnostics | ShaderSubclassHooks.cpp builds lane requests for immediate and command-recorded routes. DFPrepass.hlsl decodes the lane for Character Parts, Actor Ownership and Material Role views. EndfieldLifecycleOGTests.cpp covers legacy lifecycle contracts. | Record per-draw identity and bind it to a valid publication at replay. Baked classifier results can outlive equipment or view changes. Debug must distinguish semantic classification, draw qualification and the pixel winner. No game debug path is installed by this change. |
| Replace transport | PrepassLaneContract.h packs material role at 1/4096 with four bits and face yaw at 1/8388608. PrepassExtraTargets.cpp owns the legacy extra MRTs. DFPrepass writes the auxiliary lanes, with legacy RT7 / t70 reads by Endfield.hlsli and deferred consumers in DFLight and DFComposite. | Keep current RT6, RT7, matrix, Shadow and Ambient contracts. No reuse of float bitfields, RT7 format, t70 slot, or legacy MRT lifecycle. Isolated UInt ownership tests require the depth-winning pixel and all participating writers to agree. |
| Keep B4 face review separate | docs/endfield-face-sdf.md and the B4 shaders concern legacy face eligibility and head-orientation data. | Current Face SDF keeps its R10 contract and excludes the same directional contribution from the Character prototype. |

Actor ownership class describes the object category. Exact actor instance, shape instance and material instance identify the draw. Semantic role selects a material family. An external profile supplies parameters and may be shared. None identifies the depth-winning pixel; that comes from GPU publication. The receiver owns only the eligible directional diffuse replacement, within that publication.

The local Cloth_sweater.0012 block 504 has zero linked Extra Data blocks and the NIF string table has no ENMS.Profile. Its Alpha Test BGSM also fails the plain opaque gate. The isolated WARP path now uses the resolved cloth.cloth role for admission, and rejects a closer undeclared draw before testing a second, different material instance. CPU tests keep shared-role actors/shapes distinct and exercise the Face exclusion. The full fixture passed with MSVC /W4 /WX and D3D11 WARP draw/readback. The next capture should use a verified plain opaque target, its exact equipped reference and winning providers, and a neighboring native control. Until then the runtime remains Native.
