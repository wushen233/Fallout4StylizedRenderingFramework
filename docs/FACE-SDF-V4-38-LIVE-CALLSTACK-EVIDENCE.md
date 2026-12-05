# V4-38 live callstack evidence report

## Build and capture identity

The running instance was Fallout4.exe PID 31412, OG 1.10.163.0, image base
0x7FF76B830000 and image extent 114188288 bytes. The live F4SE log identifies
v0.6.1-dev.163 and commit b082bd356e64607587de8770b40750286407fa50.
Both Engine D3D11 requests set and read back callstacks=1 and actions-only=1.

| Capture | Request | Finish | HasCallstacks | Structured chunks with raw PCs |
| --- | --- | --- | --- | --- |
| 143238_capture.rdc | 14:37:51.666 | 14:37:57.841 | true | 0 |
| 143238_capture_2.rdc | 14:38:36.549 | 14:38:43.308 | true | 0 |

RenderDoc 1.47 replay inspected the action chunk metadata and surveyed
the full structured chunk lists. Both files expose the callstack facility
but have no nonempty raw PC arrays in those lists. The selected DrawIndexed
chunk is empty as well. There are no PCs to resolve to modules or convert
to RVAs. The cause of the empty arrays has not been determined.

## Live code and unwind

ReadProcessMemory used query/read access on the same PID. PE and exception
metadata came from the loaded image. Code reads were confined to executable
.text, including two adjacent 4 KiB windows at the DeferredLightsImpl
candidate and bounded unwind entries for selected guarded targets.

| Entry | RVA | Unwind RVA at entry | Observation |
| --- | --- | --- | --- |
| DeferredLightsImpl | 0x028529B0 | 0x036B0824 | Relative entry jump. The first unwind record covers 18 bytes. Neighboring records and live code were preserved separately. |
| SetDirtyStates | 0x01D16C00 | 0x03575C20 | Relative entry jump followed by executable code. Entry unwind span is 2135 bytes. |

These are modified live entries. The bytes are evidence of the loaded
process and cannot serve as stock hook signatures. The bounded disassembly
does not identify an exact caller for the captured Draw or establish the
ordering of its SetDirtyStates call. No process attach, breakpoint, memory
write, game restart or new hook was performed.

## Directional and writer attribution

The latest capture's new target is EID 44047, a six-index DrawIndexed whose
PS resource 10936 reflects the Skin Receiver. The captured resources are
Normal 612, Material 624, native depth 551 and RG8 RT7 24513. These IDs apply
to this file only.

| EID | Observed GPU operation | CPU frames |
| --- | --- | --- |
| 13081 | RT7 producer DrawIndexed, PS 10601 | None |
| 27776 | Last observed RT7 color writer before the directional draw, PS 10329 | None |
| 27815 | Canonical Depth dispatch, CS 389 | None |
| 27889 | DrawIndexed after RT7 production, PS 11063 | None |
| 27937 | DrawIndexedInstanced after RT7 production, PS 11039 | None |
| 28059 | Relevant depth/stencil clear in the resource-usage interval | None |
| 44047 | Directional main DrawIndexed, PS 10936 | None |

The post-producer entries are resource-usage candidates. Without CPU
frames and output/subresource verification they receive no native phase
or surface-preservation certification. The capture cannot establish a
bounded writer contract for geometry, decal, normal copy and depth
operations. The directional callsite is not formally located.

All raw logs, capture metadata, module maps, executable bytes and unwind
records remain local under build/v4-38/live. The render process remained
running. V4-37 and the dev.163 V4-38 workflow completed successfully.
