#include "assets/gltf_asset.hpp"
#include "assets/gltf_flight_animator.hpp"

#include <filesystem>
#include <cmath>
#include <array>
#include <algorithm>
#include <cstdint>
#include <vector>
#include <iostream>
#include <string_view>
#include <limits>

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


int test_material_factors_and_embedded_texture()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "material_triangle.gltf";
    const bg3::assets::GltfMeshResult result =
        bg3::assets::load_gltf_scene_mesh(fixture);

    if (!result.success)
    {
        std::cerr << "Material importer error: " << result.error << '\n';
        return fail("embedded PNG and PBR material could not be imported");
    }

    if (result.mesh.materials.size() != 2 ||
        result.mesh.primitives.size() != 1 ||
        result.mesh.textures.size() != 1)
    {
        return fail("material, primitive, or texture inventory is incorrect");
    }

    const auto& primitive = result.mesh.primitives[0];
    const auto& material = result.mesh.materials[1];
    const auto& texture = result.mesh.textures[0];
    if (primitive.first_index != 0 ||
        primitive.index_count != 3 ||
        primitive.material_index != 1)
    {
        return fail("primitive index range or material index is incorrect");
    }
    if (material.base_color_texture != 0 ||
        material.metallic_roughness_texture != 0 ||
        !material.double_sided ||
        !material.alpha_mask)
    {
        return fail("PBR texture slots or alpha material flags are incorrect");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-5F;
    };
    if (!close(material.base_color_factor[0], 0.8F) ||
        !close(material.base_color_factor[1], 0.6F) ||
        !close(material.base_color_factor[2], 0.4F) ||
        !close(material.metallic_factor, 0.25F) ||
        !close(material.roughness_factor, 0.75F) ||
        !close(material.alpha_cutoff, 0.3F))
    {
        return fail("glTF metallic-roughness material factors were not preserved");
    }

    if (texture.width != 2 || texture.height != 2 ||
        texture.pixels.size() != 16 ||
        texture.pixels[0] != 255 || texture.pixels[1] != 0 ||
        texture.pixels[2] != 0 || texture.pixels[3] != 255 ||
        texture.pixels[4] != 0 || texture.pixels[5] != 255)
    {
        return fail("embedded PNG was not decoded into the expected RGBA8 pixels");
    }

    if (result.mesh.vertices.size() != 3 ||
        !close(result.mesh.vertices[0].base_color[0], 0.8F) ||
        !close(result.mesh.vertices[0].metallic_roughness[0], 0.25F) ||
        !close(result.mesh.vertices[0].metallic_roughness[1], 0.75F) ||
        !close(result.mesh.vertices[0].material_options[0], 1.0F) ||
        !close(result.mesh.vertices[0].material_options[1], 0.3F))
    {
        return fail("PBR factors were not baked into GPU-ready vertices");
    }

    if (texture.min_filter != 9728 || texture.mag_filter != 9729 ||
        texture.wrap_s != 33648 || texture.wrap_t != 33071)
    {
        return fail("glTF sampler settings were not preserved");
    }

    return 0;
}

int test_skin_hierarchy_and_vertex_weights()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "rigged_triangle.gltf";
    const bg3::assets::GltfMeshResult result =
        bg3::assets::load_gltf_scene_mesh(fixture);

    if (!result.success)
    {
        std::cerr << "Skinned importer error: " << result.error << '\n';
        return fail("a minimal rigged triangle could not be imported");
    }

    if (result.mesh.rig_nodes.size() != 3 ||
        result.mesh.skins.size() != 1 ||
        result.mesh.skins[0].joint_node_indices != std::vector<std::uint32_t>{1} ||
        result.mesh.skins[0].inverse_bind_matrices.size() != 1 ||
        result.mesh.primitives.size() != 1)
    {
        return fail("rig node, skin, joint, or inverse-bind-matrix inventory is incorrect");
    }

    const auto& skin = result.mesh.skins[0];
    const auto& primitive = result.mesh.primitives[0];
    if (skin.skeleton_root_node_index != 1 ||
        result.mesh.rig_nodes[1].parent_index != 0 ||
        primitive.skin_index != 0 ||
        primitive.mesh_node_index != 2)
    {
        return fail("skin node hierarchy or primitive-to-rig references are incorrect");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-5F;
    };
    const auto& vertex = result.mesh.vertices[0];
    if (vertex.joints != std::array<std::uint16_t, 4>{0, 0, 0, 0} ||
        !close(vertex.weights[0], 1.0F) ||
        !close(vertex.weights[1], 0.0F) ||
        !close(vertex.weights[2], 0.0F) ||
        !close(vertex.weights[3], 0.0F))
    {
        return fail("JOINTS_0 indices or normalized WEIGHTS_0 values are incorrect");
    }

    if (!close(result.mesh.rig_nodes[2].translation[0], 1.0F) ||
        !close(result.mesh.rig_nodes[2].translation[1], -3.0F) ||
        !close(result.mesh.rig_nodes[2].translation[2], 2.0F) ||
        !close(skin.inverse_bind_matrices[0][0], 1.0F) ||
        !close(skin.inverse_bind_matrices[0][5], 1.0F) ||
        !close(skin.inverse_bind_matrices[0][10], 1.0F) ||
        !close(skin.inverse_bind_matrices[0][12], 1.0F) ||
        !close(skin.inverse_bind_matrices[0][13], -3.0F) ||
        !close(skin.inverse_bind_matrices[0][14], 2.0F) ||
        !close(skin.inverse_bind_matrices[0][15], 1.0F))
    {
        return fail("rig transforms or converted inverse-bind matrix are incorrect");
    }

    const auto bind_pose = bg3::assets::build_gltf_bind_pose(result.mesh);
    if (!bind_pose.success)
    {
        std::cerr << "Imported bind-pose error: " << bind_pose.error << '\n';
        return fail("the imported rig bind pose could not be composed");
    }
    const auto bind_palette = bg3::assets::build_gltf_skinning_palette(
        result.mesh, 0, bind_pose);
    if (!bind_palette.success || bind_palette.matrices.size() != 1)
    {
        std::cerr << "Imported bind-palette error: " << bind_palette.error << '\n';
        return fail("the imported rig did not produce its bind-pose joint palette");
    }
    for (std::size_t component = 0; component < 16; ++component)
    {
        const float expected = component % 5U == 0U ? 1.0F : 0.0F;
        if (!close(bind_palette.matrices[0][component], expected))
        {
            return fail("imported inverse-bind and baked mesh transforms do not produce an identity bind palette");
        }
    }

    return 0;
}

int test_animation_clip_import_and_sampling()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "animated_rig.gltf";
    const bg3::assets::GltfAssetResult inspected =
        bg3::assets::inspect_gltf_asset(fixture);
    if (!inspected.success || inspected.report.animations != 1 ||
        inspected.report.animation_channels != 4)
    {
        std::cerr << "Animation inspection error: " << inspected.error << '\n';
        return fail("animation clip or channel inventory is incorrect");
    }

    const bg3::assets::GltfMeshResult imported =
        bg3::assets::load_gltf_scene_mesh(fixture);
    if (!imported.success)
    {
        std::cerr << "Animation importer error: " << imported.error << '\n';
        return fail("TRS animation clip could not be imported");
    }
    if (imported.mesh.animations.size() != 1 ||
        imported.mesh.animations[0].name != "test_bird_motion" ||
        imported.mesh.animations[0].channels.size() != 4 ||
        std::abs(imported.mesh.animations[0].duration_seconds - 1.0F) > 1.0e-5F)
    {
        return fail("animation name, duration, or channel count is incorrect");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-4F;
    };

    const auto middle = bg3::assets::sample_gltf_animation(
        imported.mesh, 0, 0.5F);
    if (!middle.success || middle.local_matrices.size() != 3 ||
        middle.world_matrices.size() != 3)
    {
        std::cerr << "Middle pose error: " << middle.error << '\n';
        return fail("animation midpoint could not be evaluated");
    }

    const auto& middle_root = middle.local_matrices[0];
    const auto& middle_local = middle.local_matrices[1];
    const auto& middle_world = middle.world_matrices[1];
    const float half_angle_cosine = std::sqrt(0.5F);
    if (!close(middle_root[0], half_angle_cosine) ||
        !close(middle_root[1], half_angle_cosine) ||
        !close(middle_root[4], -half_angle_cosine) ||
        !close(middle_root[5], half_angle_cosine))
    {
        return fail("LINEAR quaternion shortest-path slerp is incorrect");
    }
    if (!close(middle_local[12], 0.0F) ||
        !close(middle_local[13], 0.0F) ||
        !close(middle_local[14], 1.0F) ||
        !close(middle_local[0], 2.5F) ||
        !close(middle_local[5], 1.5F) ||
        !close(middle_local[10], 1.5F) ||
        !close(middle_world[14], 1.0F))
    {
        return fail("LINEAR translation or CUBICSPLINE scale sampling is incorrect");
    }

    const auto bind_pose = bg3::assets::build_gltf_bind_pose(imported.mesh);
    if (!bind_pose.success ||
        bind_pose.local_trs_enabled.size() != imported.mesh.rig_nodes.size())
    {
        std::cerr << "Animation bind-pose error: " << bind_pose.error << '\n';
        return fail("bind pose did not retain local TRS values for blending");
    }

    const auto zero_blend = bg3::assets::blend_gltf_animation_poses(
        imported.mesh, bind_pose, middle, 0.0F);
    const auto full_blend = bg3::assets::blend_gltf_animation_poses(
        imported.mesh, bind_pose, middle, 1.0F);
    const auto half_blend = bg3::assets::blend_gltf_animation_poses(
        imported.mesh, bind_pose, middle, 0.5F);
    if (!zero_blend.success || !full_blend.success || !half_blend.success)
    {
        std::cerr << "Pose blend errors: " << zero_blend.error << " / "
                  << full_blend.error << " / " << half_blend.error << '\n';
        return fail("animation poses could not be cross-faded");
    }

    for (std::size_t node = 0; node < imported.mesh.rig_nodes.size(); ++node)
    {
        for (std::size_t component = 0; component < 16U; ++component)
        {
            if (!close(zero_blend.local_matrices[node][component],
                       bind_pose.local_matrices[node][component]) ||
                !close(full_blend.local_matrices[node][component],
                       middle.local_matrices[node][component]))
            {
                return fail("blend endpoints must exactly match their source poses");
            }
        }
    }

    const float quarter_sine = std::sin(3.14159265358979323846F / 8.0F);
    const float quarter_cosine = std::cos(3.14159265358979323846F / 8.0F);
    const auto& blended_root = half_blend.local_matrices[0];
    const auto& blended_joint = half_blend.local_matrices[1];
    if (!close(blended_root[0], quarter_cosine) ||
        !close(blended_root[1], quarter_sine) ||
        !close(blended_root[4], -quarter_sine) ||
        !close(blended_root[5], quarter_cosine) ||
        !close(blended_joint[14], 0.5F) ||
        !close(blended_joint[0], 1.75F) ||
        !close(blended_joint[5], 1.25F) ||
        !close(blended_joint[10], 1.25F) ||
        !close(half_blend.world_matrices[1][14], 0.5F))
    {
        return fail("TRS blend should use linear translation/scale and quaternion slerp");
    }

    const auto invalid_blend = bg3::assets::blend_gltf_animation_poses(
        imported.mesh,
        bind_pose,
        middle,
        std::numeric_limits<float>::quiet_NaN());
    if (invalid_blend.success || invalid_blend.error.empty())
    {
        return fail("non-finite blend alpha was not rejected");
    }

    const auto endpoint = bg3::assets::sample_gltf_animation(
        imported.mesh, 0, 1.0F);
    if (!endpoint.success)
    {
        std::cerr << "Endpoint pose error: " << endpoint.error << '\n';
        return fail("animation endpoint could not be evaluated");
    }
    const auto& endpoint_local = endpoint.local_matrices[1];
    if (!close(endpoint_local[12], 0.0F) ||
        !close(endpoint_local[13], 0.0F) ||
        !close(endpoint_local[14], 2.0F) ||
        !close(endpoint_local[1], 3.0F) ||
        !close(endpoint_local[4], -2.0F))
    {
        return fail("STEP quaternion rotation or endpoint TRS conversion is incorrect");
    }

    const auto wrapped = bg3::assets::sample_gltf_animation(
        imported.mesh, 0, 1.5F, true);
    if (!wrapped.success ||
        !close(wrapped.local_matrices[1][14], middle_local[14]))
    {
        return fail("looping animation time did not wrap to the expected pose");
    }

    const auto clamped = bg3::assets::sample_gltf_animation(
        imported.mesh, 0, 5.0F);
    if (!clamped.success ||
        !close(clamped.local_matrices[1][14], endpoint_local[14]))
    {
        return fail("non-looping animation time did not clamp to its last key");
    }

    const auto invalid_time = bg3::assets::sample_gltf_animation(
        imported.mesh, 0, std::numeric_limits<float>::quiet_NaN());
    if (invalid_time.success || invalid_time.error.empty())
    {
        return fail("non-finite animation sample time was not rejected");
    }

    return 0;
}

int test_bind_pose_and_skinning_palette()
{
    using Matrix = std::array<float, 16>;
    constexpr Matrix identity{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };

    bg3::assets::GltfMeshData mesh{};
    mesh.rig_nodes.resize(2);
    mesh.rig_nodes[0].local_matrix = identity;
    mesh.rig_nodes[0].local_matrix[12] = 3.0F;
    mesh.rig_nodes[1].parent_index = 0;
    mesh.rig_nodes[1].local_matrix = identity;

    bg3::assets::GltfMeshSkin skin{};
    skin.joint_node_indices = {1};
    skin.inverse_bind_matrices = {identity};
    mesh.skins.push_back(skin);

    bg3::assets::GltfMeshPrimitive primitive{};
    primitive.skin_index = 0;
    primitive.mesh_node_index = 0;
    mesh.primitives.push_back(primitive);

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-5F;
    };

    auto pose = bg3::assets::build_gltf_bind_pose(mesh);
    if (!pose.success || pose.world_matrices.size() != 2 ||
        !close(pose.world_matrices[0][12], 3.0F) ||
        !close(pose.world_matrices[1][12], 3.0F))
    {
        std::cerr << "Bind pose error: " << pose.error << '\n';
        return fail("bind-pose hierarchy composition is incorrect");
    }

    auto palette = bg3::assets::build_gltf_skinning_palette(mesh, 0, pose);
    if (!palette.success || palette.matrices.size() != 1)
    {
        std::cerr << "Bind palette error: " << palette.error << '\n';
        return fail("bind-pose skinning palette could not be built");
    }
    const Matrix& bind_matrix = palette.matrices[0];
    for (std::size_t index = 0; index < 16; ++index)
    {
        if (!close(bind_matrix[index], identity[index]))
        {
            return fail("bind-pose skinning palette is not identity");
        }
    }

    const auto cached_palette = bg3::assets::build_gltf_skinning_palette(
        mesh, 0, pose, pose);
    if (!cached_palette.success || cached_palette.matrices.size() != 1)
    {
        std::cerr << "Cached bind palette error: " << cached_palette.error << '\n';
        return fail("cached bind-pose palette construction failed");
    }
    for (std::size_t index = 0; index < 16; ++index)
    {
        if (!close(cached_palette.matrices[0][index], bind_matrix[index]))
        {
            return fail("cached and automatic bind-pose palette paths disagree");
        }
    }

    pose.world_matrices[1][13] += 2.0F;
    palette = bg3::assets::build_gltf_skinning_palette(mesh, 0, pose);
    if (!palette.success ||
        !close(palette.matrices[0][12], 0.0F) ||
        !close(palette.matrices[0][13], 2.0F) ||
        !close(palette.matrices[0][14], 0.0F))
    {
        std::cerr << "Animated palette error: " << palette.error << '\n';
        return fail("animated joint displacement was not reflected in the skinning palette");
    }

    const Matrix joint_pose_palette = palette.matrices[0];
    pose.world_matrices[0][12] += 7.0F;
    palette = bg3::assets::build_gltf_skinning_palette(mesh, 0, pose);
    if (!palette.success)
    {
        std::cerr << "Animated mesh-node palette error: " << palette.error << '\n';
        return fail("palette evaluation failed after an independent mesh-node pose change");
    }
    for (std::size_t index = 0; index < 16; ++index)
    {
        if (!close(palette.matrices[0][index], joint_pose_palette[index]))
        {
            return fail("skinning palette incorrectly used the animated mesh-node transform instead of its baked bind transform");
        }
    }

    mesh.rig_nodes[0].local_matrix[0] = 0.0F;
    const auto singular_pose = bg3::assets::build_gltf_bind_pose(mesh);
    if (!singular_pose.success)
    {
        return fail("a finite but singular node transform should remain a valid pose");
    }
    palette = bg3::assets::build_gltf_skinning_palette(
        mesh, 0, singular_pose);
    if (palette.success || palette.error.empty())
    {
        return fail("singular mesh-node transforms were not rejected for skinning");
    }

    return 0;
}

int test_prototype_pigeon_asset()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_PROJECT_DIR) /
        "assets" / "prototype_pigeon.gltf";
    const bg3::assets::GltfAssetResult inspected =
        bg3::assets::inspect_gltf_asset(fixture);
    if (!inspected.success ||
        inspected.report.meshes != 1 ||
        inspected.report.nodes != 13 ||
        inspected.report.primitives != 5 ||
        inspected.report.materials != 4 ||
        inspected.report.skins != 1 ||
        inspected.report.joints != 11 ||
        inspected.report.animations != 7 ||
        inspected.report.animation_channels != 32)
    {
        std::cerr << "Pigeon inspection error: " << inspected.error << '\n';
        return fail("prototype pigeon inventory is incorrect");
    }

    const bg3::assets::GltfMeshResult imported =
        bg3::assets::load_gltf_scene_mesh(fixture);
    if (!imported.success)
    {
        std::cerr << "Pigeon importer error: " << imported.error << '\n';
        return fail("original prototype pigeon could not be imported");
    }

    const bg3::assets::GltfMeshData& mesh = imported.mesh;
    if (mesh.vertices.size() != 2020U ||
        mesh.indices.size() != 9312U ||
        mesh.primitives.size() != 5U ||
        // Slot zero is the fallback; the four glTF materials occupy slots 1-4.
        mesh.materials.size() != 5U ||
        mesh.rig_nodes.size() != 13U ||
        mesh.skins.size() != 1U ||
        mesh.skins[0].joint_node_indices !=
            std::vector<std::uint32_t>{1U, 2U, 3U, 4U, 5U, 7U, 8U, 9U, 10U, 11U, 12U} ||
        mesh.animations.size() != 7U ||
        mesh.animations[0].name != "flap_cycle" ||
        mesh.animations[0].channels.size() != 2U ||
        mesh.animations[1].name != "idle_loop" ||
        mesh.animations[2].name != "glide_loop" ||
        mesh.animations[3].name != "stall_loop" ||
        mesh.animations[4].name != "takeoff" ||
        mesh.animations[5].name != "landing" ||
        mesh.animations[6].name != "ground_walk_loop" ||
        mesh.animations[6].channels.size() != 7U)
    {
        std::cerr << "Pigeon mesh metrics: vertices=" << mesh.vertices.size()
                  << ", indices=" << mesh.indices.size()
                  << ", primitives=" << mesh.primitives.size()
                  << ", materials=" << mesh.materials.size()
                  << ", rig_nodes=" << mesh.rig_nodes.size()
                  << ", skins=" << mesh.skins.size()
                  << ", animations=" << mesh.animations.size() << '\\n';
        if (!mesh.skins.empty())
        {
            std::cerr << "Pigeon joint node indices:";
            for (const std::uint32_t joint : mesh.skins[0].joint_node_indices)
                std::cerr << ' ' << joint;
            std::cerr << '\\n';
        }
        for (std::size_t i = 0; i < mesh.animations.size(); ++i)
        {
            std::cerr << "Pigeon animation[" << i << "]: "
                      << mesh.animations[i].name << ", channels="
                      << mesh.animations[i].channels.size() << '\\n';
        }
        return fail("prototype pigeon geometry, materials, rig, or flap clip is incomplete");
    }

    if (mesh.primitives[4].index_count != 432U ||
        mesh.primitives[4].material_index != 2U)
    {
        return fail("the two skinned legs must contribute the expected low-poly geometry");
    }

    for (const bg3::assets::GltfMeshPrimitive& primitive : mesh.primitives)
    {
        if (primitive.skin_index != 0U ||
            primitive.mesh_node_index != 6U ||
            primitive.index_count == 0U ||
            primitive.index_count % 3U != 0U)
        {
            return fail("prototype pigeon primitive does not reference its shared skin correctly");
        }
    }

    std::array<std::size_t, 11> joint_influence_counts{};
    for (const bg3::assets::GltfMeshVertex& vertex : mesh.vertices)
    {
        float weight_sum = 0.0F;
        for (std::size_t influence = 0; influence < 4U; ++influence)
        {
            if (!std::isfinite(vertex.weights[influence]) ||
                vertex.weights[influence] < 0.0F)
            {
                return fail("prototype pigeon contains an invalid vertex skin weight");
            }
            weight_sum += vertex.weights[influence];
            if (vertex.weights[influence] > 0.0F &&
                vertex.joints[influence] >= 11U)
            {
                return fail("prototype pigeon vertex references a missing joint");
            }
            if (vertex.weights[influence] > 0.0F)
            {
                ++joint_influence_counts[vertex.joints[influence]];
            }
        }
        if (std::abs(weight_sum - 1.0F) > 1.0e-4F)
        {
            return fail("prototype pigeon vertex weights are not normalized");
        }
    }
    if (joint_influence_counts[5] == 0U ||
        joint_influence_counts[6] == 0U ||
        joint_influence_counts[8] != 72U ||
        joint_influence_counts[10] != 72U ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "left_leg_joint"; }) ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "right_leg_joint"; }) ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "left_knee_joint"; }) ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "left_ankle_joint"; }) ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "right_knee_joint"; }) ||
        !std::any_of(mesh.rig_nodes.begin(), mesh.rig_nodes.end(),
            [](const auto& node) { return node.name == "right_ankle_joint"; }))
    {
        return fail("both leg joints must exist and influence their leg geometry");
    }

    const auto close = [](float left, float right)
    {
        return std::abs(left - right) <= 1.0e-4F;
    };

    const auto bind_pose = bg3::assets::build_gltf_bind_pose(mesh);
    if (!bind_pose.success)
    {
        std::cerr << "Pigeon bind-pose error: " << bind_pose.error << '\n';
        return fail("prototype pigeon bind pose could not be composed");
    }
    for (std::size_t primitive_index = 0;
         primitive_index < mesh.primitives.size(); ++primitive_index)
    {
        const auto palette = bg3::assets::build_gltf_skinning_palette(
            mesh, primitive_index, bind_pose, bind_pose);
        if (!palette.success || palette.matrices.size() != 11U)
        {
            std::cerr << "Pigeon bind-palette error: " << palette.error << '\n';
            return fail("prototype pigeon did not produce a seven-joint bind palette");
        }
        for (const auto& matrix : palette.matrices)
        {
            for (std::size_t component = 0; component < 16U; ++component)
            {
                const float expected =
                    component % 5U == 0U ? 1.0F : 0.0F;
                if (!close(matrix[component], expected))
                {
                    return fail("prototype pigeon inverse-bind matrices do not produce identity at rest");
                }
            }
        }
    }

    const std::array<std::string_view, 7> expected_clip_names{
        "flap_cycle", "idle_loop", "glide_loop",
        "stall_loop", "takeoff", "landing", "ground_walk_loop"
    };
    for (std::size_t clip_index = 0; clip_index < expected_clip_names.size(); ++clip_index)
    {
        if (mesh.animations[clip_index].name != expected_clip_names[clip_index])
        {
            return fail("prototype pigeon semantic animation names are incorrect");
        }
        const auto sampled = bg3::assets::sample_gltf_animation(
            mesh, clip_index, 0.5F, false);
        if (!sampled.success ||
            sampled.local_matrices.size() != mesh.rig_nodes.size() ||
            sampled.world_matrices.size() != mesh.rig_nodes.size())
        {
            std::cerr << "Pigeon semantic clip error: " << sampled.error << '\n';
            return fail("a bundled semantic animation clip could not be sampled");
        }
    }

    const bg3::assets::GltfFlightAnimationClips discovered_clips =
        bg3::assets::discover_gltf_flight_animation_clips(mesh);
    if (discovered_clips.idle != 1U ||
        discovered_clips.flap != 0U ||
        discovered_clips.glide != 2U ||
        discovered_clips.stall != 3U ||
        discovered_clips.takeoff != 4U ||
        discovered_clips.landing != 5U ||
        discovered_clips.ground_walk != 6U)
    {
        return fail("runtime clip discovery did not find every bundled pigeon animation");
    }

    bg3::assets::GltfFlightAnimator ik_animator(discovered_clips);
    auto ik_pose = ik_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.016, 0.0, 0.0, 1.0);
    ik_pose = ik_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.016, 0.0, 0.0, 1.0);
    if (!ik_pose.success ||
        ik_pose.local_rotations.size() != mesh.rig_nodes.size() ||
        ik_pose.local_matrices.size() != mesh.rig_nodes.size() ||
        ik_pose.world_matrices.size() != mesh.rig_nodes.size())
    {
        std::cerr << "Ground leg IK animation error: " << ik_pose.error << '\\n';
        return fail("ground-walk IK did not produce a complete rig pose");
    }
    for (const std::size_t node : {9U, 10U, 11U, 12U})
    {
        const auto& q = ik_pose.local_rotations[node];
        if (!std::isfinite(q[0]) || !std::isfinite(q[1]) ||
            !std::isfinite(q[2]) || !std::isfinite(q[3]) ||
            !std::isfinite(ik_pose.world_matrices[node][14]) ||
            std::abs(q[1]) < 1.0e-5F)
        {
            return fail("procedural knee/ankle IK generated a non-finite transform");
        }
    }

    const auto walk_pose =
        bg3::assets::sample_gltf_animation(mesh, 6U, 0.5F);
    const auto walk_palette = bg3::assets::build_gltf_skinning_palette(
        mesh, 4U, walk_pose, bind_pose);
    if (!walk_pose.success || !walk_palette.success ||
        walk_palette.matrices.size() != 11U ||
        !(std::abs(walk_palette.matrices[5][2]) > 0.2F) ||
        !(std::abs(walk_palette.matrices[6][2]) > 0.2F) ||
        !(walk_palette.matrices[5][2] * walk_palette.matrices[6][2] < 0.0F))
    {
        return fail("ground-walk animation must swing the two leg joints in opposite phases");
    }

    const auto flap_pose =
        bg3::assets::sample_gltf_animation(mesh, 0U, 0.5F);
    if (!flap_pose.success)
    {
        std::cerr << "Pigeon flap pose error: " << flap_pose.error << '\n';
        return fail("prototype pigeon flap clip could not be sampled");
    }
    const auto flap_palette = bg3::assets::build_gltf_skinning_palette(
        mesh, 1U, flap_pose, bind_pose);
    if (!flap_palette.success || flap_palette.matrices.size() != 11U ||
        !(flap_palette.matrices[1][6] < -0.5F) ||
        !(flap_palette.matrices[2][6] > 0.5F))
    {
        std::cerr << "Pigeon flap palette error: " << flap_palette.error << '\n';
        return fail("left and right wing joints did not rotate in opposite directions");
    }

    const auto half_blend = bg3::assets::blend_gltf_animation_poses(
        mesh, bind_pose, flap_pose, 0.5F);
    if (!half_blend.success ||
        !std::isfinite(half_blend.world_matrices[2][6]) ||
        !std::isfinite(half_blend.world_matrices[3][6]))
    {
        return fail("prototype pigeon wing pose could not blend from bind pose");
    }

    return 0;
}

int test_semantic_flight_animation_crossfades()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_PROJECT_DIR) /
        "assets" / "prototype_pigeon.gltf";
    const bg3::assets::GltfMeshResult imported =
        bg3::assets::load_gltf_scene_mesh(fixture);
    if (!imported.success)
    {
        std::cerr << "Flight animator fixture error: " << imported.error << '\n';
        return fail("semantic animation fixture could not be imported");
    }

    const bg3::assets::GltfMeshData& mesh = imported.mesh;
    const bg3::assets::GltfFlightAnimationClips clips =
        bg3::assets::discover_gltf_flight_animation_clips(mesh);
    if (clips.idle != 1U || clips.flap != 0U || clips.glide != 2U ||
        clips.stall != 3U || clips.takeoff != 4U || clips.landing != 5U ||
        clips.ground_walk != 6U)
    {
        return fail("semantic animator did not discover every bundled clip");
    }

    const auto bind_pose = bg3::assets::build_gltf_bind_pose(mesh);
    if (!bind_pose.success)
    {
        std::cerr << "Flight animator bind-pose error: " << bind_pose.error << '\n';
        return fail("semantic animator bind pose could not be evaluated");
    }

    const auto same_pose = [](const bg3::assets::GltfAnimationPoseResult& first,
                              const bg3::assets::GltfAnimationPoseResult& second)
    {
        if (first.local_matrices.size() != second.local_matrices.size())
        {
            return false;
        }
        for (std::size_t node = 0; node < first.local_matrices.size(); ++node)
        {
            for (std::size_t component = 0; component < 16U; ++component)
            {
                if (std::abs(first.local_matrices[node][component] -
                             second.local_matrices[node][component]) > 1.0e-4F)
                {
                    return false;
                }
            }
        }
        return true;
    };
    const auto is_intermediate = [&same_pose](
        const bg3::assets::GltfAnimationPoseResult& current,
        const bg3::assets::GltfAnimationPoseResult& from,
        const bg3::assets::GltfAnimationPoseResult& to)
    {
        return !same_pose(current, from) && !same_pose(current, to);
    };

    bg3::assets::GltfFlightAnimator animator(clips);
    auto pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::idle,
        0.10, 0.0, 0.0);
    if (!pose.success)
    {
        std::cerr << "Idle animation error: " << pose.error << '\n';
        return fail("bundled idle clip could not be evaluated");
    }
    pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::idle,
        0.10, 0.0, 0.0);
    const auto idle_target =
        bg3::assets::sample_gltf_animation(mesh, clips.idle, 0.20F, true);
    if (!pose.success || !idle_target.success || !same_pose(pose, idle_target))
    {
        return fail("idle clip did not finish its bind-pose cross-fade");
    }

    pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::glide,
        0.10, 0.0, 0.0);
    const auto glide_midpoint =
        bg3::assets::sample_gltf_animation(mesh, clips.glide, 0.10F, true);
    if (!pose.success || !glide_midpoint.success ||
        !is_intermediate(pose, idle_target, glide_midpoint))
    {
        return fail("glide clip did not cross-fade from the last idle pose");
    }

    pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::glide,
        0.10, 0.0, 0.0);
    const auto glide_endpoint =
        bg3::assets::sample_gltf_animation(mesh, clips.glide, 0.20F, true);
    if (!pose.success || !glide_endpoint.success || !same_pose(pose, glide_endpoint))
    {
        return fail("glide cross-fade did not reach the sampled target pose");
    }

    bg3::assets::GltfFlightAnimator looping_animator(clips);
    pose = looping_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::glide,
        0.10, 0.0, 0.0);
    pose = looping_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::glide,
        0.10, 0.0, 0.0);
    for (int step = 0; step < 9; ++step)
    {
        pose = looping_animator.update(
            mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::glide,
            0.10, 0.0, 0.0);
    }
    const auto wrapped_glide = bg3::assets::sample_gltf_animation(
        mesh, clips.glide, 0.10F, true);
    if (!pose.success || !wrapped_glide.success || !same_pose(pose, wrapped_glide))
    {
        return fail("glide clip clock did not wrap at the animation duration");
    }

    bg3::assets::GltfFlightAnimator ground_walk_animator(clips);
    pose = ground_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 0.0);
    pose = ground_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 0.0);
    for (int step = 0; step < 9; ++step)
    {
        pose = ground_walk_animator.update(
            mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
            0.10, 0.0, 0.0);
    }
    const auto walk_loop_target = bg3::assets::sample_gltf_animation(
        mesh, clips.ground_walk, 0.10F, true);
    if (!pose.success || !walk_loop_target.success ||
        !same_pose(pose, walk_loop_target))
    {
        return fail("ground-walk clip did not loop at its animation duration");
    }

    bg3::assets::GltfFlightAnimator slow_walk_animator(clips);
    auto slow_walk_pose = slow_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 0.5);
    slow_walk_pose = slow_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 0.5);
    const auto slow_walk_target = bg3::assets::sample_gltf_animation(
        mesh, clips.ground_walk, 0.10F, true);
    if (!slow_walk_pose.success || !slow_walk_target.success ||
        !same_pose(slow_walk_pose, slow_walk_target))
    {
        return fail("ground-walk playback should slow down with taxi speed");
    }

    bg3::assets::GltfFlightAnimator fast_walk_animator(clips);
    auto fast_walk_pose = fast_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 2.0);
    fast_walk_pose = fast_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 2.0);
    const auto fast_walk_target = bg3::assets::sample_gltf_animation(
        mesh, clips.ground_walk, 0.40F, true);
    if (!fast_walk_pose.success || !fast_walk_target.success ||
        !same_pose(fast_walk_pose, fast_walk_target))
    {
        return fail("ground-walk playback should speed up with taxi speed");
    }

    bg3::assets::GltfFlightAnimator capped_walk_animator(clips);
    auto capped_walk_pose = capped_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 100.0);
    capped_walk_pose = capped_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, 100.0);
    const auto capped_walk_target = bg3::assets::sample_gltf_animation(
        mesh, clips.ground_walk, 0.60F, true);
    if (!capped_walk_pose.success || !capped_walk_target.success ||
        !same_pose(capped_walk_pose, capped_walk_target))
    {
        return fail("ground-walk playback should be capped at three times normal speed");
    }

    const auto invalid_ground_speed = slow_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0,
        std::numeric_limits<double>::quiet_NaN());
    if (invalid_ground_speed.success || invalid_ground_speed.error.empty())
    {
        return fail("non-finite ground speed was not rejected by the flight animator");
    }

    bg3::assets::GltfFlightAnimator reverse_walk_animator(clips);
    auto reverse_walk_pose = reverse_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, -2.0);
    reverse_walk_pose = reverse_walk_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::ground_walk,
        0.10, 0.0, 1.0, -2.0);
    const auto reverse_walk_target = bg3::assets::sample_gltf_animation(
        mesh, clips.ground_walk,
        mesh.animations[clips.ground_walk].duration_seconds * 0.6F,
        true);
    if (!reverse_walk_pose.success || !reverse_walk_target.success ||
        !same_pose(reverse_walk_pose, reverse_walk_target))
    {
        return fail("reverse taxi speed should play the ground-walk clip backwards");
    }

    const auto flap_target = bg3::assets::sample_gltf_animation(
        mesh, clips.flap,
        static_cast<float>(mesh.animations[clips.flap].duration_seconds * 0.5F),
        false);
    pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::flap,
        0.05, 3.14159265358979323846, 1.0);
    if (!pose.success || !flap_target.success ||
        !is_intermediate(pose, glide_endpoint, flap_target))
    {
        return fail("phase-locked flap clip did not cross-fade from glide");
    }

    bg3::assets::GltfFlightAnimator one_shot_animator(clips);
    pose = one_shot_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::takeoff,
        0.10, 0.0, 0.0);
    pose = one_shot_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::takeoff,
        0.10, 0.0, 0.0);
    if (!pose.success || one_shot_animator.one_shot_finished())
    {
        return fail("takeoff clip should still be active near its start");
    }
    for (int step = 0; step < 8; ++step)
    {
        pose = one_shot_animator.update(
            mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::takeoff,
            0.10, 0.0, 0.0);
        if (!pose.success)
        {
            return fail("takeoff clip failed before reaching its final pose");
        }
    }
    const auto takeoff_endpoint =
        bg3::assets::sample_gltf_animation(mesh, clips.takeoff, 1.0F, false);
    if (!pose.success || !takeoff_endpoint.success ||
        !same_pose(pose, takeoff_endpoint) ||
        !one_shot_animator.one_shot_finished())
    {
        return fail("takeoff clip did not report completion at its final one-shot pose");
    }
    const auto held_takeoff = one_shot_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::takeoff,
        0.10, 0.0, 0.0);
    if (!held_takeoff.success || !same_pose(held_takeoff, takeoff_endpoint))
    {
        return fail("takeoff clip looped instead of holding its final pose");
    }

    bg3::assets::GltfFlightAnimator landing_animator(clips);
    pose = landing_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::landing,
        0.10, 0.0, 0.0);
    for (int step = 0; step < 9; ++step)
    {
        pose = landing_animator.update(
            mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::landing,
            0.10, 0.0, 0.0);
    }
    const auto landing_endpoint =
        bg3::assets::sample_gltf_animation(mesh, clips.landing, 1.0F, false);
    if (!pose.success || !landing_endpoint.success ||
        !same_pose(pose, landing_endpoint) ||
        !landing_animator.one_shot_finished())
    {
        return fail("landing clip did not report completion at its final one-shot pose");
    }

    bg3::assets::GltfFlightAnimationClips without_landing = clips;
    without_landing.landing = bg3::assets::kNoGltfAnimation;
    bg3::assets::GltfFlightAnimator missing_clip_animator(without_landing);
    pose = missing_clip_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::flap,
        0.10, 3.14159265358979323846, 1.0);
    pose = missing_clip_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::flap,
        0.10, 3.14159265358979323846, 1.0);
    if (!pose.success)
    {
        return fail("missing-clip fallback test could not initialize the flap pose");
    }
    pose = missing_clip_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::landing,
        0.10, 0.0, 0.0);
    pose = missing_clip_animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::landing,
        0.10, 0.0, 0.0);
    if (!pose.success || !same_pose(pose, bind_pose))
    {
        return fail("missing landing clip did not cross-fade fully to bind pose");
    }

    const auto invalid_delta = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::idle,
        -0.01, 0.0, 0.0);
    if (invalid_delta.success || invalid_delta.error.empty())
    {
        return fail("negative animation delta was not rejected");
    }

    animator.reset();
    pose = animator.update(
        mesh, bind_pose, bg3::assets::GltfFlightAnimationRole::idle,
        0.0, 0.0, 0.0);
    if (!pose.success)
    {
        return fail("animator reset did not permit a fresh evaluation");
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

int test_reject_null_byte_in_external_uri()
{
    const std::filesystem::path fixture =
        std::filesystem::path(BG3_TEST_ASSET_DIR) / "unsafe_null_uri.gltf";
    const bg3::assets::GltfAssetResult result =
        bg3::assets::inspect_gltf_asset(fixture);

    if (result.success)
    {
        return fail("percent-encoded null byte in an external URI was accepted");
    }
    if (result.error.find("invalid local path") == std::string::npos)
    {
        std::cerr << "Unexpected rejection: " << result.error << '\n';
        return fail("null-byte URI rejection did not explain the reason");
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
        test_material_factors_and_embedded_texture() != 0 ||
        test_skin_hierarchy_and_vertex_weights() != 0 ||
        test_animation_clip_import_and_sampling() != 0 ||
        test_bind_pose_and_skinning_palette() != 0 ||
        test_prototype_pigeon_asset() != 0 ||
        test_semantic_flight_animation_crossfades() != 0 ||
        test_reject_external_path_traversal() != 0 ||
        test_reject_null_byte_in_external_uri() != 0 ||
        test_missing_file() != 0)
    {
        return 1;
    }

    std::cout << "All Bird Game 3 glTF asset tests passed.\n";
    return 0;
}
