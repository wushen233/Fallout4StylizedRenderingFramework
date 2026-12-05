# V4-45 Hair NPR and runtime recovery

## Skin Ambient acceptance

The Owner observed a visible response to Ambient Intensity in Experimental Skin NPR. This is the first live functional pass for Skin Ambient Intensity. Tint, GPU t70 readback and restoration, Face exclusion, and stability remain open. Performance remains partial.

## Runtime recovery

The dev.174 startup, Harness connection logs and isolated profile inputs are archived locally under `build/v4-45`. The R2 session reached `mainmenu` with `dataReady=true`. After the scene command and input attempts the count remained 2591. A save load request timed out waiting for the game thread. Refocusing and reattaching did not advance the count. Window close did not end the test process, so it was terminated and MO2 returned to the original profile.

The status response establishes data readiness and menu classification. It also shows that the pipe continued serving while the game-thread request timed out. These observations leave render-thread deadlock and the cause of the main-menu stall unverified. The previous Havok fault has a distinct observed failure mode. Detach releases the client connection while the DLL remains loaded.

## Shader and state changes

- The opt-in Hair replay permutation applies the accepted Class 1 ramp to the OG DIRSPLITS2 BlendSplit direct diffuse lobe. It uses the existing alpha-capped diffuse response and applies before wrap and native shadow composition. The original anisotropic calculation and specular path remain in use. Threshold, half-width and dark tint are compile inputs for this permutation.
- The disabled permutation produced byte-identical DFLight DXBC before and after the change. Native, Neutral, Soft, Hard and a combined Skin-receiver/Hair-preview permutation compiled with SDK 10.0.26100.0 FXC. The existing WARP fixture passed when run with its shader source argument. The combined compile establishes shader compatibility only. Shared runtime request transport, simultaneous live activation, and the new numeric replay remain open.
- Ambient CPU status now carries request revision and view epoch. Older results cannot overwrite a newer request. Ambient Off clears authorization, and retirement clears the current authorization while preserving the historical bind counter. A repeated attempt encountering occupied t70 cannot update the backing buffer. The existing slot scope still owns restoration.
- Harness profiling exports the timing provenance limitation. Composite freshness is recorded independently of whether the aggregate passes came from a common GPU source frame.

## Upstream reuse audit

Hair reuses DFPrepass Class 1 and its Material RGB shading vector, the native DFLight shifted lobes, and native shadow composition. The added calculation is a tint ramp on one diffuse contribution. The existing SSS, Skylighting, SSGI, IBL, Dynamic Cubemaps, Vanilla PBR, Extended Materials, Screen Space Shadows, Character Lighting and DFComposite indirect paths retain their prior roles. No extra GPU slot is needed for the replay permutation. A shared runtime transport still requires independent Hair and Skin authorization and original CB range restoration.

The local plugin build stopped in Advanced.cpp with MSVC C1902 (program database manager mismatch). No new DLL or candidate was verified.

## V4-45R1 shared directional transport

The experimental OG receiver now borrows b13 once for both material classes.
Its 112-byte layout preserves the existing 80-byte Skin prefix and adds a
separately tagged Hair record (ABI `0x48414931`) at offsets 80 and 96.
Hair Class 1 selection has its own request and authorization. It uses the
same validated draw, depth, material, accumulation and raster checks. The
Skin strict writer veto still applies. The UI and the Harness `hair` request
edit the same session snapshot, preserving the other material's settings.

FXC verified b13, t69 and both Hair offsets. Fresh WARP tests verified Hair
alone, combined settings on Class 1 and Class 5, native non-target output,
and the existing restoration of the 65520-byte native CB and its range.
Live binding and the new real-capture numeric comparison remain open.

The VS 2022 x64 probe selected MSVC 14.44.35207 and SDK 10.0.26100.0.
Compiler, linker and PDB component versions agreed at build 35230.
The standalone `/Zi /FS` probe reproduced C1902 in the sandbox and passed
outside it. A fresh ReleaseDbg configuration then requested vcpkg dependency
resolution. The independent WARP test was built and run without PDB flags.
