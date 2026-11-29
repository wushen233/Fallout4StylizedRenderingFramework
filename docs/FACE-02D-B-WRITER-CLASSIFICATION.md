# FACE-02D-B — observed record writer rejection

Baseline: 8d87c5c3ffdc37dbee4d34a8bf989066aa395e9f (CI 46309583394).

This increment observes the existing exact ProcessCommandBuffer Draw/DrawIndexed
anchors before the native draw. During active RGBA8 transport on the immediate
context, missing replacement bindings, non-DFPrepass variants and variants
without a declared RT6 output veto the current pass. The normal dispatch and
native draw are unchanged. A recognized payload variant is only a candidate,
not positive writer proof; no proof flags are promoted.

## Outstanding evidence

- Immediate/instanced/dynamic/particle routes have conservative graphics-flush
  observations after R1, but their flush-to-draw correspondence is not proven.
  Output-only and compute flushes are excluded; exact record draws retain
  their own final anchor.
- Effective PS identity, actual MRT binding, G/B write masks, blend equations,
  depth/stencil, raster coverage and G-buffer ownership must still be verified.
- Native and plugin writers outside the observed anchors, resource clears,
  copies, resolves and compute/UAV writes remain unenumerated.
- Terrain replay retains its unconditional veto, including outer stock replay
  fallback; the isolated WARP Color fixture does not prove engine coverage.
- The synthetic FACE_TRANSPORT_RGBA8 marker is not a real Face SDF sample.
- Absence of an observed veto cannot establish coverage. Both existing positive
  View and writer proof gates remain false.

## R1 — immediate graphics flush observation

At the existing SetDirtyStates hook, after the engine flush, the same
negative-only predicate now runs for normal graphics flushes within a tracked
immediate draw route. It runs even if no replacement binding exists. It does
not run for output-only flushes, compute flushes, or record-route flushes.
The pre-existing dispatch behavior remains unchanged. False vetoes are
conservative and may reduce future eligibility; missing flushes and native
direct-device work are not proven covered. No positive coverage assertion
follows from these observations.

No new engine hooks, device-state queries, lighting activation or deployment.

## R2 — isolated actual output-state witness

The new helper checks an explicitly expected PS and slot-6 RTV against actual
D3D11 bindings, restricts the target to one RGBA8 UNORM texture subresource
with one sample, and inspects the effective OM blend descriptor (RT0 when
independent blending is disabled). It requires the active sample bit, both
G/B write bits, no alpha-to-coverage, no blending, and no D3D11.1 logic op.
Null blend state is handled as the D3D11 default. These conditions deliberately
reject some harmless states. Passing is not proof of the shader output or
pixel coverage.

The existing WARP fixture now checks the actual state and reads back pixels
for non-blended G/B writes, an R-only write mask and a destination-preserving
blend. The latter two intentionally preserve stale validity. The fixture is
synthetic; it does not assert engine draw ordering or complete coverage.

R2 did not call the helper on the production draw path. The existing View and
Writer proof gates stay false.

## R3 — bounded post-callback output observations

The existing dispatch checks candidate writer recognition before callbacks and
samples actual output state after all feature callbacks. Exact record draws
and immediate graphics flushes each have a separate process-lifetime budget
of 16 samples, with at most two per pass epoch. Only recognized payload
variants with a non-null expected PS are sampled. The immediate context and
active RGBA8 writing pass are required. A failed sample latches the existing
unsupported-writer veto; a candidate does not promote either proof flag.

Logs report epoch, frame, route, sample number and OutputStateWitness enum
value (0 invalid input, 1 PS mismatch, 2 RTV mismatch, 3 unsupported target,
4 sample mask, 5 alpha-to-coverage, 6 write mask, 7 blend, 8 logic op,
9 candidate). The budget is intentionally startup-biased, not a census or
a performance benchmark. Exhausted budgets and unsampled draws provide no
positive evidence. Exact record observations are made before the native
draw; immediate flush observations are not exact draw witnesses. Non-draw
writers and changes after the observation remain unproven.

No new hooks, state mutations, extra draws, shader changes or consumer
activation. Real-game overhead has not been measured.
