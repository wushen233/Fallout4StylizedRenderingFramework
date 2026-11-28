# Synthetic Face SDF texture fixture

This generator creates an independent, deterministic `R8G8_UNORM` DDS and a two-channel preview. Both channels are synthetic curved gradients for shader/resource plumbing checks only. This is **not** a Shinano-authored SDF and does not encode verified facial landmarks.

Reproduce with:

```powershell
python tools/face-sdf-test-adapter/generate_synthetic_texture.py build/FaceSdfSyntheticTest
```

The fixture deliberately does not include a loadable FaceSDF profile. The exact Race plugin/FormID and the mapping from the `head` Shape UVs to facial landmarks are not yet verified through the required xEdit/Outfit Studio interfaces. Do not point this texture at a live profile or infer a face basis from the Shape name. A valid author profile and test adapter remain blocked on those asset facts.
