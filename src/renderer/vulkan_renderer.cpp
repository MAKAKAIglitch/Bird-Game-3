#include "renderer/vulkan_renderer.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#ifndef BG3_SHADER_DIR
#define BG3_SHADER_DIR "shaders"
#endif

namespace bg3
{
namespace
{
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

struct DebugVertex
{
    float position[3];
    float color[3];
};

std::vector<DebugVertex> make_debug_vertices()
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

    // Placeholder bird silhouette, facing +X. It is intentionally debug
    // geometry, not an imported character model.
    constexpr float body_z = 2.25F;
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
        line(head_x + std::cos(a0) * head_radius,
             std::sin(a0) * head_radius,
             body_z + 0.19F + std::sin(a0) * head_radius,
             head_x + std::cos(a1) * head_radius,
             std::sin(a1) * head_radius,
             body_z + 0.19F + std::sin(a1) * head_radius,
             bird_r, bird_g, bird_b);
    }

    // Both wings, with leading edges and simple flight-feather guides.
    for (const float side : {-1.0F, 1.0F})
    {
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
    }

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
        !create_swapchain() ||
        !create_image_views() ||
        !create_render_pass() ||
        !create_graphics_pipeline() ||
        !create_debug_vertex_buffer() ||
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

    VkApplicationInfo applicationInfo{};
    applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    applicationInfo.pApplicationName = "Bird Game 3";
    applicationInfo.applicationVersion = VK_MAKE_VERSION(0, 2, 0);
    applicationInfo.pEngineName = "BG3 Runtime";
    applicationInfo.engineVersion = VK_MAKE_VERSION(0, 2, 0);
    applicationInfo.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &applicationInfo;
    createInfo.enabledExtensionCount = extensionCount;
    createInfo.ppEnabledExtensionNames = extensions;

    const VkResult result = vkCreateInstance(&createInfo, nullptr, &instance_);
    if (result != VK_SUCCESS)
    {
        std::cerr << "vkCreateInstance failed with VkResult " << result << '\n';
        return false;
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

bool VulkanRenderer::create_render_pass()
{
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format = swapchainImageFormat_;
    colorAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    VkRenderPassCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    createInfo.attachmentCount = 1;
    createInfo.pAttachments = &colorAttachment;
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

bool VulkanRenderer::create_framebuffers()
{
    framebuffers_.reserve(swapchainImageViews_.size());

    for (VkImageView imageView : swapchainImageViews_)
    {
        VkFramebufferCreateInfo createInfo{};
        createInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        createInfo.renderPass = renderPass_;
        createInfo.attachmentCount = 1;
        createInfo.pAttachments = &imageView;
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

    VkClearValue clearColor{};
    clearColor.color.float32[0] = 0.025F;
    clearColor.color.float32[1] = 0.055F;
    clearColor.color.float32[2] = 0.095F;
    clearColor.color.float32[3] = 1.0F;

    VkRenderPassBeginInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    renderPassInfo.renderPass = renderPass_;
    renderPassInfo.framebuffer = framebuffers_[imageIndex];
    renderPassInfo.renderArea.offset = {0, 0};
    renderPassInfo.renderArea.extent = swapchainExtent_;
    renderPassInfo.clearValueCount = 1;
    renderPassInfo.pClearValues = &clearColor;

    vkCmdBeginRenderPass(commandBuffer, &renderPassInfo, VK_SUBPASS_CONTENTS_INLINE);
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
        create_render_pass() &&
        create_framebuffers() &&
        create_render_finished_semaphores();

    if (recreated)
    {
        framebufferResized_ = false;
    }
    return recreated;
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

        cleanup_swapchain();
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }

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

    initialized_ = false;
}
} // namespace bg3
