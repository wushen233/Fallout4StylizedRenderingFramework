# V4-41 Skin surface writer evidence

Bounded review of the accepted OG dev.167 capture, 20261205_171513, before Directional EID 30973. Event and resource IDs are local to the capture.

| Event | Observed contract | Remaining runtime proof |
| --- | --- | --- |
| 20111 DFPrepass:8102 | PS 35846 binds Material 624, Depth 551 and RT7 23652 in an annotated command buffer. | A single producer binding cannot establish coverage of later geometry and equal-depth replacements. |
| 20203 ISCopy::0 | PS 25272 reads 23489. Material target is bound with RGB-only OM mask, depth writes off, RT7 absent. Both stencil faces can replace with reference 0 under ALWAYS. | Certify actual copy outputs and raster mapping. Account for this stencil mutation before subsequent stencil consumers. |
| 20295, 20305, 20315 instanced attributes | PS 25275 reads main depth 551. Material A is masked, depth writes are off and RT7 is absent. Both stencil faces use EQUAL, reference 0, read and write masks 255, KEEP on stencil and depth failure, REPLACE on pass. Passing samples already equal the replacement. | These draws occur at the capture root. The existing draw sampler does not establish complete instanced writer coverage or compare the actual output resource/subresource and raster contract at runtime. |
| 20369 clear | Clears depth and stencil on resource 23671, distinct from main depth 551 in this capture. | Validate resource identity whenever classifying this path at runtime. |
| 20662 clear | Main depth/stencil 551, stencil-only clear to zero. | Track later stencil consumers and establish continuity through Directional submission. |
| 30973 directional | Accepted V4-40R1 receiver route and disabled constants. | Also validate accumulation roles and alpha blend and certify intervening writers before enabling. |

The earlier runtime sample of 42 decal observations with zero preserving checks cannot be joined one-to-one to these GPU events. In particular, the three observed instanced draws satisfy the depth/stencil preservation predicate, unlike the stencil-mutating copy. The bounded command record invalidation branch can also bypass the existing observer. It is now counted separately. Draw observations differentiate depth-write risk, front or back stencil mutation, missing state and preservation. None of these classifications establishes full writer or clear coverage on its own.

ReleaseDbg and FaceTransportViewWitness WARP passed locally. Valid remains zero. No activation, new installation, or runtime regression of an activated path was attempted. Local outputs are under build/v4-41.

## R1 authorization boundary

Surface identity and native execution now have separate predicates. A certified stencil metadata operation can preserve the surface even if it changes stencil. It still needs evidence for subsequent native stencil selection. The Receiver constant upload uses the same conditional authorization helper as the WARP draw/readback test.

The live view does not enter Eligible. Startup of the RG8 producer only witnesses one valid binding. The existing command record and graphics flush routes still do not establish ownership of all equal-depth geometry replacements, or prove the root-level attribute draw and main stencil clear ordering across views. No capture-local IDs authorize a live view. The WARP positive and negative outputs exercise the Receiver authorization helper with controlled evidence, without certifying those engine routes.
