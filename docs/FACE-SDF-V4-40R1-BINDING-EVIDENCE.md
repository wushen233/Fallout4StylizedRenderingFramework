# V4-40R1 Autonomous Receiver Binding Evidence Report

## Outcome

OG 1.10.163.0, dev.167, source de615b729923e0d862bd8d85974f6417682f9368. Candidate CI 47500299416 passed Lint and Windows Release. The test-only WARP follow-up is b4040a8e. The game ran from an isolated MO2 profile with a copy of the Diamond City save. The startup log confirms Frame Annotations installation. The original Overwrite configuration was restored and its SHA-256 matched the pre-test value.

Across 121 game frames after requesting Hard, Opened, nativeRestored and nativeReturned each increased by 121. The observed shader and native flush were present. B13Occupied, T69Occupied and both binding readback mismatch counters remained zero. Effective mode remained Native and writerVerified remained false. The later ShaderMismatch status also occurred alongside successful opens. It covers other attempts and does not identify the captured draw.

## Actual submission

Engine D3D11 capture Fallout4_OG_0.6.0.0_20261205_171513_capture.rdc contains no CPU callstacks. EID 30973 is DrawIndexed(6,0,0) under Deferred Lights, DFLight:1200202 and the F4SRF Skin receiver scope (EID 30970). Its actual DFLight PS is capture resource 26134, DXBC SHA-256 a2ef5cdbaa5a4f6641d4c84827903f1cd9a4ebf3d005bb6de442902a9d2ba466.

| Item | Capture evidence |
| --- | --- |
| b13 | Reflection names SkinDirectionalReceiver at fixed register 13. Buffer 35953 has 80 backing bytes. The actual call uses PSSetConstantBuffers without a subrange. RenderDoc reports the default window of offset 0 and 65,536 bytes. |
| Contents | ABI 0, Valid 0, requested mode 3. The captured ramp and both tints match the Hard request. |
| t69 | Reflection names SkinFinalMarkers at fixed register 69. Resource 23652, SRV 23653, RG8 UNORM, mip 0/slice 0, 1920×1080. The same resource appears as a color target earlier in the frame. |
| View and outputs | Native depth resource 551 is both the t3 source and the depth output. Diffuse and specular targets are 757 and 760. Viewport is 1920×1080 at (0,0), depth range approximately [0.01,1]. |

EIDs 30967 and 30968 bind the receiver b13 and t69. EID 30973 submits the six indices. EID 30975 invalidates the receiver constants. EID 30976 restores b13 to native buffer 2568, FirstConstant 0 and NumConstants 4096. EID 30977 restores t69 to null. Replay reads all 65,520 bytes of buffer 2568 at EIDs 30964, 30973 and 30977 with identical SHA-256 c8dad7efb88707106523bd37a4f14eded115bc95057a496cd56020e6a61de50a. This proves the actual slot restoration at the captured boundary. It does not independently read the engine's software-side shadow cache.

## Limits

The captured target was ready while the background compilation queue was still active. This establishes its actual shader and binding behavior. Warm-cache regression and global permutation completion are separate. The exit log reports 2462 processed variants and zero failures after requesting compilation stop, which is not completion of the 2797-variant queue shown by the overlay.

Local WARP passed real Draw/Readback using a 65,520-byte original, FirstConstant 16 and NumConstants 32, the 80-byte receiver, nested same-buffer rejection and RTV/SRV alias-induced partial binding failure. The original range and full original contents were restored. Unknown occupied slot rejection remains an integration-level coverage gap in this test. The runtime logs show the actual decal certification veto, including 42 observed decal draws and zero certified preserving draws in a sampled scope. Final surface ownership, complete writer accounting and stencil lifetime remain open. Keep Valid=0 and Native fallback.

Raw RDC, replay JSON, runtime logs and Harness responses remain local.
