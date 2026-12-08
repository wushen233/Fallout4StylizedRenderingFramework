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
