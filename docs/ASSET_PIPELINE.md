# Bird asset pipeline

## Supported interchange format

The initial asset pipeline uses **glTF 2.0**:

- Prefer .glb for sharing a self-contained model with embedded buffers and images.
- .gltf is also supported when its referenced files are stored beside the model or in subfolders.
- The model inspector parses mesh primitives, vertex attributes, materials, textures, image references, nodes, skins, joints, and animation channels. A first CPU runtime importer also flattens the active scene's triangle lists, strips, and fans, bakes node transforms, converts glTF Y-up coordinates to game Z-up, and generates normals when they are absent.
- The runtime importer preserves per-primitive material ranges and imports glTF metallic-roughness factors, base-color factors, double-sided state, and alpha masks. It decodes PNG/JPEG base-color and metallic-roughness images from local files, base64 data URIs, or embedded buffer views.
- The CPU runtime importer also preserves the complete glTF node hierarchy, skin joint-to-node mapping, inverse bind matrices, and four JOINTS_0/WEIGHTS_0 influences per vertex. JOINTS_0 accepts unsigned byte/short indices; WEIGHTS_0 accepts float or normalized unsigned byte/short data. Weights are checked and normalized during import. Each imported primitive records its skin and mesh-node indices.
- TRS animation channels are imported for translation, rotation, and scale. STEP, LINEAR, and CUBICSPLINE samplers are supported. The CPU sampler performs component-wise linear/Hermite interpolation, shortest-path quaternion slerp for LINEAR rotations, quaternion normalization, clip looping or endpoint clamping, and composes local and world node matrices.
- The Vulkan path uploads base-color images as sRGB and metallic-roughness images as linear UNORM textures, creates per-material descriptor sets, and draws each primitive with its selected material. The vertex pipeline reads JOINTS_0 as unsigned 16-bit indices and WEIGHTS_0 as four floats, then blends up to four matrices from a per-primitive joint palette. Each frame in flight has its own persistently mapped storage buffer; dynamic descriptor offsets select the palette for the primitive being drawn. Palette matrices are built from the animated joint world transforms, inverse bind matrices, and inverse of the mesh node's bind-pose world transform because that transform is baked into imported positions. Static vertices use zero weights and bypass skinning. The runtime discovers animation roles by clip name: `idle`/`idle_loop`, `flap`/`flap_cycle`, `glide`/`glide_loop`, `stall`, `ground_walk`/`ground_walk_loop`, `takeoff`, and `landing` (a role name may also appear as a suffix of a prefixed name such as `pigeon_glide_loop`). State changes cross-fade from the last rendered pose over 0.2 seconds. The flap clip must contain one complete wingbeat cycle and is mapped to the 6 Hz fixed-step simulation phase. `idle`, `glide`, and `stall` clips loop on elapsed time. `ground_walk` also loops, but its clock scales with signed forward ground speed: 1 m/s is the reference rate, reverse taxi plays the clip backwards, and playback is capped at ±3×. `takeoff` and `landing` are one-shot clips that hold their final pose. A missing role uses bind pose. The flight-state controller drives idle, flap, glide, and stall from telemetry and takes takeoff/landing from physical ground-contact events. It holds each one-shot role until the clip reports completion, then returns to the regular grounded/airborne state. This Vulkan skinning path is implemented in source but still requires runtime validation on real GPUs. The fragment shader is a compact direct-lighting approximation, not the complete glTF reference PBR model or image-based lighting.
- Only TEXCOORD_0 without KHR_texture_transform is supported for these texture slots. OPAQUE and MASK are supported; BLEND materials are rejected by the current pipeline. Normal, occlusion, emissive maps, non-zero emissive factors, and extended KHR_materials properties are explicitly rejected rather than silently ignored. Mipmap generation, Basis Universal, WebP, morph targets, animated morph weights, and JOINTS_1/WEIGHTS_1 remain unsupported. Semantic clip discovery, pose cross-fading, and the seven bundled pigeon flight/ground clips are implemented. Ground-contact event selection is connected; the underlying sandbox contact geometry is still a simple infinite flat plane. GPU skinning is limited to 256 joints per skin and 4096 mesh primitives per model; total palette storage is capped at 64 MiB per frame. GPU runtime validation is still pending. The CPU importer caps the rig at 65,536 nodes, 256 skins, and 256 joints per skin.
- The importer limits compressed images to 64 MiB each, total compressed textures to 256 MiB, total decoded RGBA8 images to 256 MiB, and dimensions to 8192 × 8192. It does not judge topology quality or prove that an asset is legally reusable.

The parser is cgltf 1.15 (MIT), and PNG/JPEG decoding uses stb_image pinned to an immutable upstream commit (MIT option); both are fetched by CMake. See [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md).

## Inspect a contribution

Build the tool:

    cmake -S . -B build-assets -DBG3_BUILD_GAME=OFF -DBG3_BUILD_JOLT=OFF -DBG3_BUILD_TOOLS=ON
    cmake --build build-assets --target bg3_asset_inspector --parallel 4

Inspect a model:

    ./build-assets/bg3_asset_inspector path/to/bird.glb

Load active-scene triangle geometry on the CPU and report its bounds:

    ./build-assets/bg3_asset_inspector --mesh path/to/bird.glb

On Windows, run build-assets/Release/bg3_asset_inspector.exe path/to/bird.glb.

A successful inspection reports geometry, material, image, skeleton, and animation counts. The `--mesh` mode decodes supported triangle geometry, imports PBR factors and referenced PNG/JPEG maps, bakes node transforms, and prints vertex/index counts, primitive/material/texture counts, rig-node/skin counts, animation clips, and Z-up bounds. It checks and preserves JOINTS_0/WEIGHTS_0 plus inverse bind matrices, and the CPU API can evaluate animation and build joint palettes. The inspector itself does not render; use `birdgame --model` to exercise the Vulkan skinning path (real GPU validation is pending). Warnings are informative; they are not an automatic rejection. The asset must still be opened in Blender or a model viewer and reviewed visually.

A synthetic animation fixture exercises LINEAR translation, STEP rotation, and CUBICSPLINE scale sampling: `tests/assets/animated_rig.gltf`. It is test data, not a production bird asset.

## Bundled prototype asset

`assets/prototype_pigeon.gltf` is an original, self-contained low-poly pigeon prototype under CC0 1.0. It has approximately 2,020 vertices, 3,104 triangles, four materials, five mesh primitives, and eleven joints (body, left wing, right wing, tail, head, and left/right hip, knee, and ankle joints). The model contains seven clips: `flap_cycle`, `idle_loop`, `glide_loop`, `stall_loop`, `takeoff`, `landing`, and `ground_walk_loop`. The flap clip contains one full wingbeat and is synchronized to the flight simulation's 6 Hz phase. Idle/glide/stall loop; takeoff/landing are one-shot. Runtime discovery uses clip names rather than animation-list order. See [PROTOTYPE_PIGEON_LICENSE.md](../assets/PROTOTYPE_PIGEON_LICENSE.md) for provenance and license terms.

Run it in the game with:

    birdgame --model assets/prototype_pigeon.gltf

The asset is a renderer/rigging prototype, not a final anatomical pigeon or feather-level model. It is included so contributors can test import, inverse-bind matrices, skinning, and animation without sourcing an external asset.

## Initial bird model requirements

For a player bird, aim for:

- One clear root node with a documented forward direction.
- A body mesh with clean normals and texture coordinates.
- Articulated left and right wings, tail, neck, and legs.
- A skin with inverse bind matrices and JOINTS_0 / WEIGHTS_0 where skeletal deformation is used.
- Name the one-cycle wingbeat clip `flap_cycle` (or `flap`); the runtime discovers it by semantic name and synchronizes it to the flight simulator's 6 Hz phase.
- Name `idle`, `glide`, and `stall` clips as seamless loops; these roles loop on elapsed time.
- Name `takeoff` and `landing` clips for one-shot playback. They hold their final pose and are triggered by flight-sandbox ground-contact events.
- Name a ground locomotion loop `ground_walk` or `ground_walk_loop`; the bundled clip swings the two skinned leg joints in opposite phases; each leg is a single rigid segment with attached toe geometry, without articulated knee or ankle chains.
- Separate material groups for body plumage, primary feathers, secondary feathers, beak, eyes, and feet where that improves shading or animation.
- A sensible origin near the body's centre of mass or another documented rig reference.
- Real-world scale or a documented scale factor.

These are quality targets, not requirements for every environment asset.

## Procedural leg IK and articulated feet

The bundled pigeon rig now contains eleven skin joints: the original seven plus left/right knee and ankle joints. The feet primitive has 144 vertices; 72 vertices per side are weighted to the corresponding ankle joint. Four inverse-bind matrices were added for the new joints, preserving the bind pose.

During the `ground_walk` semantic role, the animator runs the dependency-free two-bone sagittal solver for each leg, drives hip/knee/ankle rotations from the signed gait phase, rebuilds local and world rig transforms, and sends the resulting pose through the existing GPU skinning palette path. The gait uses a small forward stride and swing-phase foot clearance. This is a procedural flat-ground gait, not terrain-aware foot placement: foot locking, uneven-ground sampling, and full stance dynamics remain future work.

The solver is covered by `birdgame_leg_ik_tests`; the bundled asset test also checks the eleven-joint hierarchy, foot weights, bind-pose palettes, and runtime IK pose generation.
 
## Feather detail and performance

Use detail where it is visible:

- Primary and secondary flight feathers can be separate mesh elements or rigged feather cards.
- Coverts and small contour feathers can use layered geometry, instancing, or normal/roughness textures.
- Fine down should use material detail rather than thousands of independently simulated rigid bodies.
- Keep wing deformation in the rig/animation system first. Per-feather physical simulation is a later, profile-driven feature.
- Provide LODs for the bird body and feather groups before populating the world with many birds.

## Coordinate and rig conventions

The game simulation currently uses a right-handed world with +Z up and +X forward. glTF assets use the glTF 2.0 right-handed, Y-up convention. The runtime importer must apply one tested basis conversion consistently to positions, normals, tangents, joints, and animation transforms.

For the first player bird, the asset pipeline will standardize the bird's forward direction to the game-space +X axis after conversion. The artist must document any model-specific correction rather than silently rotating individual meshes.

## External resources and safety

The asset inspector never executes model content. It restricts external buffer and image URIs to local files inside the model's directory, resolves symlinks before accepting them, rejects remote URLs and path traversal, and applies conservative file-size limits. Embedded data is bounded by the model-file size limit.

External image URIs are percent-decoded, canonicalized, and restricted to the model directory; remote paths and directory traversal are rejected. Image signatures and MIME types are checked before PNG/JPEG decoding. External texture files are subject to the same directory restriction as glTF buffers.

## Licensing and provenance

A technically valid model is not automatically reusable. Every contribution must include:

- Original author or source.
- Exact download or source URL.
- License name and a copy/link to its terms.
- Attribution text, when required.
- Modifications made by the contributor.
- Proof that the license permits redistribution in this repository and in forks.

Do not submit ripped game assets or assets with unclear redistribution rights. See [ASSET_POLICY.md](ASSET_POLICY.md).
