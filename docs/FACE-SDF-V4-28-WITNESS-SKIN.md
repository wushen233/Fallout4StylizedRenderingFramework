# V4-28 Exact Draw Witness and Skin Producer

## Directed diagnostics

On OG 1.10.163 only, F4SRF_OG_REPLAY_SLOTS=1 exposes Arm / reset and Stop in the existing Character Inspector. Arm opens a five-second window and budgets 64 actual indexed count-30120 candidates. Unrelated replay lists can be compared during that window but cannot consume candidate log tickets. An expired or exhausted window stops further scanning. Scope generations prevent an older scope from claiming the next window's tickets. Nested replay uses scoped thread-local restoration. Each candidate can log at any ordinal, with scope ID, thread, nesting, frame, comparison CPU time, schedule build CPU time, arguments, predicted record and slot when available, PS, index buffer and DSV. Count is a filter only. Missing sentinel, invalid list, read failures, slot/prediction limits and comparison failures are distinct. The 3/128/192 parser limits are unchanged. Real target list coverage and costs need an OG run. No additional GPU work is done by this diagnostic.

## Independent live witness procedure

Use the same dev.151 scene and an authorized local WinDbg session. Resolve Fallout4.exe's current image base with lm and verify both existing relay sites in the live disassembly. The OG site RVAs are 0x01D14329 and 0x01D1437F. The sites originally start with an indirect call sequence and may now start with the already installed call redirect. A processor execute breakpoint at the verified start observes registers before the redirect clobbers any C++ state. Use a one-shot ba e 1 /1 at the resolved address for a bounded probe, or filter the indexed probe on EDX == 30120 and continue other hits. [Microsoft WinDbg ba reference](https://learn.microsoft.com/en-us/windows-hardware/drivers/debuggercmds/ba--break-on-access-).

At the hit record process/thread and actual RIP, R15, EBX, RCX, EDX, R8D and R9D. Validate the current record allocation is readable before comparing byte +4 and the dwords at +0x3c+4*EBX and +0x14+4*EBX. Check EBX is within the observed record count using the native layout. The indexed argument tuple is EDX, R8D, R9D, and the non-indexed tuple is EDX, R8D. After resumption, correlate against the same thread, arguments, predicted pointer and predicted slot in the candidate log. Repeated hits with identical tuples need a unique ordering witness. A debugger pause can outlast the five-second comparison window; collect the candidate log first and re-arm in the same scene before taking a bounded observation. Remove the hardware breakpoints when done. Avoid altering code bytes or debug state outside these breakpoints.

No live debugger hit or new relay has been obtained. Registry generation and allocation lifetime are separate findings. The builder returns an address and the registry records a fingerprint and catalog generation. No allocation/free observer establishes that an identical address and bytes are still the same allocation. Shared material or renderer geometry does not repair that gap. Neither an argument match nor a future debugger match authorizes the producer. Existing Exact Draw/COM permissions are unchanged.

## Skin marker

The isolated DFPrepass macro writes a positive G marker into a candidate RG8 RT7 while preserving the existing R profile and A blend input. It selects opaque FACE or SKIN_TINT within third-person depth and declines HAIR, EYE, BLEND, LANDSCAPE and INSTANCED. Alpha discard retains the previous winner. Face remains included in this diagnostic marker. The WARP fixture executes Draw and Readback on an actual RG8 RTV/SRV, checking R=173 survives, first-person rejection, selected skin, occluded non-target, discarded foreground, equal-depth blended-hair rejection and equal-depth non-target clearing. FXC compiled representative isolated FACE, SKIN_TINT, HAIR, EYE, LANDSCAPE and INSTANCED DFPrepass variants.

The fixture does not establish native OM blend-write masks, all stock/fallback writers, decal behavior, terrain replay, view generations or real-game SSS equivalence. A writer that does not bind or update RT7 can leave an obsolete G marker. The installed target remains R8_UNORM and the isolated macro is not registered. Live Coverage and NPR are therefore unavailable. No ninth MRT, new production cache identity, lane encoding or altered R10 path is included.

The replay compiler now bounds the geometry divisor by 0.025, fades from Native above 0.001 to full replacement at 0.05, and rejects non-finite operands or output. FXC compiled all four variants. dev.143 replay at EID 46873 passed the rebuilt Native/Neutral bit comparison. Soft and Hard each changed 963 primary Diffuse pixels, all class 5, with zero primary Specular changes. Shader-resource-wide event enumeration remains pending.

## Concentrated OG test

Use the source-verified candidate in an independent overlay. Start with F4SRF_OG_REPLAY_SLOTS=1 and SR/FG off. Load the existing scene with Shoes equipped, then Arm / reset OG replay slot sampling in Character Inspector. Capture the new target lines and stop the sampler. In the same session the independent execute-breakpoint check can corroborate current record and slot. No startup dump, prior Face Coverage reacquisition, equipment re-bake or new RDC is needed for this step.

## dev.151 live validation

The owner armed the sampler on OG 1.10.163 in the existing Shoes scene. The verified dev.151 archive and independent overlay matched on all 229 archive files. The replay-slots process opt-in was present and the executor-body dump was absent.

The sample reached its 64-candidate budget. All 64 indexed count-30120 candidates had an available schedule and matched both arguments and record snapshot. No rejected candidates were logged. There were 64 target-bearing scopes, 63 with equal full observed/predicted counts. Scope 2003 stopped recording after 20 of 38 predictions when the sample budget reached 64. The highest observed prediction count was 65. The 3/128/192 limits were sufficient for these sampled candidate scopes. Other lists and different scenes remain unverified.

All sampled rows used thread 27940, frames 9319–9340, and predicted slot 0. Zero-based ordinals 4, 19 and 31 occurred 21, 22 and 21 times respectively. Two predicted record addresses occurred. PS was present in 22 rows, so the aggregate is not exclusively material-pass evidence. Schedule build timing was 14/42/71 us min/median/max. Compare timing was 0/0/1 us and excludes graphics state queries and logging.

The current startup log verified both original and redirected Indexed Draw windows at RVA 0x01D14329. Local capability checks found no available WinDbg/CDB installation. No independent register capture, same-submission correlation, generation confirmation or allocation lifetime witness was obtained. No breakpoint was set and the game was left running. The complete log and identity rows remain local.
