# V4-38R1 LIVE NATIVE DEBUGGER ATTRIBUTION REPORT

The dev.163 process initially matched PID 31412, start time 14:32:31,
OG 1.10.163.0, image base 0x7FF76B830000 and image extent 114188288 bytes.
The live immediate context was 0x2C5D7330BE0. Reading vtable slot +0x60
resolved the executable DrawIndexed entry to RenderDoc's wrapper, in
an executable image mapping. No vtable or game instruction was modified.

Official WinDbg installation succeeded through the Microsoft Store after
the winget download endpoint returned 403. x64 CDB 10.0.29708.1000 was
used after separate Owner consent. The hardware probe reached the
DeferredLightsImpl entry and the DrawIndexed wrapper on thread 0x22e4.
A debugger expression failed before collecting the arguments and unwind
stack. This does not identify the directional submission. Existing logs
record the exact descriptor at a TriShape flush, which is evidence of
the setup route, and cannot by itself prove the Draw boundary.

The timeout exited CDB in detach-on-exit mode, but the game threads
remained suspended. A cleanup session cleared breakpoints, resumed the
threads and used qd. A subsequent check showed zero threads reporting
Suspended, advancing CPU time and a responsive window. On Owner's
continuation request the original PID was gone, so the corrected
single-hit script failed its process identity precheck and never attached.
The reason the process exited is unknown. No restart was performed.

## Writer evidence from the latest RDC

- EIDs 13081 and 27776 bind RT7 24513, Material 624, Normal 612 and
  depth 551 at mip and slice zero. The relevant color masks are 15 and 7.
- EID 27815 reads native depth 551 and writes separate canonical depth
  26884. The directional draw reads 551 directly.
- EID 27889 samples Normal 612 and copies to 615 with a color-only PS
  and depth and stencil disabled. EID 27937 reads 615 and 551 in its
  decal pass and blends RGB into 624 with mask 7 and depth writes off.
- EID 28059 clears stencil to zero on 551. Its recorded clear flags do
  not include depth. Stencil lifetime remains relevant to authorization.
- EID 44047 uses the normal and material inputs and writes diffuse and
  specular accumulators 757 and 760. Actual CPU caller remains unknown.

Both RDCs expose HasCallstacks, yet the local 1.47 structured metadata
has zero nonempty stack arrays. No independent GUI or stack-walker
diagnosis was completed. Raw logs and resource details remain local
in build/v4-38/r1 and build/v4-38/live.

## Architecture decision

Keep the dedicated submission as the reference route if a future exact
Draw witness is available. For further development without that
dependency, evaluate a separate direct-diffuse delta pass before Composite
and SSS. It needs independent final Skin ownership and identical native
shadow inputs. Validate signed delta precision, blend and pass ordering,
specular identity and added bandwidth against the accepted replay.
Keep runtime NPR authorization disabled pending those contracts.
