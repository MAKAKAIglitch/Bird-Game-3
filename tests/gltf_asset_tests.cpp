#include "assets/gltf_asset.hpp"

#include <filesystem>
#include <cmath>
#include <cstdint>
#include <vector>
#include <iostream>
#include <string_view>

#ifndef BG3_TEST_ASSET_DIR
#error BG3_TEST_ASSET_DIR must point to tests/assets
#endif

namespace
{
int fail(std::string_view message)
{
    std::cerr << "FAIL: " << message << '\n';
    return 1;
}

int test_valid_embedded_triangle()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "minimal_triangle.gltf";
    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(fixture);

    if (!result.success)
    {
        std::cerr << "Inspector error: " << result.error << '\n';
        return fail("valid embedded triangle was rejected");
    }

    const auto& report = result.report;
    if (report.format != "glTF" || report.meshes != 1 ||
        report.primitives != 1 || report.nodes != 1 || report.scenes != 1)
    {
        return fail("mesh/scene inventory is incorrect");
    }
    if (report.vertices != 3 || report.indices != 3 || report.triangles != 1)
    {
        return fail("triangle geometry counts are incorrect");
    }
    if (!report.has_positions || !report.has_normals || !report.has_texcoords)
    {
        return fail("POSITION, NORMAL, and TEXCOORD_0 were not detected");
    }
    if (report.primitives_without_normals != 0 ||
        report.primitives_without_texcoords != 0)
    {
        return fail("complete vertex attributes were reported as missing");
    }

    return 0;
}


int test_load_active_scene_triangle()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "minimal_triangle.gltf";
    const bg3::assets::GltfMeshResult result =
        bg3::assets::load_gltf_scene_mesh(fixture);

    if (!result.success)
    {
        std::cerr << "Runtime importer error: " << result.error << '\n';
        return fail("valid triangle could not be loaded by the runtime importer");
    }

    if (result.mesh.vertices.size() != 3 ||
        result.mesh.indices != std::vector<std::uint32_t>{0, 1, 2})
    {
        return fail("runtime triangle geometry counts or indices are incorrect");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-5F;
    };
    const auto& first = result.mesh.vertices[0];
    const auto& second = result.mesh.vertices[1];
    const auto& third = result.mesh.vertices[2];

    if (!close(first.position[0], 0.0F) ||
        !close(first.position[1], 0.0F) ||
        !close(first.position[2], 0.0F) ||
        !close(second.position[0], 1.0F) ||
        !close(second.position[1], 0.0F) ||
        !close(second.position[2], 0.0F) ||
        !close(third.position[0], 0.0F) ||
        !close(third.position[1], 0.0F) ||
        !close(third.position[2], 1.0F))
    {
        return fail("glTF Y-up to game Z-up position conversion is incorrect");
    }

    if (!close(first.normal[0], 0.0F) ||
        !close(first.normal[1], -1.0F) ||
        !close(first.normal[2], 0.0F))
    {
        return fail("glTF normal conversion is incorrect");
    }
    return 0;
}


int test_parent_node_transforms_are_baked()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "transformed_triangle.gltf";
    const bg3::assets::GltfMeshResult result =
        bg3::assets::load_gltf_scene_mesh(fixture);

    if (!result.success)
    {
        std::cerr << "Transformed importer error: " << result.error << '\n';
        return fail("nested node transforms could not be loaded");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-5F;
    };
    const auto& first = result.mesh.vertices[0].position;
    const auto& second = result.mesh.vertices[1].position;
    if (!close(first[0], 2.0F) || !close(first[1], -4.0F) ||
        !close(first[2], 4.0F) || !close(second[0], 3.0F) ||
        !close(second[1], -4.0F) || !close(second[2], 4.0F))
    {
        return fail("parent and child node translations were not composed correctly");
    }
    return 0;
}

int test_reject_external_path_traversal()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "unsafe_external_buffer.gltf";
    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(fixture);

    if (result.success)
    {
        return fail("external buffer path traversal was accepted");
    }
    if (result.error.find("leave the model directory") == std::string::npos)
    {
        std::cerr << "Unexpected rejection: " << result.error << '\n';
        return fail("path traversal rejection did not explain the reason");
    }
    return 0;
}

int test_missing_file()
{
    const std::filesystem::path missing =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "does_not_exist.gltf";
    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(missing);

    if (result.success || result.error.empty())
    {
        return fail("missing model file was not rejected cleanly");
    }
    return 0;
}
} // namespace

int main()
{
    if (test_valid_embedded_triangle() != 0 ||
        test_load_active_scene_triangle() != 0 ||
        test_parent_node_transforms_are_baked() != 0 ||
        test_reject_external_path_traversal() != 0 ||
        test_missing_file() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 glTF asset tests passed.\n";
    return 0;
}
