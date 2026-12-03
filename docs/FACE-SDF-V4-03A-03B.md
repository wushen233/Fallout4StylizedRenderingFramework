# Face SDF V4-03A / V4-03B progress

## Independent cascade

Capture_3 EID 43708 has DXBC hash f1d5ba89-a12d9561-256a5e8e-2b56965f and PS bytecode SHA-256 03f466b5e4416588a4e44ae3beffdd6db215c6cc95c0e0ac810df4e212776345. Its embedded source maps to the SHADOW_ONLY main at line 5184 in the captured build. Reflection has normal/material/depth and cascade comparison t5. Its outputs are o0=result.zzzz and o1=(result.xyz,1), with no reflected ambient inputs. The captured OM uses DstColor/Zero/Add with mask 15. Exact native descriptor and defines remain unverified.

Bypass is blocked at receiver admission. The existing CPU View Witness explicitly returns Unknown for SHADOW_ONLY, and the directional mapping proof requires the existing main-light resource layout. Shadow b2 has no equivalent LightVector. Establish a separate preview-only receiver proof for the observed family and blend, current publication, RT identity, extent, View Witness and ordinary Face marker/material. Modify only the multiplied visibility term after that proof. AMBIENT and BLENDSPLIT require separate work.

## Ambient

EID 43729 uses additive blending and reflects g_tGbufferNormal, g_tGbufferMaterial, g_tGbufferShadingData, Skylighting probe data, AlbedoTexture and VertexAOTexture, and IBL environment/sky textures. This matches the resources consumed by the ambient family, but reflection alone does not isolate the gradient, AO, probe visibility or IBL terms. The existing numeric samples establish an additive difference, not its individual causes. Near-boundary sampling and offline component isolation are pending. No safe head reference direction has been demonstrated for this pass or Composite. No ambient parameter is shipped here.

## Implemented direct response

Session-only SDF direct contrast defaults to 1 and clamps to [1,4]. For admitted experimental Hybrid/Replace pixels it applies saturate((factor - 0.5) × contrast + 0.5), before Shadow Floor. Force Fully Lit retains priority. At 1 the old computation is preserved, and Multiply and native fallback retain their previous path. This shapes the SDF transition and is separate from Direct Light Intensity. Lit/Shadow Tint are deferred pending a model for nonzero shadow direct energy and independent ambient. No per-profile or physical normalization claim is made.

The new float uses byte 48 of the existing 64-byte b8 allocation. Existing field offsets and all SRV/RT slots stay fixed. CPU contract tests checked clamping, production default, nonfinite rejection and existing debug semantics. Local pinned MSVC 14.44 / SDK 10.0.26100.0 contract test and diff check passed.

For a consolidated runtime check, use the prior scene with Force Fully Lit off and compare contrast 1 and 4 in Replace and Hybrid. Verify dark/lit endpoints, narrower transitions, unchanged non-face and Multiply output, and reset to 1. Re-enable Force Fully Lit to confirm that either contrast setting yields the same fully lit result. Full CI/package and runtime acceptance are tracked separately.
