# Contributing to Bird Game 3

Thanks for considering a contribution. The project welcomes code, 3D art, animation, audio, documentation, testing, and thoughtful design proposals.

## Before starting
1. Search existing Issues and Pull Requests to avoid duplicate work.
2. For large changes, open an Issue or Discussion first so the design can be agreed on.
3. Keep changes focused. Prefer small pull requests that are easy to review.
4. Do not include personal information in commits, source files, screenshots, logs, or documentation.

## Code contributions
- Use C++20 unless a later standard is approved by the project.
- Follow the formatting and naming conventions established by nearby code.
- Keep platform-specific and CPU-specific optimizations behind capability checks.
- Provide a portable fallback for SIMD optimizations.
- Add tests for mathematical, physics, serialization, and other deterministic behavior.
- Do not add a dependency without documenting its upstream repository, exact version, license, maintenance status, and reason for use.
- Do not commit generated build output, binaries, or downloaded dependencies.

## Art and audio contributions
For bird models, use glTF 2.0 or GLB and run the repository's bg3_asset_inspector before opening a Pull Request. Follow [docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md) for rig, geometry, scale, and material expectations. A successful inspection confirms document structure only; reviewers still need to inspect the model visually.

Every submitted asset must include:
- Creator or source.
- Original download/source URL where applicable.
- Exact license and required attribution.
- Whether modification and redistribution are permitted.
- Any required source files or notices.

Do not submit assets ripped from games, websites, videos, or other projects unless their license explicitly permits the intended use. "Free download" does not mean open license.

## Pull requests
- Explain the problem and the intended change.
- List relevant tests and their results.
- Include screenshots or short recordings for visual changes when useful.
- Mention new dependencies and license changes.
- Keep unrelated formatting or refactoring out of the PR.

## Commit messages
Use short, descriptive messages, for example:
- `docs: define bird asset format`
- `physics: add lift and drag calculations`
- `renderer: add Vulkan device selection`

## Licensing
By submitting a contribution, you agree that your code contribution is made available under the repository's MIT License and your documentation contribution under CC BY 4.0, unless a different license is explicitly agreed upon before submission. Art, models, textures, animations, and audio require an explicit license declaration and may use a separate license.

You retain copyright in your contributions. Do not submit work you do not have the right to license.
