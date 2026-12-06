# Bird Game 3

**A free, open-source open-world bird flight and combat game.**

Bird Game 3 is a community-driven game project focused on detailed birds, physically grounded flight, aerial combat, and a large streamed world.

> This is an independent fan-made project inspired by the Bird Game 3 internet meme. It is not affiliated with any original creator or rights holder.

## Project goals

- Detailed, believable bird models, materials, rigs, and animations.
- Flight driven by aerodynamic forces rather than canned movement alone.
- Physical interactions, aerial combat, damage, and recovery.
- A large streamed open world with varied biomes and dynamic weather.
- Bird AI, flock behavior, and an evolving ecosystem.
- Performance-conscious C++ systems with portable CPU support and optional SIMD paths.
- A Vulkan renderer and a modular C++ runtime.
- A contributor-friendly workflow for programmers, artists, animators, sound designers, and testers.

## Current status

**Status: early prototype**

The repository currently contains:
- A C++20 CMake project.
- SDL3 window creation and Vulkan instance/surface initialization.
- GPU selection and a Vulkan logical device.
- Swapchain, image views, render pass, framebuffers, command buffers, and frame synchronization.
- A depth-tested Vulkan debug-line pipeline with a ground grid, world axes, and a wireframe bird placeholder.
- A separate Vulkan triangle pipeline for indexed static meshes, with device-local vertex/index buffers, per-material descriptor sets, sRGB base-color maps, and linear metallic-roughness maps.
- A free-fly debug camera with WASD, vertical movement, boost, and right-mouse look controls.
- A fixed-step flight sandbox connected to live keyboard controls, with flat-ground taxi controls, rolling resistance, steering and lateral grip, lift-gated takeoff, landing contact, and interpolated bird transforms.
- Procedural two-wing flapping on the debug bird, driven by a deterministic 6 Hz wingbeat phase with render-time interpolation and root-pivot transforms.
- GLSL-to-SPIR-V shader compilation through glslangValidator.
- Swapchain recreation that rebuilds format-dependent graphics pipeline resources.
- Optional Vulkan validation in Debug builds when the Khronos validation layer and `VK_EXT_debug_utils` are installed.
- A pinned Jolt Physics dependency for future rigid-body and collision integration.
- Runtime CPU feature detection for SSE2, AVX, AVX2, FMA3, AVX-512F, and NEON.
- A dependency-free aerodynamic simulation module with lift, drag, gravity, average wingbeat thrust, a simple stall model, and pitch/roll/yaw control torques.
- A bounded fixed-step clock with a 120 Hz default, catch-up limits, dropped-time reporting, and render interpolation alpha.
- A flight-sandbox test suite covering input bounds, simulation advancement, render-rate independence, state interpolation, and interpolated wingbeat phase.
- A telemetry-driven flight-animation state controller that distinguishes idle, flap, glide, and stall, with hysteresis for ground-walk transitions (WALK enters above 0.18 m/s and exits below 0.10 m/s).
- Dedicated tests for animation-state priority, hysteresis, invalid inputs, and reset behavior.
- Live flight telemetry in the window title: airspeed, altitude, angle of attack, and stall state.
- In-scene Lift, Drag, Thrust, and Weight debug vectors, backed by per-frame GPU buffers and toggled with V.
- Pinned cgltf 1.15 and stb_image dependencies for glTF 2.0 parsing and PNG/JPEG texture decoding, plus a command-line asset inspector.
- A CPU runtime glTF scene-mesh importer that flattens triangle lists/strips/fans, applies node transforms, converts Y-up coordinates to the game Z-up world, generates missing normals, preserves per-primitive material ranges, and imports rig-node hierarchy, skin joints, inverse bind matrices, and four vertex influences.
- CPU glTF animation import and sampling for translation, rotation, and scale channels, including STEP, LINEAR, and CUBICSPLINE interpolation, shortest-path quaternion slerp, looping/clamped time, and hierarchy-composed local/world node poses.
- Vulkan GPU vertex skinning with four JOINTS_0/WEIGHTS_0 influences, per-primitive joint palettes in per-frame dynamic storage buffers, and animation blending without matrix-linear rotation artifacts.
- Semantic glTF animation clips are discovered by conventional names (idle, flap, glide, stall, takeoff, landing) and cross-faded over 0.2 seconds; flap playback stays phase-locked to the 6 Hz flight simulation, ground-walk cadence follows signed forward taxi speed (1 m/s reference, capped at ±3×, so reversing plays the gait backwards), and missing clips safely fall back to bind pose.
- A bounded two-bone sagittal-plane leg IK solver for hip, knee, and ankle pitch, including mirrored bend direction, ground-pitch alignment, reach clamping, and invalid-input rejection; it is wired into the bundled eleven-joint pigeon rig for procedural ground-walk hip, knee, and ankle poses.
- An original CC0 low-poly pigeon prototype is bundled at `assets/prototype_pigeon.gltf`: 2,020 vertices, 3,104 triangles, four material groups, five mesh primitives, eleven joints (including articulated knees and ankles), and seven semantic clips for flapping, idle, glide, stall, takeoff, landing, and ground movement.
- glTF metallic-roughness material factors, base-color factors, alpha masks, base-color PNG/JPEG maps, and metallic-roughness PNG/JPEG maps.
- Optional in-game static or skinned glTF loading through `birdgame --model path/to/bird.glb`, including Vulkan indexed rendering and four-influence vertex skinning.
- Model checks for mesh geometry, vertex attributes, materials, textures, skeletons, joints, and animation channels.
- Separate camera, debug-wing, debug-force, aerodynamic, fixed-step clock, flight-sandbox, and glTF asset test executables.

The current build is still an early prototype, not a complete game. Static glTF geometry can now be loaded into GPU buffers and rendered with base-color and metallic-roughness maps. The shader uses a compact direct-lighting approximation rather than a complete image-based PBR renderer. TRS animation clips are imported and sampled on the CPU and connected to a Vulkan vertex-skinning path. For skinned models, the runtime discovers semantic clips from names such as `idle_loop`, `flap_cycle`, `glide_loop`, `stall`, `ground_walk_loop`, `takeoff`, and `landing`. Matching clips cross-fade over 0.2 seconds. A flap clip represents one complete wingbeat cycle and is synchronized to the fixed-step simulation rather than wall-clock time; roles without a matching clip fall back to bind pose. The skinning code has not yet been verified on a real Vulkan GPU with validation layers. Normal, occlusion, and emissive maps, texture transforms, blended transparency, mipmap generation, and morph targets are not implemented. A wireframe bird placeholder is controllable through the aerodynamic flight sandbox, and the repository now includes a simple low-poly pigeon prototype with an eleven-joint skin with separate hip, knee, and ankle joints on both legs. It is an engineering prototype, not a finished detailed bird or feather rig. Wingbeat input drives the averaged thrust approximation, procedural wireframe wings, and the bundled or user-supplied skinned glTF model. The validation-layer integration is implemented for Debug builds. Static glTF mesh upload, metallic-roughness materials, and base-color/metallic-roughness PNG/JPEG texture paths are implemented in code but still need a real Vulkan GPU run with validation layers. The animation-state controller selects IDLE, WALK, FLAP, GLIDE, and STALL with hysteresis, while contact events trigger one-shot TAKEOFF and LANDING clips. The bundled model now contains seven named clips. `idle_loop`, `glide_loop`, `stall_loop`, and `ground_walk_loop` loop, while `takeoff` and `landing` play once and hold their final pose. The sandbox begins grounded. Up/Down taxi forward and reverse, Left/Right steer, Q/E lower or raise the nose, and Space drives the wingbeat. In the air, the arrows return to pitch and bank control and Q/E control yaw. Ground grip suppresses lateral sliding and keeps the body upright. The `ground_walk_loop` animates alternating left/right leg swings and keeps the body, head, and tail moving. WALK enters above 0.18 m/s and exits below 0.10 m/s to prevent flicker; reverse taxi plays the gait backwards. Ground walking now uses a procedural two-bone IK solve to drive each hip, knee, and ankle, with foot vertices weighted to the ankle joints. Terrain-aware foot placement remains future work. Space supplies wingbeat thrust; takeoff also requires the configured minimum airspeed, active wingbeat, a raised nose, and positive net vertical force. A successful launch consumes a re-arm latch: after landing, the player must release Space below the takeoff threshold for at least one grounded simulation step before another launch is possible. This prevents a held wingbeat from causing an immediate bounce that interrupts the landing animation. Ground contact emits takeoff/landing events that trigger the matching one-shot clips; the controller returns to regular flight or idle after each clip completes. The ground surface is currently an infinite flat plane, not terrain or a general collision system. The first detailed bird model and platform/GPU validation also remain unfinished.

See [ROADMAP.md](ROADMAP.md) for milestones and [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) for setup.

## Technology

| Area | Choice |
|---|---|
| Language | C++20 |
| Build | CMake 3.24+ |
| Window/input | SDL3 3.4.22 |
| Rendering API | Vulkan SDK / system Vulkan loader |
| Rigid-body physics | Jolt Physics 5.7.0 (integration pending) |
| Flight simulation | Custom scalar C++20 aerodynamic model + fixed-step accumulator |
| Model import | cgltf 1.15 (MIT), CPU TRS animation sampling, Vulkan GPU skinning |
| Image decoding | stb_image (MIT option) |
| CPU baseline | Portable scalar implementation |
| Optional CPU path | Planned runtime-dispatched AVX2/FMA3 kernels; not implemented yet |

Dependencies are fetched at configure time from their official upstream repositories and pinned to release tags. Their licenses and upstream links are documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

### CPU optimization policy

- The scalar implementation is the correctness reference for custom SIMD systems.
- CPU-specific code must be selected only after runtime feature detection.
- AVX2/FMA3 is optional and cannot become a minimum requirement for the game.
- AVX-512 is optional and disabled by default.
- Never compile the whole game for AVX2/AVX-512 if that would prevent it from running on supported baseline CPUs.

## Build requirements

- CMake 3.24 or newer.
- C++20 compiler: MSVC 2022+, GCC 12+, or Clang 16+.
- Vulkan SDK or development packages, including headers, loader, and the glslangValidator tool for the game executable.
- Git (CMake FetchContent downloads SDL3, Jolt, cgltf, and stb_image for the relevant game/tool targets).

Build instructions: [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md). Model contribution requirements: [docs/ASSET_PIPELINE.md](docs/ASSET_PIPELINE.md).

On Windows, install Visual Studio 2022 with the C++ workload, CMake, and Git, then run `run.bat` from the repository root. If the Vulkan SDK is missing, the launcher offers to install the official LunarG SDK through WinGet (`KhronosGroup.VulkanSDK`); this requires internet access, about 300 MB of download, roughly 1 GB of disk space, and administrator approval for the machine-wide install. The launcher then builds the game in Release mode into `build-win-msvc/` and starts it. It keeps the terminal open after exit so errors remain visible; set `BG3_NO_PAUSE=1` to disable the final pause. Extra command-line arguments are passed to the game.

A successful Linux Release run in [GitHub Actions](https://github.com/MAKAKAIglitch/Bird-Game-3/actions) also publishes a `bird-game-3-linux-x86_64` artifact containing the executable, compiled shaders, and the CC0 prototype pigeon. Artifacts are retained for seven days; see the development guide for download steps and runtime requirements.

## Open-source policy

- The game is free to download, build, modify, and redistribute under the applicable licenses.
- Anyone may fork the repository and maintain an independent version.
- Contributions are welcome through issues and pull requests.
- Project source code is licensed under MIT.
- Project documentation is licensed under CC BY 4.0.
- Art, models, textures, animations, and audio must have an explicit compatible license recorded alongside each asset.

See [LICENSE](LICENSE), [docs/LICENSE.md](docs/LICENSE.md), [docs/ASSET_POLICY.md](docs/ASSET_POLICY.md), and [CONTRIBUTING.md](CONTRIBUTING.md).

## Community

- Bug reports and feature proposals: GitHub Issues.
- Design and general discussion: GitHub Discussions (when enabled).
- Code and asset contributions: Pull Requests.

### Current contribution tasks

- [Add the first detailed, rigged pigeon model](https://github.com/MAKAKAIglitch/Bird-Game-3/issues/1)
- [Add a Vulkan debug pipeline, camera, and test geometry](https://github.com/MAKAKAIglitch/Bird-Game-3/issues/2)
- [Connect the fixed-step flight model to interactive controls](https://github.com/MAKAKAIglitch/Bird-Game-3/issues/3)

Please keep discussions constructive and follow the [Code of Conduct](CODE_OF_CONDUCT.md).

## Disclaimer

Bird Game 3 is an experimental community project. Features, engine choices, performance targets, and schedules may change as prototypes are tested. No third-party model, texture, sound, or source-code asset is assumed to be freely reusable merely because it is publicly downloadable.

