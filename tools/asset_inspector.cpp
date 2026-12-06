#include "assets/gltf_asset.hpp"

#include <iostream>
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
} // namespace

int main(int argc, char** argv)
{
    if (argc != 2 || std::string_view(argv[1]) == "--help")
    {
        std::cout << "Bird Game 3 glTF Asset Inspector\n\n"
                     "Usage:\n"
                     "  bg3_asset_inspector <model.gltf|model.glb>\n\n"
                     "The inspector validates glTF structure and inventories mesh, "
                     "material, skin, and animation data.\n";
        return argc == 2 ? 0 : 2;
    }

    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(argv[1]);

    if (!result.success)
    {
        std::cerr << "Asset inspection failed: " << result.error << '\n';
        return 1;
    }

    print_report(result.report);
    return 0;
}
