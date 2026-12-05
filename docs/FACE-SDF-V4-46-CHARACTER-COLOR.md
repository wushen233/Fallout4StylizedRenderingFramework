# V4-46 Character Color

Endfield R1–R5 are accepted research inputs. The original R5 atlas is a CPU reference. The GPU fixture uses a separate, original RGBA8 sRGB resource and an explicit clamp sampler.

| Feature | Evidence and integration status |
| --- | --- |
| Material brightness/saturation | Shared linear RGB function and WARP draw/readback. Runtime Base routing still needs a verified material identity and a Prepass consumer witness. |
| Chromatic diffuse | Existing Hair Preview uses the shared chromatic response, retaining the existing tint and threshold defaults. WARP also exercises an independent scalar response. Runtime controls for independent RGB endpoints and scalar response remain open. |
| Shadow LUT | WARP tests actual RGBA8 sRGB decoding, a transition between adjacent B slices, and exact disabled and zero-weight bypass. t74 and s7 are test registers only. Production register ownership and restoration are open. |
| Specular color | Independent R5 numerical prototype. Runtime addition awaits a verified direct-only specular insertion point and a shadowed GPU test. |

The tested OG Directional Native DXBC matches the preceding source exactly. The Skin/Hair variant compiles and the existing joint WARP checks continue to pass. Live binding and a new candidate replay remain open.

## Upstream reuse

Reuse the existing DFLight diffuse lobe and its visibility, shifted specular, and the Character Directional receiver. Preserve SSS, GI, IBL, Skylighting, Dynamic Cubemaps, Vanilla PBR, Extended Materials, Screen Space Shadows, Character Lighting and the DFComposite indirect/HDR path. A material adjustment needs explicit evidence for its GBuffer and downstream consumers. Style profiles should initially select parameters on the CPU.
