#include "assets/gltf_asset.hpp"

#include "cgltf.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>

namespace bg3::assets
{
namespace
{
constexpr std::uintmax_t kMaximumModelFileBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t kMaximumSingleResourceBytes = 512ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t kMaximumTotalBufferBytes = 1024ULL * 1024ULL * 1024ULL;

struct CgltfDeleter
{
    void operator()(cgltf_data* data) const noexcept
    {
        if (data != nullptr)
        {
            cgltf_free(data);
        }
    }
};

const char* result_name(cgltf_result result) noexcept
{
    switch (result)
    {
    case cgltf_result_success: return "success";
    case cgltf_result_data_too_short: return "data too short";
    case cgltf_result_unknown_format: return "unknown format";
    case cgltf_result_invalid_json: return "invalid JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF";
    case cgltf_result_invalid_options: return "invalid options";
    case cgltf_result_file_not_found: return "file not found";
    case cgltf_result_io_error: return "I/O error";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "legacy glTF";
    default: return "unknown cgltf error";
    }
}

bool percent_decode_uri(std::string_view input, std::string& output) 
{
    output.clear();
    output.reserve(input.size());

    const auto hex_value = [](char value) -> int
    {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'a' && value <= 'f') return value - 'a' + 10;
        if (value >= 'A' && value <= 'F') return value - 'A' + 10;
        return -1;
    };

    for (std::size_t index = 0; index < input.size(); ++index)
    {
        if (input[index] != '%')
        {
            output.push_back(input[index]);
            continue;
        }

        if (index + 2 >= input.size())
        {
            return false;
        }

        const int high = hex_value(input[index + 1]);
        const int low = hex_value(input[index + 2]);
        if (high < 0 || low < 0)
        {
            return false;
        }

        output.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }

    return true;
}

bool path_is_within(const std::filesystem::path& root,
                    const std::filesystem::path& candidate) noexcept
{
    auto root_it = root.begin();
    auto candidate_it = candidate.begin();

    for (; root_it != root.end(); ++root_it, ++candidate_it)
    {
        if (candidate_it == candidate.end() || *root_it != *candidate_it)
        {
            return false;
        }
    }

    return true;
}

bool validate_local_resource_uri(
    const char* uri,
    const std::filesystem::path& model_directory,
    const char* resource_kind,
    bool& embedded,
    std::uintmax_t& resource_size,
    std::string& error)
{
    embedded = false;
    resource_size = 0;

    if (uri == nullptr || uri[0] == '\0')
    {
        error = std::string(resource_kind) + " has an empty URI";
        return false;
    }

    const std::string_view uri_view(uri);
    if (uri_view.starts_with("data:"))
    {
        embedded = true;
        return true;
    }

    // Remote URLs, query strings, and fragments are not loaded by this tool.
    if (uri_view.find(':') != std::string_view::npos ||
        uri_view.find('?') != std::string_view::npos ||
        uri_view.find('#') != std::string_view::npos)
    {
        error = std::string(resource_kind) + " uses a non-local or unsupported URI";
        return false;
    }

    std::string decoded_uri;
    if (!percent_decode_uri(uri_view, decoded_uri))
    {
        error = std::string(resource_kind) + " has an invalid percent-encoded URI";
        return false;
    }

    if (decoded_uri.empty() ||
        decoded_uri.find('\\0') != std::string::npos ||
        decoded_uri.find('\\') != std::string::npos)
    {
        error = std::string(resource_kind) + " has an invalid local path";
        return false;
    }

    const std::filesystem::path relative_path = std::filesystem::u8path(decoded_uri);
    if (relative_path.is_absolute() || relative_path.has_root_name() ||
        relative_path.has_root_directory())
    {
        error = std::string(resource_kind) + " must use a relative path";
        return false;
    }

    for (const auto& component : relative_path)
    {
        if (component == "..")
        {
            error = std::string(resource_kind) + " attempts to leave the model directory";
            return false;
        }
    }

    std::error_code file_error;
    const std::filesystem::path root = std::filesystem::canonical(
        model_directory, file_error);
    if (file_error)
    {
        error = "Cannot resolve model directory: " + file_error.message();
        return false;
    }

    const std::filesystem::path resolved = std::filesystem::canonical(
        root / relative_path, file_error);
    if (file_error)
    {
        error = std::string(resource_kind) + " is missing or inaccessible: " +
                decoded_uri;
        return false;
    }

    if (!path_is_within(root, resolved))
    {
        error = std::string(resource_kind) + " resolves outside the model directory";
        return false;
    }

    if (!std::filesystem::is_regular_file(resolved, file_error) || file_error)
    {
        error = std::string(resource_kind) + " is not a regular file: " + decoded_uri;
        return false;
    }

    resource_size = std::filesystem::file_size(resolved, file_error);
    if (file_error)
    {
        error = std::string("Cannot read size of ") + resource_kind + ": " +
                file_error.message();
        return false;
    }

    if (resource_size > kMaximumSingleResourceBytes)
    {
        error = std::string(resource_kind) + " exceeds the 512 MiB inspection limit";
        return false;
    }

    return true;
}

bool has_attribute(const cgltf_primitive& primitive,
                   cgltf_attribute_type type,
                   cgltf_int index = 0) noexcept
{
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i)
    {
        const cgltf_attribute& attribute = primitive.attributes[i];
        if (attribute.type == type && attribute.index == index)
        {
            return true;
        }
    }
    return false;
}

void add_warnings(GltfAssetReport& report)
{
    if (report.meshes == 0 || report.primitives == 0)
    {
        report.warnings.emplace_back("No mesh primitives were found.");
    }

    if (report.primitives_without_normals > 0)
    {
        report.warnings.emplace_back(
            "Some primitives have no NORMAL attribute; lighting may look incorrect.");
    }

    if (report.primitives_without_texcoords > 0)
    {
        report.warnings.emplace_back(
            "Some primitives have no TEXCOORD_0 attribute; standard texture mapping may be unavailable.");
    }

    if (!report.has_skin_attributes)
    {
        report.warnings.emplace_back(
            "No JOINTS_0 + WEIGHTS_0 vertex attributes were found; skeletal skinning may need authoring.");
    }

    if (report.skins == 0 && report.animations == 0)
    {
        report.warnings.emplace_back(
            "No skins or animations were found; this asset may be a static mesh.");
    }

    if (report.primitives_without_material > 0)
    {
        report.warnings.emplace_back(
            "Some primitives have no material assigned.");
    }

    if (report.non_triangle_primitives > 0)
    {
        report.warnings.emplace_back(
            "Some primitives are not triangle lists, strips, or fans; check renderer support.");
    }
}
} // namespace

GltfAssetResult inspect_gltf_asset(const std::filesystem::path& input_path)
{
    GltfAssetResult result{};

    std::error_code path_error;
    const std::filesystem::path absolute_path = std::filesystem::absolute(
        input_path, path_error).lexically_normal();
    if (path_error)
    {
        result.error = "Cannot resolve model path: " + path_error.message();
        return result;
    }

    if (!std::filesystem::is_regular_file(absolute_path, path_error) || path_error)
    {
        result.error = "Model file does not exist or is not a regular file.";
        return result;
    }

    const std::uintmax_t model_size = std::filesystem::file_size(
        absolute_path, path_error);
    if (path_error)
    {
        result.error = "Cannot read model file size: " + path_error.message();
        return result;
    }

    if (model_size > kMaximumModelFileBytes)
    {
        result.error = "Model file exceeds the 256 MiB inspection limit.";
        return result;
    }

    const std::filesystem::path model_path = std::filesystem::canonical(
        absolute_path, path_error);
    if (path_error)
    {
        result.error = "Cannot canonicalize model path: " + path_error.message();
        return result;
    }

    cgltf_options options{};
    cgltf_data* raw_data = nullptr;
    cgltf_result cgltf_status = cgltf_parse_file(
        &options, model_path.string().c_str(), &raw_data);
    if (cgltf_status != cgltf_result_success || raw_data == nullptr)
    {
        result.error = std::string("glTF parse failed: ") + result_name(cgltf_status);
        if (raw_data != nullptr)
        {
            cgltf_free(raw_data);
        }
        return result;
    }

    const std::unique_ptr<cgltf_data, CgltfDeleter> data(raw_data);
    const std::filesystem::path model_directory = model_path.parent_path();

    std::uintmax_t total_buffer_bytes = 0;
    for (cgltf_size i = 0; i < data->buffers_count; ++i)
    {
        const cgltf_buffer& buffer = data->buffers[i];
        if (buffer.uri == nullptr)
        {
            // A URI-less buffer is expected to be stored in a GLB BIN chunk.
            continue;
        }

        bool embedded = false;
        std::uintmax_t resource_size = 0;
        std::string resource_error;
        if (!validate_local_resource_uri(
                buffer.uri, model_directory, "Buffer", embedded,
                resource_size, resource_error))
        {
            result.error = resource_error;
            return result;
        }

        if (!embedded)
        {
            if (resource_size > kMaximumTotalBufferBytes - total_buffer_bytes)
            {
                result.error = "External buffers exceed the 1 GiB total inspection limit.";
                return result;
            }
            total_buffer_bytes += resource_size;
        }
    }

    for (cgltf_size i = 0; i < data->images_count; ++i)
    {
        const cgltf_image& image = data->images[i];
        if (image.uri == nullptr)
        {
            continue;
        }

        bool embedded = false;
        std::uintmax_t resource_size = 0;
        std::string resource_error;
        if (!validate_local_resource_uri(
                image.uri, model_directory, "Image", embedded,
                resource_size, resource_error))
        {
            result.error = resource_error;
            return result;
        }

        if (resource_size > kMaximumSingleResourceBytes)
        {
            result.error = "Image exceeds the 512 MiB inspection limit.";
            return result;
        }
    }

    cgltf_status = cgltf_load_buffers(
        &options, raw_data, model_path.string().c_str());
    if (cgltf_status != cgltf_result_success)
    {
        result.error = std::string("Loading glTF buffers failed: ") +
                       result_name(cgltf_status);
        return result;
    }

    cgltf_status = cgltf_validate(raw_data);
    if (cgltf_status != cgltf_result_success)
    {
        result.error = std::string("glTF validation failed: ") +
                       result_name(cgltf_status);
        return result;
    }

    GltfAssetReport& report = result.report;
    report.format = data->file_type == cgltf_file_type_glb ? "GLB" : "glTF";
    report.buffers = data->buffers_count;
    report.meshes = data->meshes_count;
    report.nodes = data->nodes_count;
    report.scenes = data->scenes_count;
    report.materials = data->materials_count;
    report.textures = data->textures_count;
    report.images = data->images_count;
    report.skins = data->skins_count;
    report.animations = data->animations_count;

    for (cgltf_size i = 0; i < data->nodes_count; ++i)
    {
        if (data->nodes[i].skin != nullptr)
        {
            ++report.skinned_nodes;
        }
    }

    for (cgltf_size i = 0; i < data->skins_count; ++i)
    {
        report.joints += data->skins[i].joints_count;
    }

    for (cgltf_size i = 0; i < data->animations_count; ++i)
    {
        report.animation_channels += data->animations[i].channels_count;
    }

    for (cgltf_size i = 0; i < data->images_count; ++i)
    {
        const cgltf_image& image = data->images[i];
        if (image.buffer_view != nullptr || (image.uri != nullptr &&
            std::string_view(image.uri).starts_with("data:")))
        {
            ++report.embedded_images;
        }
        else if (image.uri != nullptr)
        {
            ++report.external_images;
        }
    }

    for (cgltf_size mesh_index = 0; mesh_index < data->meshes_count; ++mesh_index)
    {
        const cgltf_mesh& mesh = data->meshes[mesh_index];
        for (cgltf_size primitive_index = 0;
             primitive_index < mesh.primitives_count; ++primitive_index)
        {
            const cgltf_primitive& primitive = mesh.primitives[primitive_index];
            ++report.primitives;

            const bool has_position = has_attribute(
                primitive, cgltf_attribute_type_position);
            const bool has_normal = has_attribute(
                primitive, cgltf_attribute_type_normal);
            const bool has_texcoord = has_attribute(
                primitive, cgltf_attribute_type_texcoord, 0);
            const bool has_tangent = has_attribute(
                primitive, cgltf_attribute_type_tangent);
            const bool has_joints = has_attribute(
                primitive, cgltf_attribute_type_joints, 0);
            const bool has_weights = has_attribute(
                primitive, cgltf_attribute_type_weights, 0);

            report.has_positions = report.has_positions || has_position;
            report.has_normals = report.has_normals || has_normal;
            report.has_texcoords = report.has_texcoords || has_texcoord;
            report.has_tangents = report.has_tangents || has_tangent;
            report.has_skin_attributes = report.has_skin_attributes ||
                                         (has_joints && has_weights);

            const cgltf_accessor* position_accessor = nullptr;
            for (cgltf_size attribute_index = 0;
                 attribute_index < primitive.attributes_count; ++attribute_index)
            {
                const cgltf_attribute& attribute = primitive.attributes[attribute_index];
                if (attribute.type == cgltf_attribute_type_position &&
                    attribute.index == 0)
                {
                    position_accessor = attribute.data;
                    break;
                }
            }

            const std::size_t vertex_count = position_accessor != nullptr
                ? static_cast<std::size_t>(position_accessor->count) : 0U;
            report.vertices += vertex_count;

            const std::size_t element_count = primitive.indices != nullptr
                ? static_cast<std::size_t>(primitive.indices->count) : vertex_count;
            if (primitive.indices != nullptr)
            {
                report.indices += element_count;
            }

            switch (primitive.type)
            {
            case cgltf_primitive_type_triangles:
                report.triangles += element_count / 3U;
                break;
            case cgltf_primitive_type_triangle_strip:
            case cgltf_primitive_type_triangle_fan:
                if (element_count >= 3U)
                {
                    report.triangles += element_count - 2U;
                }
                break;
            default:
                ++report.non_triangle_primitives;
                break;
            }

            if (!has_position)
            {
                report.warnings.emplace_back(
                    "A mesh primitive has no POSITION attribute.");
            }
            if (!has_normal)
            {
                ++report.primitives_without_normals;
            }
            if (!has_texcoord)
            {
                ++report.primitives_without_texcoords;
            }
            if (primitive.material == nullptr)
            {
                ++report.primitives_without_material;
            }
        }
    }

    if (data->extensions_required_count > 0)
    {
        for (cgltf_size i = 0; i < data->extensions_required_count; ++i)
        {
            const char* extension = data->extensions_required[i];
            if (extension != nullptr)
            {
                report.warnings.emplace_back(
                    std::string("Required glTF extension is not yet decoded by the game runtime: ") +
                    extension);
            }
        }
    }

    add_warnings(report);
    result.success = true;
    return result;
}
} // namespace bg3::assets
