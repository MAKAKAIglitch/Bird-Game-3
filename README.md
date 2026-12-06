# Bird Game 3

**A free, open-source open-world bird flight and combat game.**

Bird Game 3 is a community-driven game project focused on detailed birds, physically grounded flight, aerial combat, and a large seamless world. The project is at the very beginning of development: plans and architecture are being established before engine-specific implementation.

> This is an independent fan-made project inspired by the Bird Game 3 internet meme. It is not affiliated with any original creator or rights holder.

## Project goals

- Detailed, believable bird models, materials, rigs, and animations.
- Flight driven by aerodynamic forces rather than canned movement alone.
- Physical interactions, aerial combat, damage, and recovery.
- A large streamed open world with varied biomes and dynamic weather.
- Bird AI, flock behavior, and an evolving ecosystem.
- Performance-conscious C++ systems, with SIMD paths selected at runtime.
- Vulkan-based rendering, subject to the engine decision documented in [the architecture notes](docs/ARCHITECTURE.md).
- A contributor-friendly workflow for programmers, artists, animators, sound designers, and testers.

## Status

**Pre-production / repository bootstrap.** There is no playable build yet. The first milestone is a small, measurable flight prototype—not the full open world.

See [ROADMAP.md](ROADMAP.md) for milestones and [CONTRIBUTING.md](CONTRIBUTING.md) to participate.

## Technology direction

- C++20 or newer.
- Vulkan rendering path.
- CMake build system.
- SIMD: portable baseline plus runtime-dispatched optimized paths (AVX2/FMA3 on supported CPUs).
- Physics and engine components will be selected after a small integration and performance evaluation. We prefer proven, maintained libraries over rewriting mature systems.

AVX-512 is optional, never a baseline requirement. The game must remain usable on CPUs without AVX-512.

## Open-source policy

- The game is free to download, build, modify, and redistribute under the applicable licenses.
- Anyone may fork the repository and maintain an independent version.
- Contributions are welcome through issues and pull requests.
- Code is licensed under the MIT License.
- Documentation is licensed under CC BY 4.0.
- Art, models, textures, animations, and audio must have an explicit compatible license recorded alongside the asset. Do not submit assets with unclear redistribution rights.

See [LICENSE](LICENSE), [docs/ASSET_POLICY.md](docs/ASSET_POLICY.md), and [CONTRIBUTING.md](CONTRIBUTING.md).

## Community

- Bug reports and feature proposals: GitHub Issues.
- Design and general discussion: GitHub Discussions (when enabled).
- Code and asset contributions: Pull Requests.

Please keep discussions constructive and follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Disclaimer

Bird Game 3 is an experimental community project. Features, engine choices, performance targets, and schedules may change as prototypes are tested. No third-party model, texture, sound, or source-code asset is assumed to be freely reusable merely because it is publicly downloadable.
