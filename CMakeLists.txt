cmake_minimum_required(VERSION 3.24)

project(BirdGame3
    VERSION 0.1.0
    DESCRIPTION "Open-source open-world bird flight and combat game"
    LANGUAGES CXX
)

include(FetchContent)

option(BG3_BUILD_TESTS "Build lightweight project self-tests" ON)
option(BG3_BUILD_JOLT "Fetch and link Jolt Physics" ON)
option(BG3_JOLT_AVX2 "Build Jolt specifically for AVX2/FMA-capable CPUs" OFF)

# SDL3: window creation, input, and Vulkan surface integration.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_VULKAN ON CACHE BOOL "" FORCE)

FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(SDL3)

# Vulkan is supplied by the system Vulkan SDK / loader packages.
find_package(Vulkan REQUIRED)

if(BG3_BUILD_JOLT)
    # Jolt is pinned to a stable release. Keep its default build portable;
    # AVX2/FMA is an opt-in build choice, not a runtime CPU requirement.
    set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
    set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
    set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
    set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
    set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
    set(JPH_USE_DX12 OFF CACHE BOOL "" FORCE)
    set(JPH_USE_VK OFF CACHE BOOL "" FORCE)
    set(JPH_USE_MTL OFF CACHE BOOL "" FORCE)
    set(JPH_USE_WGPU OFF CACHE BOOL "" FORCE)
    set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(USE_SSE4_1 ${BG3_JOLT_AVX2} CACHE BOOL "" FORCE)
    set(USE_SSE4_2 ${BG3_JOLT_AVX2} CACHE BOOL "" FORCE)
    set(USE_AVX ${BG3_JOLT_AVX2} CACHE BOOL "" FORCE)
    set(USE_AVX2 ${BG3_JOLT_AVX2} CACHE BOOL "" FORCE)
    set(USE_FMADD ${BG3_JOLT_AVX2} CACHE BOOL "" FORCE)
    set(USE_AVX512 OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        JoltPhysics
        GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
        GIT_TAG v5.7.0
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR Build
    )
    FetchContent_MakeAvailable(JoltPhysics)
endif()

add_executable(birdgame
    src/main.cpp
    src/platform/cpu_features.cpp
    src/renderer/vulkan_renderer.cpp
)

target_compile_features(birdgame PRIVATE cxx_std_20)
target_link_libraries(birdgame PRIVATE SDL3::SDL3 Vulkan::Vulkan)

if(BG3_BUILD_JOLT)
    target_link_libraries(birdgame PRIVATE Jolt)
    target_compile_definitions(birdgame PRIVATE BG3_HAS_JOLT=1)
else()
    target_compile_definitions(birdgame PRIVATE BG3_HAS_JOLT=0)
endif()

if(MSVC)
    target_compile_options(birdgame PRIVATE /W4 /permissive-)
else()
    target_compile_options(birdgame PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BG3_BUILD_TESTS)
    enable_testing()
    add_test(NAME birdgame_self_test COMMAND birdgame --self-test)
endif()
