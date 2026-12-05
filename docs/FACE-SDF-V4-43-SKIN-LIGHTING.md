# V4-43 Skin lighting and character material foundation

The accepted OG baseline is dev.172 at 5b3313fad4f6605b5a3b875947ac325ee1eab215. CI 47508204022 passed. The baseline Capture and replay numbers in the V4-42 report are preserved. Soft and Hard presets retain their existing numbers.

## Responsibilities

| Boundary | Current implementation |
| --- | --- |
| Material selection | Strict RG8 and final Class 5 Preview remain distinct. Final class is not actor or skin identity. |
| Lighting policy | Directional Preview has its own scoped authorization and request revision. Future ambient authorization belongs to Composite. |
| Direct model | SkinDirect owns response math. The Receiver supplies parameters and selection. The native directional shadow multiplication remains downstream. |
| Ambient model | SkinAmbient accepts a fitted ambient addback in isolation. It leaves residual direct and bounce independent and runs before the original AO multiply. |
| Settings and test interface | SSS UI and F4SRF_TestSkinNprV1 read a common request snapshot. The current presentation can move later without moving the transport. |
| Runtime evidence | Binding-open and native-return evidence are separate from a captured GPU draw. Retired views retain historical evidence only. |

## Ambient and strict ownership

The proven R10 Composite split reconstructs DALC/IBL, limits its fit by the diffuse input, subtracts that native estimate, applies AO to the residual, then adds the AO-modulated ambient and SSGI bounce. Specular follows a separate path. SSS processes the first Composite result downstream. The isolated ambient test scales and tints only the fitted addback and verifies Face exclusion, non-target identity and retained residual at zero intensity. It does not authorize live Composite. An independent live policy needs actual Composite view, source and depth identities, conflict-free bindings and the actual Face Ambient ownership result, which differs from Face Direct ownership.

Strict identity should be maintained by the same passing fragments that write final Material and depth. For an unclassified replacement, a certified local RT7.G clear must exactly share coverage including alpha discard, stencil and equal-depth acceptance. A second draw or depth equality alone cannot guarantee this. Existing injected RG8 transport already demonstrates synchronized marker writes on supported variants. Root-level instanced groups and stock fallback writers lack that output coverage proof. RGB-only writers can preserve identity when their mappings are certified. Keep Material A encoding unchanged and retain strict fail-closed behavior.
