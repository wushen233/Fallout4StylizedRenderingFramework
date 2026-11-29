# FACE-02D-B — observed record writer rejection

Baseline: 8d87c5c3ffdc37dbee4d34a8bf989066aa395e9f (CI 46309583394).

This increment observes the existing exact ProcessCommandBuffer Draw/DrawIndexed
anchors before the native draw. During active RGBA8 transport on the immediate
context, missing replacement bindings, non-DFPrepass variants and variants
without a declared RT6 output veto the current pass. The normal dispatch and
native draw are unchanged. A recognized payload variant is only a candidate,
not positive writer proof; no proof flags are promoted.

## Outstanding evidence

- Immediate/instanced/dynamic/particle routes and non-draw flushes are not
  certified by these exact record anchors.
- Effective PS identity, actual MRT binding, G/B write masks, blend equations,
  depth/stencil, raster coverage and G-buffer ownership must still be verified.
- Native and plugin writers outside the observed anchors, resource clears,
  copies, resolves and compute/UAV writes remain unenumerated.
- Terrain replay retains its unconditional veto, including outer stock replay
  fallback; the isolated WARP Color fixture does not prove engine coverage.
- The synthetic FACE_TRANSPORT_RGBA8 marker is not a real Face SDF sample.
- Absence of an observed veto cannot establish coverage. Both existing positive
  View and writer proof gates remain false.

No new engine hooks, device-state queries, lighting activation or deployment.
