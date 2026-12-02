# Synthetic Face SDF texture fixture

The Shinano mesh-derived test fixture and the Blender reconstruction map NIF UVs into the same top-origin rows as the game's diffuse texture (`x = U * width`, `y = V * height`). Blender bake UVs flip V before saving so the baked PNG/DDS aligns with the diffuse image. The mapping was checked against the captured face Albedo and the NIF head UV coverage; the earlier `1-V` comparison validated an internally reused assumption and put eye openings on the wrong row.

Reproduce with:

```powershell
python tools/face-sdf-test-adapter/generate_synthetic_texture.py build/FaceSdfSyntheticTest
```

The reconstructed Shinano package also has offline threshold previews for front, quarter, side, rear-quarter, and rear light angles. Generate them from the completed local bake with:

```powershell
python tools/face-sdf-test-adapter/preview_shinano_sdf.py `
  --source E:\Workspaces\FO4\.tmp\face-sdf-directional\R3-Shinano-TestAdapter-Final\source-data `
  --output E:\Workspaces\FO4\.tmp\face-sdf-directional\R3-Shinano-TestAdapter-Final\offline-previews
```

The preview applies the `angle_threshold_coverage` rule to R/G and masks pixels outside B coverage. It is an offline threshold-semantic check, not final lighting output.

The R3 local adapter includes a complete test-only profile and MO2 package. Its Race/FormID and `head` selector are based on existing read-back evidence; runtime Shape-name preservation and Immediate draw coverage still require bounded in-game telemetry. A zero Immediate match must remain Native fallback.
