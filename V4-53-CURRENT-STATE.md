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
