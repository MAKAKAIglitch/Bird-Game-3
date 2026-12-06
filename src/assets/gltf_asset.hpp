#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

namespace bg3::assets
{
struct GltfAssetReport
{
    std::string format;
    std::size_t buffers = 0;
    std::size_t meshes = 0;
    std::size_t primitives = 0;
    std::size_t nodes = 0;
    std::size_t scenes = 0;
    std::size_t materials = 0;
    std::size_t textures = 0;
    std::size_t images = 0;
    std::size_t skins = 0;
    std::size_t skinned_nodes = 0;
    std::size_t joints = 0;
    std::size_t animations = 0;
    std::size_t animation_channels = 0;
    std::size_t vertices = 0;
    std::size_t indices = 0;
    std::size_t triangles = 0;
    std::size_t primitives_without_normals = 0;
    std::size_t primitives_without_texcoords = 0;
    std::size_t primitives_without_material = 0;
    std::size_t non_triangle_primitives = 0;
    std::size_t external_images = 0;
    std::size_t embedded_images = 0;
    bool has_positions = false;
    bool has_normals = false;
    bool has_texcoords = false;
    bool has_tangents = false;
    bool has_skin_attributes = false;
    std::vector<std::string> warnings;
};

struct GltfAssetResult
{
    bool success = false;
    std::string error;
    GltfAssetReport report;
};

// Parses and validates a .gltf or .glb asset without executing content.
// External buffers and images are restricted to files inside the model folder.
// Image payloads are inventoried but not decoded by this tool.
GltfAssetResult inspect_gltf_asset(const std::filesystem::path& path);

inline constexpr std::uint32_t kNoGltfTexture =
    std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint32_t kNoGltfNode =
    std::numeric_limits<std::uint32_t>::max();
inline constexpr std::uint32_t kNoGltfSkin =
    std::numeric_limits<std::uint32_t>::max();

struct GltfMeshVertex
{
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    std::array<float, 2> texcoord{};
    std::array<float, 4> base_color{1.0F, 1.0F, 1.0F, 1.0F};
    // X = metallic, Y = roughness.
    std::array<float, 2> metallic_roughness{1.0F, 1.0F};
    // X = alpha-mask enabled, Y = alpha cutoff.
    std::array<float, 2> material_options{0.0F, 0.5F};
    // Four glTF JOINTS_0 indices address the primitive's GltfMeshSkin.
    std::array<std::uint16_t, 4> joints{};
    // Four normalized JOINTS_0 weights. Zero weights keep static vertices unskinned.
    std::array<float, 4> weights{};
};

struct GltfRigNode
{
    std::string name;
    std::uint32_t parent_index = kNoGltfNode;
    std::array<float, 3> translation{};
    // glTF XYZW quaternion converted into the game's +Z-up basis.
    std::array<float, 4> rotation{0.0F, 0.0F, 0.0F, 1.0F};
    std::array<float, 3> scale{1.0F, 1.0F, 1.0F};
    // Column-major local matrix, converted into the game's +Z-up basis.
    std::array<float, 16> local_matrix{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    bool uses_matrix = false;
};

struct GltfMeshSkin
{
    std::string name;
    std::uint32_t skeleton_root_node_index = kNoGltfNode;
    // JOINTS_0 values index this array, not the document-wide node array.
    std::vector<std::uint32_t> joint_node_indices;
    std::vector<std::array<float, 16>> inverse_bind_matrices;
};

struct GltfMeshTexture
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Decoded, tightly packed RGBA8 pixels in glTF row order.
    std::vector<std::uint8_t> pixels;
    std::int32_t min_filter = 9987; // LINEAR_MIPMAP_LINEAR
    std::int32_t mag_filter = 9729; // LINEAR
    std::int32_t wrap_s = 10497; // REPEAT
    std::int32_t wrap_t = 10497; // REPEAT
};

struct GltfMeshMaterial
{
    std::array<float, 4> base_color_factor{1.0F, 1.0F, 1.0F, 1.0F};
    float metallic_factor = 1.0F;
    float roughness_factor = 1.0F;
    std::uint32_t base_color_texture = kNoGltfTexture;
    std::uint32_t metallic_roughness_texture = kNoGltfTexture;
    bool double_sided = false;
    bool alpha_mask = false;
    float alpha_cutoff = 0.5F;
};

struct GltfMeshPrimitive
{
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t material_index = 0;
    std::uint32_t skin_index = kNoGltfSkin;
    std::uint32_t mesh_node_index = kNoGltfNode;
};

enum class GltfAnimationInterpolation : std::uint8_t
{
    linear,
    step,
    cubic_spline
};

enum class GltfAnimationPath : std::uint8_t
{
    translation,
    rotation,
    scale
};

struct GltfAnimationChannel
{
    std::uint32_t node_index = kNoGltfNode;
    GltfAnimationPath path = GltfAnimationPath::translation;
    GltfAnimationInterpolation interpolation = GltfAnimationInterpolation::linear;
    std::uint32_t components = 3;
    std::vector<float> times;
    // Values are stored as key_count * components floats.
    std::vector<float> values;
    // CUBICSPLINE tangents are stored separately, also key_count * components.
    std::vector<float> in_tangents;
    std::vector<float> out_tangents;
};

struct GltfAnimationClip
{
    std::string name;
    float duration_seconds = 0.0F;
    std::vector<GltfAnimationChannel> channels;
};

struct GltfAnimationPoseResult
{
    bool success = false;
    std::string error;
    // Column-major local and world transforms in the game's +Z-up basis.
    std::vector<std::array<float, 16>> local_matrices;
    std::vector<std::array<float, 16>> world_matrices;
    // Retained local TRS values allow cross-fading without linearly mixing
    // rotation matrices. Matrix-authored static nodes have a zero TRS flag.
    std::vector<std::array<float, 3>> local_translations;
    std::vector<std::array<float, 4>> local_rotations;
    std::vector<std::array<float, 3>> local_scales;
    std::vector<std::uint8_t> local_trs_enabled;
};

struct GltfSkinningPaletteResult
{
    bool success = false;
    std::string error;
    // Column-major matrices matching the primitive skin's JOINTS_0 ordering.
    std::vector<std::array<float, 16>> matrices;
};

struct GltfMeshData
{
    std::vector<GltfMeshVertex> vertices;
    // Runtime scene geometry is flattened into a triangle list.
    std::vector<std::uint32_t> indices;
    // Primitive ranges stay separate so the renderer can bind their materials.
    std::vector<GltfMeshPrimitive> primitives;
    std::vector<GltfMeshMaterial> materials;
    std::vector<GltfRigNode> rig_nodes;
    std::vector<GltfMeshSkin> skins;
    std::vector<GltfAnimationClip> animations;
    // The texture vector uses glTF texture indices; unreferenced entries are empty.
    std::vector<GltfMeshTexture> textures;
};

struct GltfMeshResult
{
    bool success = false;
    std::string error;
    GltfMeshData mesh;
};

// Loads triangle geometry from the active glTF scene. Node transforms are
// baked into vertices and positions/normals are converted from glTF Y-up to
// the game's +Z-up coordinate system. Metallic-roughness materials and
// PNG/JPEG textures are decoded. Skin hierarchy, inverse bind matrices,
// and four JOINTS_0/WEIGHTS_0 influences are imported for Vulkan vertex skinning.
// TRS animation clips are sampled on the CPU and connected to per-frame GPU joint
// palettes. GPU runtime validation, morph targets, and secondary influence sets
// remain pending.
GltfMeshResult load_gltf_scene_mesh(const std::filesystem::path& path);

// Samples one imported animation at a time in seconds. Time is clamped by
// default; loop=true wraps it over the clip duration. The result contains
// local and hierarchy-composed world matrices for every imported rig node.
GltfAnimationPoseResult sample_gltf_animation(
    const GltfMeshData& mesh,
    std::size_t animation_index,
    float time_seconds,
    bool loop = false);

// Builds the unanimated hierarchy pose from imported node-local transforms.
GltfAnimationPoseResult build_gltf_bind_pose(const GltfMeshData& mesh);

// Blends two evaluated poses using linear translation/scale interpolation and
// shortest-path quaternion slerp. Matrix-authored nodes must be unchanged in
// both poses; arbitrary matrix interpolation is intentionally not attempted.
GltfAnimationPoseResult blend_gltf_animation_poses(
    const GltfMeshData& mesh,
    const GltfAnimationPoseResult& first,
    const GltfAnimationPoseResult& second,
    float alpha);

// Builds a mesh-space skin palette for one primitive. Imported positions have
// their mesh-node transform baked in, so each joint matrix includes the
// inverse mesh-node world transform before it is sent to the vertex shader.
GltfSkinningPaletteResult build_gltf_skinning_palette(
    const GltfMeshData& mesh,
    std::size_t primitive_index,
    const GltfAnimationPoseResult& pose);

// Reuses a bind pose already composed for the current model/frame.
GltfSkinningPaletteResult build_gltf_skinning_palette(
    const GltfMeshData& mesh,
    std::size_t primitive_index,
    const GltfAnimationPoseResult& pose,
    const GltfAnimationPoseResult& bind_pose);
} // namespace bg3::assets
