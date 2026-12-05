# V4-32 final writer and Skin NPR receiver

Review base: `03ccfdfe8aab07249b106323c115b162acbaf731`, Draft PR #16.
V4-30 CI 47376395851 and V4-31 CI 47379884954 completed successfully.

## Late writer evidence

RenderDoc 1.47 replay of the OG dev.154 capture ending in `003332_capture.rdc`.
The queried viewport at the late draws is 1920×1080 at (0,0), depth range
0.01–1, with scissor disabled. DSV 551 is present at all three draws.

| EID | Actual PS | Output and state | Classification |
| --- | --- | --- | --- |
| 27680 | 10726, ISCopy | t0 color sample to RTV 615, color write mask 15, no blend. No SV_Depth output. Depth and stencil tests disabled, despite the depth write mask being set. Zero depth and stencil byte changes. | Color copy, no depth or stencil ownership change at this draw. |
| 27730 | 10700, DFComposite | Decal shader with discard, depth LessEqual with depth writes disabled, stencil enabled. Material RTV 624 at slot 3 blends RGB with SrcAlpha / InvSrcAlpha, preserves A. 22 material texels changed. | Decal material attribute writer. Full eligible footprint is unresolved. |
| 27739 | 10700, DFComposite | Same reflected decal PS and outputs, depth GreaterEqual with depth writes disabled, stencil enabled. Material RGB write mask 7. Zero material texels changed in this replay. | The same material write capability, even with no observed value changes. |

The material class lives in A, which the observed material write masks preserve.
The decal draws did not change sampled depth or stencil bytes. Neither that
result nor the lack of overlap with the 22 changed texels establishes the
footprint for equal-value, equal-depth or discarded fragments. No runtime
G-only write or final resolve is authorized on this evidence.

## Directional replay

EID 46860 uses PS 10498. A traversal queried the actual PS of each Draw action
and found one use, EID 46860. Outputs are 757 (diffuse) and 760 (specular).
The replay adapter encodes intervals derived from exact 255 bytes of actual
RG8 resource 24073, excluding all 159 intermediate markers. This is a
counterfactual using the captured marker plane before writer certification.

| Comparison | Diffuse words changed | Specular words changed |
| --- | ---: | ---: |
| Captured vs rebuilt Native | 3 | 4 |
| Rebuilt Native vs rebuilt Native repeat | 0 | 0 |
| Rebuilt Native vs Neutral | 0 | 0 |
| Rebuilt Native vs Soft | 0 | 0 |
| Rebuilt Native vs Hard | 0 | 0 |

The Soft/Hard positive-response assertion failed. Replay also inspected
Composite draws 47965, 48539 and 48561. A zero-delta result cannot validate NPR
response, Face exclusion, or that late-invalidated pixels would fall back.
The local scripts and evidence are under build/v4-32, including
late-semantics.json and skin-comparison.json. Capture data and replay images
remain local.

## Integration and limits

The DFLight OG DIRSPLITS2 main diffuse sites now call the guarded Receiver
when compiled with F4SRF_SKIN_DIRECTIONAL_RECEIVER. The normal compile
continues to emit the original Face/native expression. FXC reflection
confirmed the opt-in path uses t69 (RG8 G) and b13 (80-byte constants), with
b13 shared across disjoint shader families. The WARP fixture binds those
actual slots and exercises the real Receiver with valid and invalid inputs.

The per-entry prepass status is diagnostic. There is no final ready-to-light
publication or runtime registration/binding of the experiment. The unresolved
decal footprint and lack of positive RG8 replay response block activation.
There are no additional draws, dispatches, or allocations from the Receiver
in the default shader path. No runtime cost or R8/RG8 SSS identity measurement
was taken. No live candidate is offered for installation.
