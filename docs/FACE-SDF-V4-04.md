# Face SDF V4-04 receiver groundwork

Shared publication checks now run separately from the directional receiver's light snapshot, GBuffer and raster mapping, and existing production/preview decisions. Candidate family classification recognizes main directional, pure independent cascade and ambient diffuse. Only the existing main directional receiver reaches a validated mapping. Pure cascade classification excludes AMBIENT and BLENDSPLIT. Classification alone grants no access.

## Capture_3 identity matrix

| Event | Normal | Material | Depth | Payload | Accumulation |
| --- | --- | --- | --- | --- | --- |
| Producer 16748 | MRT1 612 | MRT3 624 | DSV 551 | MRT6 24543 | N/A |
| Main 42783 | t1 612 | t2 624 | t3 / DSV 551 | reflected 24543 | RT0 757, RT1 760 |
| Shadow 43708 | t1 612 | t2 624 | t3 / DSV 551 | no reflected payload | RT0 757, RT1 760 |
| Ambient 43729 | t1 612 | t2 624 | t3 shading-data input 551, DSV 551 | no reflected payload | RT0 757, RT1 760 |

Producer MRT0 is 618 and MRT2 is 754. 42783 reads 618 at t0. Ambient also reflects albedo 618 and AO input 621. The first 192 bytes of b12 are identical at all four events. Captured shadow blend is DstColor/Zero/Add, mask 15, and ambient is One/One/Add, mask 15. Resource IDs identify this frame only.

A production implementation still needs per-family runtime raster/viewport proof, exact RT view identity, a lifetime-bound accumulation witness for multiple main draws/views, and manifested receiver SRVs and GPU matrix validation. Ambient t3 is declared as shading data, so its captured alias must not be treated as proof of a general depth contract. No new receiver is admitted, and no shader or blend output changes. Existing OG mapping is not extended to AE.

## Offline close-range sampling

RT757 at y=446, x=436 through 556 in steps of 12, measured from captured albedo coordinates. At x=472/484/496 the main red contribution is .28125 at all three points. Shadow reduces red by .087890625/.233886719/0, while the additive ambient event raises it by .189453125/.210449219/.2265625. Thus nearby differences in this slice can be driven primarily by the independent shadow draw. The earlier two-point contribution percentages cannot be generalized. These probes do not isolate gradient, IBL or AO individually. The local replay did not perform shader replacement. Ambient intensity and normal influence remain gated on isolated contribution and runtime receiver proof.

## Verification and acceptance

Pinned MSVC face contract test and diff check passed. Family classification tests cover the observed candidates, unknown family, ambient shadow and split rejection. New receiver mismatch and fallback behavior requires a running new receiver before it can be claimed verified. After implementation, use the existing camera/lighting conditions and a diagnostic off/on pair with one engine capture per state. Confirm changes are restricted to the expected pure multiplication event and exact marked pixels, then verify separate ambient output and OG/AE fallback.
