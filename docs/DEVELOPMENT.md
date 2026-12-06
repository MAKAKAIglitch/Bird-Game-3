# Development setup

## Current state

The repository contains an early C++20 Vulkan renderer. It creates an SDL3 Vulkan window, selects a physical device, creates a logical device and swapchain, and draws a depth-tested debug scene containing a ground grid, world axes, and a wireframe bird placeholder. A separate indexed triangle pipeline can render static or skinned glTF scene meshes loaded with `birdgame --model path/to/bird.glb`; skinned models use four-influence Vulkan vertex skinning. Mesh vertex and index data are staged into device-local Vulkan buffers and synchronized for vertex-input reads. A free-fly camera supports WASD movement, R/F vertical movement, Shift boost, and right-mouse look. The camera follows the bird's translational movement. Shader sources are compiled to SPIR-V during the build, and swapchain recreation rebuilds both graphics pipelines.

The static mesh/PBR image path is implemented but has not yet been verified in a real Vulkan session. The manual GitHub Actions workflow builds and runs CTest, but does not launch a graphical Vulkan window.

A dependency-free aerodynamic model runs through a 120 Hz fixed-step `FlightSandbox` in the application loop. Keyboard controls drive wingbeat thrust and pitch/roll/yaw torques, and interpolated position/orientation are applied to the wireframe bird placeholder. The flight sandbox has its own tests for control bounds, simulation advancement, frame-rate independence, and interpolation. The renderer's pure debug-force geometry builder also has tests for all four force vectors and invalid values. The placeholder now has a procedural two-wing flap animation driven by a deterministic 6 Hz phase that is interpolated between fixed simulation steps. This is debug geometry with rigid wing sections, not a detailed skeletal/feather rig. The cgltf-based asset inspector can validate glTF/GLB structure and report meshes, materials, skinning, and animation data. The CPU importer supports triangle lists, strips, and fans, bakes node transforms, converts glTF Y-up coordinates to game Z-up, preserves per-primitive metallic-roughness materials, decodes PNG/JPEG base-color and metallic-roughness textures, and imports rig-node hierarchy, inverse bind matrices, four JOINTS_0/WEIGHTS_0 influences, and TRS animation clips. CPU animation sampling supports STEP, LINEAR, and CUBICSPLINE interpolation and produces local/world node matrices. The renderer includes a four-influence Vulkan vertex-skinning path. Skinned models loaded with `birdgame --model` use semantic animation clip names: `idle`, `flap`/`flap_cycle`, `glide`, `stall`, `ground_walk_loop`, `takeoff`, and `landing`. Matching clips cross-fade from the last rendered pose over 0.2 seconds; missing clips fall back to bind pose. The flap clip contains one complete wingbeat cycle and is phase-locked to the fixed-step flight simulator. Idle, glide, stall, and ground-walk clips loop on elapsed time; takeoff and landing play once and hold their final poses. Pose blending uses quaternion slerp. Per-frame storage buffers prevent palette writes from racing frames already submitted to the GPU. This path is implemented in source but has not yet been verified in a real Vulkan session with validation layers. The sandbox starts grounded on an infinite flat plane. Up/Down drive forward/reverse taxi movement, Left/Right steer on the ground, Q/E lower or raise the nose, and a lateral-grip approximation reduces sideways sliding. In the air, the arrows control pitch and bank and Q/E control yaw. Ground-roll resistance and a lift/speed gate determine when it can leave the surface; after landing, a fresh Space release and press is required to re-arm takeoff, preventing an immediate bounce while the landing clip plays. The contact transition triggers the one-shot takeoff or landing clip. The state controller returns to the regular flight/idle state after the clip reports completion. The `ground_walk_loop` uses procedural two-bone IK to drive the hip, knee, and ankle joints in alternating phases alongside body/head/tail motion, with its playback clock scaled by signed forward taxi speed (1 m/s reference, ±3× cap, reverse playback during reverse taxi). Ground WALK enters above 0.18 m/s and exits below 0.10 m/s. Leg articulation is now present, but contact targets are still estimated for a flat surface; terrain-sampled foot placement and stance locking remain unfinished. The bundled pigeon has an eleven-joint rig with separate left/right hip, knee, and ankle joints, and seven semantic clips: idle, flap, glide, stall, takeoff, landing, and ground walk. Normal/occlusion/emissive maps, texture transforms, mipmaps, blended transparency, and morph targets remain unfinished. The bundled pigeon is a low-poly engineering prototype rather than a detailed final bird; another licensed model can also be passed with `--model`. The window title displays airspeed, altitude, angle of attack, and stall state. Jolt Physics is fetched and linked as the future rigid-body/collision dependency; its runtime integration is pending.

## Requirements

- CMake 3.24 or newer.
- Git for FetchContent dependencies when building the game executable or asset tools.
- C++20 compiler:
  - Windows: Visual Studio 2022 (MSVC).
  - Linux: GCC 12+ or Clang 16+.
- Vulkan SDK or system Vulkan development packages, including headers and loader, for the game executable.
- GLSL shader compiler: glslangValidator. The LunarG Vulkan SDK includes glslangValidator.

## Vulkan validation layers

Debug builds enable the Khronos validation layer automatically when both `VK_LAYER_KHRONOS_validation` and `VK_EXT_debug_utils` are available through the installed Vulkan loader. Warnings and errors are written to the terminal. If the layer or extension is missing, the game prints a warning and continues without validation.

The validation layer is supplied by the Vulkan SDK or a distribution package; it is not downloaded or bundled by this repository. A Debug build can be configured explicitly:

    cmake -S . -B build-debug -G Ninja \
      -DCMAKE_BUILD_TYPE=Debug \
      -DBG3_ENABLE_VULKAN_VALIDATION=ON
    cmake --build build-debug --parallel 4
    ctest --test-dir build-debug --output-on-failure

Set `-DBG3_ENABLE_VULKAN_VALIDATION=OFF` to disable the feature at compile time. Release builds do not enable the validation layer. GitHub Actions runs the complete Linux game build and test suite in Debug and Release configurations, plus a Windows MSVC job for the platform-independent simulation and renderer tests. CI does not launch a graphical Vulkan session or build the Windows Vulkan executable.

### Download the Linux build

After a successful Linux Release job, open the repository's [Actions page](https://github.com/MAKAKAIglitch/Bird-Game-3/actions), select the successful **Build and test** run, and download the **bird-game-3-linux-x86_64** artifact from its Artifacts section. The artifact is a `.tar.gz` package containing `birdgame`, compiled SPIR-V shaders, the CC0 prototype pigeon, and license notices. Extract it and run `./birdgame` or `./birdgame --model assets/prototype_pigeon.gltf` from the extracted directory.

The archive is not a self-contained Linux image: the target system still needs a Vulkan loader, a suitable GPU driver, and the normal desktop runtime libraries. The Vulkan SDK is needed to compile the project, not to run this package. Artifacts expire after seven days.
 GitHub Actions runs the complete Linux game build and test suite in Debug and Release configurations, plus a Windows MSVC job for the platform-independent simulation and renderer tests. CI does not launch a graphical Vulkan session or build the Windows Vulkan executable.

## Build and test only the simulation module

This configuration does not fetch SDL3, Jolt, or cgltf and does not require the Vulkan SDK. It is useful for contributors working on simulation math and tests.

    cmake -S . -B build-simulation -G Ninja \
      -DBG3_BUILD_GAME=OFF \
      -DBG3_BUILD_JOLT=OFF \
      -DBG3_BUILD_TOOLS=OFF \
      -DBG3_BUILD_TESTS=ON \
      -DCMAKE_BUILD_TYPE=Release
    cmake --build build-simulation --parallel 4
    ctest --test-dir build-simulation --output-on-failure


## Build the glTF asset inspector

The asset inspector is independent of SDL3, Vulkan, and Jolt. It fetches the pinned cgltf 1.15 single-header parser from its official GitHub repository.

Configure and build:

    cmake -S . -B build-assets -G Ninja \
      -DBG3_BUILD_GAME=OFF \
      -DBG3_BUILD_JOLT=OFF \
      -DBG3_BUILD_TOOLS=ON \
      -DBG3_BUILD_TESTS=ON
    cmake --build build-assets --parallel 4
    ctest --test-dir build-assets --output-on-failure

Inspect a model:

    ./build-assets/bg3_asset_inspector path/to/bird.glb

The inspector's default mode validates glTF structure and inventories model features. Its `--mesh` mode decodes supported PNG/JPEG PBR textures, imports CPU skin metadata, vertex influences, and TRS animation clips, and reports mesh/material/texture/rig/animation counts and bounds. It does not render the animated pose. Try `bg3_asset_inspector --mesh tests/assets/animated_rig.gltf` to inspect the synthetic interpolation fixture. The public CPU APIs `sample_gltf_animation`, `GltfFlightAnimator`, and `build_gltf_skinning_palette` evaluate semantic animation poses, cross-fades, and joint matrices. Use `birdgame --model tests/assets/animated_rig.gltf` to exercise the Vulkan skinning path; actual GPU validation remains pending. See [ASSET_PIPELINE.md](ASSET_PIPELINE.md) for supported formats and limitations.

## Linux (Fedora)

Install the build tools and Vulkan development files:

    sudo dnf install git cmake gcc-c++ ninja-build \
      vulkan-headers vulkan-loader-devel glslang \
      libX11-devel libXext-devel libXrandr-devel libXcursor-devel \
      libXi-devel libXfixes-devel libXScrnSaver-devel \
      wayland-devel wayland-protocols-devel libxkbcommon-devel \
      libdrm-devel mesa-libEGL-devel mesa-libGL-devel \
      alsa-lib-devel pulseaudio-libs-devel libdecor-devel

If your distribution does not provide the Vulkan development package names above, install the official LunarG Vulkan SDK for your distribution.

Configure and build:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build --parallel 4
    ctest --test-dir build --output-on-failure

Run the Vulkan debug scene:

    ./build/birdgame

Run with the repository's embedded material test triangle:

    ./build/birdgame --model tests/assets/material_triangle.gltf

Run the original rigged low-poly pigeon prototype (eleven joints, including articulated knee and ankle chains, and seven semantic flight/ground clips):

    ./build/birdgame --model assets/prototype_pigeon.gltf

Run with another static or skinned glTF/GLB mesh:

    ./build/birdgame --model path/to/bird.glb

It should open a window, print the selected Vulkan GPU, and render the debug grid, world axes, and a controllable wireframe bird placeholder. With `--model`, the imported mesh is drawn in place of the wireframe bird; skinned models discover semantic clips by name, cross-fade state changes, and synchronize the `flap_cycle` clip to the flight simulator. Flight controls: on the ground use Up/Down to taxi, Left/Right to steer, Q/E to lower or raise the nose, and Space for wingbeat thrust; in the air use Up/Down for pitch, Left/Right for bank, and Q/E for yaw. Camera controls: WASD to move, R/F vertically, Shift to boost, and hold the right mouse button to look around. Escape releases mouse-look. Press V to toggle in-scene Lift, Drag, Thrust, and Weight vectors. Resize the window to exercise swapchain recreation; close the window to exit.

## Windows

Install Visual Studio 2022 with the Desktop development with C++ workload, CMake, and Git. The `run.bat` launcher checks for an existing LunarG Vulkan SDK. If `glslangValidator` is missing and WinGet is available, it asks before installing the official `KhronosGroup.VulkanSDK` package. The install is machine-wide, can require administrator approval, downloads about 300 MB, and needs roughly 1 GB of free disk space. Without WinGet, install the SDK manually from [LunarG](https://vulkan.lunarg.com/sdk/home). The launcher refreshes the SDK environment path after installation before configuring CMake.

### Quick launch

From the repository root, double-click `run.bat` or execute it in Command Prompt:

    run.bat

The launcher configures a Release x64 build with the Visual Studio 2022 generator in the dedicated `build-win-msvc/` directory, builds only the `birdgame` target, and starts the game. It pauses before closing so configuration, compiler, or game-exit errors remain visible. Set `BG3_NO_PAUSE=1` in the environment to disable the final pause when launching from an existing terminal. It forwards any command-line arguments to the executable, for example:

    run.bat --model assets/prototype_pigeon.gltf

The launcher defaults `BG3_BUILD_JOLT` to `OFF` because Jolt is currently a future integration dependency and is not required by the active game runtime. To include it in the build, set `BG3_BUILD_JOLT_OVERRIDE=ON` before launching. The build is incremental; later launches reuse the existing build directory.


Open a Developer PowerShell in the repository root:

    cmake -S . -B build -A x64
    cmake --build build --config Release --parallel 4
    ctest --test-dir build -C Release --output-on-failure

Run:

    .\build\Release\birdgame.exe

The Vulkan SDK installer normally configures the VULKAN_SDK environment variable. If CMake cannot find Vulkan, verify that the SDK is installed and that the current terminal sees that variable.

## Useful options

Disable Jolt fetching temporarily (for a quick SDL/Vulkan bootstrap build):

    cmake -S . -B build -DBG3_BUILD_JOLT=OFF

Build Jolt specifically for AVX2/FMA-capable CPUs:

    cmake -S . -B build-avx2 -DBG3_JOLT_AVX2=ON

The AVX2 option is OFF by default. It changes the Jolt build target and must only be enabled when building for machines that support those CPU instructions. It is not a runtime-dispatched universal binary. AVX-512 remains disabled.

Print detected CPU SIMD capabilities without opening a window:

    ./build/birdgame --cpu-info

Run the lightweight self-test without opening a window:

    ./build/birdgame --self-test

On Windows, use the corresponding executable path under the selected build configuration for both commands.

## Dependencies

CMake FetchContent downloads pinned releases from official upstream repositories:

- SDL 3.4.22 — window/input and Vulkan surface integration.
- Jolt Physics 5.7.0 — rigid-body physics and collision detection.
- cgltf 1.15 — glTF/GLB parsing for the runtime mesh importer and asset inspector.
- stb_image — PNG/JPEG decoding for base-color and metallic-roughness textures.

Vulkan headers and loader come from the system Vulkan SDK / development packages.

See [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) for upstream links and license details.

## Troubleshooting

- **`glslangValidator` not found:** run `run.bat` again and accept the official LunarG Vulkan SDK install prompt, or install the SDK manually from [LunarG](https://vulkan.lunarg.com/sdk/home). Open a new terminal after a manual install so the `VULKAN_SDK` environment variable is refreshed.
- **Vulkan package not found:** install the Vulkan SDK/development package and rerun CMake from a fresh build directory.
- **No Vulkan physical device:** update/install the GPU vendor driver and verify that the Vulkan loader can see the driver.
- **Window creation fails:** check SDL's error printed to the terminal and confirm the desktop session supports Vulkan.
- **Dependency download fails:** check Git connectivity and retry CMake configuration. Dependencies are not vendored into the repository.
