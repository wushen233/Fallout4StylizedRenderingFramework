# V4-35 scoped OG engine certification candidate

The candidate limits the experimental compile request and actual PS check to
native descriptor 0x01200202. Its descriptor decodes as directional main
DIRSPLITS2, Poisson, RGB specular and BlendSplit. That macro signature
matches the dev.154 replay adapter at EID 46860. The capture does not expose
the native stage-map ID directly. The engine logs an actual PS match only
when the bound replacement and descriptor agree.

SSS requests the existing Exact Draw observer when both Skin environment
opt-ins are enabled. Existing install checks are retained. Before binding
at a candidate Draw, the observer rechecks the immediate context, original
vtable and all three live thunk slots. Slot loss disables the observer.
Native mode skips receiver queries and CB/SRV bindings on the lighting
route. The narrower compile gate leaves other light variants untouched.

At the active RG8 producer witness the candidate retains the prepass MRT
and depth identities and raster state. At the COM submission it rechecks
the current producer generation and SRV and records independent Material,
direct depth, raster and two-RTV observations. A failed direct depth match
does not imply a bad canonical copy. No canonical copy proof is inferred.
The logged comparisons are diagnostic and do not authorize the view.

| Route or operation | Candidate observation | Remaining certification |
| --- | --- | --- |
| Exact Draw COM | Direct Draw, DrawIndexed and DrawIndexedInstanced while the installed slots are owned | Actual availability in the Owner runtime and complete coverage for relevant writes |
| DrawRouteScope | Existing TriShape flush delivers Face SDF callbacks | No captured correspondence between this BlendSplit call and the flush/return window. Skin binding remains on COM |
| Opaque decals | Phase and observed depth/stencil preservation subset | Actual PS, output identities and masks, alias/subresource mapping and all submissions |
| Indirect, command lists, Dispatch, Copy, Resolve, Clear | No additional interception | Exclusion from the bounded resource write interval or a writer witness |
| Final association | Material MRT3, resource generation, direct depth, raster and accumulation probes | Main-world view provenance, canonical copy and complete writer accounting |

The engine scope deliberately submits Valid=0. It can collect variant,
route and association evidence in one session, but cannot show live
Soft/Hard lighting until the missing authorization is implemented.
There is no change to native shadow multiplication, RT7 writes, default
R8, Face SDF or the original draw count.

For one OG diagnostic session use F4SRF_OG_SKIN_COVERAGE=1 and
F4SRF_OG_SKIN_NPR=1, with SR and FG off. Use a third-person character in
direct sunlight. Select Soft or Hard and collect the existing COM install
log, Skin BlendSplit draw/draw-availability status, and the RDC from that
same session if needed. Native/Neutral visual parity is a fallback check
here. Soft/Hard visual acceptance requires a later candidate with an
eligible publication.
