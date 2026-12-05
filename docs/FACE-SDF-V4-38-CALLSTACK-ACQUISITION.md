# V4-38 live directional submission acquisition

The V4-37 normal-light EID 53092 replay remains the accepted numeric
baseline. This change adds capture evidence rather than a lighting hook.

In RenderDoc settings enable Capture CPU Callstacks for a single Engine
D3D11 capture. The default is off. With the option on, actions-only is
the default. Include non-action API calls is a separate opt-in. The
request snapshots those settings. Immediately before StartFrameCapture
the feature saves both RenderDoc options and verifies setter results and
readbacks. It restores the original values after the capture or on an
option, start or end failure. The existing F11 and file completion path
remain the capture entrypoints.

## One OG session

1. Start OG 1.10.163 with SR and FG off and the existing two Skin
   environment variables set to 1. Choose Hard NPR in a sunny outdoor
   third-person view.
2. Set Engine D3D11 and one frame. Enable Capture CPU Callstacks, leave
   non-action calls off, and capture once. Keep the game process running.
3. Check the capture log for the confirmed option values. Open the saved
   capture in RenderDoc 1.47 and check CaptureFile.HasCallstacks().
   Find the new directional draw using six indices, the Receiver PS
   reflection at b13/t69, Material and native depth inputs, and additive
   accumulation outputs. The old event/resource IDs are capture-local.
4. Record the raw PCs and resolved module ranges for the Draw chunk,
   relevant prepass and decal draws, and resource operations. Resolve
   Fallout4.exe PCs against the captured or still-live module base.
   Preserve unresolved frames. Retrieve only bounded executable windows
   for those frames and the established DeferredLightsImpl and
   SetDirtyStates entries. Verify PE ranges and unwind metadata first.
   Separate installed entry detours from the original code and decode
   the instruction ending at each return address. Do not assume a
   fixed CALL length. Keep the capture and native bytes local.

No Fallout4 process was running during preparation. There is no new
callstack-bearing RDC, callsite authorization, or live NPR activation
yet. The package is intended to obtain that evidence in one session.
