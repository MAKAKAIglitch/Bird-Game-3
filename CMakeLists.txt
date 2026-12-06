cmake_minimum_required(VERSION 3.24)

project(BirdGame3
    VERSION 0.1.0
    DESCRIPTION "Open-source open-world bird flight and combat game"
    LANGUAGES CXX
)

include(FetchContent)

option(BG3_BUILD_GAME "Build the SDL3/Vulkan game executable" ON)
option(BG3_BUILD_TOOLS "Build command-line asset tools" ON)
option(BG3_BUILD_TESTS "Build lightweight project self-tests" ON)
option(BG3_BUILD_JOLT "Fetch and link Jolt Physics for the game executable" ON)
option(BG3_JOLT_AVX2 "Build Jolt specifically for AVX2/FMA-capable CPUs" OFF)

if(BG3_BUILD_TOOLS)
    # cgltf is a single-header MIT-licensed glTF 2.0 parser with no dependencies.
    FetchContent_Declare(
        cgltf
        GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
        GIT_TAG v1.15
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR _bg3_no_cmake
    )
    FetchContent_MakeAvailable(cgltf)
endif()

if(BG3_BUILD_GAME)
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
endif()

if(BG3_BUILD_GAME AND BG3_BUILD_JOLT)
    # Jolt stays portable by default. This option is a build-time target choice,
    # not a runtime-dispatched universal binary.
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

if(BG3_BUILD_TOOLS)
    add_library(bg3_assets STATIC
        src/assets/cgltf_impl.cpp
        src/assets/gltf_asset.cpp
    )
    target_include_directories(bg3_assets PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_include_directories(bg3_assets SYSTEM PRIVATE
        ${cgltf_SOURCE_DIR}
    )
    target_compile_features(bg3_assets PUBLIC cxx_std_20)

    add_executable(bg3_asset_inspector tools/asset_inspector.cpp)
    target_link_libraries(bg3_asset_inspector PRIVATE bg3_assets)
    target_compile_features(bg3_asset_inspector PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(bg3_assets PRIVATE /W4 /permissive-)
        target_compile_options(bg3_asset_inspector PRIVATE /W4 /permissive-)
    else()
        target_compile_options(bg3_assets PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(bg3_asset_inspector PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

# The simulation library has no SDL/Vulkan dependency and can be tested alone.
add_library(bg3_simulation STATIC
    src/simulation/aerodynamics.cpp
    src/simulation/fixed_step_clock.cpp
)
target_include_directories(bg3_simulation PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(bg3_simulation PUBLIC cxx_std_20)

if(BG3_BUILD_GAME)
    add_executable(birdgame
        src/main.cpp
        src/platform/cpu_features.cpp
        src/renderer/vulkan_renderer.cpp
    )
    target_compile_features(birdgame PRIVATE cxx_std_20)
    target_link_libraries(birdgame PRIVATE bg3_simulation SDL3::SDL3 Vulkan::Vulkan)

    if(BG3_BUILD_JOLT)
        target_link_libraries(birdgame PRIVATE Jolt)
        target_compile_definitions(birdgame PRIVATE BG3_HAS_JOLT=1)
    else()
        target_compile_definitions(birdgame PRIVATE BG3_HAS_JOLT=0)
    endif()
endif()

if(MSVC)
    target_compile_options(bg3_simulation PRIVATE /W4 /permissive-)
else()
    target_compile_options(bg3_simulation PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BG3_BUILD_GAME)
    if(MSVC)
        target_compile_options(birdgame PRIVATE /W4 /permissive-)
    else()
        target_compile_options(birdgame PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(BG3_BUILD_TESTS)
    enable_testing()

    if(BG3_BUILD_GAME)
        add_test(NAME birdgame_self_test COMMAND birdgame --self-test)
    endif()

    add_executable(birdgame_aerodynamics_tests
        tests/aerodynamics_tests.cpp
    )
    target_link_libraries(birdgame_aerodynamics_tests PRIVATE bg3_simulation)
    if(MSVC)
        target_compile_options(birdgame_aerodynamics_tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(birdgame_aerodynamics_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME birdgame_aerodynamics_tests COMMAND birdgame_aerodynamics_tests)

    add_executable(birdgame_fixed_step_clock_tests
        tests/fixed_step_clock_tests.cpp
    )
    target_link_libraries(birdgame_fixed_step_clock_tests PRIVATE bg3_simulation)
    if(MSVC)
        target_compile_options(birdgame_fixed_step_clock_tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(birdgame_fixed_step_clock_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME birdgame_fixed_step_clock_tests COMMAND birdgame_fixed_step_clock_tests)

    if(BG3_BUILD_TOOLS)
        add_executable(birdgame_gltf_asset_tests
            tests/gltf_asset_tests.cpp
        )
        target_link_libraries(birdgame_gltf_asset_tests PRIVATE bg3_assets)
        target_compile_features(birdgame_gltf_asset_tests PRIVATE cxx_std_20)
        target_compile_definitions(birdgame_gltf_asset_tests PRIVATE
            BG3_TEST_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/assets"
        )
        add_test(NAME birdgame_gltf_asset_tests COMMAND birdgame_gltf_asset_tests)
    endif()
endif()
