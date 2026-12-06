#pragma once

#include "assets/gltf_asset.hpp"
#include "renderer/debug_camera.hpp"
#include "renderer/debug_wing.hpp"
#include "simulation/aerodynamics.hpp"

#include <SDL3/SDL.h>
#include <vulkan/vulkan.h>

#include <array>
#include <cstdint>
#include <vector>

namespace bg3
{
class VulkanRenderer
{
public:
    explicit VulkanRenderer(SDL_Window* window) noexcept;
    ~VulkanRenderer();

    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    bool initialize();
    bool upload_static_mesh(const assets::GltfMeshData& mesh);
    bool set_skinning_palettes(
        const std::vector<std::vector<std::array<float, 16>>>& palettes);
    bool draw_frame();
    void process_event(const SDL_Event& event);
    void update_camera(float delta_time_s);
    void set_bird_state(
        const simulation::FlightState& state,
        double wingbeat_phase_rad,
        double wingbeat_amount) noexcept;
    void set_flight_telemetry(const simulation::AeroTelemetry& telemetry) noexcept;
    void notify_window_resized() noexcept;
    void wait_idle() noexcept;

private:
    static constexpr std::uint32_t kFramesInFlight = 2;

    struct GpuMeshTexture
    {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        bool valid = false;
    };

    bool create_instance();
    bool create_surface();
    bool select_physical_device();
    bool create_logical_device();
    bool create_mesh_descriptor_set_layout();
    bool create_mesh_skinning_descriptor_set_layout();
    bool create_mesh_skinning_resources(const assets::GltfMeshData& mesh);
    bool update_mesh_skinning_buffer(std::uint32_t frame_index);
    bool create_swapchain();
    bool create_image_views();
    bool create_depth_resources();
    bool create_render_pass();
    bool create_graphics_pipeline();
    bool create_mesh_pipeline();
    bool upload_mesh_texture(const assets::GltfMeshTexture& source, VkFormat format, GpuMeshTexture& destination);
    bool create_mesh_material_descriptors(const assets::GltfMeshData& mesh, const std::vector<GpuMeshTexture>& base_color_textures, const std::vector<GpuMeshTexture>& metallic_roughness_textures, VkDescriptorPool& descriptor_pool, std::vector<VkDescriptorSet>& descriptor_sets);
    bool create_debug_vertex_buffer();
    bool create_force_vertex_buffers();
    bool update_force_vertex_buffer(std::uint32_t frame_index);
    bool create_framebuffers();
    bool create_command_pool();
    bool create_command_buffers();
    bool create_sync_objects();
    bool create_render_finished_semaphores();
    bool record_command_buffer(VkCommandBuffer commandBuffer, std::uint32_t imageIndex);
    bool recreate_swapchain();
    bool create_shader_module(const std::vector<std::uint32_t>& code, VkShaderModule& module);
    bool find_memory_type(
        std::uint32_t type_filter,
        VkMemoryPropertyFlags required,
        VkMemoryPropertyFlags preferred,
        std::uint32_t& memory_type_index) const noexcept;

    void cleanup_graphics_pipeline() noexcept;
    void cleanup_static_mesh() noexcept;
    void cleanup_mesh_skinning_resources() noexcept;
    void cleanup_gpu_mesh_texture(GpuMeshTexture& texture) noexcept;
    void cleanup_debug_geometry() noexcept;
    void cleanup_force_vertex_buffers() noexcept;
    void cleanup_depth_resources() noexcept;
    void cleanup_swapchain() noexcept;
    void cleanup() noexcept;

    SDL_Window* window_ = nullptr;

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debugMessenger_ = VK_NULL_HANDLE;
    bool validationEnabled_ = false;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    std::uint32_t graphicsQueueFamily_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue graphicsQueue_ = VK_NULL_HANDLE;
    VkQueue presentQueue_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchainImageFormat_ = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchainExtent_{};
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainImageViews_;
    std::vector<VkFramebuffer> framebuffers_;
    std::vector<VkImage> depthImages_;
    std::vector<VkDeviceMemory> depthImageMemories_;
    std::vector<VkImageView> depthImageViews_;
    VkRenderPass renderPass_ = VK_NULL_HANDLE;
    VkPipelineLayout graphicsPipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline graphicsPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshPipeline_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout meshDescriptorSetLayout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout meshSkinningDescriptorSetLayout_ = VK_NULL_HANDLE;
    VkBuffer debugVertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory debugVertexMemory_ = VK_NULL_HANDLE;
    VkBuffer meshVertexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory meshVertexMemory_ = VK_NULL_HANDLE;
    VkBuffer meshIndexBuffer_ = VK_NULL_HANDLE;
    VkDeviceMemory meshIndexMemory_ = VK_NULL_HANDLE;
    std::uint32_t meshIndexCount_ = 0;
    bool staticMeshLoaded_ = false;
    VkDescriptorPool meshDescriptorPool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> meshMaterialDescriptorSets_;
    std::vector<GpuMeshTexture> meshBaseColorTextures_;
    std::vector<GpuMeshTexture> meshMetallicRoughnessTextures_;
    std::vector<assets::GltfMeshPrimitive> meshPrimitives_;
    VkDescriptorPool meshSkinningDescriptorPool_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, kFramesInFlight> meshSkinningDescriptorSets_{};
    std::array<VkBuffer, kFramesInFlight> meshSkinPaletteBuffers_{};
    std::array<VkDeviceMemory, kFramesInFlight> meshSkinPaletteMemories_{};
    std::array<void*, kFramesInFlight> meshSkinPaletteMapped_{};
    std::array<bool, kFramesInFlight> meshSkinPaletteMemoryCoherent_{};
    VkDeviceSize meshSkinPaletteStride_ = 0;
    VkDeviceSize meshSkinPaletteBufferSize_ = 0;
    std::vector<std::uint32_t> meshSkinPaletteDynamicOffsets_;
    std::vector<std::size_t> meshSkinPaletteJointCounts_;
    std::vector<std::vector<std::array<float, 16>>> meshSkinPalettes_;
    std::uint32_t debugVertexCount_ = 0;
    std::array<VkBuffer, kFramesInFlight> forceVertexBuffers_{};
    std::array<VkDeviceMemory, kFramesInFlight> forceVertexMemories_{};
    std::array<bool, kFramesInFlight> forceVertexMemoryCoherent_{};
    std::array<void*, kFramesInFlight> forceVertexMapped_{};
    std::array<std::uint32_t, kFramesInFlight> forceVertexCounts_{};
    simulation::AeroTelemetry flightTelemetry_{};
    bool hasFlightTelemetry_ = false;
    bool forceVisualizationEnabled_ = true;
    std::uint32_t birdFirstVertex_ = 0;
    std::uint32_t birdBodyVertexCount_ = 0;
    std::uint32_t leftWingFirstVertex_ = 0;
    std::uint32_t leftWingVertexCount_ = 0;
    std::uint32_t rightWingFirstVertex_ = 0;
    std::uint32_t rightWingVertexCount_ = 0;
    std::uint32_t birdTailFirstVertex_ = 0;
    std::uint32_t birdTailVertexCount_ = 0;
    renderer::Matrix4f meshModelMatrix_{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    renderer::Matrix4f birdModelMatrix_{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    renderer::Matrix4f leftWingModelMatrix_{};
    renderer::Matrix4f rightWingModelMatrix_{};
    simulation::Vec3 lastBirdPosition_{};
    bool hasLastBirdPosition_ = false;

    VkCommandPool commandPool_ = VK_NULL_HANDLE;
    std::array<VkCommandBuffer, kFramesInFlight> commandBuffers_{};
    std::array<VkSemaphore, kFramesInFlight> imageAvailableSemaphores_{};
    std::vector<VkSemaphore> renderFinishedSemaphores_;
    std::array<VkFence, kFramesInFlight> inFlightFences_{};
    std::vector<VkFence> imagesInFlight_;
    std::uint32_t currentFrame_ = 0;
    bool initialized_ = false;
    bool framebufferResized_ = false;
    bool mouseLookActive_ = false;
    bg3::renderer::DebugCamera camera_{};
};
} // namespace bg3
