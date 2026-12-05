# V4-39 phase authorization and runtime automation

The frozen V4-37 normal-light baseline remains the numeric reference.
The three V4-38R1 attempts observed an expression failure, a first-chance
exception, and a 2268-index shadow draw through SunShadowRender and
CommandBufferRecordDraw. None identified Directional Main. No debugger
was attached for V4-39.

The dev.163 six-index target EID 44047 is at the capture root, without
an enclosing geometry or submission annotation. Its captured constant
block list has no bound b13. The accepted dev.159 result likewise had
t69 unbound. The dev.163 TriShape flush log cannot be tied to that GPU
submission. This prevents certifying the phase-scoped binding as active
at the target draw. The final writer set remains unresolved independently.

The existing native TriShape candidate now emits a capture marker only
when its disabled b13/t69 binding scope successfully opens. It closes
the marker when the binding is released, including nested draw and
repeated flush invalidation. No hook or authorization is added.

## Session automation

FO4CommunityShaders.dll provides F4SRF_TestSkinNprV1 with the Harness
0.3.0 UTF-8 JSON ABI. It requires F4SRF_TEST_API=1 and the registered
Skin experiment. An empty object reads status. A request with mode
0–3 switches the existing immutable snapshot and optionally accepts
ramp (threshold, softness half-width, intensity, floor), lightTint,
and shadowTint (linear RGB). Unknown fields and non-finite or out-of-range
values are rejected. The export does not perform GPU operations. Use
the existing communityshaders.capture request/completion API for RDC.

The configured Harness OG route points at the Owner's existing development
profile. No isolated profile or Test Save was verified for this candidate,
and no game process was running. No real mode, capture or screenshot test
was executed. The default reader remains Native. A separate signed
Direct Delta pass remains an alternative, but would still require closed
final surface ownership and same-shadow native direct subtraction before
SSS/Composite. It is not implemented in this change.
