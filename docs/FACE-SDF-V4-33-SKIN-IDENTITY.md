# V4-33 Skin identity preservation

Reviewed base: `2eb60ded1ce0d1b2a869bfbca9c7073f2f7e282a` (Draft PR #16).
V4-32 CI 47468625280 completed successfully.

## Surface identity

Skin G denotes the material category of the underlying visible surface. A writer
that changes continuous attributes can preserve that category. A replacement
surface requires a new marker or invalidation. Unclassified writers cannot
authorize a publication.

RenderDoc 1.47, OG dev.154, capture ending in `003332_capture.rdc`:

- EID 27680 copies resource 612 to 615. Resource 615 is then read as decal
  `g_tNormal` at both 27730 and 27739, and has no other recorded uses.
  The copy does not write depth, stencil, class or RT7.
- EIDs 27730 and 27739 project decal attributes using normal 615, scene depth
  551, decal records and decal textures. Neither writes depth. The material
  attachment 624 uses SrcAlpha/InvSrcAlpha with RGB write mask 7, so A retains
  the underlying class. The stencil test is Equal on both faces and the pass
  operation is Replace. With identical 0xff read and write masks, every passing
  sample already contains the reference value it would receive. Stencil- and
  depth-fail operations are Keep. This explains stencil preservation even for
  same-value fragments without relying on the observed zero byte delta.
- Certification of those individual captured draws does not establish coverage
  of late writers in a running view. The checked CPU predicate still requires
  the actual shader, surface/view relationship and complete output witness.
  No RT7 channel is modified by this change.

## Why normal replay was unchanged

The offline replacement used the original EID 46860 and the exact-positive
pixel intervals of resource 24073. It read R11G11B10 accumulation. The witness
returns an explicit RGB diagnostic only for the selected pixels. No game
shader uses these diagnostics.

| Check | Exact marker pixels |
| --- | ---: |
| Reached the active directional diffuse path | 14,108 |
| Class guard passed | 14,108 |
| Excluded by existing Face ownership | 1,318 |
| Face-unowned but NdotL at or below 0.001 | 4,018 |
| Face-unowned and NdotL above 0.001 | 8,772 |
| Finite positive native diffuse weight, before intersecting other guards | 10,012 |
| Finite light color | 14,108 |
| Detected Hard core RGB difference before shadow, threshold 0.00001 | 8,761 |
| Native detailed diffuse shadow multiplier greater than zero | 0 |
| Changed normal Soft/Hard accumulated diffuse or specular | 0 |

The capture has 138 marked pixels with nonzero accumulated diffuse, which does
not mean the replaced lobe survives. A forced-input positive control changed
all 14,108 marked pixels between reference and Hard at the diagnostic output.
The control is intentionally separate from normal lighting acceptance. The
combined shadow factor explains the loss of the changed lobe in this frame.
The probe does not isolate which individual shadow input drove it to zero.

## C++ and shader status

The C++ 80-byte ABI and D3D11 draw scope now validate the current PS, marker
view format and actual b13/t69 bindings, clear owned constants on exit, and
restore the previous bindings and CB range. WARP uses this scope and the real
Receiver HLSL with RG8 targets. It verifies native identity, valid Soft/Hard,
mid-ramp and shadow tint, missing SRV, wrong ABI and nested rejection.
Both Face-compiled and Face-free OG DFLight opt-in permutations compile and
reflect the same Receiver ABI. The Face-compiled path keeps its per-pixel
exclusion.

This scope is exercised in WARP. It is not registered on an engine draw.
Final per-view publication and runtime debit/restore at a certified native
submission, including complete late-writer accounting, remain open. Live UI
and game activation remain disabled. Default compilation, R8, and R10 are
unchanged. No candidate is offered for installation.

Local evidence is under build/v4-33: late-semantics.json, probe-counts.json,
skin-comparison.json and the isolated FXC/RenderDoc adapters.
