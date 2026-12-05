# V4-42 Final Material Preview

**Material Class 5 Preview passed the OG functional validation. Strict Skin NPR remains unqualified.** Candidate dev.172 is built from 5b3313fad4f6605b5a3b875947ac325ee1eab215. The experimental session defaults to Native with strict selection. The Preview policy uses its own ABI and exact texel alpha from the Directional draw's final t2. The preview shares the scoped b13/t69 binding and restoration with the strict route, but its shader branch does not select by t69. It leaves native depth, stencil, raster, shadow modulation and specular behavior in place.

## Coverage

| Capture | Class 5 | Exact RG8 | Intersection | Class 5 only | Marker only | Intermediate marker | Class 5 with Face producer marker |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| dev.159 EID 53092 | 13492 | 13391 | 13391 | 101 | 0 | 143 | 1116 |
| dev.167 EID 30973 | 16799 | 16790 | 16790 | 9 | 0 | 7 | 1386 |

Producer markers are coverage evidence. The difference sets do not establish skin classification errors. Face producer coverage is also distinct from actual Face Direct ownership. Material class can alias unrelated surfaces, including blended hair. This experiment does not assign individual difference pixels to a writer.

## GPU response

The dev.159 normal-light replay used same-build Native/Neutral and Preview replacements. Native repeat and Neutral had zero diffuse and specular differences. Soft changed 10997 and Hard changed 11010 diffuse pixels. Both produced zero changes outside Class 5, in the Face-excluded set, and in specular. Final display hashes differed in both Preview modes. The existing strict replay results remain 10924 and 10937. Local WARP also exercised Preview without an exact marker, a stale marker on non-Class-5, Face ownership, strict selection and rejected authorization.

In the dev.172 Engine D3D11 capture, EID 46910 is DrawIndexed(6,0,0) under Deferred Lights / DFLight:1200202 / Material Class 5 Preview. Reflection maps b13 to buffer 36331 with 80 backing bytes. Readback identifies ABI 0x464D5031, Valid 1, Hard mode 3 and 1920x1080 active/allocation extents. t2 is Material 624 and t3 is native depth 551. Diffuse and specular accumulate into 757 and 760. The native b13 range was restored to buffer 2568 (0,4096 constants); t69 restored to null. The original 65,520 bytes match before, during and after.

## Live OG validation

The isolated MO2 session loaded OG 1.10.163 and compiled all 2819 runtime variants with zero failures. Harness saved Native, Neutral, Soft and Hard PNGs after compilation completed. In the fixed-camera sunlit calf sample (1200 pixels), mean RGB-code changes versus Native were (-0.15,-0.49,-0.32) for Neutral, (-0.21,-4.43,-3.39) for Soft and (-2.14,-9.80,-7.50) for Hard. Cloth control stayed within 0.17 mean code values per channel. Separate live frames include residual temporal variation. Exact Neutral equivalence is established by the same-frame replay. The test returned to Native, detached and restored the original MO2 profile selection and configuration hash.

Full performance acceptance requires a separate clean run with annotations and capture disabled. Live parameter sweeps, wider scene/fallback validation, and individual shadow-region GPU probes remain pending. No identity conclusion is based on Class 5 alone. For strict Skin, prioritize maintaining RT7.G alongside each final surface replacement or clearing it at classified identity writers. Keep Material A encoding unchanged pending an audit of native and injected consumers. Current replay and command scopes still lack complete coverage for equal-depth replacement and root-level submissions.

Candidate ZIP SHA-256: 31987FD01151E40A3CD1AABD2349FA4FC16279943AB36865A47A9A20552B8DF7. Raw capture, logs and numerical evidence remain local.
