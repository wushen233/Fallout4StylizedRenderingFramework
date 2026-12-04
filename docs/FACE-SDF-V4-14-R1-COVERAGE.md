# V4-14-R1 Runtime Coverage

The inspected Engine D3D11 capture ended at local 17:54:05 and matches the supplied capture completion time. RenderDoc 1.47 opened the 2,907,168,108-byte file and reports 5,066 actions and 4,779 draws. A recursive search found no F4SRF player marker. RenderDoc's frame number is unspecified (0xFFFFFFFF), so the report's 26583 and 26585 cannot be equated to the capture.

The original local Inspector JSON records 8,192 observations, three immediate observations for Shinano_Eye (0x111E, Alpha Test, eye.eyeball), and eight unattributed replay draws. The supplied Face SDF statistics give separate historical evidence for cached replay. This capture currently has no verified opaque Shape or native-control attribution. Event names alone cannot establish that identity. Full ROI/mesh attribution remains open.

R1 separates the player quota, global safety ceiling, replay-attempt and background sample quotas, shape cap and annotation cap. JSON schema 2 includes counters, time, frame boundaries and a separate third-person scene inventory. The inventory takes one bounded engine task per request and stores copied data, never engine object references. Inventory presence grants no draw or pixel visibility. Candidate labels include session, frame and route. Replay still requires the same-frame validated record fingerprint for an association. Existing cached records with no matching observed build remain unknown.

Next OG test: start sampling with the equipped player visible, capture Engine D3D11 immediately, then export the schema 2 report after stopping. Compare the scene inventory, observed SetupGeometry entries, and capture markers as separate evidence.
