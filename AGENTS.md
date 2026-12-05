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

## Character NPR upstream reuse

Before implementing a character rendering feature, audit the current Community Shaders SSS, Skylighting, SSGI, IBL, Dynamic Cubemaps, Vanilla PBR, Extended Materials, Screen Space Shadows, DFLight Hair / Character Lighting and DFComposite Ambient / Indirect paths. In each stage report, record direct reuse, parameter extensions, changes to existing shader branches and any new algorithm or infrastructure with its concrete justification.

Start Skin Ambient from existing ambient and indirect contributions, Hair from the native Class 1 path, Eye from Vanilla PBR Eye Special Handling, and Cloth from existing roughness, specular and environment reflection. Preserve native SSS, shadows, GI, reflections and temporal rendering. Validate the actual feature combinations and keep corrections maintainable as upstream changes.
