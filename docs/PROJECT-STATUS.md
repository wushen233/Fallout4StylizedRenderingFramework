# F4SRF Project Status

## Frozen baselines

- V4-10 OG Deferred Face SDF: accepted experimental baseline
  `5e6dd2fc1d76d8a3491b83102be1264ee5658f9a`; PR #13 remains separate.
- V4-12 isolated prototype: accepted at
  `cf8f4fff4f68b096689f55d94992246b1edddca3`.
- V4-13 through V4-44 continues on Draft PR #16. Do not merge PR #13,
  PR #15, or PR #16 without Owner review.

## Active development

- Branch: `feature/v4-12-hybrid`, Draft [PR #16](https://github.com/wushen233/Fallout4StylizedRenderingFramework/pull/16).
- Accepted OG experimental runtime: `v0.6.0-dev.2256` at
  `fcad353ef626ed7a3fc429ee58357098f24b8576`.
  [CI 47545216825](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47545216825) passed.
- V4-46R1 live: Legacy, Chromatic and Scalar Hair Diffuse passed functional review.
  Color Influence and Skin/Hair coexistence have preliminary live evidence.
  Hair Specular remains partial. Actual 176-byte directional GPU binding/readback
  and Strict Skin writer authorization remain open.

## V4-47 Material Color and Indirect Lighting

- Hair Ambient uses the existing OG SSGI Composite view publication and scoped
  t70 binding. ABI SAM2 stores independent Class 5 Skin and Class 1 Hair controls.
  UI and the versioned test export share the revision and retirement state.
  Class 1 is an experimental material preview.
- Upstream reuse: the effect changes only reconstructed diffuse ambient addback.
  Native subtraction, AO, SSGI bounce, IBL and Skylighting inputs, specular,
  Face Ambient priority, and SSS processing remain in their existing paths.
  No new render pass or texture is required.
- WARP covers the SAM2 Hair/Skin selection, Hair-only request, Face precedence,
  and the existing SAM1 Skin fixture. Actual Composite consumption and live
  screenshots require the V4-47 candidate.
- Material Color Prepass remains disabled. The candidate insertion point is
  `output.albedo.xyz` after the native non-blended Hair gradient/fade paths.
  The active Hair Draw variant, actual Base RTV/SRV transfer and pixel-slot scope
  still require verification. Directional b13 provides no Prepass slot evidence.
- Material Shadow LUT remains a WARP model. A material-local application point
  and scoped production SRV/sampler ownership are still open.

## V4-44 disposition

- Skin Ambient reuses the upstream Composite ambient reconstruction/addback,
  with independent t70 transport and Material Class 5 Preview selection.
- dev.178 passed full CI/package checks. OG runtime confirmed shader cache
  completion and CPU receiver binding activity.
- Performance evidence is partial: Native/RG8, Neutral, Soft, and
  Soft+Ambient have retained 300-sample windows. The all-experiments-off R8
  baseline, retained Hard/Ambient-only windows, per-feature VRAM, and isolated
  Directional GPU timings are missing.
- No new live RenderDoc capture was taken. GPU pixel admission, final Ambient
  output, and Face Ambient exclusion still need capture verification.
- Strict Skin remains Native because the decal writer boundary is unverified.
  Hair is an isolated Class 1 replay/WARP prototype only.
- Two test runs ended with the same Havok physics-thread access violation at
  `Fallout4.exe+0x1DC55BD`; causality is unknown. Do not repeat the same
  scene until a controlled alternate-scene test plan is ready.

## Next verification

1. Resolve the repeated crash signature independently before another long
   profile run; preserve crash evidence and do not attribute causality from
   stack absence alone.
2. In a stable scene, capture the live Composite and verify t70 values, Face
   response exclusion, marker, matrix/raster, output values, and
   direct/ambient interaction.
3. Complete the R8-disabled Native baseline and missing Hard/Ambient-only
   windows, then measure VRAM and available Directional timing.
4. Keep Strict Skin NPR Native until the complete writer boundary is proven.
