# V4-14 Runtime Character Inspector

Review base is V4-13 2bc355df5f1204689cb98ee93869786086775fa3 on Draft PR #16. The R10 runtime baseline and the separate review branches remain independent.

## Evidence exposed by the inspector

Open the Runtime Character Inspector section in Directional Face SDF settings. Sampling starts only on request and ends on stop, a ten-second deadline, or a bounded observation budget. The report is written once per export to the F4SE user directory. It contains numeric identities from the current process only. Treat the report as local diagnostic data.

| Stage | Evidence | Limit |
| --- | --- | --- |
| Immediate Prepass SetupGeometry | Player reference and FormID, shape name and instance, renderer geometry, lighting property and material instance, descriptor and flags, native part, shape-local ENMS declaration | A Setup observation is not a Draw count. Only passes seen at the existing Prepass hook are included, so separate transparent passes can be absent. |
| Command-buffer build | Same CPU observations, first returned command record identity | Cached commands can replay without building again. A record address is not a generation-safe replay key. |
| DrawTriShape boundary | A RenderDoc marker for a unique same-frame immediate renderer geometry candidate while the annotation sink is active | Confirm the adjacent EID in the capture. Other draw routes and ambiguous candidates are not tagged. |
| Command Draw/DrawIndexed replay boundary | Frame, replay ordinal, actual bound VS/PS objects, RTV0/DSV, depth enable and write mask, stencil state, raster/blend state IDs, IA slot 0, index buffer and format | Up to eight unmatched samples. Remaining capacity is reserved for candidates tied to a same-frame command header fingerprint, unique record address and replay-list ordinal. This is diagnostic correlation, not persistent Actor or GPU pixel identity. |
| CPU opacity shortlist | Textured ordinary descriptor, no Alpha Test/Blend descriptor flags, non-null renderer geometry | Preliminary shortlist only. Actual queue/OM state, equip association and neighboring control still need evidence. |

The importer resolves the shape-local NiStringExtraData ENMS.Profile using the V4-13 declaration resolver, including cloth.cloth. Alpha descriptors remain visible in the CPU report. Equipment, ArmorAddon, NIF/BGSM origins, draw linkage where unproven, and GPU pixel ownership stay UNKNOWN. No file in MO2 or the game is read as a substitute for a live binding. Full graphics state, selected-shape pixel visualization, stable replay association, shader hashes, and automated attachment-to-ArmorAddon mapping remain open.

## Route C and Route B

The inspector changes no shaders, shader variants, GPU allocations, draw count, shader bindings or render state. Disabled overhead is an atomic flag check at the pre-existing observation points and, where applicable, reading the current frame for the existing relays. Collection uses bounded data, try-lock sampling and read-only device-context getters. CPU/GPU timings remain unmeasured. Experimental NPR lighting stays Native across OG, NG and AE.

| Candidate transport | Decision |
| --- | --- |
| Existing GBuffer or stencil | Reserve no bits without evidence across every participating writer and consumer. |
| Separate integer target | Keep V4-13 WARP as reference. 1080p R32_UINT storage alone is about 7.91 MiB; no target is allocated in game. |
| Dedicated producer scope | Requires real depth/alpha winners, all competing writers, per-view token generation, clears and replay/gear invalidation before use. |
| Read-only replay | Useful for attribution and comparison. A depth match alone cannot prove which writer owns a pixel. |

Route B remains evidence-only. Native geometry/IA and OM samples will guide its evaluation. NPC support is not enabled. No accepted Face SDF or R10 path was changed.

## One OG test

1. In OG 1.10.163, switch to a scene in which the player's equipped outfit and a neighboring native control are visible. Use Engine D3D11 as the RenderDoc capture target.
2. Open Directional Face SDF settings, expand Runtime Character Inspector, choose Sample player prepass and trigger an Engine D3D11 frame capture promptly in the same sampling window. Stop sampling and export the report.
3. Provide the capture and the exported JSON. Inspect candidates marked by the report, then correlate any TriShape labels with the actual Draw and check replay, depth, shadow, lighting and motion. The initial capture can use the current outfit. No source asset edit or manual ArmorAddon investigation is required.
