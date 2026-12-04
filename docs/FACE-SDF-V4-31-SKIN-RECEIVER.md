# V4-31 Skin NPR Receiver Review

## Accepted coverage and capture identity

Owner accepted dev.154 face/body coverage, tested views and occlusion. The D3D11 capture finished at 00:39:44.663 and matches the modification time of Fallout4_OG_0.6.0.0_20261205_003332_capture.rdc. Its RT7 is resource 24073, RG8_UNORM, 1920×1080, one mip/sample. No SkinCoverage preview resource was present. The startup had 2818 compiled variants, zero hits/failures, and logged RG8 generation 1. The 56 accepted coverage samples out of 57 do not certify the lighting writer.

## Actual writer evidence

RenderDoc 1.47 replay first directional accumulation draw EID 46860 uses DFLight.PS resource 10498. Before it, RT7 clears at EID 4037 and its last tracked color output is EID 27567. The final RT7 G histogram has 2,059,333 zeros, 14,108 exact 255 values and 159 intermediate values. Every 255 sample maps to final material class 5 in this frame. R and G are byte-identical across this frame, which does not establish image equivalence with an R8 run.

Face (786,513), leg (819,790), and hand (861,775) finish at R/G=255/255. Last RT7 changes are EIDs 21371, 20238 and 20250 respectively. The eye (802,497), hair (782,451), cloth (780,600), boot (764,1018), and background (1039,693) finish at 0/0. Hair EID 21952 removes an earlier positive at its probe. The resulting per-pixel evidence and full resource use lists remain local.

Material and scene depth have writers that do not carry RT7. EID 27680 uses ISCopy.PS 10726 with the scene DSV 551, depth writes on, RT7 unbound. EIDs 27730 and 27739 use DFComposite.PS 10700 with DSV 551, depth writes off, RT7 unbound. EID 27730 changes 22 material texels, none of which overlaps a final exact-positive marker in this capture. EID 27739 changes no material texels. These draws demonstrate incomplete RT7 participation after the last tracked RT7 write. The frame does not establish non-overlap in other views or scenes. RenderDoc GetUsage only returned a creation entry for the DFLight PS resource, so it did not establish all PS bind/use events. Resource-wide enumeration remains open.

## Receiver and rejection

SkinDirect.hlsli implements Native, Neutral, Soft and Hard direct-diffuse selection. The callable receiver requires an explicit writer-certified input, exact positive marker and Face-SDF ownership exclusion. It uses the existing grazing transition with finite checks and explicit settings for ramp, intensity, floor and tints. WARP draws with actual RG8 data exercise Native/Neutral, Soft/Hard, failed certification, Face ownership exclusion, a missing marker and grazing/backface fallback. The historical shader-replacement adapter now compiles this same helper. No runtime resource or constant slot was allocated.

The existing decal boundary supplies a separate negative Skin lighting witness, distinct from Coverage acceptance. The runtime reports producer unavailable, decal boundary unverified or writer coverage unverified. The session-only mode buttons report Requested and Effective explicitly. Their selected request remains Native at the lighting stage because writer certification and a final same-view DFLight publication are unavailable. Tints and ramp settings are exposed by the shader model but live parameter controls and DFLight bindings are pending. Face/Body encoded transport was not enabled. Default R8, R10, and default GPU work remain unchanged.

## Next concentrated validation

The candidate exposes the actual rejection reason while retaining native lighting. The missing condition is a narrow final-writer mechanism that either carries or invalidates RT7 ownership at the late depth/copy/composite boundaries and handles stock writers before authorizing a view. After that is validated, test Native/Neutral/Soft/Hard, turn the character, verify Face SDF exclusivity and SSS, and capture the main Directional Draw and later shadow modulation in one session. A coverage retest or a Shoes/Executor test is unnecessary.
