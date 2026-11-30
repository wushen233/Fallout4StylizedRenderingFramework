# FACE-02D-E2 — Effect writer audit, first increment

Baseline fa8d15abd1825c3072f4b20ae8e1cada1fb216a1 (dev.2062).
The supplied OG logs with and without Full Body First Person show both
Effect pixel IDs 0x10000405 and 0x10000425 with overlapping producer
resources and non-prepass veto. The mod is not necessary for this
observation; other mods remain present. Mapping passed in the sampled
passes. No proof flags are promoted.

ShaderFamilyDescriptor.cpp AddEffectDefines: bits 0, 2, 10, 28 are
VC, TEXTURE, LIGHTING, DECAL; bit 5 adds ADDBLEND in the second ID.
Both IDs exist in the OG and AE stock identity corpora. Effect.hlsl
PSOutput exposes Color : SV_Target0 only. Source does not establish
actual bound bytecode, fixed-function depth writes, UAV effects or
pixel ownership. Add a DXBC reflection regression for those two rows
in the existing stock and all-features compilation paths (not the
isolated-feature path). Actual in-game replacement bytecode and pixel
history remain to be checked. Do not whitelist on descriptor.

Extend the existing bounded non-prepass sample, without another pool,
with actual PS identity and OM state: effective per-slot color mask
(four bits per slot), blend/logic slot masks, RT0 RGB blend equation,
sample mask, depth enable/write state and DSV readonly flag, stencil
state. Null state uses D3D11 defaults. These are observation-boundary
states, not proof of a subsequent immediate draw, executed writes,
or ownership. WARP tests cover default and independent blend masks
and depth writes disabled. No additional hooks, shader or draw paths.

Consumer logs are reached only after BindLighting obtains the matrix
witness (directional/non-shadow, enabled, ready, matching lifetime and
both matrix snapshots). Validate then checks publication/generation,
frame, producer shared-data/light ambiguity, and producer witness
before logging. The 31-second interior gap is not attributed to any
one condition without runtime evidence.

Terrain RenderHooks PrepassBucket_Hook explicitly observes the sole
RenderPassImpl caller for command-buffer-less buckets. WorldBatch and
DecalBoundary alone do not establish that landscape used this path.
Need actual landscape draw/replay route evidence before changing
Terrain hold/replay; no unconditional terrain veto removed.

Both production view/writer proof flags remain false. This increment
does not authorize the formal consumer or modify effect payload.
