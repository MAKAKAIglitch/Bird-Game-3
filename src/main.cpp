#define SDL_MAIN_HANDLED

#include <vulkan/vulkan.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string_view>
#include <vector>

namespace
{
constexpr std::string_view kVersion = "0.2.0";

struct GpuCandidate
{
    VkPhysicalDevice device = VK_NULL_HANDLE;
    std::uint32_t graphicsQueueFamily = 0;
    int score = -1;
};

int score_device_type(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return 400;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return 300;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return 200;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return 100;
    default:
        return 0;
    }
}

class VulkanProbe
{
public:
    explicit VulkanProbe(SDL_Window* window) : window_(window) {}

    VulkanProbe(const VulkanProbe&) = delete;
    VulkanProbe& operator=(const VulkanProbe&) = delete;

    ~VulkanProbe()
    {
        shutdown();
    }

    bool initialize()
    {
        if (!create_instance())
        {
            return false;
        }

        if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_))
        {
            std::cerr << "SDL_Vulkan_CreateSurface failed: " << SDL_GetError() << '\n';
            return false;
        }

        return select_physical_device();
    }

private:
    bool create_instance()
    {
        std::uint32_t extensionCount = 0;
        const char* const* sdlExtensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
        if (sdlExtensions == nullptr || extensionCount == 0)
        {
            std::cerr << "SDL_Vulkan_GetInstanceExtensions failed: " << SDL_GetError() << '\n';
            return false;
        }

        VkApplicationInfo applicationInfo{};
        applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        applicationInfo.pApplicationName = "Bird Game 3";
        applicationInfo.applicationVersion = VK_MAKE_API_VERSION(0, 0, 2, 0);
        applicationInfo.pEngineName = "BG3 Runtime";
        applicationInfo.engineVersion = VK_MAKE_API_VERSION(0, 0, 2, 0);
        applicationInfo.apiVersion = VK_API_VERSION_1_0;

        VkInstanceCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        createInfo.pApplicationInfo = &applicationInfo;
        createInfo.enabledExtensionCount = extensionCount;
        createInfo.ppEnabledExtensionNames = sdlExtensions;

        const VkResult result = vkCreateInstance(&createInfo, nullptr, &instance_);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateInstance failed with VkResult " << result << '\n';
            return false;
        }

        return true;
    }

    bool select_physical_device()
    {
        std::uint32_t deviceCount = 0;
        VkResult result = vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr);
        if (result != VK_SUCCESS || deviceCount == 0)
        {
            std::cerr << "No Vulkan physical devices were found (VkResult "
                      << result << "). Check the installed GPU driver and Vulkan loader.\n";
            return false;
        }

        std::vector<VkPhysicalDevice> devices(deviceCount);
        result = vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data());
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkEnumeratePhysicalDevices failed with VkResult " << result << '\n';
            return false;
        }

        GpuCandidate best{};

        for (VkPhysicalDevice device : devices)
        {
            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(device, &properties);

            std::uint32_t queueCount = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, nullptr);
            std::vector<VkQueueFamilyProperties> queues(queueCount);
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queueCount, queues.data());

            for (std::uint32_t queueIndex = 0; queueIndex < queueCount; ++queueIndex)
            {
                const bool supportsGraphics =
                    (queues[queueIndex].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
                if (!supportsGraphics)
                {
                    continue;
                }

                VkBool32 supportsPresentation = VK_FALSE;
                result = vkGetPhysicalDeviceSurfaceSupportKHR(
                    device, queueIndex, surface_, &supportsPresentation);

                if (result != VK_SUCCESS || supportsPresentation != VK_TRUE)
                {
                    continue;
                }

                const int score = score_device_type(properties.deviceType);
                if (score > best.score)
                {
                    best = {device, queueIndex, score};
                }
                break;
            }
        }

        if (best.device == VK_NULL_HANDLE)
        {
            std::cerr << "No Vulkan GPU found with a queue that supports graphics and presentation.\n";
            return false;
        }

        VkPhysicalDeviceProperties selectedProperties{};
        vkGetPhysicalDeviceProperties(best.device, &selectedProperties);

        std::cout << "Vulkan initialized successfully.\n"
                  << "GPU: " << selectedProperties.deviceName << '\n'
                  << "Vulkan API: "
                  << VK_VERSION_MAJOR(selectedProperties.apiVersion) << '.'
                  << VK_VERSION_MINOR(selectedProperties.apiVersion) << '.'
                  << VK_VERSION_PATCH(selectedProperties.apiVersion) << '\n'
                  << "Graphics/presentation queue family: "
                  << best.graphicsQueueFamily << '\n';

        return true;
    }

    void shutdown()
    {
        if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE)
        {
            SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
            surface_ = VK_NULL_HANDLE;
        }

        if (instance_ != VK_NULL_HANDLE)
        {
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
        }
    }

    SDL_Window* window_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
};

int run_self_test()
{
    static_assert(VK_API_VERSION_1_0 != 0);
    static_assert(sizeof(std::uint32_t) == 4);

    if (score_device_type(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) <=
        score_device_type(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU))
    {
        std::cerr << "GPU selection priority test failed.\n";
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
        "Bird Game 3 - Vulkan bootstrap",
        1280,
        720,
        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);

    if (window == nullptr)
    {
        std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << '\n';
        SDL_Quit();
        return 1;
    }

    int exitCode = 0;
    {
        VulkanProbe vulkan(window);
        if (!vulkan.initialize())
        {
            exitCode = 1;
        }
        else
        {
            std::cout << "Close the window to exit. The swapchain and renderer "
                         "will be implemented in the next milestone.\n";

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
                SDL_Delay(16);
            }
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
