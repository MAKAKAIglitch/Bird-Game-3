#define SDL_MAIN_HANDLED

#include "platform/cpu_features.hpp"
#include "renderer/vulkan_renderer.hpp"

#include <SDL3/SDL_main.h>
#include <SDL3/SDL.h>

#include <chrono>
#include <iostream>
#include <string_view>

namespace
{
constexpr std::string_view kVersion = "0.5.0";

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

int run_application()
{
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
        else
        {
            std::cout << "Rendering the Bird Game 3 Vulkan debug scene.\n"
                         "Controls: WASD move, Space/Ctrl vertical, Shift boost, "
                         "hold right mouse to look, Escape releases mouse.\n";

            bool running = true;
            SDL_Event event{};
            auto previousFrame = std::chrono::steady_clock::now();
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

                renderer.update_camera(deltaTime);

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

        if (argument == "--version")
        {
            std::cout << "Bird Game 3 " << kVersion << '\n';
            return 0;
        }

        if (argument == "--cpu-info")
        {
            print_cpu_features();
            return 0;
        }

        if (argument == "--self-test")
        {
            return run_self_test();
        }
    }

    return run_application();
}
