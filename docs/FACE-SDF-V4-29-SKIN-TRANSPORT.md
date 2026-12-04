# V4-29 Live Skin Transport

## Candidate

On OG 1.10.163, process environment F4SRF_OG_SKIN_COVERAGE=1 adds the experimental DFPrepass define to the existing SSS shader contribution and requests RG8 for RT7. Without it the base R8 target and shader options remain unchanged. SSS must already be enabled. CheckFormatSupport validates the format features and the shared allocator creates the actual RTV/SRV. Failure retains the R8 allocation path, where the extra shader output channel is discarded and the original R payload is unchanged. The coverage view requires actual RG8 and never reinterprets R8. Shader cache keys include the effective define.

The preview samples G at the end of the same deferred prepass, after unbinding RT7. It requires matching immediate context, pass/frame and generation, an observed injected prepass variant with the experimental define, the actual RT7 bound during that callback, the green write mask and unblended operation for that observation. These are coverage diagnostics. This contract does not establish camera identity across all views or certify the final depth winner after every other GBuffer operation. The begin callback invalidates the previous preview even on another pass in the same frame. Selecting Off releases the cache at the next prepass; the preview is session-only. It requires idle compute shader and slot-zero state and verifies the SRV/UAV binding before dispatch. There is no runtime CPU readback.

## Evidence

On dev.143, RenderDoc 1.47 showed RT7 resource 25030 at the boot, leg, face, background and hair probes (18870, 19224, 19552, 20157, 21255). All five had independent blend disabled, effective full write mask and blend disabled. All used LessEqual depth; the background probe did not write depth. These observations do not cover all blended hair, terrain, decal or stock/fallback writers, and the captured RT7 is R8. A fallback shader or a writer without RT7 can leave an earlier marker. This prevents introducing a production NPR Receiver on this evidence.

PrepareCS reads Texture2D<float> at t4, so its existing profile read uses R. The producer preserves R and A and changes only G on the admitted technique family. WARP verifies RG8 writes and reads, including exact R retention and G invalidation in the fixture, then runs the packaged green-channel compute shader against real RG8. Complete in-game SSS image equality is still unverified. No new DFLight injection or authorization is shipped; Replay resource-wide use enumeration remains pending.

V4-28 live evidence accepted 64 candidates with matching predicted arguments/snapshots, 63 full scopes and a final truncated scope. Runtime record witness is still pending. Visual Studio devenv.exe is installed, but there is no running Fallout4 process to attach to in this turn. No separate startup or debugger run was requested.

At 1920x1080 the theoretical RG8 allocation increases RT7 by approximately 1.98 MiB. Preview On adds a 7.91 MiB RGBA8 output at full active extent and a 240x135 dispatch. Debug Off adds no dispatch. Default has no extra target allocation or pass. Driver allocation overhead, frame time, SR/FG compatibility and broader scene coverage remain to be measured.

## One OG validation

Use the verified V4-29 build in an independent test overlay. Start MO2/F4SE with F4SRF_OG_SKIN_COVERAGE=1 and current SSS enabled. With SR/FG off for the first test, load the existing full-body third-person scene. Under Subsurface Scattering select Skin Coverage Debug, observe face, hands and legs, and compare against hair, eyes, cloth, boots and the background. Check foreground occlusion, then switch to Off. Record a screenshot and the current startup log if the preview is unavailable or stale. Existing Shoes and Face Coverage tests are not required.
