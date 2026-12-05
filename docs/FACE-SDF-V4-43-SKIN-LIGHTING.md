# V4-43 Skin lighting and character material foundation

The accepted OG baseline is dev.172 at 5b3313fad4f6605b5a3b875947ac325ee1eab215. CI 47508204022 passed. The baseline Capture and replay numbers in the V4-42 report are preserved. Soft and Hard presets retain their existing numbers.

## Responsibilities

| Boundary | Current implementation |
| --- | --- |
| Material selection | Strict RG8 and final Class 5 Preview remain distinct. Final class is not actor or skin identity. |
| Lighting policy | Directional Preview has its own scoped authorization and request revision. Future ambient authorization belongs to Composite. |
| Direct model | SkinDirect owns response math. The Receiver supplies parameters and selection. The native directional shadow multiplication remains downstream. |
| Ambient model | SkinAmbient accepts a fitted ambient addback in isolation. It leaves residual direct and bounce independent and runs before the original AO multiply. |
| Settings and test interface | SSS UI and F4SRF_TestSkinNprV1 read a common request snapshot. The current presentation can move later without moving the transport. |
| Runtime evidence | Binding-open and native-return evidence are separate from a captured GPU draw. Retired views retain historical evidence only. |

## Ambient and strict ownership

The proven R10 Composite split reconstructs DALC/IBL, limits its fit by the diffuse input, subtracts that native estimate, applies AO to the residual, then adds the AO-modulated ambient and SSGI bounce. Specular follows a separate path. SSS processes the first Composite result downstream. The isolated ambient test scales and tints only the fitted addback and verifies Face exclusion, non-target identity and retained residual at zero intensity. It does not authorize live Composite. An independent live policy needs actual Composite view, source and depth identities, conflict-free bindings and the actual Face Ambient ownership result, which differs from Face Direct ownership.

Strict identity should be maintained by the same passing fragments that write final Material and depth. For an unclassified replacement, a certified local RT7.G clear must exactly share coverage including alpha discard, stencil and equal-depth acceptance. A second draw or depth equality alone cannot guarantee this. Existing injected RG8 transport already demonstrates synchronized marker writes on supported variants. Root-level instanced groups and stock fallback writers lack that output coverage proof. RGB-only writers can preserve identity when their mappings are certified. Keep Material A encoding unchanged and retain strict fail-closed behavior.

## Upstream Reuse Audit

| Area | Reuse classification and V4-43 scope |
| --- | --- |
| SubsurfaceScattering | Direct reuse of the producer, native SSS processing and existing settings page. The page now reads the shared request snapshot. |
| Skylighting and IBL | Direct reuse. FO4Ambient uses existing probe scale and DALC/IBL response to reconstruct the fitted ambient term. No probe or SH implementation is added. |
| ScreenSpaceGI and DFComposite | Future parameter extension at the fitted addback. The isolated prototype leaves GI bounce and the R10 path intact. Live consumption needs its own Composite binding and Face Ambient exclusion. |
| DynamicCubemaps | Direct reuse of existing environment reflection. Skin diffuse work does not change cubemap sampling or specular weight. Cloth should start with this and existing PBR roughness. |
| VanillaPBR | Direct reuse of current material response. Eye research should begin with the Class 254 special path, which already changes roughness. |
| ExtendedMaterials and ScreenSpaceShadows | Direct reuse of current material and visibility inputs. No new parallax, occlusion or shadow implementation. |
| DFLight Hair and Character Lighting | Existing shader branches remain unchanged. Audit native Class 1 response and Character Lighting coverage before adding a Hair-specific response. |
| New local code | Revision-tagged request and returned-scope state address stale observations. The isolated Skin Ambient helper applies tint and intensity only to the existing addback term. |

## Validation and limits

dev.174 was built from be412e4a64d02fdfee16523545f956e2182817c4. Package verification passed for 232 files. ZIP SHA-256 A901F14F547AEB1590479D7763D86DD72FDCE54410DF246A8499C279BCAEDD20.

ReleaseDbg passed. WARP exercised custom threshold, edge width, intensity, direct ramp floor, light and shadow tints, fully shadowed zero contribution, invalid NaN parameters, and isolated Ambient Off/On with Face/non-target fallback.

The isolated OG session completed 2819 runtime variants with zero failures. Revision 1 custom Hard provided native-return evidence with authorized mode 3. A retired view reported effective mode 0. Native restore moved to revision 2 and cleared previous authorization and evidence. Native, Neutral, Soft, Hard and custom requests were exercised after compilation with RenderDoc, annotations, SR and FG disabled. Screen captures and per-request states are local in build/v4-43/visual.json. The angle command did not establish a reliable frontal alignment, so the corresponding sweep is an outdoor fixed-camera comparison. A 252-pixel arm ROI had green-channel mean differences of +3.37 for Neutral, -4.76 for Soft, -14.98 for Hard and -13.12 for custom relative to Native. The 900-pixel environment reference stayed within 0.4 codes per channel. Temporal differences remain. Exact identity evidence is from WARP and the frozen same-frame replay.

Six interleaved 300-frame Harness waits measured end-to-end throughput at approximately 96.0–98.3 Hz for Native, 96.8–100.0 Hz for Soft and 99.1–100.1 Hz for Hard in the same outdoor session. This is an exploratory throughput sample. Harness wall time includes polling and does not provide per-frame P95, split CPU/GPU timings or experimental-off versus RG8-on cost. New lit/occluded GPU probes, indoor/Face toggle scenes and full performance acceptance remain open. The tested session restored Native, detached and recovered the original MO2 configuration and selected profile.
