# V4-19 Material Transport Integration

## Target trace and field evidence

The dev.141 schema 4 report stopped after 5.221 seconds at 1,048,576 observations with only 65,536 replay attempts. Runtime Shoes was present in the inventory, but no candidate was recorded. There was no new capture. Replay work and the target trace now use separate gates and counters. Outside a capture window the replay observers do not lock, charge target observations, inspect JSON or query D3D11 submission state. During capture a bounded replay lane admits samples before detailed collection. A manually exported failed trace now includes its own summary without requiring a capture request.

Shoes name selects preliminary diagnostic candidates. A runtime triangle or vertex count mismatch is recorded rather than dropping the candidate. Geometry type, runtime counts, immediate versus bake counts, property/material/owner rejection and publication outcomes are available. Candidates still need Player ownership and complete inventory identity for replay attribution. Arm Shoes Trace can wait for normal save loading or equipment creation. Whether the Inspector UI is available before save load has not been tested. Existing non-target bake callbacks check the watched address mask and invalidate the matching registry record without resolving background actor ownership. False positives in the mask route to an exact-address registry lookup. Dropped relevant callbacks make the scoped trace incomplete.

The generic completion remains a single-record conservative subset. A multiple-record list or uncovered draw remains unknown. Actor generation across arbitrary record reuse and an exact per-record submit boundary are still open.

## Native independent replay experiment

No DXBC replacement runs in tests/replay/v4-19-native-occlusion.py. It runs D3D11 RenderDoc Depth overlays on two real events into RenderDoc-owned outputs. It verifies full hashes of eight native MRTs and depth/stencil before and after each overlay replay. The diagnostic consumer combines the two GPU outputs, discarding shoe coverage wherever the observed later draw passes. It handles these two events only, without claiming full-scene winner coverage.

- dev.138 shoe EID 17159 uses VB 3365 offset 100275712 stride 40, a second stream in buffer 41687, VS 23585 and PS 25199.
- Later EID 17495 uses VB 3365 offset 100629248 stride 32, a second stream in buffer 41686, VS 23814 and PS 24313. It binds BC7 sRGB texture 43886, visually a female body diffuse atlas. Its exact DDS provider and runtime Shape are unresolved. The raw top mip SHA-256 is in the evidence.
- Depth Pixel History and both overlays show shoe then later writer at (482,660) and (550,680). At (480,703) only the shoe covers the probe. Neither overlay claims the Face control (500,340).
- The dev.140 shoe marker proof remains the earlier V4-18 isolated replay. It is not a new dev.141 capture.

WARP now explicitly exercises a foreground discarded writer preserving the token, then the same-position winning untagged skin writer clearing it, and retained Face exclusion. Budget regression drives over one million replay calls outside capture, then exhausts a capture quota and exercises delayed target eligibility. No native game slot, target, shader variant or draw is added. Game Material Debug / NPR remains Native pending exact replay and complete writer invalidation.

Runtime performance plan: use the same OG scene/save and settings, compare trace off, armed outside capture, and armed with one qualified target. Record native frame time and per-observer CPU samples with a fixed repeat count, compare capture cost separately. Local tests verify the gated path; no in-game CPU timing is claimed.

## Focused next test

Arm Shoes Trace before normal character creation/load when the Inspector is accessible, or keep the existing equipped character and arm before a known normal reload. Check the trace's specific target Name / Counts / Bake / Inventory evidence. Capture only after capture ready. If the native cache emits no bake, export the current trace without capturing. No global cache clear or forced actor rebuild is needed.
