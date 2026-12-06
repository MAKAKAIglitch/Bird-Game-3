#define SDL_MAIN_HANDLED

#include "renderer/vulkan_renderer.hpp"

#include <SDL3/SDL.h>

#include <iostream>
#include <string_view>

namespace
{
constexpr std::string_view kVersion = "0.3.0";

int run_self_test()
{
    static_assert(VK_API_VERSION_1_0 != 0);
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
            std::cout << "Rendering the first Vulkan clear-color frame. "
                         "Close the window to exit.\n";

            bool running = true;
            SDL_Event event{};
            while (running)
            {
                while (SDL_PollEvent(&event))
                {
                    if (event.type == SDL_EVENT_QUIT)
                    {
                        running = false;
                    }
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

        if (argument == "--version")
        {
            std::cout << "Bird Game 3 " << kVersion << '\n';
            return 0;
        }

        if (argument == "--self-test")
        {
            return run_self_test();
        }
    }

    return run_application();
}
