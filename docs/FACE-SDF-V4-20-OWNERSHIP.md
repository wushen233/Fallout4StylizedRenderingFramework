# V4-20 Native Character Ownership

The two dev.142 Inspector exports agree on every top-level section when compared as decoded JSON. Trace 1 expired after observing a Shoes bake at frame 43495; Capture 2 started at 51037 without retaining it. The replay sample was taken at frame 51038. Presenter boundary and submission frame are now exported separately. Neither is used as a global render publication.

## Recorder and capture coordination

The 90-second target search remains bounded. The first observed bake opens a distinct, non-renewable 15-minute diagnostic retention lifetime. An expired search cannot be revived. Capture Character Frame refreshes the inventory on an F4SE task. It then waits for the recorded address to appear in a live, terminated engine replay list, and compares the current fingerprint, generation and inventory tuple. The queued capture checks freshness and intervening record revision before requesting RenderDoc. Non-target reuse and ambiguous observation continue to invalidate tracked records. Capture may still complete with no valid target after a boundary change; report it as diagnostic.

List membership is only capture preflight. Multi-record submission ordinal remains unknown; the accepted single-record diagnostic still requires one observed relay submission after normal list return. A preflight hit never authenticates a GPU pixel or unobserved draw.

## New capture evidence

Engine D3D11 capture 193711 in RenderDoc 1.47. Albedo probes (480,682) and (558,681) both pass EID 18986. This DrawIndexed uses 30120 indices, DFPrepass VS 44089 / PS 48126, VB 3365 offset 100265472 stride 40, second VB 104459 offset 10560 stride 12, IB 3365 offset 100498176 stride 2. VS disassembly declares dynamically indexed PerSkin CB9 and CB10. Post-VS replay returns 30120 indices and stride 84. Three BC7 resources are 102634, 102638 and 102639. Exact CPU command record/texture provider translation remains unverified.

The native depth overlay yields 2930 shoe coverage samples without changing native MRT/depth hashes. EID 25710 clears depth/stencil 911. At first DFLight EID 43871, zero shoe coverage texels retain the same combined depth/stencil bytes. Use EID 25709 as the explicitly pre-clear diagnostic consumer boundary. Its evidence includes captured shoe coverage, depth/stencil equality and the separate Face marker. Two shoe probes survive; face and nearby ground controls are excluded. Byte equality is only a conservative filter, with equal-depth intervening writers still unproven.

## Independent GPU producer and consumer

Run v4-20-native-input.py via RenderDoc 1.47 with F4SRF_OUT and F4SRF_RDC, then compile tests/replay/v4-20-ownership.cpp with MSVC C++20 and link d3d11 and d3dcompiler. Run ownership.exe with the generated binary evidence and output PGM path. The WARP prototype uploads R8_UINT evidence, performs a compute producer into a cleared publication-local R32_UINT texture, unbinds its UAV, and runs a separate diagnostic consumer using the shared ownership HLSL. Resource views are unbound after each dispatch. It reads back 2721 valid pixels and zero mismatches across 2073600 texels. No screenshot-derived rectangle is used for identity. The active extent is 1280x720 inside the 1920x1080 allocation.

The offline prototype uses two dispatches and approximately 17.8 MiB of input and output textures at 1080p, plus a 7.91 MiB staging resource. It demonstrates isolated integer transport on real capture input. It does not run in Fallout, and no runtime GPU timing is claimed. To safely carry ownership through the observed clear, a native producer must establish ownership before the clear and separately certify all visible writers, epoch and resource invalidation. Equal-depth writers, complete target submission coverage, resize and dynamic view transitions remain unverified. No game MRT, debug view or NPR is activated.
