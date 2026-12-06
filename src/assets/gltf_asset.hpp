#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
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

struct GltfMeshVertex
{
    std::array<float, 3> position{};
    std::array<float, 3> normal{};
    std::array<float, 2> texcoord{};
};

struct GltfMeshData
{
    std::vector<GltfMeshVertex> vertices;
    // Runtime scene geometry is flattened into a triangle list.
    std::vector<std::uint32_t> indices;
};

struct GltfMeshResult
{
    bool success = false;
    std::string error;
    GltfMeshData mesh;
};

// Loads triangle geometry from the active glTF scene. Node transforms are
// baked into vertices and positions/normals are converted from glTF Y-up to
// the game's +Z-up coordinate system. Materials, textures, morph targets,
// skeletal deformation, and GPU upload are not part of this first importer.
GltfMeshResult load_gltf_scene_mesh(const std::filesystem::path& path);
} // namespace bg3::assets
