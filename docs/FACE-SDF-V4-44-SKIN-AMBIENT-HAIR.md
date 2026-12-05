# V4-44 Skin Ambient, profiling and Hair foundation

The accepted Direct baseline stays at dev.174. Its CI 47510680564 passed.

## Upstream reuse audit

| Path | Decision |
| --- | --- |
| SSS | Preserve first Composite sequencing and downstream blur. No new SSS pass. |
| DALC/IBL, Skylighting, SSGI | Reuse the existing Composite fit, residual subtraction, AO and bounce. Add optional intensity and tint only to the fitted ambient addback. Direct replacement can change the fit input, so numeric independence is not assumed. |
| Dynamic Cubemaps, Vanilla PBR, Extended Materials, Screen Space Shadows | Preserve existing reflection, Eye special handling, roughness, material and visibility paths. |
| DFLight native Hair and Character Lighting | Preserve native lobes and dynamic lighting. The Class 1 test prototype tints the low end of the native hair intensity ramp without replacing its BRDF. |
| FrameProfiler | Export a bounded window from the existing engine-frame boundary and timestamp-query results. Composite self time and total instrumented time are separate from wall-clock frame interval. A sample without a new Composite result flags timings unavailable. |
| New transport | An independent 48-byte typed SRV on Composite t70, scoped to the injected first Composite shader. Actual resources, frame, producer generation and raster are checked. Face b8 and payload remain independent. |

The ambient receiver uses the exact t3 texel to select Material Class 5. An accepted Face Ambient response takes precedence. With SSGI disabled the original early return applies. Native R8 and the strict inhibition remain. The current typed buffer ABI is 0x53414D31, with allocation and active extent in the second row, tint and intensity in the third row. Local FXC reflection confirms t70 and the unchanged Face cbuffer at b8.

## Hair and Strict identity boundary

DFPrepass opaque Hair writes Class 1 and projects the hair material vector into the tangent, bitangent and normal basis before writing Material RGB. This is a shading vector, not a full tangent basis. Blend uses a different alpha/coverage contract. In the native Directional branch the diffuse response is capped by albedo alpha and uses the first shifted lobe plus NdotL; specular is computed separately from the second shifted lobe. The dev.159 target has 9046 Class 1 texels, including (790,417), (797,461), (821,478), and (775,549) around the character's head. They establish class membership, not precise Hair ownership. WARP exercises independent tint, native/neutral identity, non-target fallback and zero external visibility. The Hair shader stays isolated.

The root-level instanced PS 25275 in the dev.167 capture is an RGB attribute writer with RT7 absent and Material A prevented by the write mask. This is not a safe geometry replacement anchor. The unresolved Strict path still needs a target variant that binds the real RT7 and writes its marker in the same accepted fragment, including depth, stencil, alpha discard and equal-depth replacement. Reusing the sampled instanced route as a second draw would not prove that contract. Strict remains Native.
