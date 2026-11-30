# FACE-02D-D-R1 — evidence review and attribution

Reported local RenderDoc 1.47 replay evidence (not independently replayed here):
dev.2057, OG 1.10.163, build 332cc84ba91477ff749275391f9cf723afc26d7f.
Capture provenance corrected from an erroneous dev.2052 label. EID 11461
producer and 21779 directional reader. Exact observed resource correspondence:
MRT0/t0 604, MRT1/t1 598, MRT3/t2 610, depth/t3 537, RT6/t66 21166.
MRT2 is 740. This is an observed physical mapping, not a global semantic
contract. Three matrix values matched offline; formal consumer was disabled.

EID 14250 is an unrelated 256x144 R32G32_FLOAT copy, not a G-buffer copy.
Reported RT6 writers: 624 full-mask draws, 16 blended 0x7 draws; two other
entries were markers. No 0x6 invalidation draw was observed. Actual blend
equation, draw route and CPU cause remain unknown. Reported 5414 retained
markers had unchanged depth, albedo and auxA; no stale marker was found by
that comparison. This does not certify pixel ownership globally; normal
and material provenance and same-depth overlapping writers still matter.

## Attribution increment

Keep the legacy production positional match unchanged. Capture MRT3 in
addition to existing resources. Explicit MRT3-to-t2 candidate comparison
checks actual identities, epoch, b12, raster state and all other required
resources; it rejects missing or unrelated resources. It is never consumed
as positive eligibility. Producer stability also checks the MRT3 identity.

The bounded existing consumer witness log now includes per-resource matches,
validity, b12, raster, candidate mapping and accumulated writer veto mask.
Mask bits: 0 unspecified, 1 missing replacement, 2 non-prepass, 3 missing
payload output, 4 output-state failure, 5 terrain replay, 6 queue rejection,
7 execution rejection, 8 stock replay fallback. Multiple causes accumulate
through publication and lighting and reset at retirement. No veto relaxed.
No new hooks, draw calls or shader changes.

Next: matched-profile sampling, terrain replay/queue/execution attribution,
then additional runtime evidence. Both proof flags remain false.
