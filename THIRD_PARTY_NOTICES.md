# Third-party notices

Bird Game 3 fetches the following dependencies at CMake configure time. Versions are pinned to release tags or immutable commit IDs rather than tracking moving branches.

| Dependency | Pinned version | Upstream | License | Purpose |
|---|---|---|---|---|
| SDL | 3.4.22 (release-3.4.22) | https://github.com/libsdl-org/SDL | zlib | Window creation, input, Vulkan surface integration |
| cgltf | 1.15 (v1.15) | https://github.com/jkuhlmann/cgltf | MIT | glTF 2.0 / GLB parsing for model inspection and import |
| stb | commit `6b5799bae8a1fe3792691ef4b72ae26434c3e799` | https://github.com/nothings/stb | Public domain or MIT (choose MIT) | PNG/JPEG decoding for glTF base-color and metallic-roughness images |
| Jolt Physics | 5.7.0 (v5.7.0) | https://github.com/jrouwe/JoltPhysics | MIT | Rigid-body physics and collision detection |
| Vulkan headers/loader | System Vulkan SDK or distribution packages | https://github.com/KhronosGroup/Vulkan-Headers and https://github.com/KhronosGroup/Vulkan-Loader | Apache 2.0 (Khronos Vulkan components; see upstream notices) | Graphics API headers and loader |

## Verification notes

Dependency metadata was checked against the official upstream repositories and release pages on 2026-12-06. Popularity figures change frequently and are intentionally not copied into this permanent file.

- SDL upstream repository: https://github.com/libsdl-org/SDL
- SDL 3.4.22 release: https://github.com/libsdl-org/SDL/releases/tag/release-3.4.22
- cgltf upstream repository: https://github.com/jkuhlmann/cgltf
- stb upstream repository: https://github.com/nothings/stb
- stb pinned commit: https://github.com/nothings/stb/commit/6b5799bae8a1fe3792691ef4b72ae26434c3e799
- cgltf 1.15 release: https://github.com/jkuhlmann/cgltf/releases/tag/v1.15
- Jolt upstream repository: https://github.com/jrouwe/JoltPhysics
- Jolt 5.7.0 release: https://github.com/jrouwe/JoltPhysics/releases/tag/v5.7.0
- Vulkan Registry: https://registry.khronos.org/vulkan/

## License handling

The licenses above describe the upstream projects. Their license texts and any required notices remain with the corresponding dependency sources fetched into the local build tree. Do not copy third-party source files into the Bird Game 3 repository without also preserving their required notices.

Before adding any dependency or asset:
1. Confirm the canonical upstream repository.
2. Pin a stable release or immutable commit.
3. Check maintenance activity, open security advisories, and release notes.
4. Read the actual license and any additional contributor terms.
5. Record the dependency and purpose here.

This file is a project dependency record, not legal advice.


## Build-time tools

The game build requires the Khronos `glslangValidator` executable to compile project GLSL files into SPIR-V. It is installed from the system package manager or the LunarG Vulkan SDK; Bird Game 3 does not bundle or redistribute the compiler.

- Upstream: https://github.com/KhronosGroup/glslang
- Repository status checked: public, not archived; approximately 3.6k GitHub stars and 1k forks at review time.
- License: the upstream `LICENSE.txt` contains multiple component notices, including BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0, GPL-3 with the Bison exception, and additional preprocessor notices. Check the exact package/SDK notices used on your system.
- The compiler version is supplied by the system package or SDK and is not pinned by this project.

## Optional Vulkan validation layer

Debug builds can use `VK_LAYER_KHRONOS_validation` through the installed Vulkan loader. The layer is not fetched, linked, or redistributed by Bird Game 3; it must be provided by the system Vulkan SDK or distribution package.

- Upstream: https://github.com/KhronosGroup/Vulkan-ValidationLayers
- License: Khronos Apache-style open-source license with component notices; consult the upstream `LICENSE.txt` and the exact installed SDK/package notices.
- The application enables the layer only in Debug builds when the layer and `VK_EXT_debug_utils` are both available. Missing support produces a warning and does not prevent normal startup.
