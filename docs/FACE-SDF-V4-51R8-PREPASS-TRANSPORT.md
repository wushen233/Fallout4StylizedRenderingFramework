# V4-51R8 Prepass transport audit

The four existing producers are Object LOD (X), Terrain Variation (Y),
Extended Materials (Z), and SSS Profile (W). DFPrepass tests each as nonzero,
including the two Z consumers. The reviewed OG 0x106 stock disassembly does
not read cb2[3], where the injected feature lane lives.

Do not encode Eye permission in W under the current contract. The old W
consumer interprets every nonzero value as SSS; changing the recipe can
invalidate old compiled consumers but does not initialize skipped writes or
retire already baked records. Immediate currently checks pointer presence
and offset, with no successful map/range witness. Command Buffer checks
register count when baking, but that alone does not witness record replacement
or current material identity at replay. The same 0x106 serves an Immediate
eye and a Command Buffer Dogmeat draw. Leave all four producer and consumer
semantics unchanged.

The existing Character Inspector route marker cannot associate this eye.
ObservePrepass admits Shoes by name; its watched-record branch invalidates
other records instead of adding shape rows. MarkImmediateCandidate only
searches those rows for a unique same-frame immediate renderer geometry
match. Enabling markers on dev.2270 does not remove that filter. An isolated
eye observation route must publish rendererData identity without widening the
existing Shoes replay registry or using names as production authorization.

The separate F4SRF_MSS_EYE_DRAW compile option stays opt-in and has no
production selector. The accepted EID 22716 replay isolates its Base RGB
effect. R3 lazy identity and the R6 one-use equality contract remain
available for a future witnessed submission. No production Eye Writer,
Lane encoding or shared consumer is enabled.
