# FACE-02D-E3.3 — Runtime DXBC metadata
Baseline 3d26d39926f7011e81989e944e2014ac2866d322, E3 WARP and full CI passed.

Attach a private per-object signature classification to replacement Effect
pixel shaders immediately after successful CreateShaderChild, using the
final bytecode (including cache hit and recompile fallback). No descriptor
whitelist, persistent cache schema change, global raw pointer table or new
hook. The private data is bound to the D3D11 child lifetime. Metadata
attachment failure leaves the shader operational but unverified. Native
and other untagged objects remain unknown. Reflection failure or unsupported
signature/resources is rejected; no distinction between these causes yet.

At the existing bounded non-prepass sample, only read the expected PS's
private data if the post-callback actual PS matches with no class instances.
Log Face effect signature: 0 unknown, 1 rejected, 2 color-only. This
is a signature diagnostic, not a preservation or final draw verdict.
Record=true denotes the existing record anchor; record=false remains
a flush sample. No per-draw reflection or additional sample budget.

WARP checks absent, positive, negative, malformed value and malformed
length, restores the negative tag, and uses object metadata in the pixel
preservation fixture. Test helper assumes a trusted creator supplies the
same bytecode that created the object; it is not a general attestation API.

Open: actual runtime signature samples, exact immediate draw anchor,
RT0 albedo identity distinct from any producer overlap, other-stage
side effects, production pixel history and all other writer coverage.
Both production proof flags and non-prepass veto remain unchanged.
