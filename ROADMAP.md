# Roadmap

The roadmap is a direction, not a promise of release dates. Milestones are completed only when their acceptance criteria are met.

## M0 — Project foundation
- [x] Create the public repository and document the project goals.
- [x] Establish the source-code and asset licensing policy.
- [x] Select a custom C++20 + Vulkan runtime architecture.
- [x] Add a CMake project and a lightweight self-test.
- [x] Pin SDL3 and Jolt Physics dependencies and document their licenses.
- [x] Add runtime CPU feature detection for SSE2, AVX, AVX2, FMA3, AVX-512F, and NEON.
- [x] Add a manually triggered Linux build workflow (not run automatically on every push).
- [ ] Add a reproducible build check on Windows and Linux.

## M1 — Vulkan renderer bootstrap
- [x] Create an SDL3 Vulkan window.
- [x] Create a Vulkan instance and presentation surface.
- [x] Enumerate GPUs and select a graphics/presentation queue.
- [x] Create a logical Vulkan device and swapchain.
- [x] Render the first clear-color frame.
- [x] Add swapchain recreation on window resize.
- [ ] Add Vulkan validation-layer support for Debug builds.
- [ ] Add a basic camera and debug geometry.

**Acceptance:** the game opens a window, selects a suitable GPU, and renders a stable frame on Windows and Linux. Platform testing is still required.

## M2 — Flight sandbox
- [ ] Add a fixed-step simulation clock.
- [ ] Implement force-based flight for one test bird.
- [ ] Model lift, drag, gravity, thrust, and stall behavior.
- [ ] Add pitch, roll, and yaw control.
- [ ] Add debug visualization of aerodynamic forces.
- [ ] Add deterministic tests for core aerodynamic calculations.
- [ ] Capture baseline CPU/GPU timings on documented hardware.

**Acceptance:** one bird can take off, glide, turn, stall, recover, and land in a repeatable test scene.

## M3 — Bird character pipeline
- [ ] Define a shared bird asset specification.
- [ ] Import a detailed pigeon model with materials and skeleton.
- [ ] Add wing, tail, neck, and leg animation.
- [ ] Add LODs and a performance budget for feathers.
- [ ] Document asset provenance and license for every imported file.

## M4 — Physical interactions and combat
- [ ] Integrate Jolt collision queries and rigid-body interactions.
- [ ] Prototype contact-based aerial attacks and defensive maneuvers.
- [ ] Add damage states that affect flight behavior.
- [ ] Add recovery, forced landing, and ground movement.

## M5 — AI and flocks
- [ ] Basic bird navigation and obstacle avoidance.
- [ ] Flocking behavior with bounded CPU cost.
- [ ] Species-specific behavior profiles.
- [ ] Wildlife activity and simple ecosystem interactions.

## M6 — Open world
- [ ] World streaming and spatial partitioning.
- [ ] First small outdoor biome.
- [ ] Terrain, vegetation, water, weather, and wind.
- [ ] LOD/HLOD and streaming performance tests.
- [ ] Save/load of player and world state.

## M7 — Multiplayer research
- [ ] Define authoritative simulation boundaries.
- [ ] Prototype synchronization of player flight.
- [ ] Measure bandwidth and latency behavior.
- [ ] Document anti-cheat and server-hosting requirements.

## Current priority

**Finish M1 before expanding the world.** The first clear-color frame is in place. Next: validation layers, debug geometry, camera controls, and an outdoor test scene. The code has not yet been compiled and tested on Windows/Linux in this development session.
