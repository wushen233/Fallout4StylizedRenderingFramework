# FACE-02D-C — non-draw inventory and runtime evidence gate

Code baseline: b89c79dce21deb1f61113ec88e24cda5be77738f.
CI 46319211113: Lint and Windows Release passed. Candidate v0.5.1-dev.2057,
CI merge commit 332cc84ba91477ff749275391f9cf723afc26d7f, 219 files,
package SHA-256 307D711A089DBDC1EF01EA9E7302424A7D0AD9E971BF82A90F7FA8A2326B8405.

## Scope and findings

The recursive tree is complete (465 C++ source/header files under src and
features); this is a targeted review of relevant implementations, not an
exhaustive scan or disassembly of the game. Line references are to the code
baseline above.

| Path and lines | Evidence | Disposition |
| --- | --- | --- |
| src/Render/PrepassExtraTargets.cpp:125-175, 178-265, 535 | Owned RT6 created with RTV/SRV bind flags only; initial clear is (1,0,0,0) | Clear is intended initialization; no normal UAV on this resource |
| src/Render/FaceTransportViewWitness.h:170-190 | CopyResource destination is an owned raw snapshot buffer | Not a G-buffer write |
| features/TerrainBlending/src/TerrainBlending.cpp:260-321 | Copy destination is separately allocated ObjectDepth; terrain replay already vetoed | Copy itself is not an overwrite of source depth |
| src/Render/RendererContext.cpp:13-19 | Generic copy helper preserves OM | No universal resource write observer |
| src/Render/CanonicalDepth.cpp:63-116 | Scene depth SRV read, owned canonical depth UAV write | Distinct destination in inspected code |
| features/ScreenSpaceShadows/src/ScreenSpaceShadows.cpp:563-601 | Depth read and mask UAV write | Distinct destination in inspected code |
| features/Skylighting/src/Skylighting.cpp:353-379 | G-buffer normals read; fullscreen debug UAV output | Distinct destination in inspected code |
| features/ScreenSpaceGI/src/ScreenSpaceGI.cpp:68-91 | Post-prepass callback sets native AO controls, not G-buffer pixels | Native AO implementation remains unverified |
| src/Render/TemporalRenderHooks.cpp:304-350; features/Upscaling/src/DynamicResolution.cpp:305-364 | G-buffer proxy remapping and region copies in Composite/SSLR routes | Verify actual ordering relative to DFLight; not a confirmed in-window writer |
| src/Render/ComputePasses.cpp:68-81 | Generic caller-supplied UAV binding and dispatch | Destinations require call-site/actual-resource evidence |
| src/Render/PrepassExtraTargets.cpp:415-492 | RT6 published after prepass; writing flag cleared; lease survives until lighting retirement | Publication is not a content-immutability proof |
| src/Render/RenderHooks.cpp:264-286, 623-644 | Prepass and lighting boundaries; opaque decals and held replay | Native event ordering and all writes remain unproven |

A direct UAV write to the private RT6 texture is not supported by its creation
flags. Other G-buffer/depth resources can be written independently, and
resource replacement or copy can change pixel ownership without touching
RT6. Clear, copy, resolve, UpdateSubresource, native dispatch, UAV, direct
device draws and external plugins are not globally observed. An identity
match does not prove unchanged contents. No additional broad hook is
justified by the currently available evidence.

## Runtime evidence request — diagnostic only

Use the verified dev.2057 package in a separate test mod/profile, with a
rollback path to dev.2042. Keep the existing private test adapter local.
Do not enable the production consumer or modify proof flags. Record actual
game version, executable/DLL/package hashes, mod profile, feature settings,
resolution, and RenderDoc version. Use the same save/camera as the dev.2042
baseline when possible. No private captures or assets in the public repo.

1. Capture an unscaled baseline with the matched face visible. Record the
   log from process start, including Face output witness, Face transport
   witness, profile/replay counters, and resource allocation/publication.
   The R3 output sampling budget is startup-biased; absent scene-specific
   samples are UNKNOWN, not PASS.
2. Capture a scene with terrain overlap/occlusion, then one with opaque
   decals or non-face occlusion. If available, exercise both command-buffer
   and immediate routes. A route not actually observed remains UNKNOWN.
3. Capture an upscaling/dynamic-resolution case separately, if supported by
   the current test profile. Record actual render/output extents. Do not
   change multiple settings in the baseline comparison.
4. In each capture identify the exact face producer, all producer MRT0/1/2,
   depth and RT6 underlying resources/subresources, and directional DFLight
   inputs (including t66 and matrix witness t68). Record draw descriptors,
   PS identity, viewport/scissor, OM masks/blending, and actual matrix
   comparison evidence where obtainable.
5. Use resource usage and pixel history, not only visual screenshots:
   enumerate writes from initialization through the directional reader,
   including clears, copies, resolves, UAV/dispatch, depth writes and draws.
   Record source/destination identities, ranges and whether a write changes
   ownership. Include post-publication events and proxy swaps. Sample face,
   adjacent non-face, occluded boundary and terrain-overlap pixels. Read
   RT6 R/G/B/A before/after relevant events; do not infer a production light
   effect from debug visualization.
6. Record any Veto and missing observations. Compare frame timings with the
   same scene/settings and note that bounded startup sampling cannot prove
   steady-state overhead. Supply a concise event ledger and log excerpt.
   Do not treat a capture or CI success as universal coverage.

Suggested event ledger: capture ID, event ID, operation, route/pass, resource
ID and subresource, source/destination, actual PS or CS, OM state,
affected pixel/region, before/after G/B, ownership effect, disposition,
evidence pointer. Mark absent/unavailable fields UNKNOWN.

## Exit decision

Static inventory: PARTIAL. CI baseline: PASS. Runtime evidence: REQUIRED.
No new engine hooks or shader changes in this document-only revision.
Keep viewIdentityVerified and writerCoverageVerified false. Only after the
actual engine paths and per-pixel invalidation are established may a separate
implementation/review consider positive eligibility. OG is the current
baseline, not the sole support target; AE/latest need their own evidence.
