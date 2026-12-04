# V4-12 Hybrid Character Rendering Prototype

## Scope and outcome

Parent is the accepted research head f1c8e829fc227300bcc3aa65bcd00ebeed77d03f.
The OG R10 baseline remains 5e6dd2fc1d76d8a3491b83102be1264ee5658f9a.
The branch exercises an isolated route C receiver and a real captured lighting lobe.
The evidence does not yet establish in-game routing for an exact Actor, Shape and material.
Retain OG as the initial target and preserve native behavior across runtimes.

No suitable owner-confirmed ordinary opaque Shape was established in the available
Shinano evidence. The existing Face profile owns Face lighting and the hair control
covers a special material. Neither is a suitable ordinary garment baseline.
Nominate an owner-controlled opaque garment Shape on a known actor for the next
capture. Preserve NIF, native skinning and animation, original texture provider,
and an adjacent non-target Shape. Record Actor reference/FormID, exact Shape name,
geometry and material provider, and opaque technique before evaluating opt-in.

## Host and ownership contracts

Render/SharedData.cpp negates TryGetSunDirectionWS for SunDirection, and obtains
DirLightColor via TryGetSunLightColor. The prototype adapter takes that
surface-to-sun world convention, transforms via view rotation and validates
finite unit direction, finite nonnegative RGB and [0,1] visibility.
For the measured directional lobe use its LightVector and LightColor_row0
convention and current output space. Keep the captured engine visibility and
normal/geometry weights. Carry Frame/View/Generation and active/allocation
extents separately. Prototype does not apply exposure, gamma or tone mapping.
Leave Scene HDR, temporal and downstream color interpretation with CS.
EndfieldRace's RGB/peak and SH mapping informs future design, with no assumption
that INI reference/minimum or hue parameters reproduce a recovered formula.

The WARP fixture independently exercises exact Actor/Shape/Material equality,
OG opaque admission, exclusive Face ownership and stale/mismatched publication.
The test passes a single owned-direct bit to a fixture receiver. It replaces
only one direct term. Native and Neutral return the incoming term exactly.
The authored analytic ramp is smoothstep over the clamped normal/sun dot.
Visibility multiplies the selected lobe once. Other illumination and alpha
stay on the existing terms. The shader core has no slot, descriptor or RT6
dependency. No new fullscreen texture, Snapshot or runtime hook was installed.

## Route C evidence

RenderDoc 1.47, historical OG capture_3, directional EID 42783.
Captured PS 9389, VS 9362, diffuse/specular RTV 757/760, R11G11B10 at 1920x1080.
Replay rebuilt the captured DIRSPLITS2 macro combination against the research
source and replaced the PS only. Temporary screen-region selection isolated
a 24x24 box and excluded the existing applied Face state. This box is only a
replay lobe probe. It does not represent production Actor/Shape identity.

Compared with the same recompiled Neutral control, the NPR replacement changed
486 diffuse texels inside the 24x24 area, zero outside, and zero specular texels.
The replacement changes the original direct-diffuse expression, preserving
the surrounding native shadow, specular, other contributions and output scale.
Against the original captured shader, the recompiled Neutral control changed
26,367 diffuse and 29 specular texels. The source/compiler difference was not
isolated, so this is not evidence of captured-stock byte identity. WARP passes
Native/Neutral equality within the fixture. Production acceptance requires
same-build Native identity, exact target identity and preservation of the
existing Face ownership gate at the actual Draw.

## Route B gate

RenderHooks.cpp scopes DrawTriShape, dynamic/instanced variants and
CommandBufferRecordDraw around native submissions. SetDirtyStates provides
the actual post-flush variant context; replay order/geometry correlation still
needs a per-target record. ShaderInjectionTargets.h exposes BSLighting,
DFPrepass and BSDF Light/Composite families. The captured directional draw
above is a screen-space lighting draw; its VS cannot stand in for the garment's
native geometry pipeline. Available evidence does not link a selected garment
through graphics and command-buffer replay to an actual dedicated forward
submission. Consequently no PS or native draw was replaced in-game.

Promotion requires a matched Actor/Shape/Material and geometry record, full
VS/PS signatures, IA streams and skeleton CBs, depth/stencil/raster/blend and
RT identities at the proposed submit point. Preserve native depth, GBuffer,
velocity and shadow casting. Verify scene visibility and that suppressing
native direct and submitting replacement direct succeed under one guard.
If either fails, retain the native whole path. Route C remains the earlier
candidate because it keeps the native geometry and temporal inputs.

## Endfield research continuation

Skin 180 uses an SDF branch with horizontal UV selection, reads the separate
SDF mask and samples Diffuse Ramp and Shadow LUT. In 829 two samples read
Diffuse Ramp t6 using different coordinates/swizzles, followed by
Spec Ramp t22 in its dedicated response; Shadow LUT t21 is also sampled twice.
MetallicGloss t17 and cubemap bindings support further branch investigation.
Both families share lookup and linear lighting primitives, while the
authoring coordinates, direction thresholds, metal weighting and host
normalization remain separate research variables. No proprietary payload
or shader was included in this prototype.

## Concentrated follow-up and performance

One OG capture session on the nominated garment should include a native frame
and an opt-in comparison in the same camera/lighting, a second nearby control
Shape, and animation/camera motion. Capture Engine D3D11 from target prepass
through lighting, shadow and temporal inputs, with the actual material and
vertex/skin bindings retained. First prove native Shape identity and no double
illumination, then compare C/B, occlusion, casting, dynamic resolution and
Motion across the same setup. Measure GPU pass timings, CPU time at draw
boundary, draw count, allocation bytes and PS permutation count using
identical settings. No game timings or production overhead are claimed.
There is no installable V4-12 gameplay experiment at this checkpoint.
