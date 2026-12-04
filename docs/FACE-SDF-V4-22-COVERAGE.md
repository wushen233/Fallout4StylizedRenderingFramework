# V4-22 Runtime Material Identity and First GPU Debug

## Runtime coverage control

The new Face Coverage Debug control is a GPU texture preview under Directional Face SDF. Selecting it runs a dedicated CS from the existing validated Face publication callback. It samples only the exact Face producer marker in the current RGBA8 payload. It writes an independent RGBA8 preview at the current active extent. It declines an invalid publication, stale producer stamp, wrong format, invalid extent, occupied CS slots or failed binding. It touches no scene color, lighting shader, MRT, DSV, or persistent material slot. Its temporary CS bindings are cleared after use. Existing native fallback and Face SDF lighting remain in place.

Green denotes the observed Face producer marker. The control uses the already validated Face binding path. It is neither Shoes coverage nor a complete winner mask: unsupported Face writers can leave stale markers and no NPR receiver consumes this texture. The project debug view starts off. With the control off there is no additional GPU pass. With it on, the control uses one compute dispatch and one reusable RGBA8 texture sized to the active region. At 1920x1080 the output is 7.91 MiB, with one logical 4-byte input and 4-byte output per active texel, about 15.82 MiB of logical traffic, before caching. There is no runtime readback. OG gameplay and CPU/GPU timing are still unmeasured.

The shipped shader was compiled with FXC /WX and executed with WARP. Readback covers an exact blue=255 marker, blue=254 rejection, and an active output smaller than its source. The material replacement regression now creates a fresh token before drawing the replacement at winning depth. Clear, equal-depth, alpha-discard and Face exclusion tests remain.

## Native material identity

OG Address Library 673619 maps ProcessCommandBuffer to RVA 0x1D13A10. A bounded dumpbin read of the locally staged OG downgrade EXE at that VA did not yield coherent control flow. This disk image did not establish per-record boundaries; no decoded in-memory equivalent or caller context was available in this investigation. Existing source anchors cover Draw and DrawIndexed; current Face SDF schedule walks records and assigns profile order. It does not independently attest zero/multiple submissions, nested paths, or generic-record lifetimes. No new relay or ordinal assumption was installed.

The existing cb2 lane writer engages the native immediate constant-group map/flush or the builder before native copying. It uses variant table offsets and a landscape/utility exclusion; it is not an unallocated general material slot. A draw-local payload in an audited free/native constant is preferable to inferring ordinal, but needs a verified register, explicit zero on non-target draws, current identity at replay, and an established pixel transport. The external observer can correlate submitted IA/OM evidence without writing state, but cannot authorize pixels until it can prove native record execution boundaries. Neither path was certified for Shoes. Eight DFPrepass MRTs remain occupied, so no ninth target or unverified GBuffer/UAV/stencil bit is used. No Shoes ownership or NPR consumer is enabled.

## Capture correction and reproducibility

The raw RenderDoc call at dev.142 EID 25710 targets resource 911 through DSV 912 with ClearFlags 2 and stencil zero. This was stencil-only. Earlier combined depth/stencil inequality does not show destruction of D24. The V4-22 raw extraction is reproducible with RenderDoc 1.47 and tests/replay/v4-22-native-clear.py, setting F4SRF_RDC to the dev.142 capture and F4SRF_OUT to a writable evidence directory.

V4-21 evidence corresponds to the earlier successful run of the native evidence script, before optional clear-byte and swap-candidate fields were added. Those optional raw data fields were not reproduced in the follow-up and remain unverified. The captured CanonicalDepth dispatch binding is EID 26974 (source 551, destination 27247), and dev.143 scene clear EID 27429 is stencil-only. No consumer ownership proof is derived from these.

The next focused test may enable Face Coverage Debug once on OG with an existing Face SDF profile and check the control preview while moving past an occluder. Compare with Off. If the same test captures Shoes, the previous relay's topology marker remains available as corroboration; no dedicated dev.144 installation is needed.
