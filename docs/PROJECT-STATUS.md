# F4SRF Project Status

## Frozen baselines

- V4-10 OG Deferred Face SDF: accepted experimental baseline
  `5e6dd2fc1d76d8a3491b83102be1264ee5658f9a`; PR #13 remains separate.
- V4-12 isolated prototype: accepted at
  `cf8f4fff4f68b096689f55d94992246b1edddca3`.
- V4-13 through V4-44 continues on Draft PR #16. Do not merge PR #13,
  PR #15, or PR #16 without Owner review.

## Active development

- Branch: `feature/v4-12-hybrid`
- Documentation snapshot parent: `37014b7e9d02d211c4384ee1d9b410e4709b907f`
- Parent: `98b29fb4463d03433dcb4f81def6184acaa609bf`
- Runtime code/build commit: `98b29fb4463d03433dcb4f81def6184acaa609bf`
- Draft PR: [#16](https://github.com/wushen233/Fallout4StylizedRenderingFramework/pull/16)
- Full CI for the unchanged runtime code commit:
  [47514049625 passed](https://github.com/wushen233/Fallout4StylizedRenderingFramework/actions/runs/47514049625).
  The documentation-only HEAD has no completed full CI; its PR Lint run
  reported runner `startup_failure`.
- `git diff --check` passed for the documentation update. A redundant local
  full-repository format scan was stopped after several minutes; the CI format
  check remains the verification for unchanged source files.
- Candidate: `v0.6.1-dev.178`, SHA-256
  `E025F563005F9779D70604C61C299A613473FBC89A2DC0D5D65339C7D327DC88`.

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
