# F4SRF Project Status

## Frozen baselines

- V4-10 OG Deferred Face SDF: accepted experimental baseline
  `5e6dd2fc1d76d8a3491b83102be1264ee5658f9a`; PR #13 remains separate.
- V4-12 isolated prototype: accepted at
  `cf8f4fff4f68b096689f55d94992246b1edddca3`.
- V4-13 through V4-44 continues on Draft PR #16. Do not merge PR #13,
  PR #15, or PR #16 without Owner review.

## Active development

- Branch: `feature/v4-12-hybrid`, Draft [PR #16](https://github.com/wushen233/Fallout4StylizedRenderingFramework/pull/16).
- Accepted OG experimental runtime: `v0.6.0-dev.2256` at
  `fcad353ef626ed7a3fc429ee58357098f24b8576`.
  [CI 47545216825](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47545216825) passed.
- V4-46R1 live: Legacy, Chromatic and Scalar Hair Diffuse passed functional review.
  Color Influence and Skin/Hair coexistence have preliminary live evidence.
  Hair Specular remains partial. Actual 176-byte directional GPU binding/readback
  and Strict Skin writer authorization remain open.

## V4-47 Material Color and Indirect Lighting

- Hair Ambient uses the existing OG SSGI Composite view publication and scoped
  t70 binding. ABI SAM2 stores independent Class 5 Skin and Class 1 Hair controls.
  UI and the versioned test export share the revision and retirement state.
  Class 1 is an experimental material preview.
- Upstream reuse: the effect changes only reconstructed diffuse ambient addback.
  Native subtraction, AO, SSGI bounce, IBL and Skylighting inputs, specular,
  Face Ambient priority, and SSS processing remain in their existing paths.
  No new render pass or texture is required.
- WARP covers the SAM2 Hair/Skin selection, Hair-only request, Face precedence,
  and the existing SAM1 Skin fixture. Actual Composite consumption and live
  screenshots require the V4-47 candidate.
- V4-47R1 Hair Material Color is wired into the OG textured, non-blended
  DFPrepass variant after native RGB evaluation and fade. The FO4-only b7
  extension preserves the first 208 bytes and uses the existing prepass upload
  and VS/PS/CS bind. The upstream b6 feature layout stays intact.
- The transform operates in the evaluated native Base RGB domain. DFLight
  samples Base through t0 and DFComposite passes Base RGB into SSGI as linear
  albedo. The preview adds no transfer conversion and preserves the native
  alpha/write contract. Active Texture SRV and Base RTV/SRV view formats still
  require one live capture. Brightness is 0–2, saturation and tint are 0–1.
- FXC reflected the b7 extension at offsets 208–239 on the representative OG
  Hair pixel shader. Blended OG and non-OG variants did not consume it.
  Targeted WARP verifies neutral, brightness, desaturation, tint, alpha
  preservation, and invalid-parameter fallback separately.
- Hair specular reuse audit: the C++ b6 HairSpecularSettings segment at offset
  704 exists, but no FO4 writer or HLSL consumer was found for those fields.
  DFLight uses the native shifted-lobe constants. A Width experiment should
  start from the native lobe exponents and retain both existing lobe inputs
  and visibility, pending a verified resource and variant contract.
- Material Shadow LUT remains a WARP model. A material-local application point
  and scoped production SRV/sampler ownership are still open.

## Hair NPR V1 acceptance

| Module | Source and automated evidence | Live functional | GPU capture accepted |
| --- | --- | --- | --- |
| Direct Diffuse | Runtime receiver and WARP | Legacy, Chromatic and Scalar passed on dev.2256 | Open for the live 176-byte receiver |
| Specular Tint/Strength | Runtime receiver and WARP | Partial on dev.2256 | Open for isolated direct-specular output |
| Material Color | OG Prepass b7, representative FXC reflection and WARP | dev.2258 daylight brightness, saturation and tint response | Open for b7 and Base view formats |
| Hair Ambient | SAM2 Composite and WARP, V4-47 full CI passed | dev.2258 daylight intensity and tint response; Skin-only and combined sampled | Open for live t70, Face precedence and restoration |

Hair NPR V1 is experimental. Performance, strict material identity and
production readiness remain open.

## V4-48 shading assessment

- The Directional path has a verified Hair lobe and external visibility, but
  the lobe is already a lighting contribution. A material LUT must operate
  before that contribution or in a reconstructed material-color candidate.
- Composite provides Base Color and a bounded reconstructed ambient contribution.
  The IBL path replaces Y in the native DALC YCoCg response. A LUT-derived
  ambient candidate must apply the changed Base Color to both terms before
  recombining, then reuse the original fit and AO. Native subtraction and SSGI
  bounce retain the original inputs. No RGB division is needed.
- The host owns Linear Clamp s13. The existing automatic sampler binding is
  target-specific. A Composite or Directional LUT needs an explicit scoped
  sampler contract plus an independently verified SRV slot. Two bilinear
  fetches and B-slice interpolation are the starting model; manual trilinear
  Load would require up to eight reads and corresponding sRGB behavior checks.
- The OG Directional Hair branch derives its diffuse response from the first
  shifted lobe as well as NdotL. The second lobe supplies direct specular.
  Width should first scale only the second lobe exponent with an exact
  multiplier-one bypass. Shifting the first lobe would couple to diffuse
  and is outside the initial specular-only experiment.
- V4-48 Width is wired into the second OG DIRSPLITS2 BlendSplit lobe through
  the existing 176-byte receiver. The previously unused HairSpecularTint.w
  contains the width multiplier. An absent/invalid value or width 1 preserves
  the native exponent. The first lobe, shift, external visibility and ambient
  specular keep their existing paths. Width is independent of Tint/Strength.
- dev.2258 came from source `052e1af2dd0267e1aa5b45e26e4764e2f7d9b723`.
  [CI 47552225142](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47552225142)
  passed, and the internal ZIP SHA-256 is
  `c11e8f46a0cc753414823afd4103e2a561fce748ef91fc69447e5a8761505f95`.
  OG runtime compiled 2819/2819 shaders. Sixteen daylight captures include
  independent parameters, combined parameters, an experimental style and Native
  restore. The screenshot regions include temporal/pose variation. Backlight,
  indoor Hair Ambient, live GPU bindings, and exact Neutral identity are open.


## V4-48R1 Ambient LUT and Chromatic Ramp

- The Class 1 OG SSGI 2D Accumulator can opt into the original R5 cool
  transform. The renderer creates a 1024×32 RGBA8 sRGB immutable texture
  (128 KiB of texels) on demand and reuses it on the same device. No reference
  assets are packaged. Off or strength zero is the exact identity option.
- SAM2 retains 64 bytes. Its reserved header lane carries a validated LUT
  weight only after scoped t71 and host Linear Clamp s13 bind and readback.
  An occupied/foreign slot yields a zero LUT weight while retaining any
  admitted Hair/Skin Ambient controls. Existing publication and generation
  validation applies. Scoped capture restores both slots.
- Only the Class 1 ambient addback is affected. The candidate evaluates
  native DALC/IBL YCoCg reconstruction with the LUT-transformed Base Color.
  The original diffuse subtraction, fit, AO and SSGI bounce remain in the
  original path. Face Ambient wins. Enabled pixels can incur a second
  irradiance/probe evaluation; live GPU timing is open. The Directional LUT
  remains open because the Hair diffuse RGB lobe alone does not establish a
  material RGB replacement point before native visibility.
- Representative OG Composite FXC reflection with and without IBL reports
  t70, t71 and s13. WARP covers the LUT helper and LUT request admission
  including Class 5 rejection and out-of-range pixels. Actual Composite
  Draw readback, slot restoration, and IBL pixel response remain open.
- Chromatic Ramp V2 adds optional independent scalar threshold/width using
  previously unused parameter lanes. Legacy and V1 remain selectable. WARP
  covers divergent RGB and scalar results. Three-node and saturation-adaptive
  curves remain future experiments. Width is independent of Specular Color;
  Hair Preview Off or Reset returns to Native.
- Original session presets, linear RGB: **Soft Anime** uses Material
  brightness 1.0, saturation 0.95, white tint; color influence 0.35, Shadow
  (0.86, 0.92, 1.0), Light (1.0, 0.98, 0.94), scalar off, Ambient intensity 1.0,
  LUT off and Specular Width 1.10. **Cool Shadow** uses Material brightness
  1.05, saturation 0.90, white tint; color influence 0.55, Shadow
  (0.72, 0.85, 1.0), Light (1.0, 0.95, 0.86), scalar off, Ambient intensity
  1.0, cool LUT strength 0.35 and Specular Width 1.45. Neither preset has
  received live acceptance.

## V4-48R2 consolidated acceptance

- Reset All Hair NPR restores Hair Material Color, Direct/Ramp/Specular,
  Hair Ambient and the Ambient Color LUT. Skin and Face settings keep their
  existing requests. UI and Harness share the same reset operation.
- The Ambient Color LUT is driven by Base RGB, with no directional-shadow
  visibility input. Directional Shadow LUT remains outside this pathway.
- The second ambient evaluation calls the Skylighting probe accessor again,
  but that accessor caches SH per shader invocation, position and normal.
  Its ambient scale still runs MultiBounceAO with the transformed Albedo.
  IBL terms and probe-derived directional factors are candidates for reuse
  after numerical equivalence and live GPU timing. No optimization was
  enabled in this candidate.

### Dev.2261 live daylight checkpoint

- CI 47561173892 passed on `676fdfcb010e6361ccc5e6bdf5dadd9857ed687e`.
  The installed OG candidate compiled 2819/2819 shaders. Use dev.2261 as the
  daylight experimental checkpoint for Ambient Color LUT, Chromatic V2 and
  Reset All Hair. Width visual closure and broad V1.1 acceptance are pending.
- The isolated LUT Off/On/Off sequence produced mean screen RGB
  (131.57,108.65,72.61), (126.18,106.33,74.43), (131.52,108.56,72.51)
  inside the same hair ROI. LUT CPU bindings increased by 11 in 12 sampled
  frames on. These are screenshot-space and CPU results, respectively.
- V1/V2 with identical color controls yielded a visible daylight contrast.
  Width 0.5/1/2 established 26/27/27 scoped CPU receivers; the sampled
  daylight images did not establish a reliable width-only visual difference.
- Soft Anime and Cool Shadow were recorded with full parameter snapshots.
  Reset disabled all four Hair requests and left Skin Direct mode 3 and
  Skin Ambient enabled. Face SDF was already active in the scene; the log
  shows successful preview and Independent Cascade bindings in the session.
  Direct before/after Face request and pixel evidence remain open.
- The final requests were restored and Harness detached. Available physical
  memory fell below 12 GiB, so no RDC was attempted. Backlit and indoor
  controls, performance, strict identity, and actual GPU binding are open.

## V4-49 Eye foundation audit

- Native DFPrepass has Eye and combined Eye paths for albedo, geometry/index,
  and reflection/normal data. Vanilla PBR tags a guarded opaque Eye
  permutation as 254 and offers Eye-specific roughness and F0. The tag is
  evidence of that permutation, with material identity and iris/sclera
  separation still open.
- Prior EndfieldRace research identified Eye 69 PreGBuffer and Eye 30 Forward
  MatCap sampling. Use it to design an original response. First test the
  Vanilla PBR Eye controls, native highlights and depth as a baseline.
  A MatCap experiment needs verified iris coverage, coordinate orientation,
  and ownership of its additive term before runtime integration.
- Combined Eye already carries per-instance material index, smoothness and
  fade data. Their meanings do not establish iris/sclera ownership. Start
  with an existing Eye 254 Draw versus an adjacent native control, using the
  current Eye GGX Roughness and F0 (0.027) controls. Validate the actual
  iris/sclera split and preserve alpha/depth before considering a MatCap
  candidate. No production Eye hook was added at this checkpoint.

## V4-49 Eye Material Color implementation

- Accepted Hair checkpoint: dev.2261 daylight experimental evidence. Width,
  isolated specular, backlight/indoor, GPU bindings and performance, Face
  exclusion, and strict identity remain separate acceptance items.
- OG Eye Material Color is session-only and defaults off. Vanilla PBR must
  contribute its Prepass permutation. The existing 254 producer retains its original gate. The Eye Color consumer
  is limited to textured, non-combined, non-blended Eye, excluding Face, Skin, Hair,
  dismemberment, instancing, terrain, and special screen/depth paths.
  The transform edits evaluated Base RGB only, after native fade. It applies
  to the whole admitted draw surface. No iris, sclera, pupil or cornea mask
  is inferred from class 254. Vanilla PBR's Eye Special Handling toggle gates
  shading, while the shader contribution gates the class write.
- Shared b7 keeps its 240-byte prefix and appends 32 bytes. Vanilla PBR UI
  offers Neutral and Reset; the existing versioned test export accepts a
  standalone eyeMaterial object. Eye settings and resets are separate from
  Hair, Skin and Face.
- Existing Eye GGX roughness, F0 0.027, smoothness and native reflection remain
  the baseline. No new specular response, ambient contribution or MatCap is
  active. SSS, Skylighting, SSGI, IBL, Dynamic Cubemaps, Extended Materials,
  Screen Space Shadows, DFLight and DFComposite keep their existing paths.
- Verified: representative OG Eye shader reflects the new fields, while AE,
  OG blended and OG Combined Eye do not consume them. Representative OG stock
  Eye DXBC matches the parent. WARP Draw/Readback verifies neutral output,
  tint, alpha, invalid parameters and wrong ABI in the color fixture.
  Actual engine depth preservation and four-material coexistence still need
  runtime evidence.
- Next OG test: compare Native, Neutral and non-neutral Eye Color at a fixed
  eye close-up, with adjacent Face and eyelash controls. Use the active Eye
  shader and GBuffer to establish whether the Owner custom model and a stock
  NPC emit 254 with Vanilla PBR on/off. Match NIF geometry, BGSM/BGEM, UVs and
  the actual material bindings before assigning an iris/sclera/cornea role.
  MatCap stays isolated until view coordinates, coverage, and specular
  contribution ownership are proven.

## V4-49R1 Eye request and MatCap controls

- The Eye 254 producer remains unchanged. Vanilla PBR shader contribution
  controls producer availability; Eye Special Handling toggles the existing
  consumer behavior. Eye Material Color has its own request and narrower
  shader gate. Harness reports runtime support separately and returns null
  for applied until a live draw proves consumption.
- Harness accepts a standalone resetEyeNpr request. It uses the same Eye-only
  settings setter as the UI reset. The isolated MatCap model projects a
  view-space normal with positive X running right and positive Y running up
  in the image. Its authored test response adds to a separate reflection term
  gated by iris coverage and native visibility. WARP covers axis orientation,
  tint, zero coverage and occlusion. No runtime MatCap resources are included.
- Eye Direct Specular and Ambient await actual material attribution. Compare
  the direct GGX/Phong output against the separate environment contribution
  before choosing an insertion point. Class 254 alone does not grant the
  Character Ambient receiver. Compare the custom eye and a stock NPC, and
  record the pale eye area with Eye controls off before interpreting it.

## V4-49R2 Eye draw attribution prerequisites

- Standalone Eye material and reset calls retain the test-export opt-in and
  OG settings validation without requiring the Skin lighting lifecycle.
  Empty queries can inspect Eye requests before Skin initializes. Mixed
  requests and unknown Eye fields are rejected before the Eye setter.
- The isolated MatCap fixture samples an original 2×2 linear RGBA8 texture
  through a D3D11 SRV and linear clamp sampler. WARP verifies both axis signs,
  non-unit normals, zero/NaN/Inf rejection, strength endpoints, alternate
  tint, partial iris coverage and visibility, and native reflection bypass.
- The prior test profile enables Avatars Race - ENMS Test Assets. Its loose
  Shinano eye NIF contains the shape string eye.eyeball and references
  Materials/Avatars/shinano/eyes/Eye.bgsm. This is an asset lead. Resolving
  the material provider and linking both eyes to actual Draws remains open.
  No local asset contents, textures or captures are included in this commit.
- The pale eye region has no confirmed cause. Record it with Eye NPR off and
  discriminate Base RGB, native specular and environment reflection before
  attributing the appearance. No 254-only Ambient, direct specular override,
  Combined Eye expansion or runtime MatCap is authorized by these findings.

## V4-50R1 corrected Shinano Eye draw

- The dev.2265 Engine D3D11 capture from 2026-12-07 identifies the corrected
  Eye_ shape at EID 19428. All 2,130 R16 indices match the original ordering,
  as do all 456 half-float UV pairs. The 1920×1080 TriangleList draw covers
  both eye probes. Bound t0/t1/t2 mip 0 compressed blocks exactly match
  Eye_d.dds, head_n.dds and head_s.dds from the active race archive.
- PS 9063 runs the generic textured alpha-tested DFPrepass path. Native Fade
  feeds Base RGB and o3.w writes 1.0 (Class 255). The bound shader reflects
  FO4SharedData as 272 bytes but its instructions only reference cb7[8]
  and do not read the Eye fields at offsets 240–271. Eye Color did not
  participate in this draw. Relaxing the Combined Eye exclusion would not
  admit the captured generic shader. Base RTV and the matching Composite
  input use R8G8B8A8 sRGB views of resource 618.
- Declaration-only test copy is staged locally. It adds shape-local
  ENMS.Profile=eye.eyeball. Parsed original fields compare equal apart from
  the extra-data list; ordered vertex, UV, index, skin and material data are
  preserved. Runtime Morph and declaration consumption remain unverified.
- Next implementation boundary: carry explicit Eye identity to the exact
  generic Prepass draw with fail-closed lifetime and preserve Alpha Test,
  Fade, Depth, and native material outputs. Class 255 and asset names cannot
  grant a global shader gate. A separate consumer identity is still needed
  for lighting and reflections. No replacement shading or new candidate is
  authorized by the current evidence alone.

## Historical V4-44 disposition

- Skin Ambient reuses the upstream Composite ambient reconstruction/addback,
  with independent t70 transport and Material Class 5 Preview selection.
- dev.178 passed full CI/package checks. OG runtime confirmed shader cache
  completion and CPU receiver binding activity.
- Performance evidence is partial: Native/RG8, Neutral, Soft, and
  Soft+Ambient have retained 300-sample windows. The all-experiments-off R8
  baseline, retained Hard/Ambient-only windows, per-feature VRAM, and isolated
  Directional GPU timings are missing.
- No new live RenderDoc capture was taken. GPU pixel admission, final Ambient
  output, and Face Ambient exclusion still need capture verification.
- Strict Skin remains Native because the decal writer boundary is unverified.
  At this historical checkpoint, Hair was an isolated Class 1 replay/WARP prototype.
- Two test runs ended with the same Havok physics-thread access violation at
  `Fallout4.exe+0x1DC55BD`; causality is unknown. Do not repeat the same
  scene until a controlled alternate-scene test plan is ready.

## Next verification

1. Resolve the repeated crash signature independently before another long
   profile run; preserve crash evidence and do not attribute causality from
   stack absence alone.
2. In a stable scene, capture the live Composite and verify t70 values, Face
   response exclusion, marker, matrix/raster, output values, and
   direct/ambient interaction.
3. Complete the R8-disabled Native baseline and missing Hard/Ambient-only
   windows, then measure VRAM and available Directional timing.
4. Keep Strict Skin NPR Native until the complete writer boundary is proven.

## V4-51 Native Eye Identity

- Stock RDC evidence shows that ordinary male and female eyes legitimately use
  Generic DFPrepass. The technique `EYE` bit is not a universal Eye material
  identity and must not be forced onto those assets.
- Native material identity now resolves from the LIGHTING material's `kEye`
  feature or the runtime `kEyeReflect` property flag. The early draw-local
  marker proposal using `SpecularParam2_row0.zw` was superseded; marker writes
  are disabled because no stock PS layout was certified. The accepted static
  Eye path uses the MSS semantic variant and its existing lifetime controls.
- The existing `EYE`/`COMBINED` path and Class 254 producer remain unchanged.
  Eye Color adds a separate Generic Eye consumer gated by native material
  identity, the existing b7 ABI, and the exact neutral bypass.
- Stock corpus and identity decision tests were added. TRIEyeMovementFramework
  and Morph compatibility are **DEFERRED** by the Owner.

## V4-51R12F Static Eye Color and Vanilla Eye handoff

- Accepted first working static Eye Color baseline: dev.2276, source HEAD
  `afb34f1d0ab2eae78f4d71e475ffbbcb9902afa2`, CI 48041389930 SUCCESS,
  artifact 16159932489. Recovered OG evidence covers Off, Neutral, Green,
  Magenta, Brightness 0.35, Saturation 0, Reset, MSS Pending-to-Bound,
  Generic restore and `published_b7=true`. Independent numeric GPU readback
  remains UNKNOWN.
- Bounded A/B on the isolated OG profile and same save passed with RenderDoc
  absent: A had the dynamic Eye environment unset and Off; B used
  `F4SRF_OG_EYE_DYNAMIC=1`, started Off, then ran Green, Magenta and Reset.
  Both reached the save, waited through stable frame windows, showed no
  `0x887a0005`, and exited normally. The earlier device removal began during
  an Effect pixel-shader creation before any Eye request, with RenderDoc
  present in the crash stack. This configuration association does not prove
  RenderDoc caused the failure.
- R12 is **PARTIAL ACCEPTANCE** pending actual Dogmeat Command Buffer/shared
  Generic-PS exclusion and an unrelated Dynamic Draw sharing that Generic PS.
  The one placed Dogmeat reference remained unloaded (`loaded=false`,
  `graphs=0`) and produced no observed Draw. EyeWhite, Eyelash, Eyebrow and
  Face observations in the Shinano scene were not Eye-authorized. Morph and
  TRIEyeMovementFramework compatibility are **DEFERRED**, not failed.
- Vanilla male/female stock NIF, `Eyes.BGSM`, textures, selector flags and
  static hashes are inventoried in the local handoff evidence. No stock
  HeadPart-to-runtime Geometry association or actual renderer route is
  established yet. This is the active V4-52 foundation task; R12's partial
  acceptance does not block it. The exact missing association/API contract
  and reuse audit are in `V4-52-CURRENT-STATE.md`. Keep Shinano-specific UV,
  Morph and TRIEyeMovementFramework work deferred.
- Full evidence and machine restoration notes:
  `E:/Workspaces/FO4/analysis/ShinanoNativeAssetNormalization/evidence/v451-rdc/V4-51R12-CURRENT-STATE.md`.

## V4-52 Vanilla Eye Foundation — R1 offline checkpoint

- Preserve the accepted static Eye Color baseline at dev.2276, source
  `afb34f1d0ab2eae78f4d71e475ffbbcb9902afa2`, CI 48041389930 and artifact
  16159932489. R12 remains **PARTIAL ACCEPTANCE** and is not a prerequisite
  for Vanilla Eye development. No R12 tests were repeated in R1.
- Static record and archive evidence identifies Myrna's female Eyes HeadPart
  `FemaleEyesHumanBrown` (`Fallout4.esm:0014EC28`) and Moe Cronin's male Eyes
  HeadPart `MaleEyesHumanBrown` (`Fallout4.esm:000209F4`), with stock assets
  resolved to official Fallout 4 BA2 archives. The detailed hashes and xEdit/
  archive evidence remain in the local V4-52 evidence directory.
- Current project CommonLibF4 is the `extern/CommonLibF4` submodule at
  `54b3909912a5734d2944f739651059af8972f25c`; nested
  `lib/commonlib-shared` is `5408d22adf937cc00e0ccd4bdeef66021172884d`.
  It supplies `BGSHeadPart::HeadPartType::kEyes`, `extraParts`, `textureSet`,
  `ChargenModel`, and `formEditorID`; `TESNPC::GetHeadParts()` includes the
  alternate-head-part map, and `TESObjectREFR::GetFaceNode()` plus
  `NiAVObject::GetObjectByName()` are available. The FO4 head-part type does
  not expose Skyrim's `partName` geometry key, and no local API or source
  contract currently proves that a FO4 HeadPart ID/editor ID maps to a
  FaceGen child name. Exact HeadPart-to-Geometry identity is therefore not
  production-authorized by this offline evidence.
- Reuse audit: `NativeEyeIdentity` reads native `kEye` material feature and
  `kEyeReflect`, and `PrepareSemanticEyeVariant` uses the existing MSS cache
  for the observed OG Deferred Prepass descriptor `0x106`. `VanillaPBR.hlsli`
  already owns Eye Special Handling, eye roughness/F0 and live environment
  exclusion. `CharacterColor.hlsli` already owns the Eye Color transform.
  No duplicate Eye lighting algorithm is proposed. The local
  `features/DynamicCubemaps` code handles generated scene/reflection cubes;
  the external Dynamic Cubemap F4 source and GFXBooster ShaderDB are not
  present in the checked workspace paths and were not downloaded.
- Runtime boundary: the previous V4-52 startup reached no NPC scene and
  issued no Eye Color request. One Dynamic-enabled startup ended with an
  `nvwgf2umx.dll` access violation before an Eye request; the Dynamic-disabled
  control reached the OG main menu and was normally closed after 852 observed
  frames. This is not an Eye-specific failure or renderer-route evidence.
  Under R1, no further stability study or repetitive runtime validation was
  done. The actual Myrna/Moe HeadPart-to-draw association and renderer route
  (Immediate vs Command Buffer) remain **UNKNOWN**.
- R1 deliverable is an offline state checkpoint, not an implementation or
  production qualification. Do not add a per-draw tree search or an
  unbounded raw-pointer cache. Continue with one concentrated vanilla male/
  female acceptance session after a reliable owner/lifecycle association and
  route are available. Morph/TRIEyeMovementFramework remain **DEFERRED**;
  Specular, Reflection controls, NPR Highlight and MatCap remain future work.
- Full evidence and the precise API gap are documented in
  `V4-52-CURRENT-STATE.md`.
