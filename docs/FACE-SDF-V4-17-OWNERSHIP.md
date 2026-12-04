# V4-17 First Native Material Ownership

## Selected target and replay

The disk-recorded MO2 开发 profile enables Vault 111 Outfit variants. Loose override order selects the CBBE Chinese translation provider for Meshes/DX/Vault111/Mini.nif and Materials/DX/Vault111/Shoes.bgsm. The local provider's DX_Vault_111_Outfit.esp resolves ARMO DXM_Vault111Mini (file FormID 01006BEC) to ARMA DXM_Vault111Mini_AA (01006BED), whose model is DX/Vault111/Mini.nif. The EX plugin has an override of the same ArmorAddon and also references it from Armor_Vault111_Underwear. These are plugin-local file IDs. The runtime equipped ARMO form remains unobserved.

Mini.nif block 79 is Shoes, with skin 80, BSLightingShaderProperty 82, no NiAlphaProperty, 5,816 vertices and 10,040 triangles. Its BGSM has Alpha Test disabled and depth write enabled. In the dev.138 Engine D3D11 capture, the boot albedo probe (480,703) passes EID 17159 at primitive 3749. DrawIndexed uses 30,120 indices, VS 23585, PS 25199, eight MRTs, and depth 911. D3D11 Replay reports depth test/write and stencil enabled, alpha-to-coverage off and full sample mask. The PS disassembly contains no discard. The independent RenderDoc Depth overlay has the boot silhouettes. This is a targeted asset/draw candidate with strong corroboration. The actual equipped FormID and runtime BGSM identity are unobserved. Backpack and Backpack Belts share an alpha-tested BGSM and stay outside the opaque test.

## Images and isolated GPU diagnostic

RenderDoc 1.47 replays the same dev.138 capture. EID 42179 provides resource 978 and Face Payload 46141 in a 1920x1080 allocation with 1280x720 active content. PNG export discards alpha for display only. The albedo probes have zero stored alpha even with valid RGB. Pre-presentation scene PNG is the complete 1280x720 R11G11B10_FLOAT composite (EID 43925, resource 45974) as mapped by RenderDoc; it is not the final post-upscale UI/present image.

At EID 17159 a before/after GPU readback detects 2,419 albedo changes in the active region; 2,103 of those exact bytes equal the value at first lighting. The local diagnostic image highlights the equal subset in teal and later differences in red. Equal bytes are not sufficient to prove uninterrupted ownership. The native Depth overlay is an isolated GPU replay output using EID 17159; its diagnostic colors are not an engine token. The numeric JSON and replay scripts preserve event, image parameters and source-data hashes. Original PNGs and derived diagnostics live under build/v4-17.

## Registry and runtime decision

Arm Character Trace is explicit and bounded at 90 seconds, with the existing absolute callback budget. Trace ready reports an available inventory and observed record candidates. Lock contention makes trace evidence incomplete. Capture export includes retention outcome, inventory readiness at frame start, candidate counts and actual RDC path. Report write success/failure is logged and shown in Inspector.

Inspector removes the speculative Record List Index to Draw Ordinal association. It waits for a normal replay-list return and accepts a diagnostic candidate only if the list is a single terminated record, exactly one native relay submission was observed, its registry fingerprint and generation match, and its full tuple is in the available inventory snapshot. Zero/multiple draws, missing observations and multi-record lists remain unknown. This proves a conservative diagnostic association, not material lifetime across arbitrary address reuse. Existing Face replay corroboration is independent.

No runtime GPU ownership resource, material-role shading view or NPR receiver is activated. The existing MRT slots are occupied. R32_UINT would require approximately 7.91 MiB at 1080p before view duplication. Complete winning-writer/clear and invalidation coverage has not been proven. Current diagnostic code adds no GPU target or draw to the game. Runtime CPU costs have not been measured.

## Focused next OG test

Use the existing Vault 111 Mini outfit. In the Inspector, arm Character Trace, then normally unequip and re-equip the outfit once to give the engine an opportunity to produce its records. Keep both boots and a neighboring surface in frame. If Trace shows ready, run Capture Character Frame and retain its automatically paired JSON and RDC. If the outfit change reused cached records, record the existing trace result instead of repeating random captures. No asset edit is needed.
