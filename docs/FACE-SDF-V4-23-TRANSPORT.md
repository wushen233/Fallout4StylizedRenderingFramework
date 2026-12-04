# V4-23 Character Material Transport

## Accepted OG control

Owner accepted the Face Coverage Debug test on OG 1.10.163, build v0.6.1-dev.145, source 246f1bf55fda1632419f8cbaabff75f907a72204. The four 1920×1080 screenshots show 3234, 360, 2869 and 0 green display pixels for front, side, partial pillar occlusion and full pillar occlusion. The counts describe the rendered UI preview. The control confirms visible Face marker behavior in these scenarios. Complete native writer coverage remains unverified.

The Face preview is now session-only. A previously stored selection is ignored on load and omitted from subsequent saves. The render publication callback releases its compute preview cache after the view is switched off. Preview results retain their snapshot through UI import and reject a mode mismatch. Failed compute preparation, allocation or temporary binding now increases the debug publication rejection count.

## Native submission evidence

For the local staged OG EXE, the version resource reports 1.10.163.0. Address Library 673619 gives RVA 0x01D13A10. The PE image base is 0x140000000 and the executable .text section begins at virtual address 0x1000 and raw offset 0x400. The resulting file offset is 0x01D12E10. Its first 16 bytes are 3D CC 76 9D C7 3D 3E C9 B7 AA AA 04 F2 0B 06 B4, matching the earlier dumpbin result. This rules out confusing RVA with raw offset in that read. Version metadata and the disk bytes do not establish the loaded executor's control flow. No Fallout4 process was present during the check.

The previous four captures provide byte-identical Shoes index data and matching IA/PS evidence. Existing relays validate native Draw and DrawIndexed anchors. The missing link is the active record payload at each individual submission, including records emitting zero or multiple draws, and exact replay lifetime. Capture ordinals and geometry counts cannot supply this link. The existing cb2 writer has variant-local offsets and face/landscape/utility constraints. Carrying a generic marker requires an independently validated field with explicit initialization and preserved identity through record copying and replay.

## Material transport and NPR status

A separate R32_UINT target would use 7.91 MiB at 1920×1080. The V4-21 WARP ownership fixture establishes feasibility when target and non-target writers both participate. Game DFPrepass already uses eight MRTs. A separate diagnostic redraw must prove that the identified native submission, native depth and exact raster match and that equal-depth competitors cannot be reported as the target. Alternate cloth or skin requires its own record-to-submission proof.

No ordinary material runtime source is authorized by the current evidence. The existing isolated Native/Neutral/NPR core remains available for testing. No new Character Material GPU transport, non-face preview, or NPR light contribution is active. This change adds zero GPU draws, dispatches, shader permutations, readbacks or texture allocations. Existing selected Face Coverage still uses one dispatch and a reusable RGBA8 texture. No frame-time claims are made.

The next useful runtime evidence is one correlated OG recording that can identify the exact active native record at a non-face draw, with selected and adjacent control geometry and the actual IA, shaders and depth state. A verified record-local identity channel is an alternative to recovering the full replay scheduler. After one succeeds, test material coverage separately from production ownership, including equal-depth overwrite, alpha discard, foreground skin, a second actor sharing the material, and resource/view changes. The accepted Face screenshot cases already cover the existing control.

## Baseline CI correction

V4-21 run 47339236717 succeeded. V4-22 run 47340928725 passed Lint and failed Windows Release at Compile runtime shaders. The test reported 265 compiled variants, zero compiler failures and one uncovered source, FO4/FaceSDF/CoverageDebugCS.hlsl. The runtime shader inventory now compiles that source as cs_5_0 alongside the existing WARP readback coverage.
