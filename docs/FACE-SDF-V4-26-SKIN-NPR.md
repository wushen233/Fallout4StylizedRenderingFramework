# V4-26 Native Executor Identity and Skin NPR Prototype

## Executor

The current FO4CommunityShaders.log identifies dev.148 commit b22185587feaf80910b9f6a9275414996c329742, OG 1.10.163.0 and 2818 shader compilations with zero failures. All nine pre/post samples agree on Address Library 673619, entry RVA 0x01D13A10 and unwind range [0x01D13A10, 0x01D1440A). The captured module base is process-local.

| Native RVA | Loaded evidence |
| --- | --- |
| 0x01D13A10 | Stores RBX and RDX to stack slots, then begins saving nonvolatile registers. CommonLib declares the second argument as char** a_records. This establishes a list argument at entry; it does not identify the current per-iteration record operand. |
| 0x01D14329 | Loads the context vtable and calls slot +0x60, DrawIndexed. |
| 0x01D1437F | Loads the context vtable and calls slot +0x68, Draw. |
| 0x01D1432F and 0x01D14385 | The same suffix loads an unsigned byte at [r15+4], increments EBX, compares EBX with the loaded byte, and starts a short unsigned-below branch at 0x01D14338 and 0x01D1438E respectively. The displacement bytes are absent. |

The repeated suffix suggests a shared iteration condition. The available bytes do not establish whether R15 addresses a record, header, packet, or other runtime structure, or whether EBX counts draws or another unit. Its initialization, the branch targets, zero/single/multiple submissions, nested executor entry and native cb2 binding order remain unverified. BuildCommandBufferParam describes builder input constants and register counts. It does not define the native replay layout. The existing association registry fingerprints the first 0x40 bytes and tracks generation; it supplies a check once a pointer is independently known. BuildReplaySchedule still advances once per record and supplies no independent call-boundary identity.

A bounded developer opt-in, F4SRF_OG_EXECUTOR_BODY=1 inherited by the game process, captures only the existing OG function's 2554 bytes before the existing entry detour. It requires the exact observed entry and unwind range, a committed executable image window inside .text, and a complete read. No new patch, runtime register inference, or admission is added. This optional output is local runtime evidence, not an engine binary artifact for Git. The full-body probe has not been executed in game. No record-to-draw bridge is enabled. The accepted startup log reports quiescence_verified=false and install_permitted=false.

## Visual replay

The replay-only experiment uses dev.143 Engine D3D11 capture 200708 with SR/FG off. It replaces DFLight.PS resource 10498 at the observed directional event 46873. Native means the same-build rebuilt DFLight, Neutral forwards the original diffuse term, and the soft and hard profiles substitute that term once. The test compares the historical captured PS separately. RenderDoc replacement is scoped to that shader resource within the replay.

The probe reads the exact integer screen texel of native material alpha and accepts class 5 when the sampled depth is greater than 0.01 and less than 1. The probe declines pixels already owned by Face SDF using its actual applied state. No loaded-game setting or persistent configuration is changed. Class 5 deliberately describes a broad native material category and can include face and multiple actors. Verified scope is the tested captured directional branch.

Soft uses ramp edges 0.20–0.60, intensity 1.00, floor 0.10 and linear light/shadow tints (1.00,0.93,0.83)/(0.86,0.59,0.75). Hard uses 0.49–0.51, 1.35, 0.05 and (1.00,0.81,0.58)/(0.54,0.30,0.63). The replacement derives geometry weight from native diffuse weight divided by positive N·L, and forwards native at grazing/back-facing pixels. Existing main shadow, contact/screen-space shadow, backface wrap and indirect/specular instructions are kept. Independent shadow-only and both downstream composites are replayed using their original shaders. Tone mapping, exposure and SSS settings are unchanged.

Native vs Neutral is bit-identical on both directional accumulators. Each NPR profile changes 964 diffuse pixels, zero outside class 5, zero in the specular accumulator, and zero with an exact Face marker. This capture does not exercise an NPR change at the four original player/control probes; the biggest differences are on the nearby NPC. At hard maximum (240,693), stored diffuse changes from (0.546875, 0.5390625, 0.53125) to (1.390625, 1.125, 0.8125). Soft maximum (196,765) changes from (0.5703125, 0.5703125, 0.5625) to (0.984375, 0.90625, 0.8125). Rebuilt Native and historical captured PS differ by 7 diffuse and 16 specular pixels at this event. This is tracked separately from the paired comparisons.

DFComposite draws 48277 and 48457 were replayed and exported. Intermediate and final-display hashes can drift between replay passes even when the main light outputs match. They are recorded rather than used as the identity gate. This experiment does not isolate SSS's numerical contribution from the two composites and their intervening work. The unchanged specular claim is scoped to the primary directional accumulator.

Reproduce with tests/replay/v4-26-skin-compile.py and v4-26-skin-replay.py, using Windows SDK FXC 10.0.26100.0, PS 5.0 /Od, the staged Shader include root, and RenderDoc 1.47. Set F4SRF_OUT to the compiled variants directory and F4SRF_RDC to capture 200708, then run the replay script with qrenderdoc --python. Keep captured assets and generated images local.

## Classification boundary

DFPrepass stores 5 in the non-blended FACE and SKIN_TINT branches and 1 in the non-blended HAIR branch. The blended SKIN_TINT path also emits 5; blended HAIR can clamp opacity to exactly 5/255, including the late gradient-remap branch. That overlapping value precludes promoting a class-only replay gate to all scenes. First Person exclusion alone cannot resolve it. Vanilla PBR's 254 precedes any proposal for a new class: it tags only a guarded opaque eye permutation, and its reader explicitly recognizes both ordinary 255 and eye 254 before special eye handling. SSS Prepare independently interprets 5 and the depth first-person rule; DFLight explicitly interprets 1 as special. This is a partial reader/writer audit, not permission to reserve another class. All four feature lanes remain binary.

No Skin NPR runtime variant, SRV, GPU pass, coverage view or session control entered the installed implementation. The replay assets exercise isolated behavior while the executor investigation continues. V4-24 CI 47346982077 and V4-25 CI 47348778504 both passed.

The repeated Native run matched both primary targets. It also reproduced Composite hash drift without a shader-code change. In the final Composite PNG, Neutral differed from Native by one pixel at one code value on the measured run. Soft and hard produced 567 and 849 pixels at a maximum RGB-channel delta of at least 8/255, respectively. The local comparison panel uses the same crop and nearest-neighbor magnification for all three variants and includes the nearby NPC where the effect is strongest. PNG metrics do not replace the raw main-target comparisons.
