# FACE-02D-E3 — Effect decal preservation fixture

Baseline f16b245dfee6df6f5c64a7a25a247e842311c744, dev.2064.
The outdoor log reports matched PS identity, shared RGB masks 0x77777777,
blend slots 0xff, logic slots 0, full sample mask, depth enabled,
depth write disabled, LESS_EQUAL, stencil disabled. Observations are
immediate flush, not exact draws. Both known Effect descriptors use
SRC_ALPHA, with INV_SRC_ALPHA or ONE destination, ADD. RenderDoc inactive
in this session. The runtime gate remains closed.

This increment is deliberately test-only (the candidate header is consumed
by a WARP fixture, not the render path). Reflect the exact fixture bytecode:
one RGBA float SV_Target0 output, no UAV/unknown resource bindings or
dynamic interfaces. Reject missing reflection, extra target, SV_Depth,
and UAV fixture. The narrow candidate requires an exact draw, verified
matching bytecode and target0 albedo identity, independently established
absence of other-stage side effects, known overlapping producer resources,
matching PS, and the observed OM state. A caller cannot infer those
independent premises from an immediate flush.

WARP: bind eight distinct RGBA8 targets and a D24S8 DSV, seed each,
draw a fullscreen triangle with synthetic Target0 shader and the two
observed blend equations. Read all texels before/after; require expected
albedo RGB, unchanged alpha, byte-exact RT1..7 and packed depth/stencil.
Negative controls actually enable depth writes or output Target6, and
require rejection and observed mutation. CPU readback is test-only.
No HLSL shipping change, no new hooks, no draw or readback in the game.
No shader-ID whitelist, veto relaxation, or coverage promotion.

The fixture cannot establish production Effect semantics: actual runtime
replacement DXBC, final draw boundary, resource/subresource identities,
other stages, pixel history, all intervening writers and non-draw paths
remain open. Terrain path and multi-version validation remain separate.
If WARP contradicts a preservation hypothesis, retain the failure and
investigate rather than weaken the assertion or allow the consumer.
