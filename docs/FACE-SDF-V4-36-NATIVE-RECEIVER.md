# V4-36 native Skin receiver routing

Review parent: `a3dd8dd5413b2a6d85e0f6f7b20869ce1afacd93`. Its CI
47481615859 completed successfully.

The Owner log identifies dev.159 and reports 94 producer publication samples,
93 accepted, 94 decal audit samples and no BlendSplit observations. These
are throttled log counts. COM rejected the shared native table with
`non_native_inline_table`. The Skin feature no longer requests that
installation. The existing observer remains available to its other callers
under its original policy.

The Engine D3D11 capture matching the log's request/finish window is
`Fallout4_OG_0.6.0.0_20261205_131917_capture.rdc`. The local audit and capture
are not checked into Git.

## Native submission scope

- `DrawRouteScope` tracks the ordinary TriShape route during Deferred
  Lighting. It stages the candidate after the first graphics flush and
  after feature dispatch. Nested scopes, a second flush and non-graphics
  flushes drop the temporary bindings. Normal return and exceptional scope
  exit both restore bindings. A flush and a return do not prove a Draw or
  the absence of an intervening state change.
- The existing command-record redirect can stage the same candidate
  immediately around its actual native Draw or DrawIndexed call. That
  scope skips terrain invalidation and reuses the existing PS, generation,
  resource and slot checks. No hook or call target was added.
- Decal depth/stencil auditing can also see observed native record
  submissions. The producer, Material, Depth, raster and accumulation
  comparisons remain evidence, not authorization. The native routes do
  not prove full decal output/source identity, canonical-depth copy or all
  relevant Clear, Copy, Resolve, Dispatch or indirect operations.

The UI distinguishes observed TriShape flush/return, unavailable COM,
actual PS and scoped binding. An observed flush does not make the view
eligible. Both native routes keep Valid=0. The original Draw count, Skin
producer, original lighting, default R8, and R10 are unchanged.

If the actual full-screen lighting submission bypasses TriShape and
command replay, the next useful route is the specific deferred-light
submission site. A different design could perform Skin replacement as a
separate pass with an engine-owned completed GBuffer contract, but would
need to preserve the original direct light/shadow and specular paths and
is not implemented here.

Local checks: Windows ReleaseDbg plugin build, WARP Receiver test and
git diff --check passed. No game deployment or new package.
## Fresh capture result

Event 53092 is a six-index D3D11 DrawIndexed. Its injected PS 11079
reflects SkinDirectionalReceiver at b13 and SkinFinalMarkers at t69.
The raw captured DXBC matches a contiguous byte range in the local
MO2 shader-cache record whose name begins 9e170009. t69 is unbound.
The Material input is 624 and native depth t3 is 551, also the
current DSV. CanonicalDepth EID 30429 dispatches from 551 into UAV
26700. The Receiver Draw samples 551 directly, so a canonical copy
witness is unnecessary for this captured t3 mapping. This does not
establish a general scene depth alias contract.

The draw uses 1920x1080 rasterization and additive One/One blending
into diffuse 757 and specular 760. RT7 resource 24470 has 13,391 exact
green markers. Diffuse changes at 13,145 of those pixels across the
native draw, so this frame provides a useful nonzero lighting baseline.
Pixel output changes do not isolate the detailed lobe shadow factor.

The RDC gives PS, resources and the D3D11 call. Its six-index Draw is
compatible with a fullscreen quad and does not identify the corresponding
native caller. Neither TriShape nor the recorded-call redirect is
certified for EID 53092 by this capture alone.
