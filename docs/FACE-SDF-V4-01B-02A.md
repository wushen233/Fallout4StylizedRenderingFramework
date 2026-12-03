# Face SDF V4-01B / V4-02A progress

## Independent shadow families

| DFLight family | Static shader output | Capture required |
| --- | --- | --- |
| SHADOW_ONLY | Target 0 receives S.zzzz and target 1 receives (S.xyz,1), where S = 1 + fade × (shadow − 1). | Confirm bound blend factors, write mask, RT identity and draw order. |
| SHADOW_ONLY_BLEND_SPLIT without AMBIENT | Same output form, using the split permutation's shadow calculation. | Confirm split selection and whether the target pixel is written. |
| SHADOW_ONLY_BLEND_SPLIT with AMBIENT | Diffuse RGB contains ambientDiffuse + S and alpha carries S. Specular RGB contains ambientSpecular + S. | Recover blend factors before separating visibility and additive lighting. |
| UNSHADOWED | Main diffuse/specular family, with Face SDF guarded by DIRECTIONAL and FACE_SDF. | Verify the actual descriptor and destination before attributing independent modulation. |

The existing CPU bind and HLSL consumer exclude SHADOW_ONLY. Its PS output signature alone cannot prove multiplication of the destination. The AMBIENT variant cannot safely be replaced by a constant. Shadow-only bypass is blocked pending actual blend, permutation and resource evidence.

## Energy

At the consumer call site native primary diffuse is L × brdfShadowMix. On relevant ordinary material branches the BRDF includes positive N·L and may include a geometry visibility term. Replace substitutes L × intensity × applied SDF factor × replacement contact, with replacement contact providing visibility where the native path skips positive-N·L contact. Hybrid interpolates the lobes. Shared downstream output scaling, including /3 where present, is already applied by DFLight. Other lobes remain separate. A complete per-permutation roughness and composite accounting and a calibrated neutral energy reference remain pending. The current intensity already provides an artistic scale. This stage adds no normalization factor.

## Diagnostic

Existing session-only directional debug b8 mode 4 encodes first rejection as code/7 in diffuse RGB. Codes are 0 applied, 1 consumer unavailable, 2 light mismatch, 3 extent/unbound payload dimensions, 4 marker/payload mismatch, 5 view mismatch, 6 special material restriction and 7 other mode rejection. CPU-rejected draws and disabled preview do not write debug output. Ordinary geometry can share rejection codes, so use an identified Face draw and inspect shader output before blending. No slots or constant buffer fields were added.

## One capture

Capture an OG frame with the residual visible and experimental Replace enabled. In RenderDoc pick one lit and one residual-dark interior Face pixel, plus one nearby non-Face pixel. In Pixel History on diffuse/specular accumulation, identify the main sun and every later writer before composite. Record EIDs, native descriptors (from matched runtime injection telemetry where necessary), active defines and shader hashes, OM RT resources/blend factors and before/after values. At the sun event record RT6 B/G, b8, target extent and matrix witness against the pass matrices. At each independent shadow event record the output and blend equation separately. Compare shadow-event changes at the two Face pixels. No matching capture was examined in this run.

## Local verification

FaceSdfContractTests compiled and exited 0 with MSVC 14.44 and Windows SDK 10.0.26100.0. git diff --check passed. Full ReleaseDbg, shader compilation/reflection, stock identity and package verification are pending.
