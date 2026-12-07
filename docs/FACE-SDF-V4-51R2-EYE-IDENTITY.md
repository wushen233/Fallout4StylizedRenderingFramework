# V4-51R2 Eye identity and OG prepass slot audit

Identity resolution accepts a valid Lighting material with native Eye evidence
or a single valid shape-local ENMS.Profile declaration for eye.eyeball or
eye.iris. Unsupported, malformed, and duplicate declarations fail closed.
A valid exclusion role paired with native Eye evidence is a conflict. The
observer reports the resolver result separately from the draw transport gate.

The local declaration-only asset was rechecked against the original Shinano A.
The existing shape block 2 differs only by its Extra Data List and count. New
block 8 is NiStringExtraData with ENMS.Profile = eye.eyeball. Root and all
other existing parsed blocks match. The private asset is not in the repository.

OG PS 0x106 maps to Stock Corpus export 2908, stripped SHA-1
2304a7b99f51c1d3b47edfe0dfb2dbdb63de75f4. Four matching DXBC payloads in
shaders011.fxp are byte identical. The stock shader uses only x/y of cb2[2].
The observed native table places the Marker at DWORD 10/11. Immediate mapped
group identity and writable span still need proof. The Generic Eye consumer
and Marker writers remain disabled.
