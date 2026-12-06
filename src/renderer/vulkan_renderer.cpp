#include "renderer/vulkan_renderer.hpp"
#include "renderer/debug_wing.hpp"
#include "renderer/debug_forces.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifndef BG3_SHADER_DIR
#define BG3_SHADER_DIR "shaders"
#endif

namespace bg3
{
namespace
{
std::string resolve_shader_directory()
{
    const std::array<std::string_view, 3> candidates{
        "shaders",
        "build/shaders",
        BG3_SHADER_DIR
    };

    for (const std::string_view candidate : candidates)
    {
        const std::filesystem::path directory(candidate);
        if (std::filesystem::is_regular_file(
                directory / "debug_lines.vert.spv") &&
            std::filesystem::is_regular_file(
                directory / "debug_lines.frag.spv") &&
            std::filesystem::is_regular_file(
                directory / "bird_mesh.vert.spv") &&
            std::filesystem::is_regular_file(
                directory / "bird_mesh.frag.spv"))
        {
            return directory.string();
        }
    }

    // Preserve the configure-time path as a useful fallback so that the
    // renderer can still report the precise missing-file path in its loader.
    return BG3_SHADER_DIR;
}

bool has_instance_layer(const char* layerName)
{
    std::uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS)
    {
        return false;
    }

    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS)
    {
        return false;
    }

    return std::any_of(layers.begin(), layers.end(),
        [layerName](const VkLayerProperties& layer)
        {
            return std::string_view(layer.layerName) == layerName;
        });
}

bool has_instance_extension(const char* extensionName)
{
    std::uint32_t count = 0;
    if (vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS)
    {
        return false;
    }

    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateInstanceExtensionProperties(
            nullptr, &count, extensions.data()) != VK_SUCCESS)
    {
        return false;
    }

    return std::any_of(extensions.begin(), extensions.end(),
        [extensionName](const VkExtensionProperties& extension)
        {
            return std::string_view(extension.extensionName) == extensionName;
        });
}

VKAPI_ATTR VkBool32 VKAPI_CALL vulkan_debug_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
    VkDebugUtilsMessageTypeFlagsEXT messageType,
    const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
    void* userData)
{
    static_cast<void>(userData);

    const char* severity =
        (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) != 0
            ? "error"
            : "warning";

    std::cerr << "[Vulkan validation " << severity << ", type=0x"
              << std::hex << messageType << std::dec << "] "
              << (callbackData != nullptr && callbackData->pMessage != nullptr
                      ? callbackData->pMessage
                      : "No message text was provided.")
              << '\n';

    return VK_FALSE;
}

VkDebugUtilsMessengerCreateInfoEXT make_debug_messenger_create_info() noexcept
{
    VkDebugUtilsMessengerCreateInfoEXT createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = vulkan_debug_callback;
    return createInfo;
}

bool has_device_extension(VkPhysicalDevice device, const char* extensionName)
{
    std::uint32_t count = 0;
    if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr) != VK_SUCCESS)
    {
        return false;
    }

    std::vector<VkExtensionProperties> extensions(count);
    if (vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data()) != VK_SUCCESS)
    {
        return false;
    }

    return std::any_of(extensions.begin(), extensions.end(),
        [extensionName](const VkExtensionProperties& extension)
        {
            return std::string_view(extension.extensionName) == extensionName;
        });
}

VkSurfaceFormatKHR choose_surface_format(const std::vector<VkSurfaceFormatKHR>& formats)
{
    for (const VkSurfaceFormatKHR& format : formats)
    {
        if (format.format == VK_FORMAT_B8G8R8A8_SRGB &&
            format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            return format;
        }
    }

    return formats.front();
}

VkCompositeAlphaFlagBitsKHR choose_composite_alpha(VkCompositeAlphaFlagsKHR supported)
{
    constexpr std::array<VkCompositeAlphaFlagBitsKHR, 4> priorities{
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
    };

    for (const auto mode : priorities)
    {
        if ((supported & mode) != 0)
        {
            return mode;
        }
    }

    return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
}

int device_score(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 400;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 300;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 200;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 100;
    default: return 0;
    }
}

using DebugVertex = renderer::DebugLineVertex;

std::vector<DebugVertex> make_debug_vertices(
    std::uint32_t& birdFirstVertex,
    std::uint32_t& birdBodyVertexCount,
    std::uint32_t& leftWingFirstVertex,
    std::uint32_t& leftWingVertexCount,
    std::uint32_t& rightWingFirstVertex,
    std::uint32_t& rightWingVertexCount,
    std::uint32_t& birdTailFirstVertex,
    std::uint32_t& birdTailVertexCount)
{
    std::vector<DebugVertex> vertices;
    vertices.reserve(512);

    const auto line = [&vertices](
        float ax, float ay, float az,
        float bx, float by, float bz,
        float red, float green, float blue)
    {
        vertices.push_back({{ax, ay, az}, {red, green, blue}});
        vertices.push_back({{bx, by, bz}, {red, green, blue}});
    };

    // XY ground grid. The game world uses +Z up and +X forward.
    for (int coordinate = -12; coordinate <= 12; ++coordinate)
    {
        const float value = static_cast<float>(coordinate);
        const float intensity = coordinate == 0 ? 0.26F : 0.105F;
        line(value, -12.0F, 0.0F, value, 12.0F, 0.0F,
             intensity, intensity * 1.25F, intensity * 1.55F);
        line(-12.0F, value, 0.0F, 12.0F, value, 0.0F,
             intensity, intensity * 1.25F, intensity * 1.55F);
    }

    // World axes.
    line(-13.0F, 0.0F, 0.015F, 13.0F, 0.0F, 0.015F, 0.95F, 0.27F, 0.24F);
    line(0.0F, -13.0F, 0.02F, 0.0F, 13.0F, 0.02F, 0.24F, 0.85F, 0.48F);
    line(0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 6.0F, 0.28F, 0.60F, 1.0F);

    birdFirstVertex = static_cast<std::uint32_t>(vertices.size());

    // Placeholder bird silhouette, facing +X. It is intentionally debug
    // geometry, not an imported character model.
    constexpr float body_z = 0.0F;
    const float bird_r = 0.22F;
    const float bird_g = 0.78F;
    const float bird_b = 0.98F;

    line(-1.0F, 0.0F, body_z, 1.25F, 0.0F, body_z,
         bird_r, bird_g, bird_b);
    line(0.90F, 0.0F, body_z, 1.35F, 0.0F, body_z + 0.12F,
         bird_r, bird_g, bird_b);
    line(1.35F, 0.0F, body_z + 0.12F,
         1.55F, 0.0F, body_z + 0.04F, bird_r, bird_g, bird_b);

    // Head ring.
    constexpr float head_x = 1.30F;
    constexpr float head_radius = 0.20F;
    for (int segment = 0; segment < 8; ++segment)
    {
        const float a0 = static_cast<float>(segment) * 0.785398163F;
        const float a1 = static_cast<float>(segment + 1) * 0.785398163F;
        line(head_x,
             std::cos(a0) * head_radius,
             body_z + 0.19F + std::sin(a0) * head_radius,
             head_x,
             std::cos(a1) * head_radius,
             body_z + 0.19F + std::sin(a1) * head_radius,
             bird_r, bird_g, bird_b);
    }

    birdBodyVertexCount = static_cast<std::uint32_t>(vertices.size()) -
                          birdFirstVertex;

    // Both wings, with leading edges and simple flight-feather guides.
    for (const float side : {-1.0F, 1.0F})
    {
        const std::uint32_t wingFirstVertex =
            static_cast<std::uint32_t>(vertices.size());
        const float root_y = side * 0.16F;
        const float tip_y = side * 2.65F;
        line(0.20F, root_y, body_z + 0.10F,
             -0.10F, side * 0.95F, body_z + 0.55F,
             bird_r, bird_g, bird_b);
        line(-0.10F, side * 0.95F, body_z + 0.55F,
             -0.48F, tip_y, body_z + 0.34F,
             bird_r, bird_g, bird_b);
        line(-0.48F, tip_y, body_z + 0.34F,
             -0.95F, side * 1.85F, body_z + 0.05F,
             bird_r, bird_g, bird_b);
        line(-0.95F, side * 1.85F, body_z + 0.05F,
             -0.55F, side * 0.55F, body_z - 0.10F,
             bird_r, bird_g, bird_b);
        line(-0.55F, side * 0.55F, body_z - 0.10F,
             0.20F, root_y, body_z + 0.10F,
             bird_r, bird_g, bird_b);

        for (int feather = 0; feather < 5; ++feather)
        {
            const float t = static_cast<float>(feather) / 4.0F;
            const float start_y = side * (0.50F + t * 1.30F);
            const float end_y = side * (1.15F + t * 1.50F);
            const float start_x = 0.05F - t * 0.50F;
            const float end_x = -0.95F + t * 0.40F;
            line(start_x, start_y, body_z + 0.42F - t * 0.15F,
                 end_x, end_y, body_z + 0.05F - t * 0.12F,
                 0.30F, 0.72F, 0.90F);
        }

        const std::uint32_t wingVertexCount =
            static_cast<std::uint32_t>(vertices.size()) - wingFirstVertex;
        if (side < 0.0F)
        {
            leftWingFirstVertex = wingFirstVertex;
            leftWingVertexCount = wingVertexCount;
        }
        else
        {
            rightWingFirstVertex = wingFirstVertex;
            rightWingVertexCount = wingVertexCount;
        }
    }

    birdTailFirstVertex = static_cast<std::uint32_t>(vertices.size());

    // Tail fan.
    for (int feather = -2; feather <= 2; ++feather)
    {
        const float side = static_cast<float>(feather) * 0.22F;
        line(-0.75F, 0.0F, body_z,
             -1.65F, side, body_z - 0.02F + std::abs(side) * 0.20F,
             bird_r, bird_g, bird_b);
    }

    // Legs and feet.
    for (const float side : {-0.12F, 0.12F})
    {
        line(-0.05F, side, body_z - 0.08F,
             -0.12F, side, body_z - 0.75F,
             0.88F, 0.62F, 0.36F);
        line(-0.12F, side, body_z - 0.75F,
             0.20F, side, body_z - 0.80F,
             0.88F, 0.62F, 0.36F);
    }

    birdTailVertexCount = static_cast<std::uint32_t>(vertices.size()) -
                          birdTailFirstVertex;
    return vertices;
}
} // namespace

VulkanRenderer::VulkanRenderer(SDL_Window* window) noexcept
    : window_(window)
{
}

VulkanRenderer::~VulkanRenderer()
{
    cleanup();
}

bool VulkanRenderer::initialize()
{
    if (window_ == nullptr)
    {
        std::cerr << "VulkanRenderer received a null SDL window.\n";
        return false;
    }

    if (!create_instance() ||
        !create_surface() ||
        !select_physical_device() ||
        !create_logical_device() ||
        !create_mesh_descriptor_set_layout() ||
        !create_mesh_skinning_descriptor_set_layout() ||
        !create_swapchain() ||
        !create_image_views() ||
        !create_depth_resources() ||
        !create_render_pass() ||
        !create_graphics_pipeline() ||
        !create_mesh_pipeline() ||
        !create_debug_vertex_buffer() ||
        !create_force_vertex_buffers() ||
        !create_framebuffers() ||
        !create_command_pool() ||
        !create_command_buffers() ||
        !create_sync_objects())
    {
        return false;
    }

    initialized_ = true;

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &properties);
    std::cout << "Vulkan device: " << properties.deviceName << '\n'
              << "Swapchain images: " << swapchainImages_.size() << '\n'
              << "Vulkan renderer initialized.\n";

    return true;
}

bool VulkanRenderer::create_instance()
{
    std::uint32_t extensionCount = 0;
    const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
    if (extensions == nullptr || extensionCount == 0)
    {
        std::cerr << "SDL_Vulkan_GetInstanceExtensions failed: " << SDL_GetError() << '\n';
        return false;
    }

    std::vector<const char*> enabledExtensions(
        extensions, extensions + extensionCount);
    std::vector<const char*> enabledLayers;

#if defined(BG3_ENABLE_VULKAN_VALIDATION)
    constexpr const char* validationLayer = "VK_LAYER_KHRONOS_validation";
    if (has_instance_layer(validationLayer) &&
        has_instance_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
    {
        validationEnabled_ = true;
        enabledLayers.push_back(validationLayer);
        enabledExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    else
    {
        std::cerr
            << "Vulkan validation was requested for this Debug build, but "
            << "VK_LAYER_KHRONOS_validation or VK_EXT_debug_utils is unavailable. "
            << "Continuing without validation. Install the Vulkan SDK or the "
            << "validation-layer package supplied by your distribution.\n";
    }
#endif

    VkApplicationInfo applicationInfo{};
    applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    applicationInfo.pApplicationName = "Bird Game 3";
    applicationInfo.applicationVersion = VK_MAKE_VERSION(0, 22, 0);
    applicationInfo.pEngineName = "BG3 Runtime";
    applicationInfo.engineVersion = VK_MAKE_VERSION(0, 22, 0);
    applicationInfo.apiVersion = VK_API_VERSION_1_0;

    VkDebugUtilsMessengerCreateInfoEXT debugInfo{};
    if (validationEnabled_)
    {
        debugInfo = make_debug_messenger_create_info();
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pNext = validationEnabled_ ? &debugInfo : nullptr;
    createInfo.pApplicationInfo = &applicationInfo;
    createInfo.enabledExtensionCount =
        static_cast<std::uint32_t>(enabledExtensions.size());
    createInfo.ppEnabledExtensionNames = enabledExtensions.data();
    createInfo.enabledLayerCount =
        static_cast<std::uint32_t>(enabledLayers.size());
    createInfo.ppEnabledLayerNames = enabledLayers.data();

    const VkResult result = vkCreateInstance(&createInfo, nullptr, &instance_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateInstance failed with VkResult " << result << '\n';
        return false;
    }

    if (validationEnabled_)
    {
        const auto createMessenger =
            reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
        if (createMessenger == nullptr)
        {
            std::cerr << "vkCreateDebugUtilsMessengerEXT is unavailable.\n";
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
            validationEnabled_ = false;
            return false;
        }

        const VkResult messengerResult =
            createMessenger(instance_, &debugInfo, nullptr, &debugMessenger_);
        if (messengerResult != VK_SUCCESS)
        {
            std::cerr << "Creating the Vulkan validation messenger failed with VkResult "
                      << messengerResult << '\n';
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
            validationEnabled_ = false;
            return false;
        }

        std::cout << "Vulkan validation layer enabled.\n";
    }

    return true;
}

bool VulkanRenderer::create_surface()
{
    if (!SDL_Vulkan_CreateSurface(window_, instance_, nullptr, &surface_))
    {
        std::cerr << "SDL_Vulkan_CreateSurface failed: " << SDL_GetError() << '\n';
        return false;
    }

    return true;
}

bool VulkanRenderer::select_physical_device()
{
    std::uint32_t deviceCount = 0;
    VkResult result = vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr);
    if (result != VK_SUCCESS || deviceCount == 0)
    {
        std::cerr << "No Vulkan physical devices found (VkResult " << result << ").\n";
        return false;
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    result = vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkEnumeratePhysicalDevices failed with VkResult " << result << '\n';
        return false;
    }

    int bestScore = -1;
    for (VkPhysicalDevice candidate : devices)
    {
        if (!has_device_extension(candidate, VK_KHR_SWAPCHAIN_EXTENSION_NAME))
        {
            continue;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(candidate, &properties);

        std::uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);

        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queueCount, queues.data());

        for (std::uint32_t index = 0; index < queueCount; ++index)
        {
            if ((queues[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0)
            {
                continue;
            }

            VkBool32 presentationSupported = VK_FALSE;
            result = vkGetPhysicalDeviceSurfaceSupportKHR(
                candidate, index, surface_, &presentationSupported);

            if (result != VK_SUCCESS || presentationSupported != VK_TRUE)
            {
                continue;
            }

            const int score = device_score(properties.deviceType);
            if (score > bestScore)
            {
                bestScore = score;
                physicalDevice_ = candidate;
                graphicsQueueFamily_ = index;
            }
            break;
        }
    }

    if (physicalDevice_ == VK_NULL_HANDLE)
    {
        std::cerr << "No Vulkan device supports graphics, presentation, and VK_KHR_swapchain.\n";
        return false;
    }

    VkPhysicalDeviceProperties selected{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &selected);
    std::cout << "Selected GPU: " << selected.deviceName << '\n';
    return true;
}

bool VulkanRenderer::create_logical_device()
{
    constexpr float queuePriority = 1.0F;

    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = graphicsQueueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &queuePriority;

    constexpr const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkPhysicalDeviceFeatures features{};
    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueInfo;
    createInfo.pEnabledFeatures = &features;
    createInfo.enabledExtensionCount = 1;
    createInfo.ppEnabledExtensionNames = deviceExtensions;

    const VkResult result = vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateDevice failed with VkResult " << result << '\n';
        return false;
    }

    vkGetDeviceQueue(device_, graphicsQueueFamily_, 0, &graphicsQueue_);
    presentQueue_ = graphicsQueue_;
    return true;
}


bool VulkanRenderer::create_mesh_descriptor_set_layout()
{
    const std::array<VkDescriptorSetLayoutBinding, 2> bindings{{
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
         VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
         VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}
    }};

    VkDescriptorSetLayoutCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    createInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
    createInfo.pBindings = bindings.data();

    const VkResult result = vkCreateDescriptorSetLayout(
        device_, &createInfo, nullptr, &meshDescriptorSetLayout_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating the Vulkan mesh descriptor layout failed with VkResult "
                  << result << '\n';
        return false;
    }
    return true;
}

bool VulkanRenderer::create_mesh_skinning_descriptor_set_layout()
{
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;

    VkDescriptorSetLayoutCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    createInfo.bindingCount = 1;
    createInfo.pBindings = &binding;

    const VkResult result = vkCreateDescriptorSetLayout(
        device_, &createInfo, nullptr, &meshSkinningDescriptorSetLayout_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating the Vulkan skinning descriptor layout failed with VkResult "
                  << result << '\n';
        return false;
    }
    return true;
}

bool VulkanRenderer::create_swapchain()
{
    VkSurfaceCapabilitiesKHR capabilities{};
    VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
        physicalDevice_, surface_, &capabilities);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed: " << result << '\n';
        return false;
    }

    std::uint32_t formatCount = 0;
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(
        physicalDevice_, surface_, &formatCount, nullptr);
    if (result != VK_SUCCESS || formatCount == 0)
    {
        std::cerr << "No Vulkan surface formats available.\n";
        return false;
    }

    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(
        physicalDevice_, surface_, &formatCount, formats.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkGetPhysicalDeviceSurfaceFormatsKHR failed: " << result << '\n';
        return false;
    }

    std::uint32_t presentModeCount = 0;
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(
        physicalDevice_, surface_, &presentModeCount, nullptr);
    if (result != VK_SUCCESS || presentModeCount == 0)
    {
        std::cerr << "No Vulkan presentation modes available.\n";
        return false;
    }

    if ((capabilities.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0)
    {
        std::cerr << "The selected Vulkan surface does not support color-attachment swapchain images.\n";
        return false;
    }

    VkSurfaceFormatKHR surfaceFormat = choose_surface_format(formats);
    if (surfaceFormat.format == VK_FORMAT_UNDEFINED)
    {
        surfaceFormat.format = VK_FORMAT_B8G8R8A8_UNORM;
        surfaceFormat.colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    }

    VkExtent2D extent{};
    if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
    {
        extent = capabilities.currentExtent;
    }
    else
    {
        int width = 0;
        int height = 0;
        if (!SDL_GetWindowSizeInPixels(window_, &width, &height) || width <= 0 || height <= 0)
        {
            std::cerr << "Cannot obtain a non-zero drawable window size.\n";
            return false;
        }

        extent.width = std::clamp(
            static_cast<std::uint32_t>(width),
            capabilities.minImageExtent.width,
            capabilities.maxImageExtent.width);
        extent.height = std::clamp(
            static_cast<std::uint32_t>(height),
            capabilities.minImageExtent.height,
            capabilities.maxImageExtent.height);
    }

    std::uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
    {
        imageCount = capabilities.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = surface_;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = surfaceFormat.format;
    createInfo.imageColorSpace = surfaceFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = capabilities.currentTransform;
    createInfo.compositeAlpha = choose_composite_alpha(capabilities.supportedCompositeAlpha);
    createInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    result = vkCreateSwapchainKHR(device_, &createInfo, nullptr, &swapchain_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateSwapchainKHR failed with VkResult " << result << '\n';
        return false;
    }

    result = vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr);
    if (result != VK_SUCCESS || imageCount == 0)
    {
        std::cerr << "vkGetSwapchainImagesKHR failed with VkResult " << result << '\n';
        return false;
    }

    swapchainImages_.resize(imageCount);
    result = vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, swapchainImages_.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkGetSwapchainImagesKHR failed with VkResult " << result << '\n';
        return false;
    }

    swapchainImages_.resize(imageCount);
    swapchainImageFormat_ = surfaceFormat.format;
    swapchainExtent_ = extent;
    imagesInFlight_.assign(imageCount, VK_NULL_HANDLE);
    return true;
}

bool VulkanRenderer::create_image_views()
{
    swapchainImageViews_.reserve(swapchainImages_.size());

    for (VkImage image : swapchainImages_)
    {
        VkImageViewCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        createInfo.image = image;
        createInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        createInfo.format = swapchainImageFormat_;
        createInfo.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
        createInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        createInfo.subresourceRange.baseMipLevel = 0;
        createInfo.subresourceRange.levelCount = 1;
        createInfo.subresourceRange.baseArrayLayer = 0;
        createInfo.subresourceRange.layerCount = 1;

        VkImageView imageView = VK_NULL_HANDLE;
        const VkResult result = vkCreateImageView(device_, &createInfo, nullptr, &imageView);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateImageView failed with VkResult " << result << '\n';
            return false;
        }

        swapchainImageViews_.push_back(imageView);
    }

    return true;
}

bool VulkanRenderer::create_depth_resources()
{
    constexpr std::array<VkFormat, 3> depthCandidates{
        VK_FORMAT_D32_SFLOAT,
        VK_FORMAT_D32_SFLOAT_S8_UINT,
        VK_FORMAT_D24_UNORM_S8_UINT
    };

    for (const VkFormat candidate : depthCandidates)
    {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice_, candidate, &properties);
        if ((properties.optimalTilingFeatures &
             VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0)
        {
            depthFormat_ = candidate;
            break;
        }
    }

    if (depthFormat_ == VK_FORMAT_UNDEFINED)
    {
        std::cerr << "No supported Vulkan depth attachment format was found.\n";
        return false;
    }

    depthImages_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
    depthImageMemories_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
    depthImageViews_.resize(swapchainImages_.size(), VK_NULL_HANDLE);

    for (std::size_t index = 0; index < swapchainImages_.size(); ++index)
    {
        VkImageCreateInfo imageInfo{};
        imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.format = depthFormat_;
        imageInfo.extent = {swapchainExtent_.width, swapchainExtent_.height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VkResult result = vkCreateImage(
            device_, &imageInfo, nullptr, &depthImages_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateImage for depth buffer failed with VkResult "
                      << result << '\n';
            cleanup_depth_resources();
            return false;
        }

        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, depthImages_[index], &requirements);

        std::uint32_t memoryTypeIndex = 0;
        if (!find_memory_type(
                requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                memoryTypeIndex))
        {
            std::cerr << "No device-local Vulkan memory type is available for depth buffers.\n";
            cleanup_depth_resources();
            return false;
        }

        allocatedMemoryTypeIndex = memoryTypeIndex;

        VkMemoryAllocateInfo allocationInfo{};
        allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = memoryTypeIndex;

        result = vkAllocateMemory(
            device_, &allocationInfo, nullptr, &depthImageMemories_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkAllocateMemory for depth buffer failed with VkResult "
                      << result << '\n';
            cleanup_depth_resources();
            return false;
        }

        result = vkBindImageMemory(
            device_, depthImages_[index], depthImageMemories_[index], 0);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkBindImageMemory for depth buffer failed with VkResult "
                      << result << '\n';
            cleanup_depth_resources();
            return false;
        }

        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = depthImages_[index];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = depthFormat_;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        result = vkCreateImageView(
            device_, &viewInfo, nullptr, &depthImageViews_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateImageView for depth buffer failed with VkResult "
                      << result << '\n';
            cleanup_depth_resources();
            return false;
        }
    }

    return true;
}

bool VulkanRenderer::create_render_pass()
{
    std::array<VkAttachmentDescription, 2> attachments{};

    VkAttachmentDescription& colorAttachment = attachments[0];
    colorAttachment.format = swapchainImageFormat_;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription& depthAttachment = attachments[1];
    depthAttachment.format = depthFormat_;
    depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentReference depthReference{};
    depthReference.attachment = 1;
    depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;
    subpass.pDepthStencilAttachment = &depthReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstAccessMask =
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    createInfo.attachmentCount = static_cast<std::uint32_t>(attachments.size());
    createInfo.pAttachments = attachments.data();
    createInfo.subpassCount = 1;
    createInfo.pSubpasses = &subpass;
    createInfo.dependencyCount = 1;
    createInfo.pDependencies = &dependency;

    const VkResult result = vkCreateRenderPass(device_, &createInfo, nullptr, &renderPass_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateRenderPass failed with VkResult " << result << '\n';
        return false;
    }

    return true;
}

bool VulkanRenderer::create_shader_module(
    const std::vector<std::uint32_t>& code,
    VkShaderModule& module)
{
    if (code.empty())
    {
        std::cerr << "Cannot create a Vulkan shader module from empty SPIR-V.\n";
        return false;
    }

    VkShaderModuleCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    createInfo.codeSize = code.size() * sizeof(std::uint32_t);
    createInfo.pCode = code.data();

    const VkResult result = vkCreateShaderModule(device_, &createInfo, nullptr, &module);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateShaderModule failed with VkResult " << result << '\n';
        return false;
    }
    return true;
}

bool VulkanRenderer::create_graphics_pipeline()
{
    const auto load_spirv = [](const std::string& path,
                               std::vector<std::uint32_t>& output) -> bool
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file)
        {
            std::cerr << "Cannot open compiled shader: " << path << '\n';
            return false;
        }

        const std::streamsize byte_count = file.tellg();
        if (byte_count <= 0 ||
            byte_count % static_cast<std::streamsize>(sizeof(std::uint32_t)) != 0)
        {
            std::cerr << "Compiled shader has an invalid SPIR-V byte size: "
                      << path << '\n';
            return false;
        }

        output.resize(static_cast<std::size_t>(byte_count) / sizeof(std::uint32_t));
        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(output.data()), byte_count))
        {
            std::cerr << "Could not read compiled shader: " << path << '\n';
            output.clear();
            return false;
        }

        return true;
    };

    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    const std::string shaderDirectory = resolve_shader_directory();
    if (!load_spirv(shaderDirectory + "/debug_lines.vert.spv", vertexCode) ||
        !load_spirv(shaderDirectory + "/debug_lines.frag.spv", fragmentCode))
    {
        return false;
    }

    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    if (!create_shader_module(vertexCode, vertexModule) ||
        !create_shader_module(fragmentCode, fragmentModule))
    {
        if (vertexModule != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device_, vertexModule, nullptr);
        }
        if (fragmentModule != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device_, fragmentModule, nullptr);
        }
        return false;
    }

    constexpr char entryPoint[] = "main";
    std::array<VkPipelineShaderStageCreateInfo, 2> shaderStages{};
    shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shaderStages[0].module = vertexModule;
    shaderStages[0].pName = entryPoint;
    shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shaderStages[1].module = fragmentModule;
    shaderStages[1].pName = entryPoint;

    const VkVertexInputBindingDescription vertexBinding{
        0, static_cast<std::uint32_t>(sizeof(DebugVertex)), VK_VERTEX_INPUT_RATE_VERTEX
    };
    const std::array<VkVertexInputAttributeDescription, 2> vertexAttributes{{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(DebugVertex, position))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(DebugVertex, color))}
    }};

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(vertexAttributes.size());
    vertexInput.pVertexAttributeDescriptions = vertexAttributes.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.depthClampEnable = VK_FALSE;
    rasterization.rasterizerDiscardEnable = VK_FALSE;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.depthBiasEnable = VK_FALSE;
    rasterization.lineWidth = 1.0F;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.blendEnable = VK_FALSE;
    colorBlendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &colorBlendAttachment;

    constexpr std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPushConstantRange cameraRange{};
    cameraRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    cameraRange.offset = 0;
    cameraRange.size = 32U * sizeof(float);

    const std::array<VkDescriptorSetLayout, 2> descriptorLayouts{
        meshDescriptorSetLayout_,
        meshSkinningDescriptorSetLayout_
    };
    if (descriptorLayouts[0] == VK_NULL_HANDLE ||
        descriptorLayouts[1] == VK_NULL_HANDLE)
    {
        std::cerr << "Graphics pipelines require both material and skinning descriptor layouts.\n";
        vkDestroyShaderModule(device_, vertexModule, nullptr);
        vkDestroyShaderModule(device_, fragmentModule, nullptr);
        return false;
    }

    VkPipelineLayoutCreateInfo layoutInfo{};
    layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutInfo.setLayoutCount = static_cast<std::uint32_t>(descriptorLayouts.size());
    layoutInfo.pSetLayouts = descriptorLayouts.data();
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &cameraRange;

    VkResult result = vkCreatePipelineLayout(
        device_, &layoutInfo, nullptr, &graphicsPipelineLayout_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreatePipelineLayout failed with VkResult " << result << '\n';
        vkDestroyShaderModule(device_, vertexModule, nullptr);
        vkDestroyShaderModule(device_, fragmentModule, nullptr);
        return false;
    }

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = static_cast<std::uint32_t>(shaderStages.size());
    pipelineInfo.pStages = shaderStages.data();
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = graphicsPipelineLayout_;
    pipelineInfo.renderPass = renderPass_;
    pipelineInfo.subpass = 0;

    result = vkCreateGraphicsPipelines(
        device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &graphicsPipeline_);

    vkDestroyShaderModule(device_, vertexModule, nullptr);
    vkDestroyShaderModule(device_, fragmentModule, nullptr);

    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateGraphicsPipelines failed with VkResult " << result << '\n';
        cleanup_graphics_pipeline();
        return false;
    }

    return true;
}


bool VulkanRenderer::create_mesh_pipeline()
{
    const auto load_spirv = [](const std::string& path,
                               std::vector<std::uint32_t>& output) -> bool
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file)
        {
            std::cerr << "Cannot open compiled mesh shader: " << path << '\n';
            return false;
        }

        const std::streamsize byte_count = file.tellg();
        if (byte_count <= 0 ||
            byte_count % static_cast<std::streamsize>(sizeof(std::uint32_t)) != 0)
        {
            std::cerr << "Compiled mesh shader has an invalid SPIR-V size: "
                      << path << '\n';
            return false;
        }

        output.resize(static_cast<std::size_t>(byte_count) / sizeof(std::uint32_t));
        file.seekg(0, std::ios::beg);
        if (!file.read(reinterpret_cast<char*>(output.data()), byte_count))
        {
            std::cerr << "Could not read compiled mesh shader: " << path << '\n';
            output.clear();
            return false;
        }
        return true;
    };

    if (graphicsPipelineLayout_ == VK_NULL_HANDLE)
    {
        std::cerr << "Mesh pipeline requires the scene pipeline layout.\n";
        return false;
    }

    const std::string shaderDirectory = resolve_shader_directory();
    std::vector<std::uint32_t> vertexCode;
    std::vector<std::uint32_t> fragmentCode;
    if (!load_spirv(shaderDirectory + "/bird_mesh.vert.spv", vertexCode) ||
        !load_spirv(shaderDirectory + "/bird_mesh.frag.spv", fragmentCode))
    {
        return false;
    }

    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule fragmentModule = VK_NULL_HANDLE;
    if (!create_shader_module(vertexCode, vertexModule) ||
        !create_shader_module(fragmentCode, fragmentModule))
    {
        if (vertexModule != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device_, vertexModule, nullptr);
        }
        if (fragmentModule != VK_NULL_HANDLE)
        {
            vkDestroyShaderModule(device_, fragmentModule, nullptr);
        }
        return false;
    }

    constexpr char entryPoint[] = "main";
    std::array<VkPipelineShaderStageCreateInfo, 2> shaderStages{};
    shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shaderStages[0].module = vertexModule;
    shaderStages[0].pName = entryPoint;
    shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shaderStages[1].module = fragmentModule;
    shaderStages[1].pName = entryPoint;

    static_assert(sizeof(assets::GltfMeshVertex) == 88U);
    static_assert(offsetof(assets::GltfMeshVertex, joints) == 64U);
    static_assert(offsetof(assets::GltfMeshVertex, weights) == 72U);
    const VkVertexInputBindingDescription vertexBinding{
        0,
        static_cast<std::uint32_t>(sizeof(assets::GltfMeshVertex)),
        VK_VERTEX_INPUT_RATE_VERTEX
    };
    const std::array<VkVertexInputAttributeDescription, 8> vertexAttributes{{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, position))},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, normal))},
        {2, 0, VK_FORMAT_R32G32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, texcoord))},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, base_color))},
        {4, 0, VK_FORMAT_R32G32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, metallic_roughness))},
        {5, 0, VK_FORMAT_R32G32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, material_options))},
        {6, 0, VK_FORMAT_R16G16B16A16_UINT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, joints))},
        {7, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<std::uint32_t>(offsetof(assets::GltfMeshVertex, weights))}
    }};

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(vertexAttributes.size());
    vertexInput.pVertexAttributeDescriptions = vertexAttributes.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterization{};
    rasterization.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterization.depthClampEnable = VK_FALSE;
    rasterization.rasterizerDiscardEnable = VK_FALSE;
    rasterization.polygonMode = VK_POLYGON_MODE_FILL;
    rasterization.cullMode = VK_CULL_MODE_NONE;
    rasterization.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterization.depthBiasEnable = VK_FALSE;
    rasterization.lineWidth = 1.0F;

    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.blendEnable = VK_FALSE;
    colorBlendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &colorBlendAttachment;

    constexpr std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = static_cast<std::uint32_t>(shaderStages.size());
    pipelineInfo.pStages = shaderStages.data();
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterization;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.pDynamicState = &dynamicState;
    pipelineInfo.layout = graphicsPipelineLayout_;
    pipelineInfo.renderPass = renderPass_;
    pipelineInfo.subpass = 0;

    const VkResult result = vkCreateGraphicsPipelines(
        device_, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &meshPipeline_);

    vkDestroyShaderModule(device_, vertexModule, nullptr);
    vkDestroyShaderModule(device_, fragmentModule, nullptr);

    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating the Vulkan static-mesh pipeline failed with VkResult "
                  << result << '\n';
        if (meshPipeline_ != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, meshPipeline_, nullptr);
            meshPipeline_ = VK_NULL_HANDLE;
        }
        return false;
    }

    return true;
}

bool VulkanRenderer::find_memory_type(
    std::uint32_t type_filter,
    VkMemoryPropertyFlags required,
    VkMemoryPropertyFlags preferred,
    std::uint32_t& memory_type_index) const noexcept
{
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);

    std::uint32_t fallback = std::numeric_limits<std::uint32_t>::max();
    for (std::uint32_t index = 0; index < memoryProperties.memoryTypeCount; ++index)
    {
        if ((type_filter & (1U << index)) == 0)
        {
            continue;
        }

        const VkMemoryPropertyFlags flags = memoryProperties.memoryTypes[index].propertyFlags;
        if ((flags & required) != required)
        {
            continue;
        }

        if ((flags & preferred) == preferred)
        {
            memory_type_index = index;
            return true;
        }

        if (fallback == std::numeric_limits<std::uint32_t>::max())
        {
            fallback = index;
        }
    }

    if (fallback == std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }

    memory_type_index = fallback;
    return true;
}

bool VulkanRenderer::create_debug_vertex_buffer()
{
    std::uint32_t birdFirstVertex = 0;
    std::uint32_t birdBodyVertexCount = 0;
    std::uint32_t leftWingFirstVertex = 0;
    std::uint32_t leftWingVertexCount = 0;
    std::uint32_t rightWingFirstVertex = 0;
    std::uint32_t rightWingVertexCount = 0;
    std::uint32_t birdTailFirstVertex = 0;
    std::uint32_t birdTailVertexCount = 0;
    const std::vector<DebugVertex> vertices = make_debug_vertices(
        birdFirstVertex,
        birdBodyVertexCount,
        leftWingFirstVertex,
        leftWingVertexCount,
        rightWingFirstVertex,
        rightWingVertexCount,
        birdTailFirstVertex,
        birdTailVertexCount);
    if (vertices.empty() ||
        vertices.size() > std::numeric_limits<std::uint32_t>::max())
    {
        std::cerr << "Debug geometry has an invalid vertex count.\n";
        return false;
    }

    const VkDeviceSize bufferSize =
        static_cast<VkDeviceSize>(vertices.size() * sizeof(DebugVertex));

    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = bufferSize;
    bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkResult result = vkCreateBuffer(
        device_, &bufferInfo, nullptr, &debugVertexBuffer_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateBuffer for debug geometry failed with VkResult "
                  << result << '\n';
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, debugVertexBuffer_, &requirements);

    std::uint32_t memoryTypeIndex = 0;
    if (!find_memory_type(
            requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            memoryTypeIndex))
    {
        std::cerr << "No host-visible Vulkan memory type is available for debug geometry.\n";
        cleanup_debug_geometry();
        return false;
    }

    VkMemoryAllocateInfo allocationInfo{};
    allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocationInfo.allocationSize = requirements.size;
    allocationInfo.memoryTypeIndex = memoryTypeIndex;

    result = vkAllocateMemory(
        device_, &allocationInfo, nullptr, &debugVertexMemory_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkAllocateMemory for debug geometry failed with VkResult "
                  << result << '\n';
        cleanup_debug_geometry();
        return false;
    }

    result = vkBindBufferMemory(device_, debugVertexBuffer_, debugVertexMemory_, 0);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkBindBufferMemory for debug geometry failed with VkResult "
                  << result << '\n';
        cleanup_debug_geometry();
        return false;
    }

    void* mapped = nullptr;
    result = vkMapMemory(device_, debugVertexMemory_, 0, VK_WHOLE_SIZE, 0, &mapped);
    if (result != VK_SUCCESS || mapped == nullptr)
    {
        std::cerr << "vkMapMemory for debug geometry failed with VkResult "
                  << result << '\n';
        cleanup_debug_geometry();
        return false;
    }

    std::memcpy(mapped, vertices.data(), static_cast<std::size_t>(bufferSize));

    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
    const bool isCoherent =
        (memoryProperties.memoryTypes[memoryTypeIndex].propertyFlags &
         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;

    if (!isCoherent)
    {
        VkMappedMemoryRange range{};
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.memory = debugVertexMemory_;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        result = vkFlushMappedMemoryRanges(device_, 1, &range);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkFlushMappedMemoryRanges for debug geometry failed with VkResult "
                      << result << '\n';
            vkUnmapMemory(device_, debugVertexMemory_);
            cleanup_debug_geometry();
            return false;
        }
    }

    vkUnmapMemory(device_, debugVertexMemory_);
    debugVertexCount_ = static_cast<std::uint32_t>(vertices.size());
    if (birdFirstVertex > debugVertexCount_)
    {
        std::cerr << "Bird debug geometry starts beyond the vertex buffer.\n";
        cleanup_debug_geometry();
        return false;
    }
    const auto range_is_valid = [vertexCount = debugVertexCount_](
        std::uint32_t first, std::uint32_t count) noexcept
    {
        return first <= vertexCount && count <= vertexCount - first;
    };
    if (!range_is_valid(birdFirstVertex, birdBodyVertexCount) ||
        !range_is_valid(leftWingFirstVertex, leftWingVertexCount) ||
        !range_is_valid(rightWingFirstVertex, rightWingVertexCount) ||
        !range_is_valid(birdTailFirstVertex, birdTailVertexCount) ||
        (birdFirstVertex % 2U) != 0U ||
        (birdBodyVertexCount % 2U) != 0U ||
        (leftWingVertexCount % 2U) != 0U ||
        (rightWingVertexCount % 2U) != 0U ||
        (birdTailVertexCount % 2U) != 0U ||
        birdFirstVertex + birdBodyVertexCount != leftWingFirstVertex ||
        leftWingFirstVertex + leftWingVertexCount != rightWingFirstVertex ||
        rightWingFirstVertex + rightWingVertexCount != birdTailFirstVertex ||
        birdTailFirstVertex + birdTailVertexCount != debugVertexCount_)
    {
        std::cerr << "Bird debug geometry contains invalid or non-contiguous line ranges.\n";
        cleanup_debug_geometry();
        return false;
    }

    birdFirstVertex_ = birdFirstVertex;
    birdBodyVertexCount_ = birdBodyVertexCount;
    leftWingFirstVertex_ = leftWingFirstVertex;
    leftWingVertexCount_ = leftWingVertexCount;
    rightWingFirstVertex_ = rightWingFirstVertex;
    rightWingVertexCount_ = rightWingVertexCount;
    birdTailFirstVertex_ = birdTailFirstVertex;
    birdTailVertexCount_ = birdTailVertexCount;
    return true;
}

bool VulkanRenderer::create_force_vertex_buffers()
{
    constexpr VkDeviceSize bufferSize = sizeof(DebugVertex) * 8U;
    for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
    {
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = bufferSize;
        bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VkResult result = vkCreateBuffer(
            device_, &bufferInfo, nullptr, &forceVertexBuffers_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Creating aerodynamic debug vertex buffer failed with VkResult "
                      << result << '\n';
            cleanup_force_vertex_buffers();
            return false;
        }

        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device_, forceVertexBuffers_[index], &requirements);

        std::uint32_t memoryTypeIndex = 0;
        if (!find_memory_type(
                requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                memoryTypeIndex))
        {
            std::cerr << "No host-visible memory type is available for aerodynamic debug data.\n";
            cleanup_force_vertex_buffers();
            return false;
        }

        VkMemoryAllocateInfo allocationInfo{};
        allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = memoryTypeIndex;

        result = vkAllocateMemory(
            device_, &allocationInfo, nullptr, &forceVertexMemories_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Allocating aerodynamic debug vertex memory failed with VkResult "
                      << result << '\n';
            cleanup_force_vertex_buffers();
            return false;
        }

        result = vkBindBufferMemory(
            device_, forceVertexBuffers_[index], forceVertexMemories_[index], 0);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Binding aerodynamic debug vertex memory failed with VkResult "
                      << result << '\n';
            cleanup_force_vertex_buffers();
            return false;
        }

        result = vkMapMemory(
            device_, forceVertexMemories_[index], 0, VK_WHOLE_SIZE, 0,
            &forceVertexMapped_[index]);
        if (result != VK_SUCCESS || forceVertexMapped_[index] == nullptr)
        {
            std::cerr << "Mapping aerodynamic debug vertex memory failed with VkResult "
                      << result << '\n';
            cleanup_force_vertex_buffers();
            return false;
        }

        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
        forceVertexMemoryCoherent_[index] =
            (memoryProperties.memoryTypes[memoryTypeIndex].propertyFlags &
             VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    }

    return true;
}

bool VulkanRenderer::update_force_vertex_buffer(std::uint32_t frame_index)
{
    if (frame_index >= kFramesInFlight)
    {
        return false;
    }

    forceVertexCounts_[frame_index] = 0;
    if (!forceVisualizationEnabled_ || !hasFlightTelemetry_ ||
        !hasLastBirdPosition_)
    {
        return true;
    }

    constexpr float forceScale = 0.25F;
    const renderer::DebugForceBatch batch =
        renderer::make_debug_force_batch(
            lastBirdPosition_, flightTelemetry_, forceScale);
    if (batch.vertex_count == 0)
    {
        return true;
    }

    if (forceVertexMapped_[frame_index] == nullptr)
    {
        std::cerr << "Aerodynamic debug vertex memory is not mapped.\n";
        return false;
    }

    const VkDeviceSize writeSize =
        static_cast<VkDeviceSize>(batch.vertex_count) * sizeof(DebugVertex);
    std::memcpy(
        forceVertexMapped_[frame_index],
        batch.vertices.data(),
        static_cast<std::size_t>(writeSize));

    if (!forceVertexMemoryCoherent_[frame_index])
    {
        VkMappedMemoryRange range{};
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.memory = forceVertexMemories_[frame_index];
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        const VkResult result = vkFlushMappedMemoryRanges(device_, 1, &range);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Flushing aerodynamic debug vertex memory failed with VkResult "
                      << result << '\n';
            return false;
        }
    }

    forceVertexCounts_[frame_index] = batch.vertex_count;
    return true;
}



bool VulkanRenderer::upload_mesh_texture(
    const assets::GltfMeshTexture& source,
    VkFormat format,
    GpuMeshTexture& destination)
{
    if (device_ == VK_NULL_HANDLE || commandPool_ == VK_NULL_HANDLE ||
        source.width == 0 || source.height == 0 ||
        source.width > 8192U || source.height > 8192U)
    {
        std::cerr << "glTF texture has invalid dimensions or renderer state.\n";
        return false;
    }

    VkPhysicalDeviceProperties deviceProperties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &deviceProperties);
    if (source.width > deviceProperties.limits.maxImageDimension2D ||
        source.height > deviceProperties.limits.maxImageDimension2D)
    {
        std::cerr << "glTF texture exceeds the selected GPU's maximum 2D image dimension.\n";
        return false;
    }

    const std::uint64_t expectedBytes =
        static_cast<std::uint64_t>(source.width) *
        static_cast<std::uint64_t>(source.height) * 4ULL;
    if (expectedBytes > 256ULL * 1024ULL * 1024ULL ||
        source.pixels.size() != expectedBytes)
    {
        std::cerr << "glTF texture pixel data has an invalid or oversized byte count.\n";
        return false;
    }

    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties(
        physicalDevice_, format, &formatProperties);
    const VkFormatFeatureFlags formatFeatures =
        formatProperties.optimalTilingFeatures;
    if ((formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) == 0)
    {
        std::cerr << "The selected GPU does not support sampling the requested RGBA8 texture format.\n";
        return false;
    }
    const bool linearFilteringSupported =
        (formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    if (!linearFilteringSupported)
    {
        std::cerr << "GPU texture format lacks linear filtering; nearest filtering will be used.\n";
    }

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    VkCommandBuffer uploadCommandBuffer = VK_NULL_HANDLE;

    const auto cleanupStaging = [&]()
    {
        if (uploadCommandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                device_, commandPool_, 1, &uploadCommandBuffer);
            uploadCommandBuffer = VK_NULL_HANDLE;
        }
        if (stagingBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, stagingBuffer, nullptr);
            stagingBuffer = VK_NULL_HANDLE;
        }
        if (stagingMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, stagingMemory, nullptr);
            stagingMemory = VK_NULL_HANDLE;
        }
    };

    VkBufferCreateInfo stagingInfo{};
    stagingInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    stagingInfo.size = static_cast<VkDeviceSize>(expectedBytes);
    stagingInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    stagingInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VkResult result = vkCreateBuffer(
        device_, &stagingInfo, nullptr, &stagingBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating image staging buffer failed with VkResult "
                  << result << '\n';
        return false;
    }

    VkMemoryRequirements stagingRequirements{};
    vkGetBufferMemoryRequirements(
        device_, stagingBuffer, &stagingRequirements);
    std::uint32_t stagingMemoryType = 0;
    if (!find_memory_type(
            stagingRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            stagingMemoryType))
    {
        std::cerr << "No host-visible memory for glTF texture staging.\n";
        cleanupStaging();
        return false;
    }

    VkMemoryAllocateInfo stagingAllocation{};
    stagingAllocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    stagingAllocation.allocationSize = stagingRequirements.size;
    stagingAllocation.memoryTypeIndex = stagingMemoryType;
    result = vkAllocateMemory(
        device_, &stagingAllocation, nullptr, &stagingMemory);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating image staging memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        return false;
    }

    result = vkBindBufferMemory(
        device_, stagingBuffer, stagingMemory, 0);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Binding image staging memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        return false;
    }

    void* mapped = nullptr;
    result = vkMapMemory(
        device_, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped);
    if (result != VK_SUCCESS || mapped == nullptr)
    {
        std::cerr << "Mapping image staging memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        return false;
    }

    std::memcpy(
        mapped, source.pixels.data(),
        static_cast<std::size_t>(expectedBytes));

    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
    const bool stagingCoherent =
        (memoryProperties.memoryTypes[stagingMemoryType].propertyFlags &
         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    if (!stagingCoherent)
    {
        VkMappedMemoryRange range{};
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.memory = stagingMemory;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        result = vkFlushMappedMemoryRanges(device_, 1, &range);
    }
    vkUnmapMemory(device_, stagingMemory);
    if (!stagingCoherent && result != VK_SUCCESS)
    {
        std::cerr << "Flushing image staging memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        return false;
    }

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = format;
    imageInfo.extent = {source.width, source.height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage =
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    result = vkCreateImage(
        device_, &imageInfo, nullptr, &destination.image);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating glTF texture image failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        return false;
    }

    VkMemoryRequirements imageRequirements{};
    vkGetImageMemoryRequirements(
        device_, destination.image, &imageRequirements);
    std::uint32_t imageMemoryType = 0;
    if (!find_memory_type(
            imageRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            imageMemoryType))
    {
        std::cerr << "No device-local memory for glTF texture image.\n";
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    VkMemoryAllocateInfo imageAllocation{};
    imageAllocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    imageAllocation.allocationSize = imageRequirements.size;
    imageAllocation.memoryTypeIndex = imageMemoryType;
    result = vkAllocateMemory(
        device_, &imageAllocation, nullptr, &destination.memory);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating glTF texture image memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    result = vkBindImageMemory(
        device_, destination.image, destination.memory, 0);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Binding glTF texture image memory failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    VkCommandBufferAllocateInfo commandAllocation{};
    commandAllocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    commandAllocation.commandPool = commandPool_;
    commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandAllocation.commandBufferCount = 1;
    result = vkAllocateCommandBuffers(
        device_, &commandAllocation, &uploadCommandBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating texture upload command buffer failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(uploadCommandBuffer, &beginInfo);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Beginning texture upload command buffer failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = destination.image;
    toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    toTransfer.subresourceRange.baseMipLevel = 0;
    toTransfer.subresourceRange.levelCount = 1;
    toTransfer.subresourceRange.baseArrayLayer = 0;
    toTransfer.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(
        uploadCommandBuffer,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        0,
        0, nullptr,
        0, nullptr,
        1, &toTransfer);

    VkBufferImageCopy copyRegion{};
    copyRegion.bufferOffset = 0;
    copyRegion.bufferRowLength = 0;
    copyRegion.bufferImageHeight = 0;
    copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copyRegion.imageSubresource.mipLevel = 0;
    copyRegion.imageSubresource.baseArrayLayer = 0;
    copyRegion.imageSubresource.layerCount = 1;
    copyRegion.imageOffset = {0, 0, 0};
    copyRegion.imageExtent = {source.width, source.height, 1};
    vkCmdCopyBufferToImage(
        uploadCommandBuffer,
        stagingBuffer,
        destination.image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        1,
        &copyRegion);

    VkImageMemoryBarrier toShader{};
    toShader.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toShader.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toShader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toShader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toShader.image = destination.image;
    toShader.subresourceRange = toTransfer.subresourceRange;
    vkCmdPipelineBarrier(
        uploadCommandBuffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0,
        0, nullptr,
        0, nullptr,
        1, &toShader);

    result = vkEndCommandBuffer(uploadCommandBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Ending texture upload command buffer failed with VkResult "
                  << result << '\n';
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &uploadCommandBuffer;
    result = vkQueueSubmit(
        graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE);
    if (result == VK_SUCCESS)
    {
        result = vkQueueWaitIdle(graphicsQueue_);
    }
    if (result != VK_SUCCESS)
    {
        std::cerr << "Uploading glTF texture pixels failed with VkResult "
                  << result << '\n';
        static_cast<void>(vkDeviceWaitIdle(device_));
        cleanupStaging();
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    vkFreeCommandBuffers(
        device_, commandPool_, 1, &uploadCommandBuffer);
    uploadCommandBuffer = VK_NULL_HANDLE;
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    stagingBuffer = VK_NULL_HANDLE;
    vkFreeMemory(device_, stagingMemory, nullptr);
    stagingMemory = VK_NULL_HANDLE;

    VkImageViewCreateInfo viewInfo{};
    viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewInfo.image = destination.image;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = format;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    result = vkCreateImageView(
        device_, &viewInfo, nullptr, &destination.view);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating glTF texture image view failed with VkResult "
                  << result << '\n';
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    const auto to_filter = [linearFilteringSupported](
        std::int32_t filter) noexcept
    {
        const bool requestsLinear =
            filter == 9729 || filter == 9985 || filter == 9987;
        if (requestsLinear && !linearFilteringSupported)
        {
            return VK_FILTER_NEAREST;
        }
        return filter == 9728 || filter == 9984 || filter == 9986
            ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    };
    const auto to_address_mode = [](std::int32_t mode) noexcept
    {
        switch (mode)
        {
        case 33071: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case 33648: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case 10497:
        default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        }
    };

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = to_filter(source.mag_filter);
    samplerInfo.minFilter = to_filter(source.min_filter);
    samplerInfo.mipmapMode =
        linearFilteringSupported &&
        (source.min_filter == 9986 || source.min_filter == 9987)
            ? VK_SAMPLER_MIPMAP_MODE_LINEAR
            : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerInfo.addressModeU = to_address_mode(source.wrap_s);
    samplerInfo.addressModeV = to_address_mode(source.wrap_t);
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.mipLodBias = 0.0F;
    samplerInfo.anisotropyEnable = VK_FALSE;
    samplerInfo.maxAnisotropy = 1.0F;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;
    samplerInfo.minLod = 0.0F;
    samplerInfo.maxLod = 0.0F;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;

    result = vkCreateSampler(
        device_, &samplerInfo, nullptr, &destination.sampler);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating glTF texture sampler failed with VkResult "
                  << result << '\n';
        cleanup_gpu_mesh_texture(destination);
        return false;
    }

    destination.valid = true;
    return true;
}

bool VulkanRenderer::create_mesh_material_descriptors(
    const assets::GltfMeshData& mesh,
    const std::vector<GpuMeshTexture>& base_color_textures,
    const std::vector<GpuMeshTexture>& metallic_roughness_textures,
    VkDescriptorPool& descriptor_pool,
    std::vector<VkDescriptorSet>& descriptor_sets)
{
    if (meshDescriptorSetLayout_ == VK_NULL_HANDLE ||
        base_color_textures.empty() ||
        metallic_roughness_textures.empty())
    {
        std::cerr << "Mesh material descriptors require a layout and fallback textures.\n";
        return false;
    }

    const std::size_t materialCount =
        std::max<std::size_t>(mesh.materials.size(), 1U);
    if (materialCount > std::numeric_limits<std::uint32_t>::max() / 2U)
    {
        std::cerr << "Static mesh contains too many materials.\n";
        return false;
    }

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount =
        static_cast<std::uint32_t>(materialCount * 2U);

    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = static_cast<std::uint32_t>(materialCount);
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;
    VkResult result = vkCreateDescriptorPool(
        device_, &poolInfo, nullptr, &descriptor_pool);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating mesh material descriptor pool failed with VkResult "
                  << result << '\n';
        return false;
    }

    std::vector<VkDescriptorSetLayout> layouts(
        materialCount, meshDescriptorSetLayout_);
    descriptor_sets.resize(materialCount, VK_NULL_HANDLE);

    VkDescriptorSetAllocateInfo allocation{};
    allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocation.descriptorPool = descriptor_pool;
    allocation.descriptorSetCount = static_cast<std::uint32_t>(materialCount);
    allocation.pSetLayouts = layouts.data();
    result = vkAllocateDescriptorSets(
        device_, &allocation, descriptor_sets.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating mesh material descriptor sets failed with VkResult "
                  << result << '\n';
        return false;
    }

    const std::uint32_t fallbackBase =
        static_cast<std::uint32_t>(base_color_textures.size() - 1U);
    const std::uint32_t fallbackMetallic =
        static_cast<std::uint32_t>(metallic_roughness_textures.size() - 1U);

    for (std::size_t index = 0; index < materialCount; ++index)
    {
        const assets::GltfMeshMaterial material =
            mesh.materials.empty() ? assets::GltfMeshMaterial{}
                                   : mesh.materials[index];

        const std::uint32_t baseIndex =
            material.base_color_texture == assets::kNoGltfTexture
                ? fallbackBase : material.base_color_texture;
        const std::uint32_t metallicIndex =
            material.metallic_roughness_texture == assets::kNoGltfTexture
                ? fallbackMetallic : material.metallic_roughness_texture;

        if (baseIndex >= base_color_textures.size() ||
            metallicIndex >= metallic_roughness_textures.size() ||
            !base_color_textures[baseIndex].valid ||
            !metallic_roughness_textures[metallicIndex].valid)
        {
            std::cerr << "A glTF material references a texture that was not uploaded.\n";
            return false;
        }

        const std::array<VkDescriptorImageInfo, 2> imageInfos{{
            {base_color_textures[baseIndex].sampler,
             base_color_textures[baseIndex].view,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            {metallic_roughness_textures[metallicIndex].sampler,
             metallic_roughness_textures[metallicIndex].view,
             VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
        }};

        std::array<VkWriteDescriptorSet, 2> writes{};
        for (std::uint32_t binding = 0; binding < writes.size(); ++binding)
        {
            writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[binding].dstSet = descriptor_sets[index];
            writes[binding].dstBinding = binding;
            writes[binding].dstArrayElement = 0;
            writes[binding].descriptorCount = 1;
            writes[binding].descriptorType =
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            writes[binding].pImageInfo = &imageInfos[binding];
        }
        vkUpdateDescriptorSets(
            device_,
            static_cast<std::uint32_t>(writes.size()),
            writes.data(),
            0,
            nullptr);
    }

    return true;
}
bool VulkanRenderer::create_mesh_skinning_resources(
    const assets::GltfMeshData& mesh)
{
    cleanup_mesh_skinning_resources();

    constexpr std::size_t kMaximumJointsPerSkin = 256U;
    constexpr VkDeviceSize kBytesPerJointMatrix = sizeof(float) * 16U;
    constexpr VkDeviceSize kPaletteRange =
        kMaximumJointsPerSkin * kBytesPerJointMatrix;
    constexpr VkDeviceSize kMaximumPaletteBufferBytes =
        64ULL * 1024ULL * 1024ULL;

    if (meshSkinningDescriptorSetLayout_ == VK_NULL_HANDLE ||
        meshPrimitives_.size() > 4096U)
    {
        std::cerr << "Skinning resources require the descriptor layout and at most 4096 mesh primitives.\n";
        return false;
    }

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &properties);
    if (properties.limits.maxStorageBufferRange < kPaletteRange)
    {
        std::cerr << "The selected GPU's storage-buffer range is too small for 256 joint matrices.\n";
        return false;
    }

    const VkDeviceSize alignment = std::max<VkDeviceSize>(
        1U, properties.limits.minStorageBufferOffsetAlignment);
    if (alignment > std::numeric_limits<VkDeviceSize>::max() - (kPaletteRange - 1U))
    {
        std::cerr << "The Vulkan storage-buffer alignment overflows the skin palette stride.\n";
        return false;
    }
    meshSkinPaletteStride_ =
        ((kPaletteRange + alignment - 1U) / alignment) * alignment;

    const std::size_t slot_count = std::max<std::size_t>(
        meshPrimitives_.size(), 1U);
    if (meshSkinPaletteStride_ == 0 ||
        slot_count > kMaximumPaletteBufferBytes / meshSkinPaletteStride_)
    {
        std::cerr << "The model requires more than 64 MiB of per-frame skin palette storage.\n";
        cleanup_mesh_skinning_resources();
        return false;
    }

    meshSkinPaletteBufferSize_ =
        static_cast<VkDeviceSize>(slot_count) * meshSkinPaletteStride_;
    if (meshSkinPaletteBufferSize_ > std::numeric_limits<std::uint32_t>::max())
    {
        std::cerr << "Skin palette dynamic offsets exceed Vulkan's 32-bit offset range.\n";
        cleanup_mesh_skinning_resources();
        return false;
    }

    constexpr std::array<float, 16> identity{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };

    meshSkinPaletteDynamicOffsets_.resize(meshPrimitives_.size());
    meshSkinPaletteJointCounts_.resize(meshPrimitives_.size(), 0U);
    meshSkinPalettes_.resize(meshPrimitives_.size());

    for (std::size_t index = 0; index < meshPrimitives_.size(); ++index)
    {
        const VkDeviceSize byte_offset =
            static_cast<VkDeviceSize>(index) * meshSkinPaletteStride_;
        if (byte_offset > std::numeric_limits<std::uint32_t>::max())
        {
            std::cerr << "A skin palette offset exceeds Vulkan's dynamic-offset range.\n";
            cleanup_mesh_skinning_resources();
            return false;
        }
        meshSkinPaletteDynamicOffsets_[index] =
            static_cast<std::uint32_t>(byte_offset);

        const std::uint32_t skin_index = meshPrimitives_[index].skin_index;
        if (skin_index == assets::kNoGltfSkin)
        {
            continue;
        }
        if (skin_index >= mesh.skins.size())
        {
            std::cerr << "A mesh primitive references a skin outside the imported model.\n";
            cleanup_mesh_skinning_resources();
            return false;
        }

        const assets::GltfMeshSkin& skin = mesh.skins[skin_index];
        if (skin.joint_node_indices.empty() ||
            skin.joint_node_indices.size() > kMaximumJointsPerSkin ||
            skin.inverse_bind_matrices.size() != skin.joint_node_indices.size())
        {
            std::cerr << "A mesh skin has an invalid joint or inverse-bind-matrix count.\n";
            cleanup_mesh_skinning_resources();
            return false;
        }

        meshSkinPaletteJointCounts_[index] = skin.joint_node_indices.size();
        meshSkinPalettes_[index].assign(
            skin.joint_node_indices.size(), identity);
    }

    for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame)
    {
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = meshSkinPaletteBufferSize_;
        bufferInfo.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VkResult result = vkCreateBuffer(
            device_, &bufferInfo, nullptr, &meshSkinPaletteBuffers_[frame]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Creating the Vulkan skin palette buffer failed with VkResult "
                      << result << '\n';
            cleanup_mesh_skinning_resources();
            return false;
        }

        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(
            device_, meshSkinPaletteBuffers_[frame], &requirements);

        std::uint32_t memory_type = 0;
        if (!find_memory_type(
                requirements.memoryTypeBits,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                memory_type))
        {
            std::cerr << "No host-visible Vulkan memory type is available for skin palettes.\n";
            cleanup_mesh_skinning_resources();
            return false;
        }

        VkMemoryAllocateInfo allocationInfo{};
        allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = memory_type;

        result = vkAllocateMemory(
            device_, &allocationInfo, nullptr, &meshSkinPaletteMemories_[frame]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Allocating Vulkan skin palette memory failed with VkResult "
                      << result << '\n';
            cleanup_mesh_skinning_resources();
            return false;
        }

        result = vkBindBufferMemory(
            device_,
            meshSkinPaletteBuffers_[frame],
            meshSkinPaletteMemories_[frame],
            0);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Binding Vulkan skin palette memory failed with VkResult "
                      << result << '\n';
            cleanup_mesh_skinning_resources();
            return false;
        }

        result = vkMapMemory(
            device_,
            meshSkinPaletteMemories_[frame],
            0,
            VK_WHOLE_SIZE,
            0,
            &meshSkinPaletteMapped_[frame]);
        if (result != VK_SUCCESS || meshSkinPaletteMapped_[frame] == nullptr)
        {
            std::cerr << "Mapping Vulkan skin palette memory failed with VkResult "
                      << result << '\n';
            cleanup_mesh_skinning_resources();
            return false;
        }

        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
        meshSkinPaletteMemoryCoherent_[frame] =
            (memoryProperties.memoryTypes[memory_type].propertyFlags &
             VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    }

    const VkDescriptorPoolSize poolSize{
        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC,
        kFramesInFlight
    };
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = kFramesInFlight;
    poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &poolSize;

    VkResult result = vkCreateDescriptorPool(
        device_, &poolInfo, nullptr, &meshSkinningDescriptorPool_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Creating the skin palette descriptor pool failed with VkResult "
                  << result << '\n';
        cleanup_mesh_skinning_resources();
        return false;
    }

    std::array<VkDescriptorSetLayout, kFramesInFlight> layouts{};
    layouts.fill(meshSkinningDescriptorSetLayout_);
    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = meshSkinningDescriptorPool_;
    allocateInfo.descriptorSetCount = kFramesInFlight;
    allocateInfo.pSetLayouts = layouts.data();

    result = vkAllocateDescriptorSets(
        device_, &allocateInfo, meshSkinningDescriptorSets_.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating per-frame skin palette descriptor sets failed with VkResult "
                  << result << '\n';
        cleanup_mesh_skinning_resources();
        return false;
    }

    for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame)
    {
        VkDescriptorBufferInfo bufferInfo{};
        bufferInfo.buffer = meshSkinPaletteBuffers_[frame];
        bufferInfo.offset = 0;
        bufferInfo.range = kPaletteRange;

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = meshSkinningDescriptorSets_[frame];
        write.dstBinding = 0;
        write.dstArrayElement = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
        write.pBufferInfo = &bufferInfo;

        vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
        if (!update_mesh_skinning_buffer(frame))
        {
            cleanup_mesh_skinning_resources();
            return false;
        }
    }

    return true;
}

bool VulkanRenderer::update_mesh_skinning_buffer(std::uint32_t frame_index)
{
    if (!staticMeshLoaded_)
    {
        return true;
    }
    if (frame_index >= kFramesInFlight ||
        meshSkinPaletteMapped_[frame_index] == nullptr ||
        meshSkinPaletteBufferSize_ == 0 ||
        meshSkinPalettes_.size() != meshSkinPaletteDynamicOffsets_.size())
    {
        std::cerr << "Skin palette frame buffer is not initialized.\n";
        return false;
    }

    std::memset(
        meshSkinPaletteMapped_[frame_index],
        0,
        static_cast<std::size_t>(meshSkinPaletteBufferSize_));

    auto* destination =
        static_cast<std::byte*>(meshSkinPaletteMapped_[frame_index]);
    for (std::size_t index = 0; index < meshSkinPalettes_.size(); ++index)
    {
        const auto& palette = meshSkinPalettes_[index];
        if (palette.empty())
        {
            continue;
        }
        if (palette.size() > 256U)
        {
            std::cerr << "A skin palette exceeds the 256-joint GPU limit.\n";
            return false;
        }

        const std::size_t byte_offset =
            meshSkinPaletteDynamicOffsets_[index];
        const std::size_t byte_count =
            palette.size() * sizeof(std::array<float, 16>);
        if (byte_offset > meshSkinPaletteBufferSize_ ||
            byte_count > meshSkinPaletteBufferSize_ - byte_offset)
        {
            std::cerr << "A skin palette write exceeds the mapped GPU buffer.\n";
            return false;
        }
        std::memcpy(destination + byte_offset, palette.data(), byte_count);
    }

    if (!meshSkinPaletteMemoryCoherent_[frame_index])
    {
        VkMappedMemoryRange range{};
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.memory = meshSkinPaletteMemories_[frame_index];
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        const VkResult result =
            vkFlushMappedMemoryRanges(device_, 1, &range);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Flushing Vulkan skin palette memory failed with VkResult "
                      << result << '\n';
            return false;
        }
    }

    return true;
}

bool VulkanRenderer::set_skinning_palettes(
    const std::vector<std::vector<std::array<float, 16>>>& palettes)
{
    if (!staticMeshLoaded_ ||
        palettes.size() != meshSkinPaletteJointCounts_.size() ||
        palettes.size() != meshPrimitives_.size())
    {
        return false;
    }

    for (std::size_t primitive_index = 0;
         primitive_index < palettes.size(); ++primitive_index)
    {
        if (palettes[primitive_index].size() !=
            meshSkinPaletteJointCounts_[primitive_index])
        {
            return false;
        }
        for (const auto& matrix : palettes[primitive_index])
        {
            for (float value : matrix)
            {
                if (!std::isfinite(value))
                {
                    return false;
                }
            }
        }
    }

    meshSkinPalettes_ = palettes;
    return true;
}

bool VulkanRenderer::upload_static_mesh(const assets::GltfMeshData& mesh)
{
    if (!initialized_ || device_ == VK_NULL_HANDLE ||
        commandPool_ == VK_NULL_HANDLE)
    {
        std::cerr << "Static mesh upload requires an initialized renderer.\n";
        return false;
    }

    constexpr std::size_t kMaximumGpuMeshVertices = 4U * 1024U * 1024U;
    constexpr std::size_t kMaximumGpuMeshIndices = 12U * 1024U * 1024U;
    if (mesh.vertices.empty() || mesh.indices.empty() ||
        mesh.vertices.size() > kMaximumGpuMeshVertices ||
        mesh.indices.size() > kMaximumGpuMeshIndices ||
        (mesh.indices.size() % 3U) != 0U ||
        mesh.indices.size() > std::numeric_limits<std::uint32_t>::max())
    {
        std::cerr << "Static mesh has an invalid vertex or triangle index count.\n";
        return false;
    }

    for (const assets::GltfMeshVertex& vertex : mesh.vertices)
    {
        for (const float value : vertex.position)
        {
            if (!std::isfinite(value))
            {
                std::cerr << "Static mesh contains a non-finite position.\n";
                return false;
            }
        }
        for (const float value : vertex.normal)
        {
            if (!std::isfinite(value))
            {
                std::cerr << "Static mesh contains a non-finite normal.\n";
                return false;
            }
        }
        for (const float value : vertex.texcoord)
        {
            if (!std::isfinite(value))
            {
                std::cerr << "Static mesh contains a non-finite texture coordinate.\n";
                return false;
            }
        }
        for (const float value : vertex.base_color)
        {
            if (!std::isfinite(value) || value < 0.0F || value > 1.0F)
            {
                std::cerr << "Static mesh contains an invalid base-color factor.\n";
                return false;
            }
        }
        for (const float value : vertex.metallic_roughness)
        {
            if (!std::isfinite(value) || value < 0.0F || value > 1.0F)
            {
                std::cerr << "Static mesh contains an invalid metallic-roughness factor.\n";
                return false;
            }
        }
        for (const float value : vertex.material_options)
        {
            if (!std::isfinite(value) || value < 0.0F || value > 1.0F)
            {
                std::cerr << "Static mesh contains invalid alpha material options.\n";
                return false;
            }
        }
    }
    for (const std::uint32_t index : mesh.indices)
    {
        if (index >= mesh.vertices.size())
        {
            std::cerr << "Static mesh index references a missing vertex.\n";
            return false;
        }
    }

    static_assert(sizeof(assets::GltfMeshVertex) == 88U);
    const VkDeviceSize vertexBytes =
        static_cast<VkDeviceSize>(mesh.vertices.size()) *
        static_cast<VkDeviceSize>(sizeof(assets::GltfMeshVertex));
    const VkDeviceSize indexBytes =
        static_cast<VkDeviceSize>(mesh.indices.size()) *
        static_cast<VkDeviceSize>(sizeof(std::uint32_t));
    if (vertexBytes == 0 || indexBytes == 0 ||
        vertexBytes > std::numeric_limits<VkDeviceSize>::max() - indexBytes)
    {
        std::cerr << "Static mesh buffer size overflowed.\n";
        return false;
    }
    const VkDeviceSize stagingBytes = vertexBytes + indexBytes;

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    VkBuffer nextVertexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory nextVertexMemory = VK_NULL_HANDLE;
    VkBuffer nextIndexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory nextIndexMemory = VK_NULL_HANDLE;
    VkCommandBuffer uploadCommandBuffer = VK_NULL_HANDLE;
    VkDescriptorPool nextDescriptorPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> nextDescriptorSets;
    std::vector<GpuMeshTexture> nextBaseColorTextures;
    std::vector<GpuMeshTexture> nextMetallicRoughnessTextures;
    std::vector<assets::GltfMeshPrimitive> nextPrimitives;

    const auto destroy_upload_resources = [&]()
    {
        if (uploadCommandBuffer != VK_NULL_HANDLE)
        {
            vkFreeCommandBuffers(
                device_, commandPool_, 1, &uploadCommandBuffer);
            uploadCommandBuffer = VK_NULL_HANDLE;
        }
        if (stagingBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, stagingBuffer, nullptr);
            stagingBuffer = VK_NULL_HANDLE;
        }
        if (stagingMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, stagingMemory, nullptr);
            stagingMemory = VK_NULL_HANDLE;
        }
        if (nextVertexBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, nextVertexBuffer, nullptr);
            nextVertexBuffer = VK_NULL_HANDLE;
        }
        if (nextVertexMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, nextVertexMemory, nullptr);
            nextVertexMemory = VK_NULL_HANDLE;
        }
        if (nextIndexBuffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, nextIndexBuffer, nullptr);
            nextIndexBuffer = VK_NULL_HANDLE;
        }
        if (nextIndexMemory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, nextIndexMemory, nullptr);
            nextIndexMemory = VK_NULL_HANDLE;
        }
        if (nextDescriptorPool != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorPool(device_, nextDescriptorPool, nullptr);
            nextDescriptorPool = VK_NULL_HANDLE;
        }
        nextDescriptorSets.clear();
        for (GpuMeshTexture& texture : nextBaseColorTextures)
        {
            cleanup_gpu_mesh_texture(texture);
        }
        for (GpuMeshTexture& texture : nextMetallicRoughnessTextures)
        {
            cleanup_gpu_mesh_texture(texture);
        }
        nextBaseColorTextures.clear();
        nextMetallicRoughnessTextures.clear();
        nextPrimitives.clear();
    };

    const auto create_buffer = [this](
        VkDeviceSize size,
        VkBufferUsageFlags usage,
        VkMemoryPropertyFlags required,
        VkMemoryPropertyFlags preferred,
        VkBuffer& buffer,
        VkDeviceMemory& memory,
        std::uint32_t& allocatedMemoryTypeIndex) -> bool
    {
        VkBufferCreateInfo bufferInfo{};
        bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferInfo.size = size;
        bufferInfo.usage = usage;
        bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

        VkResult result = vkCreateBuffer(
            device_, &bufferInfo, nullptr, &buffer);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateBuffer for static mesh failed with VkResult "
                      << result << '\n';
            return false;
        }

        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device_, buffer, &requirements);

        std::uint32_t memoryTypeIndex = 0;
        if (!find_memory_type(
                requirements.memoryTypeBits, required, preferred,
                memoryTypeIndex))
        {
            std::cerr << "No compatible Vulkan memory type for static mesh.\n";
            vkDestroyBuffer(device_, buffer, nullptr);
            buffer = VK_NULL_HANDLE;
            return false;
        }

        allocatedMemoryTypeIndex = memoryTypeIndex;

        VkMemoryAllocateInfo allocationInfo{};
        allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = memoryTypeIndex;

        result = vkAllocateMemory(
            device_, &allocationInfo, nullptr, &memory);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Allocating static mesh memory failed with VkResult "
                      << result << '\n';
            vkDestroyBuffer(device_, buffer, nullptr);
            buffer = VK_NULL_HANDLE;
            return false;
        }

        result = vkBindBufferMemory(device_, buffer, memory, 0);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Binding static mesh memory failed with VkResult "
                      << result << '\n';
            vkDestroyBuffer(device_, buffer, nullptr);
            vkFreeMemory(device_, memory, nullptr);
            buffer = VK_NULL_HANDLE;
            memory = VK_NULL_HANDLE;
            return false;
        }
        return true;
    };

    std::uint32_t stagingMemoryType = 0;
    if (!create_buffer(
            stagingBytes,
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            stagingBuffer,
            stagingMemory,
            stagingMemoryType))
    {
        destroy_upload_resources();
        return false;
    }

    void* mapped = nullptr;
    VkResult result = vkMapMemory(
        device_, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mapped);
    if (result != VK_SUCCESS || mapped == nullptr)
    {
        std::cerr << "Mapping static mesh staging memory failed with VkResult "
                  << result << '\n';
        destroy_upload_resources();
        return false;
    }

    auto* stagingBytesData = static_cast<std::byte*>(mapped);
    std::memcpy(
        stagingBytesData,
        mesh.vertices.data(),
        static_cast<std::size_t>(vertexBytes));
    std::memcpy(
        stagingBytesData + vertexBytes,
        mesh.indices.data(),
        static_cast<std::size_t>(indexBytes));

    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
    const bool stagingCoherent =
        (memoryProperties.memoryTypes[stagingMemoryType].propertyFlags &
         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
    if (!stagingCoherent)
    {
        VkMappedMemoryRange range{};
        range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
        range.memory = stagingMemory;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        result = vkFlushMappedMemoryRanges(device_, 1, &range);
    }
    vkUnmapMemory(device_, stagingMemory);
    if (!stagingCoherent && result != VK_SUCCESS)
    {
        std::cerr << "Flushing static mesh staging memory failed with VkResult "
                  << result << '\n';
        destroy_upload_resources();
        return false;
    }

    std::uint32_t nextVertexMemoryType = 0;
    std::uint32_t nextIndexMemoryType = 0;
    if (!create_buffer(
            vertexBytes,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            nextVertexBuffer,
            nextVertexMemory,
            nextVertexMemoryType) ||
        !create_buffer(
            indexBytes,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
            nextIndexBuffer,
            nextIndexMemory,
            nextIndexMemoryType))
    {
        destroy_upload_resources();
        return false;
    }

    VkCommandBufferAllocateInfo commandAllocation{};
    commandAllocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    commandAllocation.commandPool = commandPool_;
    commandAllocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandAllocation.commandBufferCount = 1;
    result = vkAllocateCommandBuffers(
        device_, &commandAllocation, &uploadCommandBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Allocating static mesh upload command buffer failed with VkResult "
                  << result << '\n';
        destroy_upload_resources();
        return false;
    }

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(uploadCommandBuffer, &beginInfo);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Beginning static mesh upload command buffer failed with VkResult "
                  << result << '\n';
        destroy_upload_resources();
        return false;
    }

    VkBufferCopy vertexCopy{};
    vertexCopy.srcOffset = 0;
    vertexCopy.dstOffset = 0;
    vertexCopy.size = vertexBytes;
    vkCmdCopyBuffer(
        uploadCommandBuffer, stagingBuffer, nextVertexBuffer, 1, &vertexCopy);

    VkBufferCopy indexCopy{};
    indexCopy.srcOffset = vertexBytes;
    indexCopy.dstOffset = 0;
    indexCopy.size = indexBytes;
    vkCmdCopyBuffer(
        uploadCommandBuffer, stagingBuffer, nextIndexBuffer, 1, &indexCopy);

    std::array<VkBufferMemoryBarrier, 2> bufferBarriers{};
    bufferBarriers[0].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    bufferBarriers[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    bufferBarriers[0].dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
    bufferBarriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bufferBarriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bufferBarriers[0].buffer = nextVertexBuffer;
    bufferBarriers[0].offset = 0;
    bufferBarriers[0].size = vertexBytes;

    bufferBarriers[1].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
    bufferBarriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    bufferBarriers[1].dstAccessMask = VK_ACCESS_INDEX_READ_BIT;
    bufferBarriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bufferBarriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    bufferBarriers[1].buffer = nextIndexBuffer;
    bufferBarriers[1].offset = 0;
    bufferBarriers[1].size = indexBytes;

    vkCmdPipelineBarrier(
        uploadCommandBuffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
        0,
        0,
        nullptr,
        static_cast<std::uint32_t>(bufferBarriers.size()),
        bufferBarriers.data(),
        0,
        nullptr);

    result = vkEndCommandBuffer(uploadCommandBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "Ending static mesh upload command buffer failed with VkResult "
                  << result << '\n';
        destroy_upload_resources();
        return false;
    }

    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &uploadCommandBuffer;
    result = vkQueueSubmit(graphicsQueue_, 1, &submitInfo, VK_NULL_HANDLE);
    if (result == VK_SUCCESS)
    {
        result = vkQueueWaitIdle(graphicsQueue_);
    }
    if (result != VK_SUCCESS)
    {
        std::cerr << "Uploading static mesh to the GPU failed with VkResult "
                  << result << '\n';
        static_cast<void>(vkDeviceWaitIdle(device_));
        destroy_upload_resources();
        return false;
    }

    vkFreeCommandBuffers(device_, commandPool_, 1, &uploadCommandBuffer);
    uploadCommandBuffer = VK_NULL_HANDLE;
    vkDestroyBuffer(device_, stagingBuffer, nullptr);
    stagingBuffer = VK_NULL_HANDLE;
    vkFreeMemory(device_, stagingMemory, nullptr);
    stagingMemory = VK_NULL_HANDLE;

    const std::size_t materialCount =
        std::max<std::size_t>(mesh.materials.size(), 1U);
    if (materialCount > 4096U || mesh.textures.size() > 4096U)
    {
        std::cerr << "Static mesh exceeds the material or texture count limit.\n";
        destroy_upload_resources();
        return false;
    }

    std::vector<std::uint8_t> usesBaseColorTexture(mesh.textures.size(), 0U);
    std::vector<std::uint8_t> usesMetallicRoughnessTexture(mesh.textures.size(), 0U);
    for (const assets::GltfMeshMaterial& material : mesh.materials)
    {
        if (material.base_color_texture != assets::kNoGltfTexture)
        {
            if (material.base_color_texture >= mesh.textures.size())
            {
                std::cerr << "Material references an invalid base-color texture index.\n";
                destroy_upload_resources();
                return false;
            }
            usesBaseColorTexture[material.base_color_texture] = 1U;
        }
        if (material.metallic_roughness_texture != assets::kNoGltfTexture)
        {
            if (material.metallic_roughness_texture >= mesh.textures.size())
            {
                std::cerr << "Material references an invalid metallic-roughness texture index.\n";
                destroy_upload_resources();
                return false;
            }
            usesMetallicRoughnessTexture[
                material.metallic_roughness_texture] = 1U;
        }
    }

    nextBaseColorTextures.resize(mesh.textures.size() + 1U);
    nextMetallicRoughnessTextures.resize(mesh.textures.size() + 1U);
    for (std::size_t index = 0; index < mesh.textures.size(); ++index)
    {
        const assets::GltfMeshTexture& texture = mesh.textures[index];
        if ((usesBaseColorTexture[index] != 0U ||
             usesMetallicRoughnessTexture[index] != 0U) &&
            (texture.width == 0 || texture.height == 0 || texture.pixels.empty()))
        {
            std::cerr << "A referenced glTF texture has no decoded pixel data.\n";
            destroy_upload_resources();
            return false;
        }

        if (usesBaseColorTexture[index] != 0U &&
            !upload_mesh_texture(
                texture,
                VK_FORMAT_R8G8B8A8_SRGB,
                nextBaseColorTextures[index]))
        {
            destroy_upload_resources();
            return false;
        }
        if (usesMetallicRoughnessTexture[index] != 0U &&
            !upload_mesh_texture(
                texture,
                VK_FORMAT_R8G8B8A8_UNORM,
                nextMetallicRoughnessTextures[index]))
        {
            destroy_upload_resources();
            return false;
        }
    }

    assets::GltfMeshTexture whiteTexture{};
    whiteTexture.width = 1;
    whiteTexture.height = 1;
    whiteTexture.pixels = {255U, 255U, 255U, 255U};
    const std::size_t fallbackTextureIndex = mesh.textures.size();
    if (!upload_mesh_texture(
            whiteTexture,
            VK_FORMAT_R8G8B8A8_SRGB,
            nextBaseColorTextures[fallbackTextureIndex]) ||
        !upload_mesh_texture(
            whiteTexture,
            VK_FORMAT_R8G8B8A8_UNORM,
            nextMetallicRoughnessTextures[fallbackTextureIndex]))
    {
        destroy_upload_resources();
        return false;
    }

    if (!create_mesh_material_descriptors(
            mesh,
            nextBaseColorTextures,
            nextMetallicRoughnessTextures,
            nextDescriptorPool,
            nextDescriptorSets))
    {
        destroy_upload_resources();
        return false;
    }

    if (mesh.primitives.empty())
    {
        nextPrimitives.push_back({
            0U,
            static_cast<std::uint32_t>(mesh.indices.size()),
            0U
        });
    }
    else
    {
        nextPrimitives = mesh.primitives;
    }

    for (const assets::GltfMeshPrimitive& primitive : nextPrimitives)
    {
        if (primitive.index_count == 0 ||
            (primitive.index_count % 3U) != 0U ||
            primitive.first_index > mesh.indices.size() ||
            primitive.index_count > mesh.indices.size() - primitive.first_index ||
            primitive.material_index >= materialCount)
        {
            std::cerr << "Static mesh contains an invalid primitive range or material index.\n";
            destroy_upload_resources();
            return false;
        }

        if (primitive.skin_index != assets::kNoGltfSkin)
        {
            if (primitive.skin_index >= mesh.skins.size() ||
                primitive.mesh_node_index >= mesh.rig_nodes.size())
            {
                std::cerr << "A skinned primitive has an invalid skin or mesh-node reference.\n";
                destroy_upload_resources();
                return false;
            }

            const assets::GltfMeshSkin& skin = mesh.skins[primitive.skin_index];
            if (skin.joint_node_indices.empty() ||
                skin.joint_node_indices.size() > 256U ||
                skin.inverse_bind_matrices.size() != skin.joint_node_indices.size())
            {
                std::cerr << "A skinned primitive references an invalid joint palette.\n";
                destroy_upload_resources();
                return false;
            }

            for (std::size_t draw_index = primitive.first_index;
                 draw_index < static_cast<std::size_t>(primitive.first_index) +
                                  primitive.index_count;
                 ++draw_index)
            {
                const assets::GltfMeshVertex& vertex =
                    mesh.vertices[mesh.indices[draw_index]];
                float weight_sum = 0.0F;
                for (std::size_t influence = 0; influence < 4U; ++influence)
                {
                    const float weight = vertex.weights[influence];
                    if (!std::isfinite(weight) || weight < 0.0F)
                    {
                        std::cerr << "A skinned vertex contains an invalid influence weight.\n";
                        destroy_upload_resources();
                        return false;
                    }
                    weight_sum += weight;
                    if (weight > 0.0F &&
                        vertex.joints[influence] >= skin.joint_node_indices.size())
                    {
                        std::cerr << "A vertex joint index exceeds its primitive skin palette.\n";
                        destroy_upload_resources();
                        return false;
                    }
                }
                if (!std::isfinite(weight_sum) || weight_sum > 1.001F ||
                    (weight_sum > 1.0e-5F && std::abs(weight_sum - 1.0F) > 1.0e-3F))
                {
                    std::cerr << "Skinned vertex weights are not normalized.\n";
                    destroy_upload_resources();
                    return false;
                }
            }
        }
    }

    const VkResult idleResult = vkDeviceWaitIdle(device_);
    if (idleResult != VK_SUCCESS)
    {
        std::cerr << "Waiting for the Vulkan device before replacing the mesh failed "
                  << "with VkResult " << idleResult << '\n';
        destroy_upload_resources();
        return false;
    }

    cleanup_static_mesh();
    meshVertexBuffer_ = nextVertexBuffer;
    meshVertexMemory_ = nextVertexMemory;
    meshIndexBuffer_ = nextIndexBuffer;
    meshIndexMemory_ = nextIndexMemory;
    meshIndexCount_ = static_cast<std::uint32_t>(mesh.indices.size());
    meshDescriptorPool_ = nextDescriptorPool;
    meshMaterialDescriptorSets_ = std::move(nextDescriptorSets);
    meshBaseColorTextures_ = std::move(nextBaseColorTextures);
    meshMetallicRoughnessTextures_ = std::move(nextMetallicRoughnessTextures);
    meshPrimitives_ = std::move(nextPrimitives);
    staticMeshLoaded_ = true;

    // Ownership has moved to the renderer; upload cleanup must not destroy
    // these handles if skinning resource creation fails.
    nextVertexBuffer = VK_NULL_HANDLE;
    nextVertexMemory = VK_NULL_HANDLE;
    nextIndexBuffer = VK_NULL_HANDLE;
    nextIndexMemory = VK_NULL_HANDLE;
    nextDescriptorPool = VK_NULL_HANDLE;

    if (!create_mesh_skinning_resources(mesh))
    {
        cleanup_static_mesh();
        return false;
    }

    std::cout << "Uploaded static glTF mesh: "
              << mesh.vertices.size() << " vertices, "
              << mesh.indices.size() / 3U << " triangles, "
              << mesh.materials.size() << " materials, "
              << mesh.textures.size() << " glTF textures.\n";
    destroy_upload_resources();
    return true;
}

bool VulkanRenderer::create_framebuffers()
{
    if (depthImageViews_.size() != swapchainImageViews_.size())
    {
        std::cerr << "Depth image count does not match swapchain image count.\n";
        return false;
    }

    framebuffers_.reserve(swapchainImageViews_.size());

    for (std::size_t index = 0; index < swapchainImageViews_.size(); ++index)
    {
        const std::array<VkImageView, 2> attachments{
            swapchainImageViews_[index],
            depthImageViews_[index]
        };

        VkFramebufferCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        createInfo.renderPass = renderPass_;
        createInfo.attachmentCount = static_cast<std::uint32_t>(attachments.size());
        createInfo.pAttachments = attachments.data();
        createInfo.width = swapchainExtent_.width;
        createInfo.height = swapchainExtent_.height;
        createInfo.layers = 1;

        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        const VkResult result = vkCreateFramebuffer(device_, &createInfo, nullptr, &framebuffer);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateFramebuffer failed with VkResult " << result << '\n';
            return false;
        }

        framebuffers_.push_back(framebuffer);
    }

    return true;
}

bool VulkanRenderer::create_command_pool()
{
    VkCommandPoolCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    createInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    createInfo.queueFamilyIndex = graphicsQueueFamily_;

    const VkResult result = vkCreateCommandPool(device_, &createInfo, nullptr, &commandPool_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateCommandPool failed with VkResult " << result << '\n';
        return false;
    }

    return true;
}

bool VulkanRenderer::create_command_buffers()
{
    VkCommandBufferAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocateInfo.commandPool = commandPool_;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = kFramesInFlight;

    const VkResult result = vkAllocateCommandBuffers(
        device_, &allocateInfo, commandBuffers_.data());
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkAllocateCommandBuffers failed with VkResult " << result << '\n';
        return false;
    }

    return true;
}

bool VulkanRenderer::create_sync_objects()
{
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
    {
        VkResult result = vkCreateSemaphore(
            device_, &semaphoreInfo, nullptr, &imageAvailableSemaphores_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateSemaphore failed with VkResult " << result << '\n';
            return false;
        }

        result = vkCreateFence(device_, &fenceInfo, nullptr, &inFlightFences_[index]);
        if (result != VK_SUCCESS)
        {
            std::cerr << "vkCreateFence failed with VkResult " << result << '\n';
            return false;
        }
    }

    return create_render_finished_semaphores();
}

bool VulkanRenderer::create_render_finished_semaphores()
{
    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    renderFinishedSemaphores_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
    for (VkSemaphore& semaphore : renderFinishedSemaphores_)
    {
        const VkResult result = vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &semaphore);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Creating per-image presentation semaphore failed with VkResult "
                      << result << '\n';
            return false;
        }
    }

    return true;
}

bool VulkanRenderer::record_command_buffer(
    VkCommandBuffer commandBuffer,
    std::uint32_t imageIndex)
{
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

    VkResult result = vkBeginCommandBuffer(commandBuffer, &beginInfo);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkBeginCommandBuffer failed with VkResult " << result << '\n';
        return false;
    }

    std::array<VkClearValue, 2> clearValues{};
    clearValues[0].color.float32[0] = 0.025F;
    clearValues[0].color.float32[1] = 0.055F;
    clearValues[0].color.float32[2] = 0.095F;
    clearValues[0].color.float32[3] = 1.0F;
    clearValues[1].depthStencil.depth = 1.0F;
    clearValues[1].depthStencil.stencil = 0;

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = renderPass_;
    renderPassInfo.framebuffer = framebuffers_[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = static_cast<std::uint32_t>(clearValues.size());
    renderPassInfo.pClearValues = clearValues.data();

    vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);

    vkCmdBindPipeline(
        commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, graphicsPipeline_);

    const VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(
        commandBuffer, 0, 1, &debugVertexBuffer_, &vertexOffset);

    VkViewport viewport{};
    viewport.x = 0.0F;
    viewport.y = 0.0F;
    viewport.width = static_cast<float>(swapchainExtent_.width);
    viewport.height = static_cast<float>(swapchainExtent_.height);
    viewport.minDepth = 0.0F;
    viewport.maxDepth = 1.0F;
    vkCmdSetViewport(commandBuffer, 0, 1, &viewport);

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = swapchainExtent_;
    vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

    const float aspectRatio = swapchainExtent_.height > 0
        ? static_cast<float>(swapchainExtent_.width) /
          static_cast<float>(swapchainExtent_.height)
        : 1.0F;
    const std::array<float, 16> viewProjection =
        camera_.view_projection(aspectRatio);
    std::array<float, 32> sceneConstants{};
    std::copy(viewProjection.begin(), viewProjection.end(), sceneConstants.begin());

    const renderer::Matrix4f identityModel{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    const auto draw_range = [&](const renderer::Matrix4f& model,
                                std::uint32_t first_vertex,
                                std::uint32_t vertex_count)
    {
        if (vertex_count == 0)
        {
            return;
        }

        std::copy(model.begin(), model.end(), sceneConstants.begin() + 16);
        vkCmdPushConstants(
            commandBuffer,
            graphicsPipelineLayout_,
            VK_SHADER_STAGE_VERTEX_BIT,
            0,
            static_cast<std::uint32_t>(sceneConstants.size() * sizeof(float)),
            sceneConstants.data());
        vkCmdDraw(commandBuffer, vertex_count, 1, first_vertex, 0);
    };

    draw_range(identityModel, 0, birdFirstVertex_);
    if (staticMeshLoaded_)
    {
        vkCmdBindPipeline(
            commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, meshPipeline_);

        const VkDeviceSize meshOffset = 0;
        vkCmdBindVertexBuffers(
            commandBuffer, 0, 1, &meshVertexBuffer_, &meshOffset);
        vkCmdBindIndexBuffer(
            commandBuffer, meshIndexBuffer_, 0, VK_INDEX_TYPE_UINT32);

        std::copy(
            meshModelMatrix_.begin(), meshModelMatrix_.end(),
            sceneConstants.begin() + 16);
        vkCmdPushConstants(
            commandBuffer,
            graphicsPipelineLayout_,
            VK_SHADER_STAGE_VERTEX_BIT,
            0,
            static_cast<std::uint32_t>(sceneConstants.size() * sizeof(float)),
            sceneConstants.data());

        for (std::size_t primitiveIndex = 0;
             primitiveIndex < meshPrimitives_.size(); ++primitiveIndex)
        {
            const assets::GltfMeshPrimitive& primitive =
                meshPrimitives_[primitiveIndex];
            if (primitive.material_index >= meshMaterialDescriptorSets_.size() ||
                primitiveIndex >= meshSkinPaletteDynamicOffsets_.size())
            {
                std::cerr << "A rendered mesh primitive has no material descriptor set.\n";
                return false;
            }

            const VkDescriptorSet materialSet =
                meshMaterialDescriptorSets_[primitive.material_index];
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                graphicsPipelineLayout_,
                0,
                1,
                &materialSet,
                0,
                nullptr);

            const VkDescriptorSet skinningSet =
                meshSkinningDescriptorSets_[currentFrame_];
            const std::uint32_t skinningOffset =
                meshSkinPaletteDynamicOffsets_[primitiveIndex];
            vkCmdBindDescriptorSets(
                commandBuffer,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                graphicsPipelineLayout_,
                1,
                1,
                &skinningSet,
                1,
                &skinningOffset);
            vkCmdDrawIndexed(
                commandBuffer,
                primitive.index_count,
                1,
                primitive.first_index,
                0,
                0);
        }
    }
    else
    {
        draw_range(birdModelMatrix_, birdFirstVertex_, birdBodyVertexCount_);
        draw_range(
            leftWingModelMatrix_, leftWingFirstVertex_, leftWingVertexCount_);
        draw_range(
            rightWingModelMatrix_, rightWingFirstVertex_, rightWingVertexCount_);
        draw_range(
            birdModelMatrix_, birdTailFirstVertex_, birdTailVertexCount_);
    }

    if (forceVertexCounts_[currentFrame_] > 0)
    {
        vkCmdBindPipeline(
            commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, graphicsPipeline_);
        const VkDeviceSize forceVertexOffset = 0;
        vkCmdBindVertexBuffers(
            commandBuffer,
            0,
            1,
            &forceVertexBuffers_[currentFrame_],
            &forceVertexOffset);
        draw_range(identityModel, 0, forceVertexCounts_[currentFrame_]);
    }
    vkCmdEndRenderPass(commandBuffer);

    result = vkEndCommandBuffer(commandBuffer);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkEndCommandBuffer failed with VkResult " << result << '\n';
        return false;
    }

    return true;
}

bool VulkanRenderer::draw_frame()
{
    if (!initialized_)
    {
        return false;
    }

    int drawableWidth = 0;
    int drawableHeight = 0;
    if (!SDL_GetWindowSizeInPixels(window_, &drawableWidth, &drawableHeight))
    {
        std::cerr << "SDL_GetWindowSizeInPixels failed: " << SDL_GetError() << '\n';
        return false;
    }
    if (drawableWidth <= 0 || drawableHeight <= 0)
    {
        return true;
    }

    if (framebufferResized_)
    {
        if (!recreate_swapchain())
        {
            return false;
        }
        if (framebufferResized_)
        {
            return true;
        }
    }

    const VkResult waitResult = vkWaitForFences(
        device_, 1, &inFlightFences_[currentFrame_], VK_TRUE, UINT64_MAX);
    if (waitResult != VK_SUCCESS)
    {
        std::cerr << "vkWaitForFences failed with VkResult " << waitResult << '\n';
        return false;
    }

    if (!update_force_vertex_buffer(currentFrame_) ||
        !update_mesh_skinning_buffer(currentFrame_))
    {
        return false;
    }

    std::uint32_t imageIndex = 0;
    VkResult result = vkAcquireNextImageKHR(
        device_,
        swapchain_,
        UINT64_MAX,
        imageAvailableSemaphores_[currentFrame_],
        VK_NULL_HANDLE,
        &imageIndex);

    if (result == VK_ERROR_OUT_OF_DATE_KHR)
    {
        return recreate_swapchain();
    }
    const bool acquireSuboptimal = result == VK_SUBOPTIMAL_KHR;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
    {
        std::cerr << "vkAcquireNextImageKHR failed with VkResult " << result << '\n';
        return false;
    }

    if (imagesInFlight_[imageIndex] != VK_NULL_HANDLE)
    {
        result = vkWaitForFences(device_, 1, &imagesInFlight_[imageIndex], VK_TRUE, UINT64_MAX);
        if (result != VK_SUCCESS)
        {
            std::cerr << "Waiting for swapchain image fence failed: " << result << '\n';
            return false;
        }
    }

    imagesInFlight_[imageIndex] = inFlightFences_[currentFrame_];

    result = vkResetFences(device_, 1, &inFlightFences_[currentFrame_]);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkResetFences failed with VkResult " << result << '\n';
        return false;
    }

    result = vkResetCommandBuffer(commandBuffers_[currentFrame_], 0);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkResetCommandBuffer failed with VkResult " << result << '\n';
        return false;
    }

    if (!record_command_buffer(commandBuffers_[currentFrame_], imageIndex))
    {
        return false;
    }

    constexpr VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAvailableSemaphores_[currentFrame_];
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffers_[currentFrame_];
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &renderFinishedSemaphores_[imageIndex];

    result = vkQueueSubmit(graphicsQueue_, 1, &submitInfo, inFlightFences_[currentFrame_]);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkQueueSubmit failed with VkResult " << result << '\n';
        return false;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderFinishedSemaphores_[imageIndex];
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain_;
    presentInfo.pImageIndices = &imageIndex;

    result = vkQueuePresentKHR(presentQueue_, &presentInfo);
    if (result == VK_ERROR_OUT_OF_DATE_KHR ||
        result == VK_SUBOPTIMAL_KHR ||
        acquireSuboptimal ||
        framebufferResized_)
    {
        if (!recreate_swapchain())
        {
            return false;
        }
    }
    else if (result != VK_SUCCESS)
    {
        std::cerr << "vkQueuePresentKHR failed with VkResult " << result << '\n';
        return false;
    }

    currentFrame_ = (currentFrame_ + 1) % kFramesInFlight;
    return true;
}

bool VulkanRenderer::recreate_swapchain()
{
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);

    if (width <= 0 || height <= 0)
    {
        return true;
    }

    const VkResult idleResult = vkDeviceWaitIdle(device_);
    if (idleResult != VK_SUCCESS)
    {
        std::cerr << "vkDeviceWaitIdle failed during swapchain recreation: "
                  << idleResult << '\n';
        return false;
    }

    for (VkSemaphore semaphore : renderFinishedSemaphores_)
    {
        if (semaphore != VK_NULL_HANDLE)
        {
            vkDestroySemaphore(device_, semaphore, nullptr);
        }
    }
    renderFinishedSemaphores_.clear();

    cleanup_swapchain();

    const bool recreated =
        create_swapchain() &&
        create_image_views() &&
        create_depth_resources() &&
        create_render_pass() &&
        create_graphics_pipeline() &&
        create_mesh_pipeline() &&
        create_framebuffers() &&
        create_render_finished_semaphores();

    if (recreated)
    {
        framebufferResized_ = false;
    }
    return recreated;
}

void VulkanRenderer::cleanup_graphics_pipeline() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    if (meshPipeline_ != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(device_, meshPipeline_, nullptr);
        meshPipeline_ = VK_NULL_HANDLE;
    }
    if (graphicsPipeline_ != VK_NULL_HANDLE)
    {
        vkDestroyPipeline(device_, graphicsPipeline_, nullptr);
        graphicsPipeline_ = VK_NULL_HANDLE;
    }
    if (graphicsPipelineLayout_ != VK_NULL_HANDLE)
    {
        vkDestroyPipelineLayout(device_, graphicsPipelineLayout_, nullptr);
        graphicsPipelineLayout_ = VK_NULL_HANDLE;
    }
}


void VulkanRenderer::cleanup_gpu_mesh_texture(
    GpuMeshTexture& texture) noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        texture = {};
        return;
    }

    if (texture.sampler != VK_NULL_HANDLE)
    {
        vkDestroySampler(device_, texture.sampler, nullptr);
        texture.sampler = VK_NULL_HANDLE;
    }
    if (texture.view != VK_NULL_HANDLE)
    {
        vkDestroyImageView(device_, texture.view, nullptr);
        texture.view = VK_NULL_HANDLE;
    }
    if (texture.image != VK_NULL_HANDLE)
    {
        vkDestroyImage(device_, texture.image, nullptr);
        texture.image = VK_NULL_HANDLE;
    }
    if (texture.memory != VK_NULL_HANDLE)
    {
        vkFreeMemory(device_, texture.memory, nullptr);
        texture.memory = VK_NULL_HANDLE;
    }
    texture.valid = false;
}

void VulkanRenderer::cleanup_mesh_skinning_resources() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        meshSkinningDescriptorSets_.fill(VK_NULL_HANDLE);
        meshSkinPaletteBuffers_.fill(VK_NULL_HANDLE);
        meshSkinPaletteMemories_.fill(VK_NULL_HANDLE);
        meshSkinPaletteMapped_.fill(nullptr);
        meshSkinPaletteMemoryCoherent_.fill(false);
        meshSkinPaletteStride_ = 0;
        meshSkinPaletteBufferSize_ = 0;
        meshSkinPaletteDynamicOffsets_.clear();
        meshSkinPaletteJointCounts_.clear();
        meshSkinPalettes_.clear();
        return;
    }

    if (meshSkinningDescriptorPool_ != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(device_, meshSkinningDescriptorPool_, nullptr);
        meshSkinningDescriptorPool_ = VK_NULL_HANDLE;
    }
    meshSkinningDescriptorSets_.fill(VK_NULL_HANDLE);

    for (std::uint32_t frame = 0; frame < kFramesInFlight; ++frame)
    {
        if (meshSkinPaletteMapped_[frame] != nullptr &&
            meshSkinPaletteMemories_[frame] != VK_NULL_HANDLE)
        {
            vkUnmapMemory(device_, meshSkinPaletteMemories_[frame]);
            meshSkinPaletteMapped_[frame] = nullptr;
        }
        if (meshSkinPaletteBuffers_[frame] != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, meshSkinPaletteBuffers_[frame], nullptr);
            meshSkinPaletteBuffers_[frame] = VK_NULL_HANDLE;
        }
        if (meshSkinPaletteMemories_[frame] != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, meshSkinPaletteMemories_[frame], nullptr);
            meshSkinPaletteMemories_[frame] = VK_NULL_HANDLE;
        }
        meshSkinPaletteMemoryCoherent_[frame] = false;
    }

    meshSkinPaletteStride_ = 0;
    meshSkinPaletteBufferSize_ = 0;
    meshSkinPaletteDynamicOffsets_.clear();
    meshSkinPaletteJointCounts_.clear();
    meshSkinPalettes_.clear();
}

void VulkanRenderer::cleanup_static_mesh() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    cleanup_mesh_skinning_resources();

    if (meshDescriptorPool_ != VK_NULL_HANDLE)
    {
        vkDestroyDescriptorPool(device_, meshDescriptorPool_, nullptr);
        meshDescriptorPool_ = VK_NULL_HANDLE;
    }
    meshMaterialDescriptorSets_.clear();

    for (GpuMeshTexture& texture : meshBaseColorTextures_)
    {
        cleanup_gpu_mesh_texture(texture);
    }
    meshBaseColorTextures_.clear();

    for (GpuMeshTexture& texture : meshMetallicRoughnessTextures_)
    {
        cleanup_gpu_mesh_texture(texture);
    }
    meshMetallicRoughnessTextures_.clear();
    meshPrimitives_.clear();

    if (meshVertexBuffer_ != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(device_, meshVertexBuffer_, nullptr);
        meshVertexBuffer_ = VK_NULL_HANDLE;
    }
    if (meshVertexMemory_ != VK_NULL_HANDLE)
    {
        vkFreeMemory(device_, meshVertexMemory_, nullptr);
        meshVertexMemory_ = VK_NULL_HANDLE;
    }
    if (meshIndexBuffer_ != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(device_, meshIndexBuffer_, nullptr);
        meshIndexBuffer_ = VK_NULL_HANDLE;
    }
    if (meshIndexMemory_ != VK_NULL_HANDLE)
    {
        vkFreeMemory(device_, meshIndexMemory_, nullptr);
        meshIndexMemory_ = VK_NULL_HANDLE;
    }
    meshIndexCount_ = 0;
    staticMeshLoaded_ = false;
}

void VulkanRenderer::cleanup_force_vertex_buffers() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
    {
        if (forceVertexMapped_[index] != nullptr)
        {
            vkUnmapMemory(device_, forceVertexMemories_[index]);
            forceVertexMapped_[index] = nullptr;
        }
        if (forceVertexBuffers_[index] != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(device_, forceVertexBuffers_[index], nullptr);
            forceVertexBuffers_[index] = VK_NULL_HANDLE;
        }
        if (forceVertexMemories_[index] != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, forceVertexMemories_[index], nullptr);
            forceVertexMemories_[index] = VK_NULL_HANDLE;
        }
        forceVertexMemoryCoherent_[index] = false;
        forceVertexCounts_[index] = 0;
    }
}

void VulkanRenderer::cleanup_debug_geometry() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    cleanup_force_vertex_buffers();
    if (debugVertexBuffer_ != VK_NULL_HANDLE)
    {
        vkDestroyBuffer(device_, debugVertexBuffer_, nullptr);
        debugVertexBuffer_ = VK_NULL_HANDLE;
    }
    if (debugVertexMemory_ != VK_NULL_HANDLE)
    {
        vkFreeMemory(device_, debugVertexMemory_, nullptr);
        debugVertexMemory_ = VK_NULL_HANDLE;
    }
    debugVertexCount_ = 0;
}

void VulkanRenderer::cleanup_depth_resources() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    for (VkImageView imageView : depthImageViews_)
    {
        if (imageView != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device_, imageView, nullptr);
        }
    }
    depthImageViews_.clear();

    for (VkImage image : depthImages_)
    {
        if (image != VK_NULL_HANDLE)
        {
            vkDestroyImage(device_, image, nullptr);
        }
    }
    depthImages_.clear();

    for (VkDeviceMemory memory : depthImageMemories_)
    {
        if (memory != VK_NULL_HANDLE)
        {
            vkFreeMemory(device_, memory, nullptr);
        }
    }
    depthImageMemories_.clear();
    depthFormat_ = VK_FORMAT_UNDEFINED;
}

void VulkanRenderer::cleanup_swapchain() noexcept
{
    if (device_ == VK_NULL_HANDLE)
    {
        return;
    }

    for (VkFramebuffer framebuffer : framebuffers_)
    {
        if (framebuffer != VK_NULL_HANDLE)
        {
            vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
    }
    framebuffers_.clear();

    cleanup_graphics_pipeline();
    cleanup_depth_resources();

    if (renderPass_ != VK_NULL_HANDLE)
    {
        vkDestroyRenderPass(device_, renderPass_, nullptr);
        renderPass_ = VK_NULL_HANDLE;
    }

    for (VkImageView imageView : swapchainImageViews_)
    {
        if (imageView != VK_NULL_HANDLE)
        {
            vkDestroyImageView(device_, imageView, nullptr);
        }
    }
    swapchainImageViews_.clear();
    swapchainImages_.clear();
    imagesInFlight_.clear();

    if (swapchain_ != VK_NULL_HANDLE)
    {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

void VulkanRenderer::process_event(const SDL_Event& event)
{
    if (window_ == nullptr)
    {
        return;
    }

    if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
        event.button.button == SDL_BUTTON_RIGHT)
    {
        if (SDL_SetWindowRelativeMouseMode(window_, true))
        {
            mouseLookActive_ = true;
            std::cout << "Camera mouse-look enabled (hold right mouse button).\n";
        }
        else
        {
            std::cerr << "Could not enable relative mouse mode: "
                      << SDL_GetError() << '\n';
        }
    }
    else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP &&
             event.button.button == SDL_BUTTON_RIGHT)
    {
        SDL_SetWindowRelativeMouseMode(window_, false);
        mouseLookActive_ = false;
    }
    else if (event.type == SDL_EVENT_MOUSE_MOTION && mouseLookActive_)
    {
        constexpr float sensitivity = 0.0025F;
        camera_.rotate(
            event.motion.xrel * sensitivity,
            -event.motion.yrel * sensitivity);
    }
    else if (event.type == SDL_EVENT_KEY_DOWN &&
             event.key.scancode == SDL_SCANCODE_V &&
             !event.key.repeat)
    {
        forceVisualizationEnabled_ = !forceVisualizationEnabled_;
        std::cout << "Aerodynamic force vectors "
                  << (forceVisualizationEnabled_ ? "enabled" : "disabled")
                  << ".\n";
    }
    else if (event.type == SDL_EVENT_KEY_DOWN &&
             event.key.scancode == SDL_SCANCODE_ESCAPE &&
             mouseLookActive_)
    {
        SDL_SetWindowRelativeMouseMode(window_, false);
        mouseLookActive_ = false;
    }
    else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && mouseLookActive_)
    {
        SDL_SetWindowRelativeMouseMode(window_, false);
        mouseLookActive_ = false;
    }
}

void VulkanRenderer::update_camera(float delta_time_s)
{
    const bool* keyboard = SDL_GetKeyboardState(nullptr);
    if (keyboard == nullptr)
    {
        return;
    }

    bg3::renderer::CameraMovement movement{};
    movement.forward =
        static_cast<float>(keyboard[SDL_SCANCODE_W]) -
        static_cast<float>(keyboard[SDL_SCANCODE_S]);
    movement.right =
        static_cast<float>(keyboard[SDL_SCANCODE_D]) -
        static_cast<float>(keyboard[SDL_SCANCODE_A]);
    movement.up =
        static_cast<float>(keyboard[SDL_SCANCODE_R]) -
        static_cast<float>(keyboard[SDL_SCANCODE_F]);
    movement.boost =
        keyboard[SDL_SCANCODE_LSHIFT] || keyboard[SDL_SCANCODE_RSHIFT];

    camera_.move(movement, delta_time_s);
}

void VulkanRenderer::set_bird_state(
    const simulation::FlightState& state,
    double wingbeat_phase_rad,
    double wingbeat_amount) noexcept
{
    const auto& position = state.position_m;
    const auto& angles = state.orientation;
    if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z) ||
        !std::isfinite(angles.pitch_rad) ||
        !std::isfinite(angles.roll_rad) ||
        !std::isfinite(angles.yaw_rad))
    {
        return;
    }

    const double cp = std::cos(angles.pitch_rad);
    const double sp = std::sin(angles.pitch_rad);
    const double cy = std::cos(angles.yaw_rad);
    const double sy = std::sin(angles.yaw_rad);
    const double cr = std::cos(angles.roll_rad);
    const double sr = std::sin(angles.roll_rad);

    constexpr double birdScale = 0.14;
    const double forwardX = cp * cy * birdScale;
    const double forwardY = cp * sy * birdScale;
    const double forwardZ = sp * birdScale;

    const double unrolledRightX = -sy;
    const double unrolledRightY = cy;
    const double unrolledUpX = -sp * cy;
    const double unrolledUpY = -sp * sy;
    const double unrolledUpZ = cp;

    const double rightX = (cr * unrolledRightX - sr * unrolledUpX) * birdScale;
    const double rightY = (cr * unrolledRightY - sr * unrolledUpY) * birdScale;
    const double rightZ = -sr * unrolledUpZ * birdScale;
    const double upX = (cr * unrolledUpX + sr * unrolledRightX) * birdScale;
    const double upY = (cr * unrolledUpY + sr * unrolledRightY) * birdScale;
    const double upZ = cr * unrolledUpZ * birdScale;

    const std::array<double, 16> model{
        forwardX, forwardY, forwardZ, 0.0,
        rightX, rightY, rightZ, 0.0,
        upX, upY, upZ, 0.0,
        position.x, position.y, position.z, 1.0
    };

    std::array<float, 16> nextModel{};
    for (std::size_t index = 0; index < model.size(); ++index)
    {
        nextModel[index] = static_cast<float>(model[index]);
        if (!std::isfinite(nextModel[index]))
        {
            return;
        }
    }

    if (hasLastBirdPosition_)
    {
        const renderer::Vec3f cameraOffset{
            static_cast<float>(position.x - lastBirdPosition_.x),
            static_cast<float>(position.y - lastBirdPosition_.y),
            static_cast<float>(position.z - lastBirdPosition_.z)
        };
        camera_.translate(cameraOffset);
    }

    birdModelMatrix_ = nextModel;
    meshModelMatrix_ = nextModel;
    constexpr float inverseDebugBirdScale = 1.0F / 0.14F;
    for (std::size_t index = 0; index < 12; ++index)
    {
        meshModelMatrix_[index] *= inverseDebugBirdScale;
    }
    const float flapAngle = renderer::wing_flap_angle(
        wingbeat_phase_rad, wingbeat_amount);
    leftWingModelMatrix_ = renderer::make_wing_model_matrix(
        birdModelMatrix_, -1.0F, flapAngle);
    rightWingModelMatrix_ = renderer::make_wing_model_matrix(
        birdModelMatrix_, 1.0F, flapAngle);
    lastBirdPosition_ = position;
    hasLastBirdPosition_ = true;
}

void VulkanRenderer::set_flight_telemetry(
    const simulation::AeroTelemetry& telemetry) noexcept
{
    flightTelemetry_ = telemetry;
    hasFlightTelemetry_ =
        std::isfinite(telemetry.lift_force_n.x) &&
        std::isfinite(telemetry.lift_force_n.y) &&
        std::isfinite(telemetry.lift_force_n.z) &&
        std::isfinite(telemetry.drag_force_n.x) &&
        std::isfinite(telemetry.drag_force_n.y) &&
        std::isfinite(telemetry.drag_force_n.z) &&
        std::isfinite(telemetry.thrust_force_n.x) &&
        std::isfinite(telemetry.thrust_force_n.y) &&
        std::isfinite(telemetry.thrust_force_n.z) &&
        std::isfinite(telemetry.weight_force_n.x) &&
        std::isfinite(telemetry.weight_force_n.y) &&
        std::isfinite(telemetry.weight_force_n.z);
}

void VulkanRenderer::notify_window_resized() noexcept
{
    framebufferResized_ = true;
}

void VulkanRenderer::wait_idle() noexcept
{
    if (device_ != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(device_);
    }
}

void VulkanRenderer::cleanup() noexcept
{
    if (mouseLookActive_ && window_ != nullptr)
    {
        SDL_SetWindowRelativeMouseMode(window_, false);
        mouseLookActive_ = false;
    }

    if (device_ != VK_NULL_HANDLE)
    {
        vkDeviceWaitIdle(device_);

        for (std::uint32_t index = 0; index < kFramesInFlight; ++index)
        {
            if (imageAvailableSemaphores_[index] != VK_NULL_HANDLE)
            {
                vkDestroySemaphore(device_, imageAvailableSemaphores_[index], nullptr);
            }
            if (inFlightFences_[index] != VK_NULL_HANDLE)
            {
                vkDestroyFence(device_, inFlightFences_[index], nullptr);
            }
        }

        for (VkSemaphore semaphore : renderFinishedSemaphores_)
        {
            if (semaphore != VK_NULL_HANDLE)
            {
                vkDestroySemaphore(device_, semaphore, nullptr);
            }
        }
        renderFinishedSemaphores_.clear();

        if (commandPool_ != VK_NULL_HANDLE)
        {
            vkDestroyCommandPool(device_, commandPool_, nullptr);
            commandPool_ = VK_NULL_HANDLE;
        }

        cleanup_static_mesh();
        cleanup_debug_geometry();
        cleanup_swapchain();
        if (meshSkinningDescriptorSetLayout_ != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorSetLayout(
                device_, meshSkinningDescriptorSetLayout_, nullptr);
            meshSkinningDescriptorSetLayout_ = VK_NULL_HANDLE;
        }
        if (meshDescriptorSetLayout_ != VK_NULL_HANDLE)
        {
            vkDestroyDescriptorSetLayout(
                device_, meshDescriptorSetLayout_, nullptr);
            meshDescriptorSetLayout_ = VK_NULL_HANDLE;
        }
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE)
    {
        SDL_Vulkan_DestroySurface(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }

    if (debugMessenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE)
    {
        const auto destroyMessenger =
            reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
                vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroyMessenger != nullptr)
        {
            destroyMessenger(instance_, debugMessenger_, nullptr);
        }
        debugMessenger_ = VK_NULL_HANDLE;
    }

    if (instance_ != VK_NULL_HANDLE)
    {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    validationEnabled_ = false;

    initialized_ = false;
}
} // namespace bg3
