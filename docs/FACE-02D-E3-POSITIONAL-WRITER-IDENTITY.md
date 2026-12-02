# FACE-02D-E3.4B — Positional writer identity
Baseline 1121171221d2d5848371d910536b8345aee5270c; CI 46490441009 passed.

Loose resource overlap is retained as a diagnostic only. Reuse the existing
single-subresource identity rules (2D mip zero, one mip, array slice and
sample, exact extent) for target0, DSV and target6. Require distinct producer
roles before asserting positional identity. Target0 must equal producer
MRT0; DSV must equal producer depth; target6 must equal producer payload
and the expected private RTV resource. No claim of semantic material
ownership or pixel coverage follows from these identities.

Add the three booleans to existing bounded nonprepass logs. The test-only
Effect preservation predicate consumes them rather than an independently
supplied albedo boolean. Keep the legacy overlap and all production vetoes.

WARP coverage: matched positions, swapped MRT0/1 with identical overlap,
payload moved to MRT5, missing DSV, wrong dimensions, aliased producer
roles, unknown producer. Existing synthetic pixel fixture still tests
preservation and actual negative mutation.

Immediate flush is still not an exact draw. The existing record draw
redirects only cover ProcessCommandBuffer Draw/DrawIndexed. The six
immediate renderer routes need version-specific callsite evidence
before adding any final anchor. No new engine offsets, hooks, shader
changes or runtime draw/readback introduced. Runtime signature and
positional evidence, actual draw and pixel history, other-stage side
effects, terrain and full writer coverage remain open.
