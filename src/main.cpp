#define SDL_MAIN_HANDLED

#include "assets/gltf_asset.hpp"
#include "assets/gltf_flight_animator.hpp"
#include "platform/cpu_features.hpp"
#include "renderer/vulkan_renderer.hpp"
#include "simulation/flight_sandbox.hpp"
#include "simulation/flight_animation_state.hpp"

#include <SDL3/SDL_main.h>
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace
{
constexpr std::string_view kVersion = "0.21.0";

void print_cpu_features()
{
    const bg3::CpuFeatures cpu = bg3::detect_cpu_features();

    std::cout << "CPU SIMD support (including OS state):\n"
              << "  SSE2:    " << (cpu.sse2 ? "yes" : "no") << '\n'
              << "  AVX:     " << (cpu.avx ? "yes" : "no") << '\n'
              << "  AVX2:    " << (cpu.avx2 ? "yes" : "no") << '\n'
              << "  FMA3:    " << (cpu.fma3 ? "yes" : "no") << '\n'
              << "  AVX-512F:" << (cpu.avx512f ? " yes" : " no") << '\n'
              << "  NEON:    " << (cpu.neon ? "yes" : "no") << '\n';
}

int run_self_test()
{
    const bg3::CpuFeatures cpu = bg3::detect_cpu_features();

    if ((cpu.avx2 && !cpu.avx) ||
        (cpu.fma3 && !cpu.avx) ||
        (cpu.avx512f && !cpu.avx))
    {
        std::cerr << "CPU feature dependency test failed.\n";
        return 1;
    }

    std::cout << "Bird Game 3 self-test passed.\n";
    return 0;
}

std::string describe_animation_clip(
    const bg3::assets::GltfMeshData& model,
    std::size_t clip_index)
{
    if (clip_index >= model.animations.size())
    {
        return "bind pose";
    }
    return model.animations[clip_index].name;
}

bg3::assets::GltfFlightAnimationRole to_gltf_animation_role(
    bg3::simulation::FlightAnimationState state) noexcept
{
    switch (state)
    {
    case bg3::simulation::FlightAnimationState::idle:
        return bg3::assets::GltfFlightAnimationRole::idle;
    case bg3::simulation::FlightAnimationState::flapping:
        return bg3::assets::GltfFlightAnimationRole::flap;
    case bg3::simulation::FlightAnimationState::gliding:
        return bg3::assets::GltfFlightAnimationRole::glide;
    case bg3::simulation::FlightAnimationState::stalled:
        return bg3::assets::GltfFlightAnimationRole::stall;
    case bg3::simulation::FlightAnimationState::walking:
        return bg3::assets::GltfFlightAnimationRole::ground_walk;
    case bg3::simulation::FlightAnimationState::takeoff:
        return bg3::assets::GltfFlightAnimationRole::takeoff;
    case bg3::simulation::FlightAnimationState::landing:
        return bg3::assets::GltfFlightAnimationRole::landing;
    }
    return bg3::assets::GltfFlightAnimationRole::idle;
}

bool update_model_skinning(
    bg3::VulkanRenderer& renderer,
    const bg3::assets::GltfMeshData& model,
    bg3::assets::GltfFlightAnimator& animator,
    bg3::simulation::FlightAnimationState animation_state,
    double delta_time_s,
    double wingbeat_phase_rad,
    double wingbeat_amount,
    double ground_forward_speed_mps)
{
    const bool has_skinned_primitive = std::any_of(
        model.primitives.begin(),
        model.primitives.end(),
        [](const bg3::assets::GltfMeshPrimitive& primitive)
        {
            return primitive.skin_index != bg3::assets::kNoGltfSkin;
        });
    if (!has_skinned_primitive)
    {
        return true;
    }
    if (!std::isfinite(wingbeat_phase_rad) ||
        !std::isfinite(wingbeat_amount) ||
        !std::isfinite(ground_forward_speed_mps))
    {
        std::cerr << "Flight animation input contains a non-finite value.\n";
        return false;
    }

    const bg3::assets::GltfAnimationPoseResult bind_pose =
        bg3::assets::build_gltf_bind_pose(model);
    if (!bind_pose.success)
    {
        std::cerr << "Could not evaluate the bird bind pose: "
                  << bind_pose.error << '\n';
        return false;
    }
    const bg3::assets::GltfAnimationPoseResult pose = animator.update(
        model,
        bind_pose,
        to_gltf_animation_role(animation_state),
        delta_time_s,
        wingbeat_phase_rad,
        wingbeat_amount,
        ground_forward_speed_mps);
    if (!pose.success)
    {
        std::cerr << "Could not evaluate the semantic flight animation: "
                  << pose.error << '\n';
        return false;
    }

    std::vector<std::vector<std::array<float, 16>>> palettes(
        model.primitives.size());
    for (std::size_t primitive_index = 0;
         primitive_index < model.primitives.size(); ++primitive_index)
    {
        const bg3::assets::GltfMeshPrimitive& primitive =
            model.primitives[primitive_index];
        if (primitive.skin_index == bg3::assets::kNoGltfSkin)
        {
            continue;
        }

        const bg3::assets::GltfSkinningPaletteResult palette =
            bg3::assets::build_gltf_skinning_palette(
                model, primitive_index, pose, bind_pose);
        if (!palette.success)
        {
            std::cerr << "Could not build the bird skinning palette: "
                      << palette.error << '\n';
            return false;
        }
        palettes[primitive_index] = palette.matrices;
    }

    if (!renderer.set_skinning_palettes(palettes))
    {
        std::cerr << "The Vulkan renderer rejected the current skinning palettes.\n";
        return false;
    }
    return true;
}

int run_application(const std::filesystem::path* model_path)
{
    bg3::assets::GltfMeshData loaded_model;
    if (model_path != nullptr)
    {
        bg3::assets::GltfMeshResult import_result =
            bg3::assets::load_gltf_scene_mesh(*model_path);
        if (!import_result.success)
        {
            std::cerr << "Could not import model '" << model_path->string()
                      << "': " << import_result.error << '\n';
            return 1;
        }

        loaded_model = std::move(import_result.mesh);
        std::cout << "CPU glTF import: " << loaded_model.vertices.size()
                  << " vertices, " << loaded_model.indices.size() / 3U
                  << " triangles.\n";
    }

    SDL_SetMainReady();

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << '\n';
        return 1;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Bird Game 3 - Vulkan renderer",
        1280,
        720,
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);

    if (window == nullptr)
    {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }

    int exitCode = 0;
    {
        bg3::VulkanRenderer renderer(window);
        if (!renderer.initialize())
        {
            exitCode = 1;
        }
        else if (model_path != nullptr &&
                 !renderer.upload_static_mesh(loaded_model))
        {
            exitCode = 1;
        }
        else
        {
            if (model_path == nullptr)
            {
                std::cout << "Rendering the Bird Game 3 flight sandbox with the "
                             "procedural wireframe bird.\n";
            }
            else
            {
                std::cout << "Rendering the imported glTF mesh with Vulkan skinning. "
                             "Semantic clips are selected by name and cross-faded when present.\n";
                std::cout << "Animation clips: "
                          << "idle=" << describe_animation_clip(loaded_model, animation_clips.idle)
                          << ", flap=" << describe_animation_clip(loaded_model, animation_clips.flap)
                          << ", glide=" << describe_animation_clip(loaded_model, animation_clips.glide)
                          << ", stall=" << describe_animation_clip(loaded_model, animation_clips.stall)
                          << ", ground_walk=" << describe_animation_clip(loaded_model, animation_clips.ground_walk)
                          << ", takeoff=" << describe_animation_clip(loaded_model, animation_clips.takeoff)
                          << ", landing=" << describe_animation_clip(loaded_model, animation_clips.landing)
                          << '\n';
            }
            std::cout << "Flight: on ground, Up/Down taxi and Left/Right steer; "
                         "Space adds wingbeat thrust; Q/E lower or raise the nose. "
                         "In air, Up/Down pitch, Left/Right bank, Q/E yaw.\n"
                         "Model loading: birdgame --model path/to/bird.glb\n"
                         "Camera: WASD move, R/F vertical, Shift boost, "
                         "hold right mouse to look, Escape releases mouse. "
                         "V toggles aerodynamic force vectors.\n";

            bg3::simulation::FlightSandbox flight;
            bg3::simulation::FlightAnimationStateController animation_state_controller;
            const bg3::assets::GltfFlightAnimationClips animation_clips =
                bg3::assets::discover_gltf_flight_animation_clips(loaded_model);
            bg3::assets::GltfFlightAnimator model_animator(animation_clips);
            const bool has_skinned_model = std::any_of(
                loaded_model.primitives.begin(),
                loaded_model.primitives.end(),
                [](const bg3::assets::GltfMeshPrimitive& primitive)
                {
                    return primitive.skin_index != bg3::assets::kNoGltfSkin;
                });
            bg3::simulation::FlightAnimationState animation_state =
                bg3::simulation::FlightAnimationState::idle;
            renderer.set_bird_state(
                flight.interpolated_state(),
                flight.interpolated_wingbeat_phase_rad(),
                flight.interpolated_wingbeat_amount());

            bool running = true;
            SDL_Event event{};
            auto previousFrame = std::chrono::steady_clock::now();
            auto previousTelemetryUpdate = previousFrame;
            while (running)
            {
                const auto currentFrame = std::chrono::steady_clock::now();
                const float deltaTime = std::chrono::duration<float>(
                    currentFrame - previousFrame).count();
                previousFrame = currentFrame;

                while (SDL_PollEvent(&event))
                {
                    renderer.process_event(event);
                    if (event.type == SDL_EVENT_QUIT)
                    {
                        running = false;
                    }
                    else if (event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
                    {
                        renderer.notify_window_resized();
                    }
                }

                const bool* keyboard = SDL_GetKeyboardState(nullptr);
                if (keyboard != nullptr)
                {
                    bg3::simulation::FlightControl controls{};
                    controls.wingbeat =
                        static_cast<double>(keyboard[SDL_SCANCODE_SPACE]);
                    const double forward_input =
                        static_cast<double>(keyboard[SDL_SCANCODE_UP]) -
                        static_cast<double>(keyboard[SDL_SCANCODE_DOWN]);
                    const double steering_input =
                        static_cast<double>(keyboard[SDL_SCANCODE_RIGHT]) -
                        static_cast<double>(keyboard[SDL_SCANCODE_LEFT]);
                    if (flight.state().grounded)
                    {
                        controls.ground_throttle = forward_input;
                        controls.ground_steer = steering_input;
                        controls.ground_pitch =
                            static_cast<double>(keyboard[SDL_SCANCODE_E]) -
                            static_cast<double>(keyboard[SDL_SCANCODE_Q]);
                    }
                    else
                    {
                        controls.pitch = forward_input;
                        controls.roll = steering_input;
                        controls.yaw =
                            static_cast<double>(keyboard[SDL_SCANCODE_E]) -
                            static_cast<double>(keyboard[SDL_SCANCODE_Q]);
                    }

                    if (!flight.set_controls(controls))
                    {
                        std::cerr << "Flight controls contain invalid values.\n";
                        exitCode = 1;
                        running = false;
                    }
                }

                if (running)
                {
                    const bg3::simulation::FixedStepResult simulationResult =
                        flight.advance(static_cast<double>(deltaTime));
                    if (simulationResult.invalid_input || simulationResult.callback_failed)
                    {
                        std::cerr << "Flight simulation step failed.\n";
                        exitCode = 1;
                        running = false;
                    }
                    else
                    {
                        const auto& simulation_state = flight.state();
                        const double ground_speed_mps = std::hypot(
                            simulation_state.velocity_mps.x,
                            simulation_state.velocity_mps.y);
                        animation_state = animation_state_controller.update(
                            flight.telemetry(),
                            flight.interpolated_wingbeat_amount(),
                            simulation_state.grounded,
                            flight.contact_event(),
                            !has_skinned_model || model_animator.one_shot_finished(),
                            ground_speed_mps > 0.15);
                        renderer.set_bird_state(
                            flight.interpolated_state(),
                            flight.interpolated_wingbeat_phase_rad(),
                            flight.interpolated_wingbeat_amount());
                        renderer.set_flight_telemetry(flight.telemetry());
                        renderer.update_camera(deltaTime);
                    }
                }

                if (running && model_path != nullptr &&
                    !loaded_model.skins.empty())
                {
                    if (!update_model_skinning(
                            renderer,
                            loaded_model,
                            model_animator,
                            animation_state,
                            static_cast<double>(deltaTime),
                            flight.interpolated_wingbeat_phase_rad(),
                            flight.interpolated_wingbeat_amount(),
                            flight.state().velocity_mps.x *
                                std::cos(flight.state().orientation.yaw_rad) +
                            flight.state().velocity_mps.y *
                                std::sin(flight.state().orientation.yaw_rad)))
                    {
                        exitCode = 1;
                        running = false;
                    }
                }

                if (running &&
                    currentFrame - previousTelemetryUpdate >= std::chrono::milliseconds(250))
                {
                    constexpr double kRadiansToDegrees = 57.29577951308232;
                    const auto& flightState = flight.state();
                    const auto& telemetry = flight.telemetry();

                    std::ostringstream title;
                    title << std::fixed << std::setprecision(1)
                          << "Bird Game 3 | " << telemetry.airspeed_mps << " m/s"
                          << " | Alt " << flightState.position_m.z << " m"
                          << " | AoA " << telemetry.angle_of_attack_rad * kRadiansToDegrees
                          << " deg"
                          << " | " << bg3::simulation::flight_animation_state_name(animation_state);

                    if (!SDL_SetWindowTitle(window, title.str().c_str()))
                    {
                        std::cerr << "SDL_SetWindowTitle failed: " << SDL_GetError() << '\n';
                    }
                    previousTelemetryUpdate = currentFrame;
                }

                if (running && !renderer.draw_frame())
                {
                    std::cerr << "Vulkan frame submission failed.\n";
                    exitCode = 1;
                    running = false;
                }

                SDL_Delay(1);
            }

            renderer.wait_idle();
        }
    }

    SDL_DestroyWindow(window);
    SDL_Quit();
    return exitCode;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc > 1)
    {
        const std::string_view argument{argv[1]};

        if (argument == "--version" && argc == 2)
        {
            std::cout << "Bird Game 3 " << kVersion << '\n';
            return 0;
        }

        if (argument == "--cpu-info" && argc == 2)
        {
            print_cpu_features();
            return 0;
        }

        if (argument == "--self-test" && argc == 2)
        {
            return run_self_test();
        }

        if (argument == "--help" && argc == 2)
        {
            std::cout << "Bird Game 3 " << kVersion << "\n\n"
                         "Usage:\n"
                         "  birdgame\n"
                         "  birdgame --model <file.gltf|file.glb>\n"
                         "  birdgame --version\n"
                         "  birdgame --cpu-info\n"
                         "  birdgame --self-test\n";
            return 0;
        }

        if (argument == "--model" && argc == 3)
        {
            const std::filesystem::path modelPath{argv[2]};
            return run_application(&modelPath);
        }

        std::cerr << "Invalid arguments. Run birdgame --help.\n";
        return 2;
    }

    return run_application(nullptr);
}
