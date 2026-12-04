# V4-18 Targeted Character Transport

## dev.140 acceptance evidence

The paired Engine D3D11 capture Fallout4_OG_0.6.0.0_20261204_185400_capture.rdc ends at 19:00:17. Marker 17472 precedes the Face Draw 17473, frame 52659, session 2. The supplied schema 3 report records 156 inventory objects, one Face replay match, zero generic records, and no capture error. Its contention count applies only to that capture. The cause of the previous trace loss remains unknown.

The two boot albedo probes (509,666) and (579,676) both pass EID 16811 in this capture, in addition to earlier background EID 13784. The face probe (523,345) passes 17473. The neighboring control (600,678) has no 16811 hit. These replay facts corroborate the Shoes target; they do not identify its native command record.

## Isolated GPU producer/consumer proof of concept

Compile tests/replay/v4-18-shoe-marker.hlsl with FXC ps_5_0 and main to marker.cso in F4SRF_OUT. Run v4-18-shoe-marker.py via qrenderdoc with F4SRF_OUT and F4SRF_CAPTURE_DIR set. It gates the historical native pixel shader on no discard/depth export, replaces it inside replay with a distinct marker shader writing Albedo slot 0, and compares the target event immediately before/after with the same replacement installed. The consumer inspects the marked set at first DFLight. D3D11 native depth/stencil bytes at the target compare equal. Undoing the replacement restores all eight native MRTs byte-for-byte against the baseline at that event. The replacement is shader-resource scoped, so earlier/later draws sharing it may also be replaced during the interval. The evidence is a controlled event delta, not a writer coverage proof.

| Capture | Prepass / first DFLight | New marker pixels | Still marked at lighting | Outside active 1280×720 |
| --- | --- | ---: | ---: | ---: |
| dev.138 | 17159 / 42179 | 2606 | 2290 | 0 |
| dev.140 | 16811 / 45241 | 2869 | 2642 | 0 |

Face and adjacent ground probes are unmarked in both. In dev.138, probe (482,660) changes at the shoe draw and again at DFPrepass EID 17495 (30927 indices, PS 24313) after the shoe draw. Probe (550,680) has the same later writer. This concrete competing writer rules out treating a persistent independent shoe token as authoritative without invalidation. No material ownership claim is made from equal original Albedo bytes.

The eight producer MRT slots are occupied. An independent production R32_UINT target would take approximately 7.91 MiB per 1920×1080 view, excluding any snapshots, and would need winner-equivalent depth/stencil, all non-target writer invalidation, publication clear/resize and verified binding restore. A ninth MRT, unproven stencil bits and existing Face Payload channels are excluded. No production GPU resource, debug color or NPR receiver is activated. Native behavior remains the default for all runtimes.

## Target Trace

For the diagnostic only, the observer filters for the known Shoes name and native counts 5816 vertices / 10040 triangles before property and owner resolution. The name and counts select a target for investigation; record and capture candidates still need the Player reference, full shape/property/material/renderer tuple, fingerprint and conservative single-record replay evidence. Target tracking adds no engine owner query to background geometry. Runtime overhead was not benchmarked.

Schema 4 saves the prior trace summary in a separate object before capture reset, including stop reason, contention, elapsed time and target records even when rejected. It exposes retention reasons, inventory generation, freshness, independent replay rejection counts, and the paired RDC path. Inventory refresh runs on a bounded F4SE task and is queued after an observed bake, or requested explicitly with Refresh target inventory. Capture ready requires an observed target record and a matching live snapshot no older than 120 engine frames. Multiple/zero submissions, non-unique lists, missing records and stale snapshots remain uncorrelated. Record address reuse outside an observed lifetime remains a diagnostic limitation, so no result authorizes GPU transport.

For the next test, arm the trace and normally re-equip Vault 111 Mini once. Capture only when the UI shows capture ready. If an observed bake outlives inventory freshness, use Refresh target inventory once, then capture on ready. If the engine does not build a record, export the trace for the stop reason; do not repeat generic frame captures.
