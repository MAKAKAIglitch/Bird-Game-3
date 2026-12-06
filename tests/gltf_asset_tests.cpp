#include "assets/gltf_asset.hpp"

#include <filesystem>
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
        test_reject_external_path_traversal() != 0 ||
        test_missing_file() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 glTF asset tests passed.\n";
    return 0;
}
