# V4-37 directional submission and scoped Skin authorization

Review parent `649b722ecda7ba12521df708124c6b1aa7ab83b1`.

## Directional callsite

The OG capture EID 53092 executes DrawIndexed(6, 0, 0), TriangleList, VS
10669 and PS 11079. Its R16 index buffer is resource 2953 at byte offset
256. Vertex streams 0 and 1 are resources 2953 and 20014. These constrain
the submission signature but do not identify the native caller.
RenderDoc CaptureFile.HasCallstacks() is false.

CommonLibF4 identifies DeferredLightsImpl as OG Address Library 1108521 and
SetDirtyStates as 1557284. The local OG address table resolves those to
0x028529B0 and 0x01D16C00. A bounded PE unwind-range inspection of the
local downgrade EXE could not recover coherent instructions at either
entry. The known ProcessCommandBuffer entry 0x01D13A10 likewise does not
decode coherently in that disk image, despite its previously verified
in-memory range. Disk content is not a sound basis for patch bytes,
an ABI proof or an inferred native caller. The existing DeferredLightsImpl
and SunShadowRender scopes give phase information only. No new callsite
hook is installed.

## Direct-depth and output checks

The candidate now requires the same single-subresource depth identity
at the producer DSV, consumer t3 and actual Draw DSV. The existing
resource-view helpers check a single mip, slice and sample and exact
allocation dimensions. The generation and frame checks remain. It
also checks current Material identity, exact raster mapping, distinct
accumulation RTVs and One/One Add with full color masks for both targets
before staging the experimental binding. These checks do not substitute
for view provenance, exact submission or bounded writer accounting.
The authorized bit remains clear. No canonical depth copy dependency is
introduced for the captured direct-depth route.

## Normal-light replay

At EID 53092, the same-build Native repeat and Neutral both have zero
diffuse and specular differences from rebuilt Native. The capture versus
rebuilt Native differs by 7 diffuse and 45 specular words. The replay
adapter uses exact positive runs extracted from actual RT7 resource 24470,
not captured dynamic b13/t69 bindings. Native lighting and shadow
multiplication remain in the Soft/Hard substitutions.

| Mode | Changed diffuse pixels | Outside exact markers | Intermediate marker changes | Changed specular pixels |
| --- | ---: | ---: | ---: | ---: |
| Soft | 10,924 | 0 | 0 | 0 |
| Hard | 10,937 | 0 | 0 | 0 |

The sampled hard-core diagnostic reports changes before downstream shadow
and output processing. The shadow probe is positive on 13,172 of 13,391
exact marker pixels. Both normal NPR modes change the final display hash
while Native repeat and Neutral match it. Individual Composite resources
also change on Native repeat, so their byte hashes alone do not establish
an isolated NPR delta. No late-writer invalidated-region mask was certified.
Binary capture evidence, disassembly and game bytes remain local under
build/v4-37.

## Architecture decision

- Dedicated directional submission preserves native blend order, shadow and
  specular and avoids an extra pass. It remains preferred if the six-index
  engine call and final writer contract can be witnessed from live code.
- An engine-owned final GBuffer classification pass could make resource
  provenance explicit, but material class alone cannot reconstruct covered
  Skin identity after relevant writes. It needs a surviving marker and
  closed writer contract or a validated final surface classification.
- A separate Skin direct delta pass requires access to both original and
  replacement detailed diffuse under identical shadows. It must add only
  their difference to the correct target before Composite and SSS. Target
  precision, signed delta, ordering, specular preservation and extra
  bandwidth must be measured. A screen-space brightness adjustment cannot
  implement that contract.

No live NPR package is produced while exact submission and writer
certification are unresolved.
