# Project Agent Guidance

## Tool and version selection

- Prefer tools already installed and usable in this workspace, and prefer current stable releases when they satisfy the task.
- Treat historical tool, SDK, MCP, library, and script versions as provenance or reproducibility references, not mandatory pins by default.
- Require an explicit version pin only when supported by a concrete ABI/API constraint, runtime compatibility requirement, reproducible-build contract, or demonstrated incompatibility.
- Do not reject a working tool, download an older version, or repeat installation solely because its version differs from a historical record. First test the installed version and adapt the task script where reasonable.
- Record the actual tool versions used and any concrete compatibility limitation found.

## Face SDF test assets

- Keep Shinano-derived meshes and generated textures in local test artifacts; do not publish third-party/private game assets.
- Label reconstructed and synthetic assets accurately. Never describe a mesh-derived test texture as an authored or recovered legacy texture.
- Do not install test packages into a game or MO2 profile unless the Owner explicitly authorizes deployment.

## Required product scope and handoff

- Before any rendering design, implementation, or review, read [docs/rebuild/README.md](docs/rebuild/README.md), [ARCHITECTURE.md](docs/rebuild/ARCHITECTURE.md), [ROADMAP.md](docs/rebuild/ROADMAP.md), [RESEARCH.md](docs/rebuild/RESEARCH.md), and the relevant current-stage report. Verify active branch/PR and actual CI/runtime evidence.
- F4SRF targets both Arknights: Endfield and Girls' Frontline 2: Exilium across characters, environments, and color/post-processing. Face SDF is one component; character-first is sequencing, not a permanent environment exclusion.
- Implementation is **Endfield-first**, not concurrent dual-style development. Complete the current V4-10 baseline, study the local EndfieldRace reference, validate the reusable rendering route and build Endfield character, environment and color integration first. Defer formal Exilium research/implementation until the Owner accepts the Endfield route and authorizes that next phase. Exilium remains a long-term target, not a gate for Endfield milestones. Preserve extension boundaries without speculative Exilium-specific implementation.
- Build shared rendering technologies into a reusable core. Express differing artistic parameters, resources and necessary shading models through selectable Native / Endfield / Exilium / Custom profiles and Character / Environment / Color subprofiles. Do not silently narrow the project to one style or assume both reference games have identical algorithms.
- Compare Deferred, dedicated Character Forward and Hybrid routes using actual evidence. Preserve accepted experimental baselines and safe native fallback; do not lock a candidate architecture into a production ABI without evidence.
- Respect author permissions: local reference research is not permission to publish proprietary shaders, binaries, meshes or textures. No automatic merge, game deployment or release.
