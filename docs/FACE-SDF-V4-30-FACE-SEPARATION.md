# V4-30 Skin Coverage Face Separation

## Accepted baseline

Owner accepted dev.153 body, neck, hands and legs and the tested occlusion scene. Face was missing. The local OG log records 2,796 variants, 465 compiled, 2,331 hits, zero failures and 22.3 seconds. The compute preview compiled and was later reused. Face SDF sample 1800 has 898 replay profile matches and payload binds with zero replay invalid and zero RT6 unavailable. Those are RT6 diagnostics.

## Face exclusion

The local dev.153 cache embeds effective FXC command lines. Reading the PS cache for BSDFPREPASS_PS_SOURCE=1, FACE=1 and F4SRF_SKIN_PRODUCER_ISOLATED=1 yielded 24 entries. Every entry also carries EYE=1, FACE_SDF=1 and SUBSURFACE_SCATTERING=1. Seven carry ALPHA_TEST; one carries SKIN_TINT. None of these 24 has BLEND, HAIR or INSTANCED. The dev.153 filter treated any EYE bit as a veto. Therefore these compiled FACE variants could not emit a positive G marker, even if they passed depth and the correct RG8 target was bound. The cache establishes a concrete producer exclusion; it cannot identify the winning PS in the uncaptured dev.153 frame.

The historical dev.143 face writer at 19552, PS resource 10041, declares SV_Target7 and binds resource 25030 in R8. At (784,491), R=255, RT6.B=255, class=5 and decoded D24 depth is 0.9425524. The inspected values persist after hair event 21255 and to DFLight 46873. The leg control at (810,786) has Class 5, R=255 and depth 0.9417458. This narrows the historical depth and target hypotheses but does not provide dev.153 final G or interpolant proof. It also does not certify later blend, decal, terrain or fallback writers.

## Correction and boundaries

Coverage classifies FACE as face skin even when EYE is also defined. Eye-only and SKIN_TINT with EYE but without FACE remain excluded, as do blend, hair, landscape, instanced and first-person cases. The existing binary RG8 encoding is retained. This changes no SSS profile output or Face SDF ownership. WARP includes FACE+EYE, eye-only and blended FACE+EYE, alongside existing alpha/depth/equal-depth controls. Actual FACE+EYE DFPrepass compiles with FXC.

Startup logs report the runtime, opt-in, effective state and requested format, define and view count. Allocation and bounded publication logs report actual format and eligibility separately. RGBA preview conversion returns success only when it issues a dispatch after verified bindings; failed conversion invalidates the preview and cannot publish the previous result. The menu gives the prerequisite when the opt-in is absent or SSS cannot run. Off continues to skip the preview dispatch.

Production Skin NPR remains native. No independent Skin Writer certification or lighting publication was claimed. A valid coverage preview still needs a matching final writer, exact view and resource lifetime before it can authorize lighting. Separate body/face encoded transport and exhaustive writer checks are deferred until those facts are available. Default R8, W lane, RT6 and R10 ownership remain unchanged. Full SSS image equivalence and shader-resource-wide replay enumeration still remain open.

## Concentrated acceptance

Use the verified V4-30 build under the existing OG Skin Coverage opt-in and SSS settings. Confirm the previously missing face mark now appears without turning eyes or hair into positive marks. In the same session, one capture if necessary should track RT7 G at the face writer and the final GBuffer winner through decals and terrain, plus the unchanged SSS profile and Face lighting. No Shoes/Executor retest or standalone body-coverage repeat is needed.
