# V4-53 RT7 diagnostic live acceptance

## Preconditions

- Build/package provenance must match the latest successful CI of PR #17.
- Preserve dev.2295 and PR #16; use an isolated MO2 candidate.
- OG 1.10.163 only for this experiment. Keep AE production unchanged.
- Launch with F4SRF_OG_EYE_PIXEL_PREVIEW=1, without F4SRF_OG_SKIN_COVERAGE=1.
- Active Subsurface Scattering and Vanilla PBR. Enable Eye Color with neutral
  values (brightness/saturation 1, tint white) to request the admitted MSS
  shader. Alternatively use the already supported non-neutral reflection
  request, but do not change lighting controls during comparisons.
- Debug view: Subsurface Scattering / MSS Eye Raw RT7 B (not final ownership).

## Capture matrix

| Case | Expected raw B observation |
| --- | --- |
| Generic MSS eye, front | Eye silhouette only |
| Side / blink | Only surviving visible eye pixels |
| Hair / opaque occlusion | No visible marker on nearer non-eye surface |
| Native Eye control | No MSS marker |
| Non-eye face / cloth / terrain | No MSS marker |
| Eye Color disabled + reflection neutral | No MSS marker (selector not requested) |
| Return to enabled neutral Eye Color | Marker returns |
| Reload / camera or scene change | No stale view marker |

Record paired normal/debug images at fixed pose and lighting where practical.
A raw marker mismatch is evidence for investigation, not proof of which writer
caused it. No visual difference in native lighting is expected from RT7 itself.

## Evidence to return

- Full FO4CommunityShaders log with package identity.
- Relevant RT7 allocation, writer observations/roles/signatures/sample budgets,
  diagnostic lifetime and directional candidate lines, including frame and epoch.
- One RenderDoc capture only if the raw image or ownership remains ambiguous;
  capture a visible MSS eye and at least one foreground non-eye occluder.
- Verify raw_ready, sampled one_candidate, signature passed and the directional
  material/depth/raster association separately. Zero observations are not success.
- writer_veto retains coverage-unproven; lighting_authorized must remain false.
- If RGBA8 falls back, debug is unavailable, or any crash occurs, retain the
  evidence and revert to dev.2295. Do not claim acceptance of final pixel ownership.
