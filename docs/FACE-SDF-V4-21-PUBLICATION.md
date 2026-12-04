# V4-21 Runtime Ownership Publication and Material Debug

## SR/FG disabled capture

The dev.143 paired capture 200708 was replayed with RenderDoc 1.47. The runtime report records retained target bake preflight on frame 30905, presenter frame 30906, and native submission frame 30907. Exact generic matches are zero. The Face marker at EID 19551 is an independent positive control.

Both boot probes (725,1022) and (840,1023) pass GBuffer draw EID 18870. It submits 30,120 indices with DFPrepass VS 9725 / PS 10191, VB0 2953 at 100284928 with stride 40, VB1 20440 at 7040 with stride 12, and R16 indices at offset 100517632. Its BC7 bindings are 19514/19519/19515. VS uses dynamically indexed Skin CB9/CB10. Post-VS returns 30,120 indices with stride 84. All 60,240 native index bytes hash identically across dev.138, dev.140, dev.142 and dev.143. This strongly corroborates the geometry without equating a CPU pointer with a RenderDoc ID.

The actual Shoes viewport is (0,0) 1920x1080, depth range 0.01 to 1.0, and scissor is disabled. The scene DSV allocation is 1920x1080 D24S8 typeless. GBuffer Albedo 618 has the same allocation. The local PNG is material Albedo, not the presentation image.

Render::CanonicalDepth dispatch 26974 reads native depth 551 and writes distinct canonical resource 27247. The subsequent native ClearDepthStencilView at EID 27429 addresses view 552 of resource 551, flags 2 and stencil value 0. This is a stencil-only clear. EID 27440 clears resource 776 using flags 3, which is a different resource. The DFLight evidence at EID 46873 binds scene depth 551 and the native GBuffer again. CanonicalDepth is a depth transform and has no record, material, or writer identity. Neither unchanged depth nor a clear boundary supplies ownership.

## Runtime changes and limits

The existing exact Draw/DrawIndexed relay exports element count, start and base vertex. Captured indexed submissions with 30,120 indices are sampled independently of the eight background slots. A Shoes candidate marker additionally requires a pixel shader, stride 40 and R16_UINT. The marker is explicitly topology evidence; it does not bind an inventory record or authorize pixels. No list-index-to-ordinal mapping is installed. The current native relay cannot prove complete per-record submission coverage, including zero/multiple submits or nested paths. Multi-record mapping, true production writer coverage, and exact record lifetime remain unverified.

Extended WARP draw/readback covers an independent integer token surviving a native depth clear with a matching publication, rejection on resource generation mismatch, and an equal-depth non-target winner explicitly clearing the token. Earlier discard, foreground skin, active extent and Face-exclusion tests remain in the fixture. The isolated fixture uses a separate target and does not reserve a host slot.

There is no game ownership texture, pixel debug view or NPR enabled. All eight MRTs are in use. A separate R32_UINT target would cost 7.91 MiB per 1920x1080 view before snapshots. Complete native writer invalidation (including equal-depth, decals, terrain and instanced paths) and a validated target submission are prerequisites for game ownership. The diagnostics add zero GPU passes, zero texture allocation, and zero per-frame readback to the game. CPU timing remains unmeasured. Any later integer transport should remain at native extent through deferred consumption, without filtered upscaling or generated-frame reauthorization.

## Focused next check

No repeat of the prior plain Trace capture is needed. If evaluating the new submit evidence, use a single OG capture with the retained Shoes record to look for the new index-count candidate marker and compare its full IA/OM signature against EID 18870. The build does not provide a material debug toggle or change lighting.
