#define SDL_MAIN_HANDLED

#include "assets/gltf_asset.hpp"
#include "platform/cpu_features.hpp"
#include "renderer/vulkan_renderer.hpp"
#include "simulation/flight_sandbox.hpp"

#include <SDL3/SDL_main.h>
#include <SDL3/SDL.h>

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string_view>
#include <utility>

namespace
{
constexpr std::string_view kVersion = "0.10.0";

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
                             "procedural wireframe bird.\n"
                             "Flight: Space flap, arrows pitch/bank, Q/E yaw.\n";
            }
            else
            {
                std::cout << "Rendering a static glTF mesh. The whole mesh follows "
                             "flight position and orientation; skeletal wing "
                             "animation is not implemented yet.\n";
            }
            std::cout << "Model loading: birdgame --model path/to/bird.glb\n"
                         "Camera: WASD move, R/F vertical, Shift boost, "
                         "hold right mouse to look, Escape releases mouse. "
                         "V toggles aerodynamic force vectors.\n";

            bg3::simulation::FlightSandbox flight;
            renderer.set_bird_state(
                flight.interpolated_state(),
                flight.interpolated_wingbeat_phase_rad(),
                flight.controls().wingbeat);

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
                    controls.pitch =
                        static_cast<double>(keyboard[SDL_SCANCODE_UP]) -
                        static_cast<double>(keyboard[SDL_SCANCODE_DOWN]);
                    controls.roll =
                        static_cast<double>(keyboard[SDL_SCANCODE_RIGHT]) -
                        static_cast<double>(keyboard[SDL_SCANCODE_LEFT]);
                    controls.yaw =
                        static_cast<double>(keyboard[SDL_SCANCODE_E]) -
                        static_cast<double>(keyboard[SDL_SCANCODE_Q]);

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
                        renderer.set_bird_state(
                            flight.interpolated_state(),
                            flight.interpolated_wingbeat_phase_rad(),
                            flight.controls().wingbeat);
                        renderer.set_flight_telemetry(flight.telemetry());
                        renderer.update_camera(deltaTime);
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
                          << (telemetry.stalled ? " | STALL" : "");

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
