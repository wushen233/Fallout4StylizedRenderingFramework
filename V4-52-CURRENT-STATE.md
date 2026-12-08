# V4-52 — VANILLA EYE FOUNDATION & FIRST NATIVE EYE COLOR REVIEW

Updated: 2026-12-08 (Asia/Hong_Kong)

## Scope and baseline

- Continue from the accepted static Eye Color candidate dev.2276:
  source `afb34f1d0ab2eae78f4d71e475ffbbcb9902afa2`, CI 48041389930
  SUCCESS, artifact 16159932489.
- R12 remains **PARTIAL ACCEPTANCE** because its Dogmeat Command Buffer and
  same-Generic-PS negative controls were not observed. This does not block
  vanilla Eye development. R1 did not repeat R12 tests or its stability A/B.
- TRIEyeMovementFramework and eye Morph compatibility remain **DEFERRED**.
  Shinano UV analysis and Face SDF RG Swap are out of scope.
- No formal character assets were edited, copied into the repository, or
  uploaded. No merge or formal release occurred.

## Verified vanilla records and assets

- Female: Myrna, `NPC_:Fallout4.esm:00002CBF`, uses the unoverridden Eyes
  HeadPart `FemaleEyesHumanBrown`, `HDPT:Fallout4.esm:0014EC28`, with model
  `actors\character\characterassets\faceparts\femaleeyes.nif`.
- Male: Moe Cronin, `NPC_:Fallout4.esm:00002CB2`, uses the unoverridden Eyes
  HeadPart `MaleEyesHumanBrown`, `HDPT:Fallout4.esm:000209F4`, with model
  `actors\character\characterassets\faceparts\maleeyes.nif`.
- Both HeadParts reference the stock eye texture set. The unmodified NIF,
  `Eyes.BGSM`, and DDS providers resolved to official Fallout 4 BA2s in the
  isolated profile. The source profile had Community Fixes Merged texture
  overrides and an Avatars Race override, so it was not accepted as a vanilla
  provider baseline; the isolated copy disabled those two providers.
- Female and male NIF hashes and asset-provider/index evidence are retained
  outside the source repository under the local
  `analysis/ShinanoNativeAssetNormalization/evidence/` directory:
  `v452-stock-asset-hashes.json`, `v452-vanilla-profile-asset-index.json`,
  `v452-vanilla-profile-xedit.json`, `v452-npc-headpart-records.json` and
  `v452-male-eye-candidates.json`.
- Separate female Wet, female AO, and male Wet/Lash extra parts were found in
  records and must not be conflated with the primary Eyes HeadPart.

## Community source and local API audit

- The project uses `extern/CommonLibF4` at
  `54b3909912a5734d2944f739651059af8972f25c`, with nested
  `lib/commonlib-shared` at `5408d22adf937cc00e0ccd4bdeef66021172884d`.
- The checked `BGSHeadPart` definition provides `HeadPartType::kEyes = 0x2`,
  `extraParts`, `textureSet`, `ChargenModel`, and `formEditorID`. `TESNPC`
  provides `GetHeadParts(bool a_alternate = true)`,
  `GetAlternateHeadPartListMap()`, and `GetRootFaceNPC()`. `TESObjectREFR`
  exposes `GetFaceNode()`, `Get3D()`, `Load3D()`, and `Set3D()`; `BSFaceGenNiNode`
  inherits the scene-graph node, and `NiAVObject::GetObjectByName()` performs
  exact object-name equality.
- The gap: this Fallout 4 `BGSHeadPart` has `formEditorID`, but no Skyrim-style
  `partName` member or documented HeadPart-ID-to-FaceGen-child mapping.
  `GetFaceNode()` and `GetObjectByName()` alone do not prove that a node is
  owned by a specific current HeadPart. The local `TESNPC` API covers
  alternate HeadParts but does not, by itself, cover LooksMenu/F4EE overlays.
  Local F4SE `CharGenInterface.cpp` demonstrates a distinct overlay list via
  `HasOverlays()` / `GetOverlayHeadParts()`; that effective list must be
  accounted for before claiming the live actor identity.
- The Skyrim RaceMenu approach is a useful design reference only: it resolves
  current HeadPart to a FaceGen node child by the Skyrim `partName` key. That
  key/API contract is absent from the checked FO4 structure, so the Skyrim
  mechanism is not transplanted as-is. HeadPart Enhanced source was not
  installed into the workspace; its documented `GetRootFaceNPC()` and 3D
  rebuild lifecycle are design references, not a tested FO4 implementation.
- The current renderer observer can report native feature/flags, PS identity,
  and Immediate/Command Buffer path when the target draw is actually seen.
  `CharacterInspector.cpp` already calls
  `TESObjectREFR::FindReferenceFor3D(geometry)`, but then filters to
  `PlayerCharacter` and emits `actor_ownership: player`. This is a reusable
  owner-resolution seam for a bounded NPC diagnostic; it is not current
  Myrna/Moe evidence and does not directly identify which HeadPart supplied
  the geometry. No production pre-draw owner cache, invalidation hook, or FO4
  assembly callback was established from existing source.
- The user-provided Dynamic Cubemap F4 source was not found in checked local
  workspace paths. The existing F4SRF `features/DynamicCubemaps` feature is
  not that plug-in; it manages generated environment/reflection cubemaps and
  did not establish `EyeCubeMap` material classification. Nexus download was
  not attempted. GFXBooster/F4GFXBoosterShaderDB was likewise not present in
  checked local paths and is not required to continue Eye Color.

## Reuse audit

- `src/Render/NativeEyeIdentity.h` and `ShaderSubclassHooks.cpp` use the
  native LIGHTING `kEye` feature and `kEyeReflect` property flag, while ENMS
  remains an explicit declaration input with conflict checks. Shape names and
  texture paths are observer hints only; they do not grant the production
  Eye role.
- `src/Render/ShaderInjectionVariants.cpp` prepares an asynchronous MSS
  semantic Eye variant from the observed native descriptor and keeps it in a
  separate `semanticEyeDraw` key. `ShaderSubclassHooks.cpp` currently leaves
  b2 marker writes disabled (`writeEye = false`). The early marker experiment
  is historical and superseded by the MSS variant route.
- `package/Shaders/FO4/CharacterPrototype/CharacterColor.hlsli` contains the
  existing `CharacterEyeMaterialColor` transform and ABI `0x454D4331`.
  `package/Shaders/FO4/VanillaPBR.hlsli` already implements Eye Special
  Handling including the Eye roughness/F0 behavior and existing live
  environment exclusion. R1 adds no new Eye lighting, reflection, highlight,
  or MatCap algorithm.
- Route evidence from Shinano does not transfer to Myrna or Moe. The earlier
  R12 observer recorded its own semantic route/path, but neither vanilla actor
  reached a rendered test scene in the V4-52 attempt. Vanilla Immediate versus
  Command Buffer is **UNKNOWN**.

## Runtime observations and limit

- This checkpoint used the isolated `F4SRF-V4-52-Vanilla-Eye-Test` profile,
  OG runtime 1.10.163, no RenderDoc, and no saved-game load. It did not issue
  any Eye Color API request or reach Myrna/Moe in a visible 3D scene.
- One Dynamic-enabled startup ended at about 40 seconds in
  `nvwgf2umx.dll` with an access violation before any Eye request. It was not
  a `DXGI_ERROR_DEVICE_REMOVED` report and is not attributed to Eye Color.
  The Dynamic-disabled control reached the main menu and was normally exited
  after Harness observed 852 frames. This is bounded setup evidence only;
  R1 starts no driver study and repeats no stability matrix.
- Device log and crash artifacts remain local in the Fallout 4 F4SE log
  directory (`crash-2026-12-08-21-39-19.log` and
  `FO4CommunityShaders.log`); they are not copied into the repository.
- The active Game process is closed. MO2 remains open on the isolated copied
  test profile. The original profile and saves were not edited.

## Decision and next concentrated acceptance

- R1 is an **OFFLINE FOUNDATION CHECKPOINT**, not a vanilla Eye implementation
  acceptance and not production qualification. Existing static Eye Color
  code stays at dev.2276. No source code was changed because the actual
  vanilla actor-to-geometry owner and Renderer Route are still unverified.
- The precise missing capability is a reliable, lifecycle-aware mapping from
  the actor's effective (including overlay/alternate) Eyes HeadPart identity
  to the geometry submitted by its FaceGen tree, plus proof of whether that
  draw is Immediate or Command Buffer. The checked FO4 APIs expose the actor
  FaceGen node and head-part lists separately but no direct link between them.
  Do not substitute `geometry->name`, NIF path, texture path, index count,
  actor name, or generic PS ID as production authorization.
- At the next single concentrated vanilla session, observe Myrna and Moe only
  after `loaded=true`, 3D present, visible/in render range, and an actual Eye
  draw. Record effective HeadPart/overlay identity, native material feature
  and flags, PS descriptor, owner evidence, and route. Then reuse the existing
  MSS resolver/lifetime/cache and Eye Color algorithm for Green, Magenta, Off,
  Reset, Generic restoration, and one reliable non-target exclusion. If both
  positives pass, add remaining color parameters in that same acceptance
  session. Numeric b7 GPU readback is not required for this stage.
- If the actor-to-geometry association remains unavailable, keep the native
  Eye role on the existing runtime evidence boundary and report the missing
  source/runtime contract; do not introduce a per-draw recursive graph walk or
  an unbounded pointer cache.

## R2 targeted NPC observation

The OG Harness test export accepts a standalone numeric request
`{"observeEyeRef": <reference FormID>}`. Call it after Harness confirms the
actor is loaded and visible. The request checks for 3D and a FaceGen node on the
game thread. Use the actual reference returned by Harness, rather than the
Myrna or Moe base FormID.

Each arm allows up to 300 frames, 2048 candidate owner lookups, 64 unique
prepass rows and 32 Immediate route rows. The startup observation window does
not limit this path. HeadPart rows report the CommonLib effective-list snapshot,
including alternate parts. The snapshot still needs correlation to the draw.
Command Buffer rows report bake evidence. Replay submission remains unverified.

The diagnostic uses the existing prepass hooks and does not grant Eye Color
permission, extend descriptor admission, or change the CharacterInspector Shoes
registry. The dev.2276 runtime candidate is the rollback baseline.

## R2 live evidence and declared Immediate variant

CI 48088090423 passed for diagnostic commit
`abac95c7f5f20ba6c620acca2539c7aa0ea2accb`. Artifact 16182895328 is dev.2279.
The verified archive SHA-256 is
`6a3916ffa65f8e1eab8fb189b81fd170f0d52a676e7f86a333decc2c32cf4447`.
The verified deployed DLL SHA-256 is
`83313f52a0ef259cb5a56ae489467713fa26e2a938c768b4d4b8b596f72e1d8b`.
The overlay is enabled only in the isolated Vanilla Eye profile. dev.2276
remains available for rollback. The session used OG 1.10.163.0, QASmoke,
Dynamic Selector off and no RenderDoc. The game exited normally.

- Myrna ref `FF001031` loaded and was visible. The effective Eyes HDPT
  `0014EC28` and the owner-resolved geometry both reported the exact identifier
  `FemaleEyesHumanBrown`. The primary geometry had lighting feature `0x1`,
  flags `0x8190400283`, and `kEyeReflect=false`. NativeEyeIdentity denied
  Eye Color. Immediate descriptor `0x0100101E` normalized to PS
  `0x01000006`, observed on renderer route 5 (DrawDynamicTriShape).
  The same geometry baked descriptor `0x101E` with PS `0x6`. Actual replay
  of that baked record remains unverified.
- Moe ref `FF001059` loaded and was visible. The arm captured the effective
  Eyes HDPT `000209F4`. It captured bake rows for Wet and Lashes and no
  attributable primary eye prepass row. Male primary feature, flags, shader
  and route remain unknown. Check the sampling filter and preexisting baked
  record lifetime before another run.
- Wet and Lashes reported no Eye Color identity. Selector-off observation
  does not establish exclusion with a dedicated Eye variant bound.
- The first run reached both actors but skipped the arm because the local
  runner read the wrong level of the Harness ref object. The corrected run
  captured both screenshots and arm responses. Evidence remains local as
  `v452-r2-runtime-first.json`, `v452-r2-runtime.json`, `v452-r2-live.log`,
  and `v452-r2-{Myrna,Moe}.png`.

The follow-up source adds an exact `0x01000006` Immediate MSS variant for
valid explicit ENMS Eye declarations. The shader allows the observed
additional alpha mask permutation while retaining the existing Eye transform,
b7 admission and scoped Generic restore. The original `0x106` path retains
its existing identity rules. This does not grant stock automatic identity,
enable a Command Buffer replacement, or declare any actor asset.
Green/Magenta, Off/Reset and Generic restore for both vanilla actors remain
unverified. A declaration-only test would need to tag the actual instantiated
FaceGen geometry. Tagging a model file alone does not prove that the NPC
uses that geometry at runtime.

## R2 functional run

CI 48094703293 passed for `7e6454ce9b2574a9292a21f88040e915c9b67869`.
Artifact 16183749875 (dev.2280) was verified and deployed only to the isolated
Vanilla Eye profile. Deployed DLL SHA-256:
`c083ac46a11da75be63374342710c07ff4bb948c4c9835590f1aa0b2946da6c6`.
dev.2276 remains available for rollback.

- Myrna's isolated FaceGen copy adds one NiStringExtraData block to
  `FemaleEyesHumanBrown` (block 46). Reloading the copy verified all other
  original fields and unparsed block remainders. The live renderer confirmed
  explicit declaration and Eye Color admission on the actual
  `0x01000006` Additional Alpha Mask Immediate draw.
- With Dynamic Selector enabled, Green transitioned from Pending to Bound
  after prewarming. Magenta also bound. The log records b7 publication and
  Generic PS restoration. Off recorded Disabled. Reset returned disabled
  default parameters through the API. No restore ownership loss or failure
  was logged.
- The fast capture frames came before the rebuilt actor was visibly drawn.
  The later captures could not be correlated to the Immediate binding.
  Visible Green/Magenta and Off/Reset equivalence remain unverified.
  Neutral, Brightness and Saturation were withheld pending visual positives.
- During active color requests, Wet, Lashes and Face rows had no Eye
  authorization. Wet and Lashes were seen at Bake. These rows do not prove
  their final replay PS binding. No attributable Eye AO draw was captured.
- Moe's stock FaceGen contains the exact primary shape
  `MaleEyesHumanBrown`. Re-enabling the loaded test reference exposed the
  actual owner-resolved main eye matching effective HeadPart `000209F4`.
  Its feature was `0x1`, flags `0xa190400283`, and EyeReflect false.
  Route 5 (DrawDynamicTriShape) used descriptor `0x0100101F` and PS
  `0x01000007`. Bake used PS `0x7`. Actual final replay remains unknown.
- The male follow-up source admits the observed Immediate PS only with
  the existing valid explicit Eye declaration. No male test asset was
  deployed and no male bind or color response has been validated.
- Both samples support exact HeadPart Editor ID correlation. Automatic
  production authorization still needs proof of unique ownership in the
  current FaceGen subtree and invalidation on 3D changes. It remains off.
  The functional runs exited normally and saved no game state.

Local evidence: `v452-r2f-rebuild-live.log`, `v452-r2f-live.log`,
`v452-r2f-runtime.json` and the per-case logs in the V4-52 evidence directory.

## R2 visual acceptance on dev.2281

CI 48100605219 succeeded for `6f14a8e7cc49371e3e71b3617aec73a676be4452`.
Artifact 16188640035 was verified and deployed to the isolated Vanilla Eye
profile. Deployed DLL SHA-256:
`1b9e69612b428fb22e7b75c2e5471cd35875b37b37b1aadd1156e45221f5fb0b`.
Both declaration-only FaceGen overlays were active. Moe's original extra-data
references were preserved and one ENMS declaration was appended to the exact
primary eye shape. Reload verification found no other original block field
or unparsed remainder changes. dev.2276 remains available for rollback.

Both actors ran in one OG QASmoke session with Dynamic Selector enabled and
RenderDoc absent. The game exited normally. For each actor the camera stayed
fixed across Green, Magenta, Off and Reset. Capture bursts sampled both fade-in
and fully visible frames.

- Moe showed visibly green and magenta eyes in the earliest fade-in frames.
  His `0x01000007` Immediate draws recorded Bound and Restored for both
  requests. Fully visible frames showed stock eye color while the color
  request remained active. Off recorded Disabled and Reset returned disabled
  defaults. Both fully visible Off and Reset sequences showed stock color.
- Myrna's `0x01000006` Green request encountered Pending during the short
  Immediate window in this run. dev.2280 previously recorded Green Bind and
  Restore. Magenta bound and restored in this run. Its first captured frame
  lacked visible eyes and later visible frames were stock. Female visual
  acceptance remains open.
- The visible male response proves that the compiled male color consumer
  can affect final eye pixels and that the parameters reached it. Across the
  live log b7 publication and Generic PS restoration were observed and no
  restore failure or ownership loss was logged. Diagnostic output is capped.
- The identified transition is between the early Immediate binding and
  the fully visible stock-color frames. For example the female Green window
  started at frame 5236 with Pending and the same geometry baked PS `0x6`
  at frame 5242. For Moe the target baked PS `0x7` after the early
  Immediate draw. The capture and log comparison does not identify a replay
  submission for those records or establish that replay overwrote the color.
  A record-to-submission witness would resolve that specific gap.
- Stable visual acceptance remains partial for both actors. Automatic
  identity authorization and the follow-up parameter and negative controls
  remain pending until the stable color output is verified.

Local evidence: `v452-r2v-runtime.json`, `v452-r2v-live.log`, per-case
logs and PNG bursts, and `v452-r2v-eye-detail.png` in the V4-52 evidence
directory.

## R3 Command Buffer Eye Color

CI 48119348422 produced dev.2284 (artifact 16196087599) from
f273403b44ddfc32462f418acb9647fa5a33cfa3. In the isolated OG QASmoke
session, Myrna's authorized record replayed with actual record and slot
witnesses and a matching fingerprint. Color requests logged MSS Bind and
Generic Restore. Off logged Disabled and Reset returned the defaults.
Both fully visible actors still showed stock eye color. The game exited
normally. The bounded witness log did not tie each capture to a replay
draw, and the RenderDoc attempts did not produce an RDC.

The follow-up corrects a compile gate. Replay PS 0x6/0x7 lack both native
alpha flags used by the old gate, so their semantic variants omitted the
Eye Color consumer. The MSS permutation define now admits the consumer
without enabling the native Additional Alpha Mask path. Runtime binding
still requires the existing Eye authorization and exact replay witness.
Bounded logs include the effective defines and record/slot on bind.

Local incremental plugin build passed. The local test matrix was stopped
due to CPU load. Stable visual acceptance and replay exclusion remain open.
The dev.2276 and dev.2281 rollback baselines remain available.
