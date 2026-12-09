# V4-53 Eye Lighting

Base: dev.2285 / 3e9d23b0ef2b2b0486e86a26a02446d3331f9f38.
Accepted CI 48146889852, artifact 16211101337. R4 was preserved in its
original worktree and in the sibling r4-checkpoint folder, with binary
diff, index diff, status, HEAD and the untracked lifetime header.

## Implemented foundation

OG Harness accepts a standalone eyeLighting object with enabled,
specularStrength (0–2) and roughnessMultiplier (0.25–4). Defaults are
disabled and neutral values are 1. Reset Eye NPR clears the settings.
The versioned b7 extension starts at byte 272. Existing offsets remain
unchanged. Invalid values and mismatched ABI leave the baseline intact.

The consumer is the existing VanillaPBR GGX Evaluate for native Class
254. Strength scales the completed direct specular lobe without changing
F0 or albedo. Roughness changes only the Evaluate-local roughness, with
the existing legal clamp. Composite live environment still uses the
original shared Roughness function. Native Class 254 generation and
classification are unchanged.

## Remaining work

MSS declared vanilla eyes keep the generic class. The native Class 254
consumer does not qualify those eyes for lighting. Prepass auxA.xy carry
gloss/specular inputs and the downstream consumers reuse material data;
changing those channels alone does not provide independent direct and
environment controls. Declared-eye lighting requires a verified pixel
identity channel, including its format, overwrite behavior and readers.
Reflection strength, UI/persistence and authored-cube/live/SSR
qualification remain open. No candidate CI, runtime or negative draw
acceptance has been performed for this worktree.

## R1 pixel identity gate

Class 253 is rejected as a standalone MSS identity. DFPrepass writes
continuous blend alpha into auxA.w, including the value 253/255. The
terrain blending branch can write a continuous terrainBlendFactor there
as well. A numeric equality or tolerance test on that lane cannot prove
an authorized opaque producer. Decoding 253 as Generic could also change
a legitimate fractional value seen by an existing consumer. No class
reservation, write, or remap was enabled.

RT6 is the alternative evaluated in source. DFPrepass uses red for
parallax; green and blue are Face SDF factor/validity (or diagnostic
payload), and alpha carries blend opacity or opaque one. The existing
transport documentation also records R8 fallback and incomplete
writer coverage. No independent lane with a verified overwrite policy
was established. This review did not measure auxA formats or replay
coverage on the live runtime.

The native Class 254 GGX foundation remains independently useful. A
valid zero strength now returns zero before evaluating the specular
lobe, and nonzero strength multiplies the completed contribution.
MSS Lighting-only, Reflection, UI, FXC/WARP and game acceptance remain
open. No new shader transport or material-class change was deployed.

## GitHub handoff: native direct-control validation candidate

The native GGX parameter validation and final-lobe scaling are shared with a
WARP draw fixture. The fixture covers neutral, disabled/invalid ABI, strength
0/2, roughness endpoints, Generic/Class 253/Skin rejection and invalid floats.
It does not establish the full engine GGX output or final pixel attribution.
The b7 reflection field list and probe include offsets 272–287. The Vanilla
PBR page exposes session-only native Class 254 direct GGX controls, a lighting
neutral button and the combined Eye NPR reset. Disabled settings retain their
requested slider values but publish no lighting ABI. No persistent settings
or reflection control is added. MSS generic eye lighting remains blocked on a
verified pixel identity and overwrite contract. CI and live acceptance pending.

## R2 experimental environment amplitude (source candidate)

The prior OG capture in docs/FACE-SDF-V4-25-MATERIAL.md identifies MRT3
as the directional DFLight t2 input; DFPrepass auxA.xy carry gloss and
specular, while the distinct MRT2 material.z stores sqrt(matVal * 0.02).
DFComposite's material.z / prm.y / material.y (from .yz) is squared and
scaled by 50 in its environment terms. ISSSLRPrepass names the distinct
input SSRMaskR_CubeMapG_EnvMapScaleBTex and reads R for SSR admission.
SSGI Prepare reads gloss from GBufferAmbient (MRT3), not MRT2.z.
This is a bounded source/capture mapping, not a full live writer audit.

The existing exact Eye Prepass variants now multiply only MRT2.z by
sqrt(reflectionStrength), with a 0–1 attenuation range, exact neutral
bypass and invalid-input fallback. It changes the encoded environment
amplitude, not probe selection, SSR eligibility, Base RGB, MRT3 gloss,
specular or material class. The downstream weighted environment terms can
include authored cube, live cube, SSR or SSGI specular; their actual route
and contribution are unverified. This is not a universal reflection-off
switch and cannot remove baked texture highlights or direct specular.
No extra MRT, sampler, mask or render pass is added.

ELT2 (0x454C5432) uses the prior reserved b7 lane at 284; total size remains
288. Native GGX helper and ABI tests follow the version. Reflection-only
requests may use existing MSS draw authorization with Color disabled;
frame publication rejects inconsistent request/ABI state. Exact Record,
Slot, Fingerprint and native draw qualification remain unchanged. UI and
Harness share the session request/reset; readback of applied remains null.
WARP fixture adds eight encoded-amplitude cases including old ABI, neutral,
zero, fractional strength and invalid inputs. Full shader CI and live
GBuffer mapping/quantization, visible reflection and exclusion are pending.
The new control is experimental. Independent direct GGX on Generic MSS
eyes still needs reliable pixel identity. No Class 253/254 remap or RT6/7
semantic writer was added.

## R2 compiled consumer regression gate

The native direct-control/UI candidate 57d530a passed CI 48286589417
(Windows Release and Lint, candidate artifact 16279052109; artifact name
uses the PR merge checkout identity). Reflection source d58cdf7 initially
failed only on DFPrepass indentation, fixed in 4ed93da. The OG feature-on
stock corpus now explicitly compiles the five selector IDs 0x106,
0x01000006/7, 0x6/7 with the semantic options and checks actual DXBC
reflection for used EyeColorAbi, EyeLightingAbi and EyeReflectionStrength.
The corresponding ordinary PS must not read these fields; native 0x43 must.
The semantic PS must preserve the generic graphics signatures. This is a
compile/consumer regression gate, not a final GPU ownership proof.

The existing RT6 publication and RT7 skin coverage mechanisms still have
writer-coverage/decal qualification gaps (V4-24/V4-29). No new pixel marker
or class reservation is enabled. Generic direct GGX remains open.

## R2 reflection test correction

CI 48293945723 passed for 4ed93da (dev.2291, PR merge checkout
f6e0ec157cb2afa63ef2a8d2fea16626638be2c2, artifact 16281692372).
The later consumer gate in CI 48301394390 failed on 0x106 before checking
the other selector IDs. The new test used an unqualified buffer/member
lookup, unlike the existing substrate ABI checker which resolves the actual
binding and accepts namespace-qualified member names. The gate now uses b7
binding reflection and enumerates members, checks their offsets/sizes and
reports each missing/unused field separately. The positive and negative
consumer requirements and signature equality remain mandatory. This is a
suspected test lookup defect, not yet a confirmed cause of the CI failure.
No production shader, selector or ABI change was made. Live deployment is
held until the corrected consumer gate is verified.
