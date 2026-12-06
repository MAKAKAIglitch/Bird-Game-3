# Development setup

## Current state

The repository currently contains a small dependency-free C++20 bootstrap. It verifies that the compiler and CMake setup work; it is not a game build and does not render a window yet.

## Requirements

- CMake 3.24 or newer.
- A C++20 compiler:
  - MSVC 2022 or newer.
  - GCC 11 or newer.
  - Clang 14 or newer.

## Build

From the repository root:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build --output-on-failure
```

On multi-configuration generators such as Visual Studio, use:

```sh
ctest --test-dir build -C Release --output-on-failure
```

Run the bootstrap:

```sh
./build/birdgame --version
```

On Windows, the executable is normally `build/Release/birdgame.exe` with Visual Studio generators, or `build/birdgame.exe` with single-configuration generators.

## Dependencies

No third-party runtime dependencies are currently required. Vulkan, physics, windowing, and asset libraries will be added only after the engine strategy is selected and their upstream health, license, and integration cost have been checked.
