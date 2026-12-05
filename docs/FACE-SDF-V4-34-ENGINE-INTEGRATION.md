# V4-34 engine integration

Review parent: `e14ef85eb63746bf7a058396fc4d2a1da9e7965f`.
OG experiment only. Normal startup continues to use R8 and adds no GPU pass.
The experiment requires both F4SRF_OG_SKIN_COVERAGE=1 and
F4SRF_OG_SKIN_NPR=1. These opt-ins do not grant writer authorization.

## Engine path

SSS registers a DFLight contribution through the real shader injection
registry. The compile request consumes the request token, excludes the SSS
prepass define from DFLight, and emits the Receiver define only for OG
Directional DIRSPLITS2 excluding Shadow-only, Ambient and BlendSplit.
This keeps the marker/constant ABI in the compile-cache identity and
excludes the observed BlendSplit permutation from live activation.

The Skin lifecycle opens a per-thread prepass epoch, retains an RG8 producer
candidate after the existing producer witness, enters the DeferredLights
callbacks and retires on exit. A nested lighting scope or mismatched frame,
device or immediate context rejects the candidate. This is a producer
candidate, not an eligible final GBuffer publication.

The existing Exact Draw COM forwarder checks the real engine-bound variant
and queries the actual PS. It can bind the candidate RG8 SRV and owned b13
around the single native call with Valid=0. The scope validates same-device
resources, texture shape, slots and restores the prior CB range and SRV.
The two slots must be unoccupied at the engine entry. The UI keeps mode and
tuning values in an immutable snapshot consumed by this scope, and reports
the actual PS and binding observations separately from the requested mode.
No new COM install path or permissions are added.

## Writer accounting and gaps

| Engine boundary | Present evidence | Still unverified |
| --- | --- | --- |
| DeferredPrePass | Frame, epoch, immediate context, device, producer generation and retained SRV | Final material/depth resources, subresource identity and view witness |
| WorldOpaqueDecals | Phase entry and normal return. Existing COM forwarding can count observed draws and check the actual depth/stencil preservation subset | Actual decal PS and effective defines, all output views and masks, source subresources, complete coverage of the phase |
| Exact Draw COM | DrawIndexed, Draw and DrawIndexedInstanced where the observer retained ownership, plus actual injected PS test | DrawInstanced, indirect, command-list submissions and tracked native route coverage; observer availability in the Owner environment |
| DeferredLightsImpl | Candidate entered before the observed Draw and retired on exit | Canonical depth copy witness, accumulation RTV, raster and blend association |
| Resource/compute operations | No proof added | Relevant Dispatch, Copy, Resolve, Clear and non-observed aliases |

A decal phase alone does not authorize a Skin writer. The recorded
depth/stencil check distinguishes preserving states without asserting the
remaining shader and resource conditions. The full writer certification
and final Material/Depth association are missing, so this build never
uploads Valid=1. It does not alter the accepted Face SDF path or RT7 channels.

## Local checks

The Windows ReleaseDbg plugin target compiled. WARP Receiver Draw/Readback
passed after the same-device and RG8 texture validation was added. No
in-game test or install was performed. Package and full shader-matrix status
are tracked by CI rather than inferred from the local plugin build.
