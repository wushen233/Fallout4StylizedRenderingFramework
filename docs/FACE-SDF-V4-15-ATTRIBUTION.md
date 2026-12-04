# V4-15 Character Draw Attribution

RenderDoc 1.47 opened Fallout4_OG_0.6.0.0_20261204_180825_capture.rdc as D3D11. The capture has 5,152 actions and 4,921 draws. Its write time of 18:13:15 matches the dev.137 capture completion window. GBuffer albedo 978 is 1920×1080, with visible content in the upper-left active region.

| ROI | DFPrepass EID | Draw evidence |
| --- | --- | --- |
| Face (500,340) | 19226 | 13,104 indices exactly match the logged 4,368 triangles. Primitive 3785 passed on both albedo 978 and face payload 68758. Strong head candidate. |
| Eye (489,322) | 18331, 24229 | Multiple passing prepass draws. Exact Shape unconfirmed. |
| Glove region (476,463) | 18205 | 30,948 indices, single passing draw at the probe. Exact NIF and queue unconfirmed. |
| Strap region (536,419) | 18747, 18759 | Multiple passing prepass draws. |
| Foot region (481,704) | 18255 | Multiple fragments from the same draw. |
| Nearby control (569,483) | 25055 | Nearby passing scene draw. |

Evidence JSON preserves passing events, primary shader and IA/CB/OM resource IDs. Pixel History pass flags establish survival of tests, not the numerical value change. Deferred lighting EID 41720 reads albedo 978, normal 972, material 984, depth 911 and face payload 68758, and writes 1117/1120. Exact eye/outfit NIF and Post-VS corroboration remain open. The eight PS-null Inspector replay samples remain unattributed.

Capture Character Frame requests one Engine D3D11 capture. Matching request ID gates sampling and markers at the existing RenderDoc frame boundaries. Pending automatic export is processed when the Inspector UI draws again. The JSON joins the complete nonzero Shape/Property/Material/RendererGeometry tuple as a snapshot comparison. Scene presence grants no draw or pixel authority.

The replay probe reuses the existing Face SDF profile association through the original draw relay. A cached Face match corroborates profile selection, not exact geometry identity. Inspector record candidates still require the same frame and fingerprint. Generic cached records and ambiguous record-to-draw mapping remain unknown. No global cache refresh is attempted.

Pixel transport and pixel debug views remain gated. No integer target or new GBuffer/Stencil bit is allocated. Coverage of all writers, native depth/discard winners, clears, resource reuse and view invalidation is unproven. Cloth lighting remains Native. CPU/GPU overhead has not been benchmarked.
