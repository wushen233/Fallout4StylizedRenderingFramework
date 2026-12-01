# E3.4C-1 — Immediate exact draw anchor contract

Status: evidence-backed candidate descriptors and pure relay byte planning only. No live patch installer, runtime callback, or consumer eligibility change.

## Provenance

Integrated baseline `debd29e09b520f72f1f0868d09da0e51c679feb1`, CommonLibF4 `9c3e9bf7ae99394a9c41b087f66afa0356b9a09c`. Owner-supplied OG 1.10.163.0 and AE 1.11.240.0 executables, respective Address Library databases. SHA-256 of OG EXE: `de0d932e3d66d61619c36a2f47678964e1ab7ee4840e7be57b37c0f15c0d5bd1`; AE EXE: `fdcef37ac1230af6d0b0050eb2142b139ef3a867b37b9211fb6edfcc646072f8`. The fourteen small candidate instruction windows were rechecked against raw PE bytes. Full binaries and private captures are not distributed.

Six immediate renderer functions per runtime, seven Draw sites per runtime, 112 syntactic intraprocedural paths per runtime. All enumerated paths reach SetDirtyStates(false,false) before one identified Draw, assuming callees return normally. IA binds follow the flush; transitive helper effects and other writers remain unproven. NG has no verified executable and must not receive guessed anchors.

## Contract

- Select by exact four-component file version, not a broad runtime family. Anchor includes Address Library ID, function RVA and exact .pdata span, relative patch window and CALL offset, method and replay prefix.
- Require exact observed bytes and bounds. A matching byte window is necessary, not proof of ownership or safe concurrent installation.
- Generate data-only leaf relay: replay overwritten argument setup, then RIP-relative indirect tail jump with embedded 64-bit destination. No extra stack frame, CALL, or scratch-register clobber before replay. AE dynamic consumes live EAX; AE particle needs both prefix instructions; instanced requires both existing stack arguments.
- Four AE windows need no argument replay. All OG sites except instanced need replay. The original call continuation must remain after the whole validated window.
- These descriptors and byte plans are not installed or used by production render code.

## Next acceptance gates

1. Executable synthetic Windows x64 ABI test: replay register inputs, flags where relevant, stack arguments and continuation; compare against original instruction/COM call. Review unwind, CFG/CET and trampoline range/lifetime before any live installer.
2. Prove original COM call target semantics, including loaded vtable register versus re-read target and intervening third-party interception. Do not assume a fresh virtual dispatch is equivalent under foreign hooks.
3. Whole-group prevalidation and transactional patch/rollback under an appropriate quiescent installation window. Never enable a partly installed group; reject unsupported builds and modified bytes. No global vtable replacement.
4. Separate existing flush feature callbacks from read-only exact draw observation. No duplicate callback or draw. Preserve route identity, matched-face correlation, bounded logging and all existing sticky vetoes.
5. Runtime regression on synchronized candidate first, then exact writer observations and RenderDoc pixel history. Neither viewIdentityVerified nor writerCoverageVerified may be promoted by this contract or byte tests.

All existing tests and production code remain unchanged. Unit tests cover table selection, byte mismatch at every window byte, incorrect function bounds/RVA, unknown versions, invalid sites, exact relay prefix and tail encoding. They do not execute the emitted relay or establish runtime coverage.

## E3.4C-2 — synthetic executable ABI harness

Adds a Windows x64 unit executable, not a game hook. It allocates a private RW page, builds two synthetic callers (original indirect call vs CALL + NOP into the generated relay), an entry capture probe and unwind records, then changes the page to RX and flushes the instruction cache. Both callers have registered unwind metadata; the relay and entry probe are stack-neutral leaf code. The probe records entry RSP, return address and five arithmetic flags before tail-jumping to the method-specific C++ capture. Forty-two paired cases cover all 14 windows and three distinct arithmetic inputs, including wraparound. Each compares arguments to independent expected values, call count, arithmetic flags (OF/CF/ZF/SF/PF, not undefined AF), stack alignment, and continuation marker. The instanced capture receives both stack arguments. The patched CALL returns to window+5, not the old CALL continuation address; remaining NOPs bridge to the end of the full window. This corrects the imprecise earlier return-address wording. Test-only functions register and unregister unwind metadata and release their pages; no live patching. The original path and relay intentionally use the same synthetic target. This does not establish preservation of the original loaded COM target when a real vtable or foreign hook changes, real CFG/CET compatibility, asynchronous unwind behavior at all production sites, thread quiescence, rollback, or complete writer coverage. Those remain explicit blockers before live installation. The test has not run until CI reports it passed.

## E3.4C-3A — original target and continuation reference

Adds data-only end-aligned CALL5 planning (leading NOPs, CALL ending at the original continuation), signed rel32 range checks and a stack-neutral pass-through relay that replays the full original prefix and changes only the indirect CALL opcode extension to JMP. The synthetic harness adds 42 paired executions with intentionally distinct loaded/current vtables; four AE windows load the current table within the original window, whereas the remaining windows use the already loaded table. The original and pass-through paths must reach the same marked target, with identical typed arguments, compared arithmetic flags, stack alignment and relative return continuation. This is a reference for future observer integration, not an observing relay or a game installer. The observer must still carry the resolved target across its own callbacks, with a verified ABI and unwind contract. The legacy fixed-target 42 paired cases remain intact. Format-only correction to the prior harness is included. No production hooks, shader changes, release, or gate changes. CI acceptance remains pending.
