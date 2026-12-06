# Architecture

## Engine decision

Bird Game 3 uses a **custom C++20 runtime with Vulkan**, built on top of mature open-source libraries. The project will own its game architecture, flight simulation, rendering integration, world streaming, and tools.

This is a deliberate trade-off: it gives the community full control and keeps the project independent of a large engine's internal architecture, but it means the project must build its own renderer, asset pipeline, editor tools, and streaming systems over time.

We will reuse existing libraries instead of rewriting mature low-level systems without a clear reason.

## Evaluated directions

| Candidate | Advantages | Trade-offs | Decision |
|---|---|---|---|
| O3DE | Full C++ engine, editor, renderer, streaming and tools; Apache 2.0-based open-source project | Large source/build footprint and engine-specific architecture; additional third-party license notices | Not selected for the initial runtime |
| Unreal Engine 5 | Extensive ready-made game systems, editor, C++, Vulkan RHI | Epic's proprietary engine license and royalty terms do not match the project's goal of a fully permissive, independently forkable codebase | Not selected |
| Custom SDL3 + Vulkan runtime | Direct control, small modular foundation, permissive dependency licenses, independent forks | Renderer, asset pipeline, world tools and streaming must be built by this project | **Selected** |

The choice can be revisited through a public design discussion if a concrete technical reason emerges.

## Initial dependency set

Dependencies are pinned in CMake and listed in [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

- **SDL3 3.4.22:** window creation, input, and platform-specific Vulkan surface integration. zlib license.
- **Vulkan SDK / loader:** graphics API headers, loader, and development tools. See the upstream Khronos/LunarG notices.
- **Jolt Physics 5.7.0:** intended for rigid-body simulation and collision detection. MIT license. Integration is pending.

The custom aerodynamic model is separate from Jolt. Jolt will handle rigid-body collisions and physical interactions; it does not replace the force-based bird flight model.

## System boundaries

These are logical boundaries; the source tree may evolve as implementation progresses.

- **Platform:** windowing, input, filesystem, timing, threads.
- **Renderer:** Vulkan instance/device, swapchain, render graph, materials, lighting, GPU resource lifetime.
- **World:** terrain, streaming, spatial index, environment, weather.
- **Bird:** species configuration, skeleton, animation, locomotion, flight controller.
- **Aerodynamics:** lift, drag, thrust, stall, wind, turbulence.
- **Physics:** Jolt integration, contacts, constraints, collision queries.
- **AI:** navigation, flocking, perception, behavior.
- **Combat:** attack windows, contact events, damage, recovery.
- **Audio:** spatial sound, bird calls, environment.
- **Assets:** glTF/GLB parsing, mesh and skeleton inventory, material/texture references, runtime import, GPU upload.
- **Tools:** asset validation, import, profiling, debugging.
- **Networking:** future multiplayer synchronization; not part of the first prototype.

## Flight simulation

The first dependency-free force model is implemented in the simulation module under src/simulation. It uses SI units and currently calculates:

- Gravity from mass and the environment gravity vector.
- Air-relative velocity from bird velocity minus wind velocity.
- Dynamic pressure, lift, profile drag, induced drag, and body parasite drag.
- Average wingbeat thrust along the bird's forward axis.
- Angle of attack and a simple post-stall lift falloff.
- Pitch, roll, and yaw control torques with angular damping.
- Semi-implicit Euler integration for a caller-supplied fixed timestep.

A reusable fixed-step accumulator lives under `src/simulation/fixed_step_clock.*`. It defaults to 120 Hz, limits the number of catch-up updates per frame, reports discarded backlog, and provides an interpolation alpha. `FlightSandbox` connects it to per-frame keyboard controls, stores previous/current flight states, and supplies interpolated state to the renderer.

The module is a tunable gameplay approximation, not CFD and not yet a biologically calibrated pigeon model. The first sandbox uses averaged wingbeat thrust, while a separate deterministic phase drives a procedural rigid-section wing animation on the debug placeholder. It is not yet a deforming feather/skeletal rig and has not been tuned against recorded pigeon flight data. The default species-like parameters are placeholders for prototyping. Wing-stroke kinematics, dynamic stall, feather deformation, and unsteady airflow remain future work. See [FLIGHT_MODEL.md](FLIGHT_MODEL.md).

The simulation library has no SDL, Vulkan, or Jolt dependency. Its aerodynamic, fixed-step clock, and flight-sandbox tests can be configured independently so contributors can work on the flight model without installing graphics SDKs.

## Asset pipeline

The initial model interchange format is glTF 2.0 / GLB. The command-line inspector uses cgltf 1.15 (MIT) to parse documents and validate referenced buffers. It reports mesh, primitive, vertex-attribute, material, texture, image, skin, joint, and animation-channel counts. The CPU runtime importer loads the active scene, bakes node transforms, flattens triangle lists/strips/fans, generates missing normals, converts glTF Y-up coordinates into game Z-up, preserves per-primitive material ranges, and decodes metallic-roughness factors plus PNG/JPEG base-color and metallic-roughness images. It also preserves rig-node hierarchy, joint-to-node mappings, inverse bind matrices, and four JOINTS_0/WEIGHTS_0 influences per vertex. TRS animation clips are imported and sampled on the CPU with STEP, LINEAR, and CUBICSPLINE interpolation; the sampler emits local and hierarchy-composed world matrices. The Vulkan renderer uploads vertex/index buffers through staging buffers into device-local memory, uploads sRGB and linear texture images with explicit layout transitions, and draws each primitive with its material descriptor set. A separate set-1 dynamic storage-buffer descriptor supplies each primitive's 4-influence joint palette. Each in-flight frame owns a separate mapped palette buffer updated only after its fence has completed. The runtime discovers semantic glTF clips by conventional names (idle, flap, glide, stall, ground walk, takeoff, and landing) and cross-fades from the last rendered pose over 0.2 seconds. Flap playback is phase-locked to the fixed-step flight simulation; idle, glide, and stall loops advance on elapsed time, ground-walk playback scales with signed forward ground speed (1 m/s reference, capped at ±3×, with reverse playback during reverse taxi), while takeoff and landing play once and hold their final pose. Missing roles fall back to bind pose. CPU TRS blending uses quaternion slerp and linear translation/scale interpolation, never matrix-linear rotation blending, and the flap pose is additionally weighted by the smoothed wingbeat envelope. The resulting pose is converted to joint palettes relative to the mesh node's baked bind-pose transform before drawing. A transfer-to-vertex-input barrier and transfer-to-fragment-shader image barriers make the uploaded resources visible to their respective pipeline stages. External buffer and image URIs are restricted to the model directory; remote paths and directory traversal are rejected. The flight-animation controller now selects idle, flap, glide, and stall states from telemetry with hysteresis; the bundled model now supplies seven clips, including ground walk; takeoff and landing are one-shot roles, and ground-contact events trigger those one-shot states. The FlightSandbox enables an infinite flat ground plane by default with taxi throttle, steering, bounded nose pitch, lateral grip, rolling resistance, and lift/speed-gated takeoff; the seven-joint pigeon includes skinned left/right leg geometry, and the ground-walk clip swings the legs in alternating phases; articulated knees/ankles and terrain-aware foot placement remain unfinished. Full image-based lighting, normal/occlusion/emissive maps, texture transforms, mipmap generation, blended transparency, and morph targets also remain unfinished. The new GPU skinning path still needs real Windows/Linux Vulkan validation. See [ASSET_PIPELINE.md](ASSET_PIPELINE.md).

## CPU and SIMD strategy

- Portable scalar implementation is the correctness reference for custom aerodynamic calculations.
- Optimized implementations are selected at runtime after CPU feature detection.
- AVX2/FMA3 is an optional optimization path, not a minimum requirement.
- AVX-512 is optional and disabled by default.
- Jolt's optional AVX2 build setting is a build-time target choice, not runtime dispatch. Keep it OFF for general-purpose builds.
- SIMD code must be tested against the scalar reference within defined tolerances.
- Avoid compiling the whole executable for the newest instruction set; isolate optimized code paths.
- Profile before optimizing. Memory layout, batching, and job scheduling may matter more than instruction width.

## Performance principles

- Fixed-step simulation with render interpolation.
- Multi-thread independent bird updates where safe.
- Reduced simulation frequency and fidelity for distant wildlife.
- Spatial partitioning for nearby interactions.
- LOD for meshes, feathers, animation, and AI.
- Explicit CPU/GPU budgets and repeatable benchmarks.

## Current implementation

The current renderer:
1. Initializes SDL3 video and creates a Vulkan-capable window.
2. Retrieves the Vulkan instance extensions required by SDL3.
3. Creates a Vulkan instance and presentation surface.
4. Selects a physical GPU with a graphics queue that supports presentation and VK_KHR_swapchain.
5. Creates a logical device and queue.
6. Creates a swapchain, image views, render pass, framebuffers, command buffers, semaphores, and fences.
7. Records a clear-color render pass, draws the grid and debug geometry with the line pipeline, and optionally binds the static-mesh pipeline and index buffer to draw an imported glTF model.
8. Recreates swapchain-dependent resources after the window size changes.
The renderer now has a line-list pipeline and an indexed triangle pipeline, GLSL-to-SPIR-V build steps, a host-visible debug vertex buffer, a grid and axes, a wireframe bird placeholder, and an optional static glTF mesh path with device-local vertex/index buffers, decoded sRGB/linear texture images, and per-material descriptor sets. A separate free-fly camera supplies a Vulkan-compatible view-projection matrix and SDL3 keyboard/mouse controls. The flight sandbox now feeds position and Euler orientation into a model transform, and the camera follows the bird's translation. The debug bird's left and right wing ranges use independent root-pivot transforms driven by the fixed-step wingbeat phase, with the fractional clock remainder used to smooth rendering above 120 FPS. Aerodynamic force vectors are written into separate per-frame host-visible vertex buffers only after the corresponding frame fence has completed, then drawn in world space with the debug line pipeline. This is debug geometry rather than a production mesh. The debug pipeline uses per-swapchain depth attachments and depth testing. The indexed mesh pipeline reads four joint indices and weights per vertex, uses per-primitive dynamic storage-buffer palettes, and discovers semantic clips by name, phase-locks the flap clip to the fixed-step flight wingbeat phase, and cross-fades changing poses over 0.2 seconds using quaternion slerp and a smoothed flap envelope. Debug builds can enable `VK_LAYER_KHRONOS_validation` when the layer and `VK_EXT_debug_utils` are installed; warnings and errors are sent to a callback, while Release builds omit the layer. Real Windows/Linux GPU validation of static mesh, PBR textures, and skeletal skinning is still pending. A telemetry-driven IDLE/FLAP/GLIDE/STALL selector now feeds the model animation path, the bundled pigeon now has seven semantic clips, including a ground-walk loop; terrain-aware ground contact, full image-based lighting, additional material maps, and morph targets remain unfinished. A platform module also detects CPU SIMD features, including OS-managed AVX/AVX-512 state, without executing unsupported instructions.

## Next technical milestones

1. Verify Debug validation output and the complete renderer on Windows and Linux GPUs.
2. Verify static glTF mesh, PBR material, and texture upload with Vulkan validation on Windows and Linux.
3. Add a numeric in-scene flight telemetry overlay and calibrate force-vector scale and flight response against reference data.
4. Validate CPU-sampled TRS poses and GPU vertex skinning on Windows/Linux, then import a detailed bird rig and replace rigid-section debug wing motion with skeletal/feather articulation.
5. Extend glTF materials with normal, occlusion, and emissive maps plus mipmap generation.
6. Import the first detailed pigeon and implement skeletal wing, tail, neck, and leg animation.
