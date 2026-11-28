# FACE-01A-R1 Review Notes

## Changes

- Shared RT6 production activity is independent of whether a contributor registered a diagnostic telemetry callback. The FaceSDF producer may activate, bind, and publish with the diagnostic feature absent or disabled.
- The reviewed descriptor `0x8000105E` is eligible when the resolved shader material feature is Face. The `EYE` descriptor bit is permitted only in that case; SkinTint and the existing unsupported pass bits remain rejected. The real eye material remains rejected by the material-feature check.
- The current draw setup remains Immediate-only. ARCH-01D observed Face CommandBuffer lane bakes, but did not associate them with EID 15570 replay. No replay ownership shortcut was added; CommandBuffer draws remain Native.
- SDF evaluation now returns `{factor, valid}`. A failed basis, texture, light, or sample check leaves RT6.G/B at their cleared values instead of writing a valid neutral factor.
- The angular field blends R/G continuously around frontal light and moves the smoothstep threshold from 0.5 at frontal light to 0.75 near a side light. Backlight, near-profile light, invalid, reflected, degenerate, and nonuniform draw bases fail closed. Outfit Studio's documented axes support the Shinano candidate `Right=+X, Forward=+Y, Up=+Z`, so the contract is `cross(Right, Forward) = Up`; the candidate still needs author confirmation and the supplied axes are never flipped to satisfy validation.
- The factor multiplies the existing direct diffuse response under the existing shadow mix; it does not replace Parallax, SSS, specular, IBL, or the native shadow term.

## Explicit Runtime Veto

The current injection callback does not provide a stable view identity, and the existing RT6 capture does not establish complete invalidation coverage for every possible writer. RT6 resource-pointer equality is therefore not treated as view identity. The consumer requires both `viewIdentityVerified` and `writerCoverageVerified`; neither is set by the current source path, so the consumer remains fail-closed and rendering remains Native.

The latest available capture is `Fallout4_OG_0.5.1.0_20261128_072535_capture.rdc`. EID 15570 is a `DrawIndexed` prepass event (13,104 indices) with RT6 at color output slot 6, `ResourceId::22672`, 1920×1080 `R8G8B8A8_UNORM`. A bounded RenderDoc MCP resource-binding scan from EID 15570 through the capture's last RT6 usage (EID 25024) found no shader-read binding of that RT6 resource. This is producer evidence only; consumer light/view association remains UNKNOWN. No new capture was requested.

The Face draw's Immediate versus CommandBuffer route is also UNKNOWN for EID 15570. Existing CommandBuffer lane bake evidence is not proof of replay ownership for that event.

## Synthetic Asset Fixture

`tools/face-sdf-test-adapter/generate_synthetic_texture.py` creates an independent DX10 `R8G8_UNORM` DDS and left/right channel preview. The generated DDS is marked TEST-ONLY. It is a resource plumbing fixture, not an authored face map. A loadable TOML adapter is BLOCKED because this session has no connected Outfit Studio/xEdit MCP and no verified Shinano Race plugin Local FormID, runtime Face selector, UV-to-face mapping, or author-approved basis. None of those values are guessed here.

The retained Outfit Studio evidence records static NIF Shape `head`, 2,341 vertices, 4,368 triangles, and the tool axes +X right / +Y front / +Z up. The accepted capture/NIF comparison independently establishes matching index and UV streams for that sample. These facts support the candidate basis `Right=+X, Forward=+Y, Up=+Z` and handedness `cross(Right, Forward)=Up`; the basis is still awaiting author confirmation. A read-only legacy `FO4AnimeHeadRenderer/config/Shinano.json` names `Avatars_Race.esp` and lists runtime FormIDs `FE03F001` and `FE03F048`; those are load-order encoded values, not verified plugin-local FormIDs, so they are not copied into a runtime profile.

The source remains Immediate-only. ARCH-01D observed Face CommandBuffer lane Bake records, while the accepted RenderDoc replay has no proven link from those records to its target EID. That route is therefore still rejected by eligibility. The accepted RT6 capture proves the Producer, but not a DFLight read, stable View identity, or complete writer invalidation. The consumer is deliberately forced to Native by the unverified View and writer-coverage gates.

Validation for this correction was limited to the two standalone contract test executables compiled sequentially with the installed MSVC toolchain; no full plugin or shader build was run. The publication unit test covers the contributor activity aggregate and publication-state transitions, but does not invoke the engine-facing `RegisterParallaxFaceTransportTarget` registration function. That remaining integration coverage is not claimed as PASS.

The generated package is not a runtime adapter and must not be enabled as one. Its manifest records texture dimensions, format, and hashes.
