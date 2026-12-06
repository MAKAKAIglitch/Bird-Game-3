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
- [x] Add optional Vulkan validation-layer support for Debug builds (platform runtime verification pending).
- [x] Add the initial debug grid, world axes, wireframe bird placeholder, and free-fly camera controls (platform build verification pending).
- [x] Add per-swapchain depth attachments and depth-tested rendering (platform build verification pending).
- [ ] Verify the complete debug scene, camera controls, depth buffer, and shader build on Windows and Linux.

**Acceptance:** the game opens a window, selects a suitable GPU, and renders a stable frame on Windows and Linux. Platform testing is still required.

## M2 — Flight sandbox
- [x] Add a dependency-free SI-unit aerodynamic force model.
- [x] Model relative airflow, lift, profile/induced drag, parasite drag, gravity, and average wingbeat thrust.
- [x] Add an initial angle-of-attack and post-stall response.
- [x] Add pitch, roll, and yaw control torques with angular damping.
- [x] Add deterministic tests for the force model and integration step.
- [x] Add a reusable fixed-step clock with a bounded catch-up budget and backlog reporting.
- [x] Connect the 120 Hz fixed-step clock to the application loop and keyboard flight controls.
- [x] Expose basic airspeed, altitude, angle-of-attack, and stall telemetry in the window title.
- [x] Add toggleable in-scene Lift, Drag, Thrust, and Weight debug vectors.
- [x] Add an optional flat ground plane, ground-roll resistance, lift-gated takeoff, and landing contact to the flight sandbox.
- [x] Add forward/reverse ground throttle, steering, nose-pitch control, lateral grip, and upright ground posture.
- [x] Emit takeoff/landing contact events and trigger the matching one-shot animation clips until completion.
- [x] Require a fresh wingbeat release after landing before another takeoff can occur.
- [x] Extract force-vector geometry into a Vulkan-independent helper and test directions, colors, scaling, and invalid input.
- [ ] Add a compact in-scene telemetry overlay with numeric force/airspeed readouts.
- [ ] Capture baseline CPU timings on documented hardware.
- [x] Connect flight state and interpolated transforms to the controllable wireframe bird placeholder (skeletal/feather articulation remains future work).
- [x] Add deterministic procedural flapping to the two wireframe wings, with root-pivot transforms and tests.

**Acceptance:** one bird can take off, glide, turn, stall, recover, and land in a repeatable test scene.

## M3 — Bird character pipeline
- [ ] Define a shared bird asset specification.
- [x] Evaluate and pin the MIT-licensed cgltf 1.15 glTF 2.0 parser.
- [x] Add a command-line glTF/GLB inspector for meshes, materials, vertex attributes, skins, joints, and animation channels.
- [x] Add a CPU runtime importer for active-scene triangle geometry, node transforms, and Y-up to Z-up conversion.
- [x] Add a Vulkan triangle pipeline and staged device-local vertex/index upload for optional static glTF meshes (GPU runtime verification pending).
- [x] Import metallic-roughness factors, base-color and metallic-roughness PNG/JPEG maps, preserve primitive material ranges, and bind per-material Vulkan descriptors (GPU runtime verification pending).
- [x] Import rig-node hierarchy, skin joint references, inverse bind matrices, and four JOINTS_0/WEIGHTS_0 influences on the CPU.
- [x] Import TRS animation clips and sample STEP, LINEAR, and CUBICSPLINE channels into local/world node poses, with looping and quaternion interpolation.
- [x] Add four-influence GPU vertex skinning with per-primitive dynamic storage-buffer palettes and connect sampled joint poses to the Vulkan renderer (platform/GPU runtime validation pending).
- [x] Phase-lock the first one-cycle wingbeat clip to the fixed-step flight simulation and blend TRS poses back to bind pose with a smoothed visual envelope.
- [x] Add telemetry-driven IDLE/FLAP/GLIDE/STALL state selection with hysteresis.
- [x] Discover semantic glTF clips by conventional names and cross-fade IDLE, FLAP, GLIDE, and STALL poses; missing clips fall back to bind pose.
- [x] Add idle, glide, and stall loop clips plus one-shot takeoff and landing clips to the bundled pigeon.
- [x] Connect takeoff and landing clip selection to physical ground-state events and return to normal flight/idle animations after the one-shot clips finish.
- [x] Add a looped `ground_walk_loop` pose clip with alternating left/right leg swings.
- [x] Extend the pigeon to a seven-joint skin with two leg bones, weighted foot geometry, and bind-pose matrices.
- [x] Add leg joints and a real alternating step gait.
- [x] Scale the ground-walk animation clock with taxi speed and cap the playback rate.
- [x] Add separate WALK enter/exit speed thresholds and reverse the gait clock for reverse taxi.
- [x] Add and test a portable two-bone leg IK solver with mirrored knee bend, foot-ground pitch alignment, and safe reach limits.
- [x] Add articulated knee/ankle chains, ankle-weighted foot geometry, and procedural two-bone IK during ground walking.
- [ ] Replace the flat-plane gait target with terrain-sampled foot contact and stance locking.
- [ ] Validate skinned rendering with Vulkan validation layers on Windows and Linux GPUs.
- [x] Define a shared initial bird asset specification and contribution checks.
- [x] Add an original CC0 low-poly pigeon prototype with four material groups, a seven-joint rig with skinned feet, and seven semantic flight/ground clips.
- [ ] Replace the prototype with a detailed pigeon model and refine its feather/wing geometry using the asset inspector.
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

Run Debug builds with Vulkan validation layers and verify the debug scene plus static glTF/PBR texture rendering on Windows and Linux. Next, validate GPU skinning on Windows and Linux, then validate ground contact, ground taxi controls, and all seven prototype clips visually on Vulkan, and refine the pigeon into a detailed model. Do not start large-world streaming until the flight sandbox and a first bird asset can be profiled together.
