#include "assets/gltf_asset.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

namespace
{
void print_report(const bg3::assets::GltfAssetReport& report)
{
    std::cout << "Format: " << report.format << '\n'
              << "Buffers: " << report.buffers << '\n'
              << "Scenes: " << report.scenes << '\n'
              << "Nodes: " << report.nodes << '\n'
              << "Meshes: " << report.meshes << '\n'
              << "Primitives: " << report.primitives << '\n'
              << "Vertices: " << report.vertices << '\n'
              << "Indices: " << report.indices << '\n'
              << "Triangles: " << report.triangles << '\n'
              << "Materials: " << report.materials << '\n'
              << "Textures: " << report.textures << '\n'
              << "Images: " << report.images << '\n'
              << "  Embedded images: " << report.embedded_images << '\n'
              << "  External images: " << report.external_images << '\n'
              << "Skins: " << report.skins << '\n'
              << "Skinned nodes: " << report.skinned_nodes << '\n'
              << "Skin joints: " << report.joints << '\n'
              << "Animations: " << report.animations << '\n'
              << "Animation channels: " << report.animation_channels << '\n'
              << "Attributes:\n"
              << "  POSITION: " << (report.has_positions ? "yes" : "no") << '\n'
              << "  NORMAL: " << (report.has_normals ? "yes" : "no") << '\n'
              << "  TEXCOORD_0: " << (report.has_texcoords ? "yes" : "no") << '\n'
              << "  TANGENT: " << (report.has_tangents ? "yes" : "no") << '\n'
              << "  JOINTS_0 + WEIGHTS_0: "
              << (report.has_skin_attributes ? "yes" : "no") << '\n';

    if (report.warnings.empty())
    {
        std::cout << "Warnings: none\n";
    }
    else
    {
        std::cout << "Warnings:\n";
        for (const std::string& warning : report.warnings)
        {
            std::cout << "  - " << warning << '\n';
        }
    }

    std::cout << "\nStructural validation passed. "
                 "Asset licensing must be checked separately.\n";
}

void print_mesh_report(const bg3::assets::GltfMeshData& mesh)
{
    std::array<float, 3> minimum{
        std::numeric_limits<float>::max(),
        std::numeric_limits<float>::max(),
        std::numeric_limits<float>::max()
    };
    std::array<float, 3> maximum{
        std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest(),
        std::numeric_limits<float>::lowest()
    };

    for (const bg3::assets::GltfMeshVertex& vertex : mesh.vertices)
    {
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            minimum[axis] = std::min(minimum[axis], vertex.position[axis]);
            maximum[axis] = std::max(maximum[axis], vertex.position[axis]);
        }
    }

    std::cout << "Runtime mesh import passed.\n"
              << "Vertices: " << mesh.vertices.size() << '\n'
              << "Triangle indices: " << mesh.indices.size() << '\n'
              << "Triangles: " << mesh.indices.size() / 3U << '\n'
              << "Primitives: " << mesh.primitives.size() << '\n'
              << "Materials: " << (mesh.materials.empty() ? 0U : mesh.materials.size() - 1U) << '\n'
              << "Rig nodes: " << mesh.rig_nodes.size() << '\n'
              << "Skins: " << mesh.skins.size() << '\n'
              << "Animations: " << mesh.animations.size() << '\n'
              << "glTF textures: " << mesh.textures.size() << '\n'
              << "Decoded textures: " << std::count_if(
                     mesh.textures.begin(), mesh.textures.end(),
                     [](const auto& texture) { return !texture.pixels.empty(); }) << '\n'
              << "Animation clips:\n";
    for (const bg3::assets::GltfAnimationClip& clip : mesh.animations)
    {
        std::cout << "  - " << (clip.name.empty() ? "<unnamed>" : clip.name)
                  << ": " << clip.duration_seconds << " s, "
                  << clip.channels.size() << " channels\n";
    }

    std::cout << "Coordinate system: right-handed, Z-up\n"
              << "Bounds:\n"
              << "  X: " << minimum[0] << " .. " << maximum[0] << '\n'
              << "  Y: " << minimum[1] << " .. " << maximum[1] << '\n'
              << "  Z: " << minimum[2] << " .. " << maximum[2] << '\n'
              << "Note: CPU import preserves rig nodes, skin joints, inverse bind "
                 "matrices, and four vertex influences. TRS clips can be sampled into "
                 "local/world poses and joint palettes. This inspector does not render; "
                 "use birdgame --model to exercise Vulkan skinning.\n";
}
} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--help")
    {
        std::cout << "Bird Game 3 glTF Asset Inspector\n\n"
                     "Usage:\n"
                     "  bg3_asset_inspector <model.gltf|model.glb>\n"
                     "  bg3_asset_inspector --mesh <model.gltf|model.glb>\n\n"
                     "Default mode validates structure and inventories model data.\n"
                     "--mesh loads active-scene triangle geometry on the CPU and "
                     "reports its bounds and imported animation clips. CPU animation "
                     "sampling is supported; GPU skin deformation is not yet rendered.\n";
        return 0;
    }

    const bool load_mesh = argc == 3 &&
                           std::string_view(argv[1]) == "--mesh";
    const bool inspect_model = argc == 2;
    if (!load_mesh && !inspect_model)
    {
        std::cerr << "Invalid arguments. Run bg3_asset_inspector --help.\n";
        return 2;
    }

    const char* model_path = argv[load_mesh ? 2 : 1];
    if (load_mesh)
    {
        const bg3::assets::GltfMeshResult result =
            bg3::assets::load_gltf_scene_mesh(model_path);
        if (!result.success)
        {
            std::cerr << "Runtime mesh import failed: " << result.error << '\n';
            return 1;
        }

        print_mesh_report(result.mesh);
        return 0;
    }

    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(model_path);
    if (!result.success)
    {
        std::cerr << "Asset inspection failed: " << result.error << '\n';
        return 1;
    }

    print_report(result.report);
    return 0;
}
