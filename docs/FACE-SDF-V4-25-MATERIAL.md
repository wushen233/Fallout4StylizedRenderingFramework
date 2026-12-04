# V4-25 Native Material NPR and Executor Recovery

## OG capture classification

RenderDoc 1.47 replayed the existing dev.143 Engine D3D11 capture 200708 with SR/FG off. DFLight EID 46873 actually reads material resource 624 at PS t2. Its 1920×1080 RGBA8_UNORM alpha is the input to the SSS class predicate. DFPrepass writes that material at MRT slot 3. Its slot 6 is RGBA8 Face/Parallax resource 25033 and slot 7 is R8_UNORM SSS Profile resource 25030. The R8 allocation has one stored channel.

| Albedo-identified probe | Coordinate | Material alpha byte | RT7 Profile | RT6 B |
| --- | --- | --- | --- | --- |
| Marked face | 784, 491 | 5 | 255 | 255 |
| Leg skin | 810, 786 | 5 | 255 | 0 |
| Hand skin | 969, 692 | 5 | 255 | 0 |
| Cloth | 765, 611 | 255 | 0 | 0 |
| Boot | 725, 1022 | 255 | 0 | 0 |
| Hair | 782, 451 | 1 | 0 | 0 |
| Eye | 765, 492 | 255 | 0 | 0 |
| Background surface | 1150, 750 | 255 | 0 | 0 |

All eight probe tuples are stable across their centered 3×3 neighborhoods. Full material SHA-256 is db79060151c80aa3c8011495fc54ef006887edcf34947323092b2a575fd75d12. The histogram counts 2,049,376 alpha-255 pixels, 15,714 class-5 pixels and 8,434 class-1 pixels. The remaining 76 pixels carry intermediate codes (see replay JSON). They have not been established as distinct semantic classes; the stock writer stores saturated material or eye metadata and draw blending can also produce intermediate bytes. Class 5 contains 1,350 exact Face-marker pixels. Among class 5, 14,257 pixels have profile 255 and RT6.B 0, and the marked Face samples have the same profile 255. No body-only admission follows from these values. The raw profile is an SSS classification, and alpha 255 is demonstrably shared by multiple materials and the scene.

The SSS class with its First Person rejection is suitable for an isolated NPR class experiment covering any class-5 skin, including face. No positive body-only qualifier or Actor identity was found. The runtime would need to exclude Face SDF ownership independently before replacing directional diffuse, so the prototype remains isolated and lighting stays native.

To reproduce, run tests/replay/v4-25-material-evidence.py using qrenderdoc --python with F4SRF_RDC pointing to capture 200708 and F4SRF_OUT to a writable directory. Inspect material-evidence.json, material-writers.json, and albedo.png. The script operates on replay only. Raw capture, textures and scene images remain local.

## Launch-only Executor probe

On OG 1.10.163, the existing command-buffer entry installer now records the three code windows immediately before and after its first detour. The already existing call redirects produce a separate after/failure sample. These observations use the same Address Library route identity, check executable image ownership, report read failure reasons and use same-module unwind metadata. On supported startup a diagnostic log includes phase, expected and resolved entry RVA, site RVA, actual bytes and unwind range. Existing preflight and hook authorization are unchanged. No additional patch, Draw, Dispatch, GPU allocation or frame readback is introduced.

Install the verified V4-25 candidate in a separate test overlay, launch OG 1.10.163 normally to the main menu, exit, and return the new FO4CommunityShaders log containing OG command buffer image lines. No save load, equipment change, Trace or new capture is required for this step. The probe has not yet run in the game, and record boundaries, live operands, and the link between replay and identity are still unverified.

## Lane and alternative material identity

The X/Y/Z/W ownership and reader list from V4-24 still applies. All four integers from 0 to 3 are exactly representable as float, but the current shader reads each flag with a nonzero test, so 2 already changes the original false flag into true. A compatible codec would need a paired versioned reader for every affected cached variant and a record lifetime handshake before writing 2 or 3. V4-25 keeps existing binary writes. No WARP or variant-matrix certification of an extended codec is claimed.

The current builder Shader-object match is insufficient to prove a same-object nested variant. The builder parameter reports register counts and data pointers but carries no explicit pixel variant ID. OG CPU work-buffer span remains unverified. NG/AE rejects a mismatching pixel object before writing, and its existing constants may still be present on a rejected path. None of those cases can authorize a new material payload. The observed BGSM/surface-resource relation would also need an explicit material-level opt-in at a verified native submission plus a pixel winner witness. A shared SRV does not authorize a Shape or Actor. No codec, asset modification, RTV expansion, or production admission was added.

Pixel History on resource 624 returned these last value-changing events at or before EID 46873: face 19552 (PS 10041), body leg 19224 and hand 19236 (PS 10015), cloth 18820 and boot 18870 (PS 10191), eye 18946 (PS 10191), and hair 21255 (PS 10035). These are per-coordinate Material writes, not an exhaustive writer set or proof of durable identity. The history deliberately omits passing writes that leave the whole texel unchanged.
