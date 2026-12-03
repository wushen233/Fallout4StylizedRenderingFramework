# FACE-02D-D-R2 — matched sampling and terrain execution attribution

Baseline 80121043788a2031d8857a4c074a27b96fdd4d02; CI 46357428585
passed; dev.2059 merge 15c089c2f5ed4f0a7ca35b50d850b12245108e7c.

R3 startup samples in dev.2057 were exhausted before the actual profile
appeared. Split the existing budget into four independent pools (ordinary
immediate, ordinary record, matched immediate, matched record), 16 each
per process, at most two per pool per pass epoch. The existing selected
Face profile PS callback marks only its current dispatch scope; nested
dispatches restore the previous scope. The read-only D3D11 sample is taken
after feature callbacks, using the pre-dispatch expected shader. A match
means CPU profile selection, not GPU pixel ownership. No positive proof
flag is assigned.

Per-pass terrain event counts accumulate in the writing phase, survive
publication, and reset at retirement. At the existing bounded matched
consumer log, report replay, depth-ready/fallback, opaque/color/data
callbacks, missing target, queue wrong route/no scope/occupied, queued,
executed and execution rejected. Counts describe observed callback and
submission events, not successful pixel writes. An execution rejection
does not yet identify the precise state predicate. No sample or zero count
proves absence of an unobserved route. Logs are emitted only if the
existing consumer witness reaches its bounded logging site.

All old vetoes remain, including the unconditional terrain replay veto.
No new engine hooks, shader changes, or extra draw paths. No change to
production mapping or consumer eligibility. Runtime overhead and the
new diagnostic output remain to be measured on the game.
