#include "assets/gltf_asset.hpp"

#include "cgltf.h"
#include "stb_image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>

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
        decoded_uri.find('\0') != std::string::npos ||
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


constexpr std::size_t kMaximumCompressedTextureBytes = 64U * 1024U * 1024U;
constexpr std::uint64_t kMaximumTotalCompressedTextureBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaximumTotalDecodedTextureBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uint32_t kMaximumTextureDimension = 8192U;

bool decode_base64_data_uri(
    std::string_view uri,
    std::vector<std::uint8_t>& output,
    std::string& error)
{
    output.clear();
    const std::size_t comma = uri.find(',');
    if (!uri.starts_with("data:") || comma == std::string_view::npos ||
        uri.substr(0, comma).find(";base64") == std::string_view::npos)
    {
        error = "Embedded image URI must use a base64 data URI.";
        return false;
    }

    const std::string_view header = uri.substr(0, comma);
    if (!header.starts_with("data:image/png;") &&
        !header.starts_with("data:image/jpeg;"))
    {
        error = "Only embedded PNG and JPEG data URIs are supported.";
        return false;
    }

    const std::string_view payload = uri.substr(comma + 1U);
    if (payload.empty() || (payload.size() % 4U) != 0U)
    {
        error = "Embedded image has invalid base64 padding.";
        return false;
    }
    if (payload.size() > (kMaximumCompressedTextureBytes * 4U / 3U) + 8U)
    {
        error = "Embedded image exceeds the 64 MiB compressed texture limit.";
        return false;
    }

    const auto decode_character = [](unsigned char value) noexcept -> int
    {
        if (value >= 'A' && value <= 'Z') return value - 'A';
        if (value >= 'a' && value <= 'z') return value - 'a' + 26;
        if (value >= '0' && value <= '9') return value - '0' + 52;
        if (value == '+') return 62;
        if (value == '/') return 63;
        return -1;
    };

    output.reserve((payload.size() / 4U) * 3U);
    std::uint32_t accumulator = 0;
    int bit_count = 0;
    bool padding_started = false;
    std::size_t padding_count = 0;

    for (const char raw_character : payload)
    {
        const auto character = static_cast<unsigned char>(raw_character);
        if (character == '=')
        {
            padding_started = true;
            ++padding_count;
            if (padding_count > 2U)
            {
                error = "Embedded image has invalid base64 padding.";
                return false;
            }
            continue;
        }

        if (padding_started)
        {
            error = "Embedded image has data after base64 padding.";
            return false;
        }

        const int decoded = decode_character(character);
        if (decoded < 0)
        {
            error = "Embedded image contains an invalid base64 character.";
            return false;
        }

        accumulator = (accumulator << 6U) |
                      static_cast<std::uint32_t>(decoded);
        bit_count += 6;
        if (bit_count >= 8)
        {
            bit_count -= 8;
            output.push_back(static_cast<std::uint8_t>(
                (accumulator >> static_cast<unsigned int>(bit_count)) & 0xFFU));
        }
    }

    const std::size_t expected_padding = payload.ends_with("==") ? 2U
        : payload.ends_with("=") ? 1U : 0U;
    const bool valid_final_quantum =
        (padding_count == 0U && bit_count == 0) ||
        (padding_count == 1U && bit_count == 2) ||
        (padding_count == 2U && bit_count == 4);
    const std::uint32_t unused_bit_mask = bit_count == 0
        ? 0U
        : (1U << static_cast<unsigned int>(bit_count)) - 1U;
    if (padding_count != expected_padding ||
        !valid_final_quantum ||
        (accumulator & unused_bit_mask) != 0U ||
        output.empty() || output.size() > kMaximumCompressedTextureBytes)
    {
        output.clear();
        error = "Embedded image has invalid or oversized base64 data.";
        return false;
    }

    return true;
}

bool read_gltf_image_payload(
    const cgltf_image& image,
    const std::filesystem::path& model_directory,
    std::vector<std::uint8_t>& bytes,
    std::string& error)
{
    bytes.clear();

    if (image.mime_type != nullptr)
    {
        const std::string_view mime_type(image.mime_type);
        if (mime_type != "image/png" && mime_type != "image/jpeg")
        {
            error = "Only PNG and JPEG glTF images are supported by the runtime importer.";
            return false;
        }
    }

    if (image.buffer_view != nullptr)
    {
        const std::uint8_t* source =
            cgltf_buffer_view_data(image.buffer_view);
        const cgltf_size source_size = image.buffer_view->size;
        if (source == nullptr || source_size == 0 ||
            source_size > kMaximumCompressedTextureBytes)
        {
            error = "Embedded image buffer view is empty or exceeds 64 MiB.";
            return false;
        }
        bytes.assign(source, source + source_size);
        return true;
    }

    if (image.uri == nullptr)
    {
        error = "glTF image has neither a URI nor an embedded buffer view.";
        return false;
    }

    const std::string_view uri(image.uri);
    if (uri.starts_with("data:"))
    {
        return decode_base64_data_uri(uri, bytes, error);
    }

    bool embedded = false;
    std::uintmax_t resource_size = 0;
    if (!validate_local_resource_uri(
            image.uri,
            model_directory,
            "Image",
            embedded,
            resource_size,
            error))
    {
        return false;
    }

    if (embedded || resource_size == 0 ||
        resource_size > kMaximumCompressedTextureBytes)
    {
        error = "External image is empty or exceeds the 64 MiB compressed texture limit.";
        return false;
    }

    std::string decoded_uri;
    if (!percent_decode_uri(uri, decoded_uri))
    {
        error = "Image has an invalid percent-encoded URI.";
        return false;
    }

    std::error_code file_error;
    const std::filesystem::path root =
        std::filesystem::canonical(model_directory, file_error);
    if (file_error)
    {
        error = "Cannot resolve model directory for image loading: " +
                file_error.message();
        return false;
    }
    const std::filesystem::path resolved =
        std::filesystem::canonical(root / std::filesystem::u8path(decoded_uri),
                                    file_error);
    if (file_error || !path_is_within(root, resolved))
    {
        error = "Image path could not be safely resolved inside the model directory.";
        return false;
    }

    std::ifstream file(resolved, std::ios::binary | std::ios::ate);
    if (!file)
    {
        error = "Could not open glTF image file.";
        return false;
    }

    const std::streamsize size = file.tellg();
    if (size <= 0 ||
        static_cast<std::uintmax_t>(size) > kMaximumCompressedTextureBytes)
    {
        error = "External image file is empty or exceeds the 64 MiB compressed texture limit.";
        return false;
    }

    bytes.resize(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), size))
    {
        bytes.clear();
        error = "Could not read the complete glTF image file.";
        return false;
    }

    return true;
}

bool decode_gltf_texture(
    const cgltf_texture& texture,
    const std::filesystem::path& model_directory,
    GltfMeshTexture& output,
    std::uint64_t& total_compressed_bytes,
    std::uint64_t& total_decoded_bytes,
    std::string& error)
{
    if (texture.image == nullptr)
    {
        if (texture.has_basisu || texture.has_webp)
        {
            error = "Basis Universal and WebP glTF textures are not supported yet.";
        }
        else
        {
            error = "glTF texture does not reference a supported image.";
        }
        return false;
    }

    std::vector<std::uint8_t> compressed;
    if (!read_gltf_image_payload(
            *texture.image, model_directory, compressed, error))
    {
        return false;
    }

    if (compressed.size() >
        kMaximumTotalCompressedTextureBytes - total_compressed_bytes)
    {
        error = "The active model exceeds the 256 MiB total compressed texture limit.";
        return false;
    }
    total_compressed_bytes += compressed.size();

    constexpr std::array<std::uint8_t, 8> kPngSignature{
        0x89U, 0x50U, 0x4EU, 0x47U, 0x0DU, 0x0AU, 0x1AU, 0x0AU
    };
    const bool is_png = compressed.size() >= kPngSignature.size() &&
        std::equal(kPngSignature.begin(), kPngSignature.end(), compressed.begin());
    const bool is_jpeg = compressed.size() >= 3U &&
        compressed[0] == 0xFFU && compressed[1] == 0xD8U &&
        compressed[2] == 0xFFU;
    if (!is_png && !is_jpeg)
    {
        error = "glTF image data is not a PNG or JPEG file.";
        return false;
    }
    if (texture.image != nullptr && texture.image->mime_type != nullptr)
    {
        const std::string_view mime_type(texture.image->mime_type);
        if ((mime_type == "image/png" && !is_png) ||
            (mime_type == "image/jpeg" && !is_jpeg))
        {
            error = "glTF image MIME type does not match the encoded file.";
            return false;
        }
    }

    if (compressed.size() > static_cast<std::size_t>(
            std::numeric_limits<int>::max()))
    {
        error = "Compressed image is too large for the image decoder.";
        return false;
    }

    int width = 0;
    int height = 0;
    int source_channels = 0;
    if (stbi_info_from_memory(
            compressed.data(),
            static_cast<int>(compressed.size()),
            &width,
            &height,
            &source_channels) == 0 ||
        width <= 0 || height <= 0 ||
        static_cast<std::uint32_t>(width) > kMaximumTextureDimension ||
        static_cast<std::uint32_t>(height) > kMaximumTextureDimension)
    {
        const char* reason = stbi_failure_reason();
        error = std::string("Image dimensions are invalid or exceed 8192: ") +
                (reason != nullptr ? reason : "unknown decoder error");
        return false;
    }

    const std::uint64_t decoded_size =
        static_cast<std::uint64_t>(width) *
        static_cast<std::uint64_t>(height) * 4ULL;
    if (decoded_size > kMaximumTotalDecodedTextureBytes - total_decoded_bytes)
    {
        error = "The active model exceeds the 256 MiB total decoded texture limit.";
        return false;
    }

    stbi_uc* decoded = stbi_load_from_memory(
        compressed.data(),
        static_cast<int>(compressed.size()),
        &width,
        &height,
        &source_channels,
        STBI_rgb_alpha);
    if (decoded == nullptr)
    {
        const char* reason = stbi_failure_reason();
        error = std::string("PNG/JPEG decoding failed: ") +
                (reason != nullptr ? reason : "unknown decoder error");
        return false;
    }

    output.width = static_cast<std::uint32_t>(width);
    output.height = static_cast<std::uint32_t>(height);
    output.pixels.assign(decoded, decoded + static_cast<std::size_t>(decoded_size));
    stbi_image_free(decoded);
    total_decoded_bytes += decoded_size;

    if (texture.sampler != nullptr)
    {
        const cgltf_sampler& sampler = *texture.sampler;
        if (sampler.min_filter != cgltf_filter_type_undefined)
        {
            output.min_filter = static_cast<std::int32_t>(sampler.min_filter);
        }
        if (sampler.mag_filter != cgltf_filter_type_undefined)
        {
            output.mag_filter = static_cast<std::int32_t>(sampler.mag_filter);
        }
        if (sampler.wrap_s != cgltf_wrap_mode_repeat)
        {
            output.wrap_s = static_cast<std::int32_t>(sampler.wrap_s);
        }
        if (sampler.wrap_t != cgltf_wrap_mode_repeat)
        {
            output.wrap_t = static_cast<std::int32_t>(sampler.wrap_t);
        }
    }

    return true;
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

GltfMeshResult load_gltf_scene_mesh(const std::filesystem::path& input_path)
{
    constexpr std::size_t kMaximumRuntimeVertices = 4U * 1024U * 1024U;
    constexpr std::size_t kMaximumRuntimeIndices = 12U * 1024U * 1024U;
    constexpr float kNormalEpsilon = 1.0e-8F;

    GltfMeshResult result{};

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
        result.error = "Model file exceeds the 256 MiB runtime import limit.";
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
    cgltf_result status = cgltf_parse_file(
        &options, model_path.string().c_str(), &raw_data);
    if (status != cgltf_result_success || raw_data == nullptr)
    {
        result.error = std::string("glTF parse failed: ") + result_name(status);
        if (raw_data != nullptr)
        {
            cgltf_free(raw_data);
        }
        return result;
    }

    const std::unique_ptr<cgltf_data, CgltfDeleter> data(raw_data);
    const std::filesystem::path model_directory = model_path.parent_path();

    std::uintmax_t total_external_buffer_bytes = 0;
    for (cgltf_size index = 0; index < data->buffers_count; ++index)
    {
        const cgltf_buffer& buffer = data->buffers[index];
        if (buffer.uri == nullptr)
        {
            continue; // GLB binary chunk.
        }

        bool embedded = false;
        std::uintmax_t resource_size = 0;
        std::string resource_error;
        if (!validate_local_resource_uri(
                buffer.uri,
                model_directory,
                "Buffer",
                embedded,
                resource_size,
                resource_error))
        {
            result.error = resource_error;
            return result;
        }

        if (!embedded)
        {
            if (resource_size > kMaximumTotalBufferBytes -
                                    total_external_buffer_bytes)
            {
                result.error =
                    "External buffers exceed the 1 GiB runtime import limit.";
                return result;
            }
            total_external_buffer_bytes += resource_size;
        }
    }

    status = cgltf_load_buffers(
        &options, raw_data, model_path.string().c_str());
    if (status != cgltf_result_success)
    {
        result.error = std::string("Loading glTF buffers failed: ") +
                       result_name(status);
        return result;
    }

    status = cgltf_validate(raw_data);
    if (status != cgltf_result_success)
    {
        result.error = std::string("glTF validation failed: ") +
                       result_name(status);
        return result;
    }

    if (data->extensions_required_count != 0)
    {
        result.error =
            "The active model requires glTF extensions that the runtime importer "
            "does not decode yet.";
        return result;
    }

    for (cgltf_size index = 0; index < data->buffer_views_count; ++index)
    {
        if (data->buffer_views[index].has_meshopt_compression)
        {
            result.error =
                "EXT_meshopt_compression buffer views are not supported by the runtime importer yet.";
            return result;
        }
    }

    if (data->materials_count > 4096U || data->textures_count > 4096U)
    {
        result.error = "The model exceeds the 4096 material or texture import limit.";
        return result;
    }

    result.mesh.materials.resize(data->materials_count + 1U);
    result.mesh.textures.resize(data->textures_count);
    std::vector<std::uint8_t> referenced_textures(data->textures_count, 0U);

    const auto assign_texture = [&](
        const cgltf_texture_view& texture_view,
        std::uint32_t& output_index) -> bool
    {
        if (texture_view.texture == nullptr)
        {
            output_index = kNoGltfTexture;
            return true;
        }

        if (texture_view.texcoord != 0 || texture_view.has_transform)
        {
            result.error =
                "Only TEXCOORD_0 without KHR_texture_transform is supported for glTF PBR textures.";
            return false;
        }

        const cgltf_size texture_index =
            cgltf_texture_index(data.get(), texture_view.texture);
        if (texture_index >= data->textures_count ||
            texture_index >= kNoGltfTexture)
        {
            result.error = "A glTF material references a texture outside the document.";
            return false;
        }

        output_index = static_cast<std::uint32_t>(texture_index);
        referenced_textures[texture_index] = 1U;
        return true;
    };

    for (cgltf_size index = 0; index < data->materials_count; ++index)
    {
        const cgltf_material& source_material = data->materials[index];
        GltfMeshMaterial& material = result.mesh.materials[index + 1U];

        if (source_material.has_pbr_specular_glossiness || source_material.unlit)
        {
            result.error =
                "KHR_materials_pbrSpecularGlossiness and KHR_materials_unlit are not supported by the runtime renderer.";
            return result;
        }
        if (source_material.has_clearcoat ||
            source_material.has_transmission ||
            source_material.has_volume ||
            source_material.has_ior ||
            source_material.has_specular ||
            source_material.has_sheen ||
            source_material.has_emissive_strength ||
            source_material.has_iridescence ||
            source_material.has_diffuse_transmission ||
            source_material.has_anisotropy ||
            source_material.has_dispersion)
        {
            result.error =
                "Extended KHR_materials PBR properties are not supported by the current runtime renderer.";
            return result;
        }
        if (source_material.normal_texture.texture != nullptr ||
            source_material.occlusion_texture.texture != nullptr ||
            source_material.emissive_texture.texture != nullptr ||
            source_material.emissive_factor[0] != 0.0F ||
            source_material.emissive_factor[1] != 0.0F ||
            source_material.emissive_factor[2] != 0.0F)
        {
            result.error =
                "Normal, occlusion, and emissive material data is not supported by the current runtime renderer.";
            return result;
        }
        if (source_material.alpha_mode == cgltf_alpha_mode_blend)
        {
            result.error =
                "BLEND alpha materials are not supported by the current opaque runtime pipeline; OPAQUE and MASK are supported.";
            return result;
        }

        const cgltf_pbr_metallic_roughness& pbr =
            source_material.pbr_metallic_roughness;
        for (std::size_t component = 0; component < material.base_color_factor.size(); ++component)
        {
            const float value = pbr.base_color_factor[component];
            if (!std::isfinite(value) || value < 0.0F || value > 1.0F)
            {
                result.error = "A PBR baseColorFactor component is outside the [0, 1] range.";
                return result;
            }
            material.base_color_factor[component] = value;
        }

        material.metallic_factor = pbr.metallic_factor;
        material.roughness_factor = pbr.roughness_factor;
        material.double_sided = source_material.double_sided;
        material.alpha_mask = source_material.alpha_mode == cgltf_alpha_mode_mask;
        material.alpha_cutoff = source_material.alpha_cutoff;

        if (!std::isfinite(material.metallic_factor) ||
            material.metallic_factor < 0.0F || material.metallic_factor > 1.0F ||
            !std::isfinite(material.roughness_factor) ||
            material.roughness_factor < 0.0F || material.roughness_factor > 1.0F ||
            !std::isfinite(material.alpha_cutoff) ||
            material.alpha_cutoff < 0.0F || material.alpha_cutoff > 1.0F)
        {
            result.error = "PBR metallic, roughness, or alpha-cutoff values are outside their valid range.";
            return result;
        }

        if (!assign_texture(
                pbr.base_color_texture, material.base_color_texture) ||
            !assign_texture(
                pbr.metallic_roughness_texture,
                material.metallic_roughness_texture))
        {
            return result;
        }
    }

    std::uint64_t total_compressed_texture_bytes = 0;
    std::uint64_t total_decoded_texture_bytes = 0;
    for (cgltf_size index = 0; index < data->textures_count; ++index)
    {
        if (referenced_textures[index] == 0U)
        {
            continue;
        }

        if (!decode_gltf_texture(
                data->textures[index],
                model_directory,
                result.mesh.textures[index],
                total_compressed_texture_bytes,
                total_decoded_texture_bytes,
                result.error))
        {
            result.mesh = {};
            return result;
        }
    }

    using Matrix = std::array<float, 16>;
    constexpr Matrix kIdentity{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };

    const auto multiply_matrix = [](const Matrix& left,
                                    const Matrix& right) noexcept
    {
        Matrix output{};
        for (std::size_t column = 0; column < 4; ++column)
        {
            for (std::size_t row = 0; row < 4; ++row)
            {
                float value = 0.0F;
                for (std::size_t inner = 0; inner < 4; ++inner)
                {
                    value += left[inner * 4U + row] *
                             right[column * 4U + inner];
                }
                output[column * 4U + row] = value;
            }
        }
        return output;
    };

    struct NodeVisit
    {
        const cgltf_node* node = nullptr;
        Matrix parent_matrix{};
    };

    std::vector<NodeVisit> pending_nodes;
    const cgltf_scene* active_scene = data->scene;
    if (active_scene == nullptr && data->scenes_count != 0)
    {
        active_scene = &data->scenes[0];
    }

    if (active_scene != nullptr)
    {
        pending_nodes.reserve(active_scene->nodes_count);
        for (cgltf_size index = 0; index < active_scene->nodes_count; ++index)
        {
            pending_nodes.push_back({active_scene->nodes[index], kIdentity});
        }
    }
    else
    {
        // Documents without a scene use all root nodes as a useful fallback.
        for (cgltf_size index = 0; index < data->nodes_count; ++index)
        {
            if (data->nodes[index].parent == nullptr)
            {
                pending_nodes.push_back({&data->nodes[index], kIdentity});
            }
        }
    }

    std::unordered_set<const cgltf_node*> visited_nodes;
    visited_nodes.reserve(data->nodes_count);
    std::vector<std::uint8_t> generated_normal_flags;
    std::vector<std::array<float, 3>> generated_normal_sums;

    const auto fail = [&result](std::string message)
    {
        result.mesh = {};
        result.error = std::move(message);
        return result;
    };

    constexpr std::size_t kMaximumRigNodes = 65536U;
    constexpr std::size_t kMaximumSkins = 256U;
    constexpr std::size_t kMaximumJointsPerSkin = 256U;
    if (data->nodes_count > kMaximumRigNodes ||
        data->skins_count > kMaximumSkins)
    {
        return fail("The model exceeds the 65536 rig-node or 256 skin import limit.");
    }

    const Matrix basis{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 1.0F, 0.0F,
        0.0F, -1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    const Matrix inverse_basis{
        1.0F, 0.0F, 0.0F, 0.0F,
        0.0F, 0.0F, -1.0F, 0.0F,
        0.0F, 1.0F, 0.0F, 0.0F,
        0.0F, 0.0F, 0.0F, 1.0F
    };
    const auto convert_matrix = [&](const Matrix& source) noexcept
    {
        return multiply_matrix(
            multiply_matrix(basis, source), inverse_basis);
    };

    result.mesh.rig_nodes.resize(data->nodes_count);
    for (cgltf_size node_index = 0; node_index < data->nodes_count; ++node_index)
    {
        const cgltf_node& source_node = data->nodes[node_index];
        GltfRigNode& target_node = result.mesh.rig_nodes[node_index];
        if (source_node.name != nullptr)
        {
            target_node.name = source_node.name;
        }

        if (source_node.parent != nullptr)
        {
            const cgltf_size parent_index =
                cgltf_node_index(data.get(), source_node.parent);
            if (parent_index >= data->nodes_count ||
                parent_index >= kNoGltfNode)
            {
                return fail("A rig node references a parent outside the document.");
            }
            target_node.parent_index = static_cast<std::uint32_t>(parent_index);
        }

        target_node.uses_matrix = source_node.has_matrix != 0;
        if (source_node.has_translation)
        {
            target_node.translation = {
                source_node.translation[0],
                -source_node.translation[2],
                source_node.translation[1]
            };
        }
        if (source_node.has_rotation)
        {
            target_node.rotation = {
                source_node.rotation[0],
                -source_node.rotation[2],
                source_node.rotation[1],
                source_node.rotation[3]
            };
        }
        if (source_node.has_scale)
        {
            target_node.scale = {
                source_node.scale[0],
                source_node.scale[2],
                source_node.scale[1]
            };
        }

        Matrix source_local{};
        cgltf_node_transform_local(&source_node, source_local.data());
        target_node.local_matrix = convert_matrix(source_local);
        for (float value : target_node.local_matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("A rig node contains a non-finite local transform.");
            }
        }
        for (float value : target_node.translation)
        {
            if (!std::isfinite(value))
            {
                return fail("A rig node contains a non-finite translation.");
            }
        }
        for (float value : target_node.rotation)
        {
            if (!std::isfinite(value))
            {
                return fail("A rig node contains a non-finite rotation.");
            }
        }
        for (float value : target_node.scale)
        {
            if (!std::isfinite(value))
            {
                return fail("A rig node contains a non-finite scale.");
            }
        }
    }

    result.mesh.skins.resize(data->skins_count);
    for (cgltf_size skin_index = 0; skin_index < data->skins_count; ++skin_index)
    {
        const cgltf_skin& source_skin = data->skins[skin_index];
        GltfMeshSkin& target_skin = result.mesh.skins[skin_index];
        if (source_skin.name != nullptr)
        {
            target_skin.name = source_skin.name;
        }
        if (source_skin.joints_count == 0 ||
            source_skin.joints_count > kMaximumJointsPerSkin)
        {
            return fail("A skin must contain between 1 and 256 joints.");
        }

        if (source_skin.skeleton != nullptr)
        {
            const cgltf_size root_index =
                cgltf_node_index(data.get(), source_skin.skeleton);
            if (root_index >= data->nodes_count || root_index >= kNoGltfNode)
            {
                return fail("A skin skeleton root references a node outside the document.");
            }
            target_skin.skeleton_root_node_index =
                static_cast<std::uint32_t>(root_index);
        }

        target_skin.joint_node_indices.reserve(source_skin.joints_count);
        for (cgltf_size joint_index = 0;
             joint_index < source_skin.joints_count; ++joint_index)
        {
            const cgltf_size node_index =
                cgltf_node_index(data.get(), source_skin.joints[joint_index]);
            if (node_index >= data->nodes_count || node_index >= kNoGltfNode)
            {
                return fail("A skin joint references a node outside the document.");
            }
            target_skin.joint_node_indices.push_back(
                static_cast<std::uint32_t>(node_index));
        }

        target_skin.inverse_bind_matrices.resize(source_skin.joints_count);
        if (source_skin.inverse_bind_matrices != nullptr)
        {
            const cgltf_accessor& accessor = *source_skin.inverse_bind_matrices;
            if (accessor.type != cgltf_type_mat4 ||
                accessor.component_type != cgltf_component_type_r_32f ||
                accessor.count != source_skin.joints_count)
            {
                return fail("A skin inverseBindMatrices accessor must be float MAT4 with one matrix per joint.");
            }

            std::vector<float> source_matrices(
                static_cast<std::size_t>(source_skin.joints_count) * 16U);
            if (cgltf_accessor_unpack_floats(
                    &accessor, source_matrices.data(), source_matrices.size()) !=
                source_matrices.size())
            {
                return fail("Could not decode skin inverseBindMatrices.");
            }

            for (cgltf_size joint_index = 0;
                 joint_index < source_skin.joints_count; ++joint_index)
            {
                Matrix source_matrix{};
                const std::size_t offset =
                    static_cast<std::size_t>(joint_index) * 16U;
                std::copy_n(
                    source_matrices.begin() + static_cast<std::ptrdiff_t>(offset),
                    16U,
                    source_matrix.begin());
                for (float value : source_matrix)
                {
                    if (!std::isfinite(value))
                    {
                        return fail("A skin inverse bind matrix contains a non-finite value.");
                    }
                }
                target_skin.inverse_bind_matrices[joint_index] =
                    convert_matrix(source_matrix);
            }
        }
        else
        {
            std::fill(
                target_skin.inverse_bind_matrices.begin(),
                target_skin.inverse_bind_matrices.end(),
                kIdentity);
        }
    }

    constexpr std::size_t kMaximumAnimations = 256U;
    constexpr std::size_t kMaximumAnimationChannels = 8192U;
    constexpr std::uint64_t kMaximumAnimationKeyframes = 1'000'000ULL;
    constexpr std::uint64_t kMaximumAnimationFloats = 16ULL * 1024ULL * 1024ULL;
    if (data->animations_count > kMaximumAnimations)
    {
        return fail("The model exceeds the 256 animation clip import limit.");
    }

    std::uint64_t total_animation_keyframes = 0;
    std::uint64_t total_animation_floats = 0;
    std::size_t total_animation_channels = 0;
    result.mesh.animations.reserve(data->animations_count);

    for (cgltf_size animation_index = 0;
         animation_index < data->animations_count; ++animation_index)
    {
        const cgltf_animation& source_animation = data->animations[animation_index];
        if (source_animation.channels_count == 0 ||
            source_animation.channels_count > kMaximumAnimationChannels -
                total_animation_channels)
        {
            return fail("An animation is empty or the model exceeds the 8192 animation-channel limit.");
        }
        total_animation_channels += source_animation.channels_count;

        GltfAnimationClip clip{};
        if (source_animation.name != nullptr)
        {
            clip.name = source_animation.name;
        }
        clip.channels.reserve(source_animation.channels_count);

        for (cgltf_size channel_index = 0;
             channel_index < source_animation.channels_count; ++channel_index)
        {
            const cgltf_animation_channel& source_channel =
                source_animation.channels[channel_index];
            if (source_channel.sampler == nullptr ||
                source_channel.target_node == nullptr)
            {
                return fail("An animation channel has no sampler or target node.");
            }

            const cgltf_size sampler_index = cgltf_animation_sampler_index(
                &source_animation, source_channel.sampler);
            if (sampler_index >= source_animation.samplers_count)
            {
                return fail("An animation channel references a sampler outside its animation.");
            }

            const cgltf_size node_index = cgltf_node_index(
                data.get(), source_channel.target_node);
            if (node_index >= data->nodes_count || node_index >= kNoGltfNode)
            {
                return fail("An animation channel targets a node outside the document.");
            }
            if (source_channel.target_node->has_matrix)
            {
                return fail("Animated nodes must use TRS properties; matrix-authored targets are not supported.");
            }

            GltfAnimationPath path = GltfAnimationPath::translation;
            std::uint32_t components = 3U;
            switch (source_channel.target_path)
            {
            case cgltf_animation_path_type_translation:
                path = GltfAnimationPath::translation;
                break;
            case cgltf_animation_path_type_rotation:
                path = GltfAnimationPath::rotation;
                components = 4U;
                break;
            case cgltf_animation_path_type_scale:
                path = GltfAnimationPath::scale;
                break;
            case cgltf_animation_path_type_weights:
                return fail("Morph-weight animation channels are not supported by the runtime importer.");
            default:
                return fail("An animation channel uses an invalid or unsupported target path.");
            }

            for (const GltfAnimationChannel& existing : clip.channels)
            {
                if (existing.node_index == static_cast<std::uint32_t>(node_index) &&
                    existing.path == path)
                {
                    return fail("An animation contains duplicate channels for the same node and TRS path.");
                }
            }

            const cgltf_animation_sampler& source_sampler =
                *source_channel.sampler;
            if (source_sampler.input == nullptr || source_sampler.output == nullptr)
            {
                return fail("An animation sampler is missing its input or output accessor.");
            }
            const cgltf_accessor& input_accessor = *source_sampler.input;
            const cgltf_accessor& output_accessor = *source_sampler.output;
            if (input_accessor.type != cgltf_type_scalar ||
                input_accessor.component_type != cgltf_component_type_r_32f ||
                input_accessor.count == 0)
            {
                return fail("Animation input accessors must be non-empty float SCALAR timelines.");
            }
            if (output_accessor.component_type != cgltf_component_type_r_32f ||
                output_accessor.type != (components == 4U
                    ? cgltf_type_vec4 : cgltf_type_vec3))
            {
                return fail("Animation output accessors must use float VEC3 or VEC4 values matching their target path.");
            }

            GltfAnimationInterpolation interpolation =
                GltfAnimationInterpolation::linear;
            std::uint64_t records_per_key = 1U;
            switch (source_sampler.interpolation)
            {
            case cgltf_interpolation_type_linear:
                interpolation = GltfAnimationInterpolation::linear;
                break;
            case cgltf_interpolation_type_step:
                interpolation = GltfAnimationInterpolation::step;
                break;
            case cgltf_interpolation_type_cubic_spline:
                interpolation = GltfAnimationInterpolation::cubic_spline;
                records_per_key = 3U;
                break;
            default:
                return fail("An animation sampler uses an unsupported interpolation mode.");
            }

            const std::uint64_t key_count =
                static_cast<std::uint64_t>(input_accessor.count);
            if (key_count > kMaximumAnimationKeyframes - total_animation_keyframes)
            {
                return fail("The model exceeds the one-million imported animation keyframe limit.");
            }
            total_animation_keyframes += key_count;

            const std::uint64_t expected_output_count = key_count * records_per_key;
            if (expected_output_count !=
                static_cast<std::uint64_t>(output_accessor.count))
            {
                return fail("An animation output accessor has an unexpected number of key values.");
            }
            const std::uint64_t output_float_count =
                expected_output_count * static_cast<std::uint64_t>(components);
            if (output_float_count > kMaximumAnimationFloats -
                                         total_animation_floats)
            {
                return fail("The model exceeds the 16-million-float animation data limit.");
            }
            total_animation_floats += output_float_count;

            std::vector<float> source_times(input_accessor.count);
            if (cgltf_accessor_unpack_floats(
                    &input_accessor, source_times.data(), source_times.size()) !=
                source_times.size())
            {
                return fail("Could not decode an animation input timeline.");
            }
            for (std::size_t key = 0; key < source_times.size(); ++key)
            {
                if (!std::isfinite(source_times[key]) || source_times[key] < 0.0F ||
                    (key != 0U && source_times[key] <= source_times[key - 1U]))
                {
                    return fail("Animation key times must be finite, non-negative, and strictly increasing.");
                }
            }

            std::vector<float> source_values(
                static_cast<std::size_t>(output_float_count));
            if (cgltf_accessor_unpack_floats(
                    &output_accessor, source_values.data(), source_values.size()) !=
                source_values.size())
            {
                return fail("Could not decode an animation output accessor.");
            }
            for (float value : source_values)
            {
                if (!std::isfinite(value))
                {
                    return fail("An animation output contains a non-finite value.");
                }
            }

            GltfAnimationChannel channel{};
            channel.node_index = static_cast<std::uint32_t>(node_index);
            channel.path = path;
            channel.interpolation = interpolation;
            channel.components = components;
            channel.times = std::move(source_times);
            const std::size_t key_value_count =
                channel.times.size() * static_cast<std::size_t>(components);
            channel.values.resize(key_value_count);
            if (interpolation == GltfAnimationInterpolation::cubic_spline)
            {
                channel.in_tangents.resize(key_value_count);
                channel.out_tangents.resize(key_value_count);
            }

            const auto convert_animation_value = [path](
                const float* input, float* output) noexcept
            {
                switch (path)
                {
                case GltfAnimationPath::translation:
                    output[0] = input[0];
                    output[1] = -input[2];
                    output[2] = input[1];
                    break;
                case GltfAnimationPath::rotation:
                    output[0] = input[0];
                    output[1] = -input[2];
                    output[2] = input[1];
                    output[3] = input[3];
                    break;
                case GltfAnimationPath::scale:
                    output[0] = input[0];
                    output[1] = input[2];
                    output[2] = input[1];
                    break;
                }
            };

            for (std::size_t key = 0; key < channel.times.size(); ++key)
            {
                const std::size_t source_record =
                    key * static_cast<std::size_t>(records_per_key);
                const std::size_t target_offset =
                    key * static_cast<std::size_t>(components);
                if (interpolation == GltfAnimationInterpolation::cubic_spline)
                {
                    convert_animation_value(
                        source_values.data() + source_record * components,
                        channel.in_tangents.data() + target_offset);
                    convert_animation_value(
                        source_values.data() + (source_record + 1U) * components,
                        channel.values.data() + target_offset);
                    convert_animation_value(
                        source_values.data() + (source_record + 2U) * components,
                        channel.out_tangents.data() + target_offset);
                }
                else
                {
                    convert_animation_value(
                        source_values.data() + key * components,
                        channel.values.data() + target_offset);
                }

                if (path == GltfAnimationPath::rotation)
                {
                    const float* quaternion = channel.values.data() + target_offset;
                    const float length_squared =
                        quaternion[0] * quaternion[0] +
                        quaternion[1] * quaternion[1] +
                        quaternion[2] * quaternion[2] +
                        quaternion[3] * quaternion[3];
                    if (!std::isfinite(length_squared) ||
                        length_squared <= 1.0e-12F)
                    {
                        return fail("Animation rotation keys must contain non-zero finite quaternions.");
                    }
                }
            }

            clip.duration_seconds = std::max(
                clip.duration_seconds, channel.times.back());
            clip.channels.push_back(std::move(channel));
        }

        result.mesh.animations.push_back(std::move(clip));
    }

    while (!pending_nodes.empty())
    {
        NodeVisit visit = std::move(pending_nodes.back());
        pending_nodes.pop_back();
        if (visit.node == nullptr)
        {
            return fail("The active scene contains a null node reference.");
        }

        if (!visited_nodes.insert(visit.node).second)
        {
            continue;
        }
        if (visited_nodes.size() > data->nodes_count)
        {
            return fail("The active scene node graph exceeds the document node count.");
        }

        const cgltf_size source_node_index =
            cgltf_node_index(data.get(), visit.node);
        if (source_node_index >= data->nodes_count ||
            source_node_index >= kNoGltfNode)
        {
            return fail("The active scene references a node outside the document.");
        }
        const std::uint32_t mesh_node_index =
            static_cast<std::uint32_t>(source_node_index);
        std::uint32_t skin_index = kNoGltfSkin;
        if (visit.node->skin != nullptr)
        {
            const cgltf_size source_skin_index =
                cgltf_skin_index(data.get(), visit.node->skin);
            if (source_skin_index >= data->skins_count ||
                source_skin_index >= kNoGltfSkin)
            {
                return fail("A mesh node references a skin outside the document.");
            }
            skin_index = static_cast<std::uint32_t>(source_skin_index);
        }

        Matrix local_matrix{};
        cgltf_node_transform_local(visit.node, local_matrix.data());
        const Matrix world_matrix =
            multiply_matrix(visit.parent_matrix, local_matrix);
        for (float value : world_matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("A scene node has a non-finite world transform.");
            }
        }

        for (cgltf_size child_index = 0;
             child_index < visit.node->children_count; ++child_index)
        {
            pending_nodes.push_back({
                visit.node->children[child_index],
                world_matrix
            });
        }

        if (visit.node->has_mesh_gpu_instancing)
        {
            return fail(
                "EXT_mesh_gpu_instancing is not supported by the runtime importer yet.");
        }

        const cgltf_mesh* mesh = visit.node->mesh;
        if (mesh == nullptr)
        {
            continue;
        }

        const float a00 = world_matrix[0];
        const float a01 = world_matrix[4];
        const float a02 = world_matrix[8];
        const float a10 = world_matrix[1];
        const float a11 = world_matrix[5];
        const float a12 = world_matrix[9];
        const float a20 = world_matrix[2];
        const float a21 = world_matrix[6];
        const float a22 = world_matrix[10];

        const float c00 = a11 * a22 - a12 * a21;
        const float c01 = a12 * a20 - a10 * a22;
        const float c02 = a10 * a21 - a11 * a20;
        const float c10 = a02 * a21 - a01 * a22;
        const float c11 = a00 * a22 - a02 * a20;
        const float c12 = a01 * a20 - a00 * a21;
        const float c20 = a01 * a12 - a02 * a11;
        const float c21 = a02 * a10 - a00 * a12;
        const float c22 = a00 * a11 - a01 * a10;
        const float determinant =
            a00 * c00 + a01 * c01 + a02 * c02;

        if (!std::isfinite(determinant) ||
            std::abs(determinant) <= kNormalEpsilon)
        {
            return fail("A mesh node has a singular or invalid world transform.");
        }

        for (cgltf_size primitive_index = 0;
             primitive_index < mesh->primitives_count; ++primitive_index)
        {
            const cgltf_primitive& primitive = mesh->primitives[primitive_index];
            if (primitive.has_draco_mesh_compression)
            {
                return fail("Draco-compressed mesh primitives are not supported yet.");
            }
            if (primitive.targets_count != 0)
            {
                return fail("Morph-target mesh primitives are not supported yet.");
            }
            if (primitive.type != cgltf_primitive_type_triangles &&
                primitive.type != cgltf_primitive_type_triangle_strip &&
                primitive.type != cgltf_primitive_type_triangle_fan)
            {
                return fail("Only triangle-list, triangle-strip, and triangle-fan primitives are supported.");
            }

            const cgltf_accessor* position_accessor =
                cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
            const cgltf_accessor* normal_accessor =
                cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
            const cgltf_accessor* texcoord_accessor =
                cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, 0);
            const cgltf_accessor* joints_accessor =
                cgltf_find_accessor(&primitive, cgltf_attribute_type_joints, 0);
            const cgltf_accessor* weights_accessor =
                cgltf_find_accessor(&primitive, cgltf_attribute_type_weights, 0);

            if (has_attribute(primitive, cgltf_attribute_type_joints, 1) ||
                has_attribute(primitive, cgltf_attribute_type_weights, 1))
            {
                return fail("Only JOINTS_0 and WEIGHTS_0 are supported; secondary influence sets are not imported.");
            }
            if (skin_index == kNoGltfSkin &&
                (joints_accessor != nullptr || weights_accessor != nullptr))
            {
                return fail("JOINTS_0/WEIGHTS_0 attributes require a skin on their mesh node.");
            }
            if (skin_index != kNoGltfSkin &&
                (joints_accessor == nullptr || weights_accessor == nullptr))
            {
                return fail("A skinned primitive must provide both JOINTS_0 and WEIGHTS_0.");
            }

            if (position_accessor == nullptr ||
                position_accessor->type != cgltf_type_vec3 ||
                position_accessor->component_type != cgltf_component_type_r_32f ||
                position_accessor->count == 0)
            {
                return fail("A triangle primitive must have a non-empty float VEC3 POSITION accessor.");
            }

            const std::size_t vertex_count =
                static_cast<std::size_t>(position_accessor->count);
            if (vertex_count > kMaximumRuntimeVertices ||
                result.mesh.vertices.size() >
                    kMaximumRuntimeVertices - vertex_count)
            {
                return fail("The active scene exceeds the 4 million vertex import limit.");
            }
            std::uint32_t material_index = 0;
            if (primitive.material != nullptr)
            {
                const cgltf_size source_material_index =
                    cgltf_material_index(data.get(), primitive.material);
                if (source_material_index >= data->materials_count ||
                    source_material_index + 1U >= result.mesh.materials.size())
                {
                    return fail("A mesh primitive references a material outside the document.");
                }
                material_index =
                    static_cast<std::uint32_t>(source_material_index + 1U);
            }
            const GltfMeshMaterial& material =
                result.mesh.materials[material_index];
            if (normal_accessor != nullptr &&
                (normal_accessor->type != cgltf_type_vec3 ||
                 normal_accessor->count != position_accessor->count))
            {
                return fail("A NORMAL accessor must be VEC3 with the same count as POSITION.");
            }
            if (texcoord_accessor != nullptr &&
                (texcoord_accessor->type != cgltf_type_vec2 ||
                 texcoord_accessor->count != position_accessor->count))
            {
                return fail("A TEXCOORD_0 accessor must be VEC2 with the same count as POSITION.");
            }
            if (skin_index != kNoGltfSkin)
            {
                const cgltf_skin& skin = data->skins[skin_index];
                if (joints_accessor->type != cgltf_type_vec4 ||
                    (joints_accessor->component_type != cgltf_component_type_r_8u &&
                     joints_accessor->component_type != cgltf_component_type_r_16u) ||
                    joints_accessor->normalized ||
                    joints_accessor->count != position_accessor->count)
                {
                    return fail("JOINTS_0 must be a non-normalized unsigned-byte/unsigned-short VEC4 matching POSITION.");
                }
                const bool valid_float_weights =
                    weights_accessor->component_type == cgltf_component_type_r_32f &&
                    !weights_accessor->normalized;
                const bool valid_normalized_integer_weights =
                    weights_accessor->normalized &&
                    (weights_accessor->component_type == cgltf_component_type_r_8u ||
                     weights_accessor->component_type == cgltf_component_type_r_16u);
                if (weights_accessor->type != cgltf_type_vec4 ||
                    (!valid_float_weights && !valid_normalized_integer_weights) ||
                    weights_accessor->count != position_accessor->count)
                {
                    return fail("WEIGHTS_0 must be float or normalized unsigned-byte/unsigned-short VEC4 matching POSITION.");
                }
                if (skin.joints == nullptr ||
                    skin.joints_count == 0 ||
                    skin.joints_count > kMaximumJointsPerSkin)
                {
                    return fail("The active skin has an invalid joint count.");
                }
            }
            if ((material.base_color_texture != kNoGltfTexture ||
                 material.metallic_roughness_texture != kNoGltfTexture) &&
                texcoord_accessor == nullptr)
            {
                return fail("A material uses a texture but its primitive has no TEXCOORD_0 accessor.");
            }

            if (visit.node->weights_count != 0)
            {
                return fail("Node-level morph weights are not supported by the runtime importer yet.");
            }

            std::vector<float> positions(vertex_count * 3U);
            const cgltf_size position_float_count =
                cgltf_accessor_unpack_floats(
                    position_accessor, positions.data(), positions.size());
            if (position_float_count != positions.size())
            {
                return fail("Could not decode the primitive POSITION accessor.");
            }

            std::vector<float> normals;
            if (normal_accessor != nullptr)
            {
                normals.resize(vertex_count * 3U);
                if (cgltf_accessor_unpack_floats(
                        normal_accessor, normals.data(), normals.size()) !=
                    normals.size())
                {
                    return fail("Could not decode the primitive NORMAL accessor.");
                }
            }

            std::vector<float> texcoords;
            if (texcoord_accessor != nullptr)
            {
                texcoords.resize(vertex_count * 2U);
                if (cgltf_accessor_unpack_floats(
                        texcoord_accessor, texcoords.data(), texcoords.size()) !=
                    texcoords.size())
                {
                    return fail("Could not decode the primitive TEXCOORD_0 accessor.");
                }
            }

            std::vector<float> joint_values;
            std::vector<float> weight_values;
            if (skin_index != kNoGltfSkin)
            {
                joint_values.resize(vertex_count * 4U);
                weight_values.resize(vertex_count * 4U);
                if (cgltf_accessor_unpack_floats(
                        joints_accessor, joint_values.data(), joint_values.size()) !=
                    joint_values.size())
                {
                    return fail("Could not decode JOINTS_0.");
                }
                if (cgltf_accessor_unpack_floats(
                        weights_accessor, weight_values.data(), weight_values.size()) !=
                    weight_values.size())
                {
                    return fail("Could not decode WEIGHTS_0.");
                }
            }

            std::vector<std::uint32_t> source_indices;
            if (primitive.indices != nullptr)
            {
                if (primitive.indices->type != cgltf_type_scalar ||
                    primitive.indices->is_sparse)
                {
                    return fail("Indexed primitives require a non-sparse SCALAR index accessor.");
                }

                const std::size_t index_count =
                    static_cast<std::size_t>(primitive.indices->count);
                if (index_count > kMaximumRuntimeIndices)
                {
                    return fail("A primitive exceeds the 12 million index import limit.");
                }
                source_indices.resize(index_count);
                if (cgltf_accessor_unpack_indices(
                        primitive.indices,
                        source_indices.data(),
                        sizeof(std::uint32_t),
                        source_indices.size()) != source_indices.size())
                {
                    return fail("Could not decode the primitive index accessor.");
                }
            }
            else
            {
                source_indices.resize(vertex_count);
                for (std::size_t index = 0; index < vertex_count; ++index)
                {
                    source_indices[index] = static_cast<std::uint32_t>(index);
                }
            }

            std::vector<std::uint32_t> triangle_indices;
            if (primitive.type == cgltf_primitive_type_triangles)
            {
                if (source_indices.size() < 3U ||
                    (source_indices.size() % 3U) != 0U)
                {
                    return fail("A triangle-list index count must be a non-zero multiple of three.");
                }
                triangle_indices = std::move(source_indices);
            }
            else if (primitive.type == cgltf_primitive_type_triangle_strip)
            {
                if (source_indices.size() < 3U)
                {
                    return fail("A triangle strip must contain at least three indices.");
                }
                const std::size_t expanded_count =
                    (source_indices.size() - 2U) * 3U;
                if (expanded_count > kMaximumRuntimeIndices -
                                         result.mesh.indices.size())
                {
                    return fail("Expanded triangle strip exceeds the 12 million index import limit.");
                }
                triangle_indices.reserve(expanded_count);
                for (std::size_t index = 2; index < source_indices.size(); ++index)
                {
                    if ((index & 1U) == 0U)
                    {
                        triangle_indices.push_back(source_indices[index - 2U]);
                        triangle_indices.push_back(source_indices[index - 1U]);
                    }
                    else
                    {
                        triangle_indices.push_back(source_indices[index - 1U]);
                        triangle_indices.push_back(source_indices[index - 2U]);
                    }
                    triangle_indices.push_back(source_indices[index]);
                }
            }
            else
            {
                if (source_indices.size() < 3U)
                {
                    return fail("A triangle fan must contain at least three indices.");
                }
                const std::size_t expanded_count =
                    (source_indices.size() - 2U) * 3U;
                if (expanded_count > kMaximumRuntimeIndices -
                                         result.mesh.indices.size())
                {
                    return fail("Expanded triangle fan exceeds the 12 million index import limit.");
                }
                triangle_indices.reserve(expanded_count);
                for (std::size_t index = 2; index < source_indices.size(); ++index)
                {
                    triangle_indices.push_back(source_indices[0]);
                    triangle_indices.push_back(source_indices[index - 1U]);
                    triangle_indices.push_back(source_indices[index]);
                }
            }

            if (triangle_indices.size() >
                kMaximumRuntimeIndices - result.mesh.indices.size())
            {
                return fail("The active scene exceeds the 12 million index import limit.");
            }

            const std::size_t base_vertex = result.mesh.vertices.size();
            if (base_vertex + vertex_count >
                static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
            {
                return fail("The active scene exceeds the 32-bit vertex index range.");
            }

            for (std::size_t vertex_index = 0;
                 vertex_index < vertex_count; ++vertex_index)
            {
                const float x = positions[vertex_index * 3U];
                const float y = positions[vertex_index * 3U + 1U];
                const float z = positions[vertex_index * 3U + 2U];
                const float world_x =
                    world_matrix[0] * x + world_matrix[4] * y +
                    world_matrix[8] * z + world_matrix[12];
                const float world_y =
                    world_matrix[1] * x + world_matrix[5] * y +
                    world_matrix[9] * z + world_matrix[13];
                const float world_z =
                    world_matrix[2] * x + world_matrix[6] * y +
                    world_matrix[10] * z + world_matrix[14];

                GltfMeshVertex vertex{};
                // glTF is right-handed Y-up; the game uses right-handed Z-up.
                vertex.position = {world_x, -world_z, world_y};
                vertex.base_color = material.base_color_factor;
                vertex.metallic_roughness = {
                    material.metallic_factor,
                    material.roughness_factor
                };
                vertex.material_options = {
                    material.alpha_mask ? 1.0F : 0.0F,
                    material.alpha_cutoff
                };

                if (normal_accessor != nullptr)
                {
                    const float nx = normals[vertex_index * 3U];
                    const float ny = normals[vertex_index * 3U + 1U];
                    const float nz = normals[vertex_index * 3U + 2U];

                    const float normal_x =
                        (c00 * nx + c01 * ny + c02 * nz) / determinant;
                    const float normal_y =
                        (c10 * nx + c11 * ny + c12 * nz) / determinant;
                    const float normal_z =
                        (c20 * nx + c21 * ny + c22 * nz) / determinant;
                    const float length_squared =
                        normal_x * normal_x + normal_y * normal_y +
                        normal_z * normal_z;
                    if (!std::isfinite(length_squared) ||
                        length_squared <= kNormalEpsilon)
                    {
                        return fail("A transformed NORMAL contains an invalid direction.");
                    }
                    const float inverse_length =
                        1.0F / std::sqrt(length_squared);
                    vertex.normal = {
                        normal_x * inverse_length,
                        -normal_z * inverse_length,
                        normal_y * inverse_length
                    };
                }

                if (texcoord_accessor != nullptr)
                {
                    vertex.texcoord = {
                        texcoords[vertex_index * 2U],
                        texcoords[vertex_index * 2U + 1U]
                    };
                }

                if (skin_index != kNoGltfSkin)
                {
                    float weight_sum = 0.0F;
                    const std::size_t influence_offset = vertex_index * 4U;
                    const std::size_t joint_count =
                        result.mesh.skins[skin_index].joint_node_indices.size();
                    for (std::size_t influence = 0; influence < 4U; ++influence)
                    {
                        const float joint_value =
                            joint_values[influence_offset + influence];
                        const float weight_value =
                            weight_values[influence_offset + influence];
                        if (!std::isfinite(joint_value) ||
                            joint_value < 0.0F ||
                            std::floor(joint_value) != joint_value ||
                            joint_value >= static_cast<float>(joint_count) ||
                            joint_value > static_cast<float>(
                                std::numeric_limits<std::uint16_t>::max()))
                        {
                            return fail("A JOINTS_0 value is non-finite or outside the active skin joint range.");
                        }
                        if (!std::isfinite(weight_value) || weight_value < 0.0F)
                        {
                            return fail("A WEIGHTS_0 value is non-finite or negative.");
                        }
                        vertex.joints[influence] =
                            static_cast<std::uint16_t>(joint_value);
                        vertex.weights[influence] = weight_value;
                        weight_sum += weight_value;
                    }
                    if (!std::isfinite(weight_sum) || weight_sum <= kNormalEpsilon)
                    {
                        return fail("A skinned vertex must have a positive finite influence-weight sum.");
                    }
                    const float inverse_weight_sum = 1.0F / weight_sum;
                    for (float& weight : vertex.weights)
                    {
                        weight *= inverse_weight_sum;
                    }
                }

                for (float value : vertex.position)
                {
                    if (!std::isfinite(value))
                    {
                        return fail("A decoded POSITION contains a non-finite value.");
                    }
                }
                for (float value : vertex.texcoord)
                {
                    if (!std::isfinite(value))
                    {
                        return fail("A decoded TEXCOORD_0 contains a non-finite value.");
                    }
                }

                result.mesh.vertices.push_back(vertex);
                generated_normal_flags.push_back(
                    static_cast<std::uint8_t>(normal_accessor == nullptr));
                generated_normal_sums.push_back({0.0F, 0.0F, 0.0F});
            }

            const std::size_t first_index = result.mesh.indices.size();
            for (std::size_t index = 0; index < triangle_indices.size(); index += 3U)
            {
                std::uint32_t first = triangle_indices[index];
                std::uint32_t second = triangle_indices[index + 1U];
                std::uint32_t third = triangle_indices[index + 2U];
                if (first >= vertex_count || second >= vertex_count ||
                    third >= vertex_count)
                {
                    return fail("A primitive index references a vertex outside POSITION.");
                }
                if (determinant < 0.0F)
                {
                    std::swap(second, third);
                }

                result.mesh.indices.push_back(
                    static_cast<std::uint32_t>(base_vertex) + first);
                result.mesh.indices.push_back(
                    static_cast<std::uint32_t>(base_vertex) + second);
                result.mesh.indices.push_back(
                    static_cast<std::uint32_t>(base_vertex) + third);
            }

            result.mesh.primitives.push_back({
                static_cast<std::uint32_t>(first_index),
                static_cast<std::uint32_t>(triangle_indices.size()),
                material_index,
                skin_index,
                mesh_node_index
            });
        }
    }

    if (result.mesh.vertices.empty() || result.mesh.indices.empty())
    {
        return fail("The active glTF scene contains no supported triangle mesh geometry.");
    }

    // Generate smooth vertex normals for primitives that do not provide NORMAL.
    for (std::size_t index = 0; index < result.mesh.indices.size(); index += 3U)
    {
        const std::uint32_t first = result.mesh.indices[index];
        const std::uint32_t second = result.mesh.indices[index + 1U];
        const std::uint32_t third = result.mesh.indices[index + 2U];
        const auto& a = result.mesh.vertices[first].position;
        const auto& b = result.mesh.vertices[second].position;
        const auto& c = result.mesh.vertices[third].position;

        const float ab_x = b[0] - a[0];
        const float ab_y = b[1] - a[1];
        const float ab_z = b[2] - a[2];
        const float ac_x = c[0] - a[0];
        const float ac_y = c[1] - a[1];
        const float ac_z = c[2] - a[2];
        const std::array<float, 3> face_normal{
            ab_y * ac_z - ab_z * ac_y,
            ab_z * ac_x - ab_x * ac_z,
            ab_x * ac_y - ab_y * ac_x
        };

        for (const std::uint32_t vertex_index : {first, second, third})
        {
            if (generated_normal_flags[vertex_index] != 0)
            {
                auto& sum = generated_normal_sums[vertex_index];
                sum[0] += face_normal[0];
                sum[1] += face_normal[1];
                sum[2] += face_normal[2];
            }
        }
    }

    for (std::size_t index = 0;
         index < result.mesh.vertices.size(); ++index)
    {
        if (generated_normal_flags[index] == 0)
        {
            continue;
        }

        auto& normal = result.mesh.vertices[index].normal;
        const auto& sum = generated_normal_sums[index];
        const float length_squared =
            sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2];
        if (!std::isfinite(length_squared) ||
            length_squared <= kNormalEpsilon)
        {
            normal = {0.0F, 0.0F, 1.0F};
        }
        else
        {
            const float inverse_length = 1.0F / std::sqrt(length_squared);
            normal = {
                sum[0] * inverse_length,
                sum[1] * inverse_length,
                sum[2] * inverse_length
            };
        }
    }

    result.success = true;
    return result;
}

GltfAnimationPoseResult sample_gltf_animation(
    const GltfMeshData& mesh,
    std::size_t animation_index,
    float time_seconds,
    bool loop)
{
    GltfAnimationPoseResult result{};
    const auto fail = [&result](std::string message)
    {
        result.local_matrices.clear();
        result.world_matrices.clear();
        result.error = std::move(message);
        return result;
    };

    if (animation_index >= mesh.animations.size())
    {
        return fail("Animation index is outside the imported clip list.");
    }
    if (!std::isfinite(time_seconds))
    {
        return fail("Animation sample time must be finite.");
    }

    const GltfAnimationClip& clip = mesh.animations[animation_index];
    if (!std::isfinite(clip.duration_seconds) || clip.duration_seconds < 0.0F)
    {
        return fail("Animation clip has an invalid duration.");
    }

    const std::size_t node_count = mesh.rig_nodes.size();
    if (node_count >= kNoGltfNode)
    {
        return fail("Rig node count exceeds the supported pose index range.");
    }

    float sample_time = time_seconds;
    if (loop && clip.duration_seconds > 0.0F)
    {
        sample_time = std::fmod(sample_time, clip.duration_seconds);
        if (sample_time < 0.0F)
        {
            sample_time += clip.duration_seconds;
        }
    }

    std::vector<std::array<float, 3>> translations(node_count);
    std::vector<std::array<float, 4>> rotations(node_count);
    std::vector<std::array<float, 3>> scales(node_count);
    std::vector<std::uint8_t> animated_nodes(node_count, 0U);

    result.local_matrices.reserve(node_count);
    result.local_trs_enabled.resize(node_count, 0U);
    for (std::size_t index = 0; index < node_count; ++index)
    {
        const GltfRigNode& node = mesh.rig_nodes[index];
        translations[index] = node.translation;
        rotations[index] = node.rotation;
        scales[index] = node.scale;
        result.local_matrices.push_back(node.local_matrix);
        result.local_trs_enabled[index] = node.uses_matrix ? 0U : 1U;
    }

    const auto normalize_quaternion = [](
        std::array<float, 4>& quaternion) noexcept
    {
        const float length_squared =
            quaternion[0] * quaternion[0] +
            quaternion[1] * quaternion[1] +
            quaternion[2] * quaternion[2] +
            quaternion[3] * quaternion[3];
        if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F)
        {
            return false;
        }
        const float inverse_length = 1.0F / std::sqrt(length_squared);
        for (float& component : quaternion)
        {
            component *= inverse_length;
        }
        return true;
    };

    const auto slerp = [&](const std::array<float, 4>& first,
                           const std::array<float, 4>& second,
                           float alpha,
                           std::array<float, 4>& output)
    {
        std::array<float, 4> left = first;
        std::array<float, 4> right = second;
        if (!normalize_quaternion(left) || !normalize_quaternion(right))
        {
            return false;
        }

        float cosine =
            left[0] * right[0] +
            left[1] * right[1] +
            left[2] * right[2] +
            left[3] * right[3];
        if (cosine < 0.0F)
        {
            cosine = -cosine;
            for (float& component : right)
            {
                component = -component;
            }
        }
        cosine = std::clamp(cosine, -1.0F, 1.0F);

        if (cosine > 0.9995F)
        {
            for (std::size_t component = 0; component < 4; ++component)
            {
                output[component] =
                    left[component] +
                    alpha * (right[component] - left[component]);
            }
        }
        else
        {
            const float angle = std::acos(cosine);
            const float sine = std::sin(angle);
            if (!std::isfinite(sine) || std::abs(sine) <= 1.0e-7F)
            {
                return false;
            }
            const float left_weight =
                std::sin((1.0F - alpha) * angle) / sine;
            const float right_weight = std::sin(alpha * angle) / sine;
            for (std::size_t component = 0; component < 4; ++component)
            {
                output[component] =
                    left_weight * left[component] +
                    right_weight * right[component];
            }
        }
        return normalize_quaternion(output);
    };

    const auto sample_channel = [&](const GltfAnimationChannel& channel,
                                    std::array<float, 4>& output) -> bool
    {
        const std::size_t components = channel.components;
        const std::size_t key_count = channel.times.size();
        if (key_count == 0U || (components != 3U && components != 4U) ||
            channel.values.size() != key_count * components)
        {
            return false;
        }
        if (channel.interpolation == GltfAnimationInterpolation::cubic_spline &&
            (channel.in_tangents.size() != key_count * components ||
             channel.out_tangents.size() != key_count * components))
        {
            return false;
        }

        std::size_t left = 0U;
        std::size_t right = 0U;
        const auto upper = std::upper_bound(
            channel.times.begin(), channel.times.end(), sample_time);
        if (upper == channel.times.begin())
        {
            left = 0U;
            right = 0U;
        }
        else if (upper == channel.times.end())
        {
            left = key_count - 1U;
            right = left;
        }
        else
        {
            right = static_cast<std::size_t>(
                std::distance(channel.times.begin(), upper));
            left = right - 1U;
        }

        const auto read_value = [&](const std::vector<float>& values,
                                    std::size_t key,
                                    std::array<float, 4>& destination)
        {
            const std::size_t offset = key * components;
            for (std::size_t component = 0; component < components; ++component)
            {
                destination[component] = values[offset + component];
            }
        };

        if (left == right ||
            channel.interpolation == GltfAnimationInterpolation::step)
        {
            read_value(channel.values, left, output);
        }
        else
        {
            const float first_time = channel.times[left];
            const float second_time = channel.times[right];
            const float interval = second_time - first_time;
            if (!std::isfinite(interval) || interval <= 0.0F)
            {
                return false;
            }
            const float alpha = std::clamp(
                (sample_time - first_time) / interval, 0.0F, 1.0F);

            if (channel.interpolation == GltfAnimationInterpolation::linear)
            {
                std::array<float, 4> first{};
                std::array<float, 4> second{};
                read_value(channel.values, left, first);
                read_value(channel.values, right, second);
                if (channel.path == GltfAnimationPath::rotation)
                {
                    if (!slerp(first, second, alpha, output))
                    {
                        return false;
                    }
                }
                else
                {
                    for (std::size_t component = 0;
                         component < components; ++component)
                    {
                        output[component] =
                            first[component] +
                            alpha * (second[component] - first[component]);
                    }
                }
            }
            else if (channel.interpolation ==
                     GltfAnimationInterpolation::cubic_spline)
            {
                const float alpha_squared = alpha * alpha;
                const float alpha_cubed = alpha_squared * alpha;
                const float h00 = 2.0F * alpha_cubed -
                                  3.0F * alpha_squared + 1.0F;
                const float h10 = alpha_cubed -
                                  2.0F * alpha_squared + alpha;
                const float h01 = -2.0F * alpha_cubed +
                                  3.0F * alpha_squared;
                const float h11 = alpha_cubed - alpha_squared;
                const std::size_t first_offset = left * components;
                const std::size_t second_offset = right * components;
                for (std::size_t component = 0;
                     component < components; ++component)
                {
                    output[component] =
                        h00 * channel.values[first_offset + component] +
                        h10 * interval *
                            channel.out_tangents[first_offset + component] +
                        h01 * channel.values[second_offset + component] +
                        h11 * interval *
                            channel.in_tangents[second_offset + component];
                }
            }
            else
            {
                return false;
            }
        }

        if (channel.path == GltfAnimationPath::rotation)
        {
            return normalize_quaternion(output);
        }
        for (std::size_t component = 0; component < components; ++component)
        {
            if (!std::isfinite(output[component]))
            {
                return false;
            }
        }
        return true;
    };

    for (const GltfAnimationChannel& channel : clip.channels)
    {
        if (channel.node_index >= node_count)
        {
            return fail("Animation channel targets a node outside the imported rig.");
        }
        const std::uint32_t expected_components =
            channel.path == GltfAnimationPath::rotation ? 4U : 3U;
        if (channel.components != expected_components)
        {
            return fail("Animation channel has an invalid component count.");
        }

        std::array<float, 4> sampled{};
        if (!sample_channel(channel, sampled))
        {
            return fail("Could not sample an animation channel; its key data is invalid.");
        }

        const std::size_t node_index = channel.node_index;
        switch (channel.path)
        {
        case GltfAnimationPath::translation:
            translations[node_index] = {sampled[0], sampled[1], sampled[2]};
            break;
        case GltfAnimationPath::rotation:
            rotations[node_index] = sampled;
            break;
        case GltfAnimationPath::scale:
            scales[node_index] = {sampled[0], sampled[1], sampled[2]};
            break;
        default:
            return fail("Animation channel has an unsupported TRS path.");
        }
        animated_nodes[node_index] = 1U;
    }

    const auto compose_trs = [](
        const std::array<float, 3>& translation,
        const std::array<float, 4>& rotation,
        const std::array<float, 3>& scale,
        std::array<float, 16>& matrix)
    {
        std::array<float, 4> quaternion = rotation;
        const float length_squared =
            quaternion[0] * quaternion[0] +
            quaternion[1] * quaternion[1] +
            quaternion[2] * quaternion[2] +
            quaternion[3] * quaternion[3];
        if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F)
        {
            return false;
        }
        const float inverse_length = 1.0F / std::sqrt(length_squared);
        for (float& component : quaternion)
        {
            component *= inverse_length;
        }

        const float x = quaternion[0];
        const float y = quaternion[1];
        const float z = quaternion[2];
        const float w = quaternion[3];
        const float xx = x * x;
        const float yy = y * y;
        const float zz = z * z;
        const float xy = x * y;
        const float xz = x * z;
        const float yz = y * z;
        const float wx = w * x;
        const float wy = w * y;
        const float wz = w * z;

        matrix = {
            (1.0F - 2.0F * (yy + zz)) * scale[0],
            (2.0F * (xy + wz)) * scale[0],
            (2.0F * (xz - wy)) * scale[0],
            0.0F,
            (2.0F * (xy - wz)) * scale[1],
            (1.0F - 2.0F * (xx + zz)) * scale[1],
            (2.0F * (yz + wx)) * scale[1],
            0.0F,
            (2.0F * (xz + wy)) * scale[2],
            (2.0F * (yz - wx)) * scale[2],
            (1.0F - 2.0F * (xx + yy)) * scale[2],
            0.0F,
            translation[0],
            translation[1],
            translation[2],
            1.0F
        };

        for (float value : matrix)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        return true;
    };

    for (std::size_t index = 0; index < node_count; ++index)
    {
        if (animated_nodes[index] == 0U)
        {
            continue;
        }
        if (!compose_trs(
                translations[index], rotations[index], scales[index],
                result.local_matrices[index]))
        {
            return fail("An animated node produced an invalid TRS transform.");
        }
    }

    result.local_translations = translations;
    result.local_rotations = rotations;
    result.local_scales = scales;

    const auto multiply_matrix = [](
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> output{};
        for (std::size_t column = 0; column < 4U; ++column)
        {
            for (std::size_t row = 0; row < 4U; ++row)
            {
                float value = 0.0F;
                for (std::size_t inner = 0; inner < 4U; ++inner)
                {
                    value += left[inner * 4U + row] *
                             right[column * 4U + inner];
                }
                output[column * 4U + row] = value;
            }
        }
        return output;
    };

    result.world_matrices.resize(node_count);
    std::vector<std::vector<std::uint32_t>> children(node_count);
    std::vector<std::uint32_t> traversal;
    traversal.reserve(node_count);
    std::vector<std::uint8_t> visited(node_count, 0U);

    for (std::size_t index = 0; index < node_count; ++index)
    {
        const std::uint32_t parent = mesh.rig_nodes[index].parent_index;
        if (parent == kNoGltfNode)
        {
            traversal.push_back(static_cast<std::uint32_t>(index));
            visited[index] = 1U;
        }
        else
        {
            if (parent >= node_count || parent == index)
            {
                return fail("Rig hierarchy contains an invalid parent-node index.");
            }
            children[parent].push_back(static_cast<std::uint32_t>(index));
        }
    }

    if (node_count != 0U && traversal.empty())
    {
        return fail("Rig hierarchy contains no root node.");
    }

    for (std::size_t cursor = 0; cursor < traversal.size(); ++cursor)
    {
        const std::uint32_t node_index = traversal[cursor];
        const std::uint32_t parent =
            mesh.rig_nodes[node_index].parent_index;
        result.world_matrices[node_index] =
            parent == kNoGltfNode
                ? result.local_matrices[node_index]
                : multiply_matrix(
                    result.world_matrices[parent],
                    result.local_matrices[node_index]);

        for (const std::uint32_t child : children[node_index])
        {
            if (visited[child] != 0U)
            {
                return fail("Rig hierarchy contains a repeated or cyclic node.");
            }
            visited[child] = 1U;
            traversal.push_back(child);
        }
    }

    if (traversal.size() != node_count)
    {
        return fail("Rig hierarchy contains an unreachable node or a cycle.");
    }

    for (const auto& matrix : result.world_matrices)
    {
        for (float value : matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("Animation produced a non-finite world transform.");
            }
        }
    }

    result.success = true;
    return result;
}

GltfAnimationPoseResult build_gltf_bind_pose(const GltfMeshData& mesh)
{
    GltfAnimationPoseResult result{};
    const auto fail = [&result](std::string message)
    {
        result.local_matrices.clear();
        result.world_matrices.clear();
        result.error = std::move(message);
        return result;
    };

    const std::size_t node_count = mesh.rig_nodes.size();
    if (node_count >= kNoGltfNode)
    {
        return fail("Rig node count exceeds the supported pose index range.");
    }

    result.local_matrices.reserve(node_count);
    result.local_translations.resize(node_count);
    result.local_rotations.resize(node_count);
    result.local_scales.resize(node_count);
    result.local_trs_enabled.resize(node_count, 0U);
    for (std::size_t index = 0; index < node_count; ++index)
    {
        const GltfRigNode& node = mesh.rig_nodes[index];
        for (const float value : node.local_matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("Bind pose contains a non-finite local transform.");
            }
        }
        result.local_matrices.push_back(node.local_matrix);
        result.local_translations[index] = node.translation;
        result.local_rotations[index] = node.rotation;
        result.local_scales[index] = node.scale;
        result.local_trs_enabled[index] = node.uses_matrix ? 0U : 1U;
    }

    const auto multiply_matrix = [](
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> output{};
        for (std::size_t column = 0; column < 4U; ++column)
        {
            for (std::size_t row = 0; row < 4U; ++row)
            {
                float value = 0.0F;
                for (std::size_t inner = 0; inner < 4U; ++inner)
                {
                    value += left[inner * 4U + row] *
                             right[column * 4U + inner];
                }
                output[column * 4U + row] = value;
            }
        }
        return output;
    };

    result.world_matrices.resize(node_count);
    std::vector<std::vector<std::uint32_t>> children(node_count);
    std::vector<std::uint32_t> traversal;
    traversal.reserve(node_count);
    std::vector<std::uint8_t> visited(node_count, 0U);

    for (std::size_t index = 0; index < node_count; ++index)
    {
        const std::uint32_t parent = mesh.rig_nodes[index].parent_index;
        if (parent == kNoGltfNode)
        {
            traversal.push_back(static_cast<std::uint32_t>(index));
            visited[index] = 1U;
        }
        else
        {
            if (parent >= node_count || parent == index)
            {
                return fail("Rig hierarchy contains an invalid parent-node index.");
            }
            children[parent].push_back(static_cast<std::uint32_t>(index));
        }
    }

    if (node_count != 0U && traversal.empty())
    {
        return fail("Rig hierarchy contains no root node.");
    }

    for (std::size_t cursor = 0; cursor < traversal.size(); ++cursor)
    {
        const std::uint32_t node_index = traversal[cursor];
        const std::uint32_t parent =
            mesh.rig_nodes[node_index].parent_index;
        result.world_matrices[node_index] =
            parent == kNoGltfNode
                ? result.local_matrices[node_index]
                : multiply_matrix(
                    result.world_matrices[parent],
                    result.local_matrices[node_index]);

        for (const std::uint32_t child : children[node_index])
        {
            if (visited[child] != 0U)
            {
                return fail("Rig hierarchy contains a repeated or cyclic node.");
            }
            visited[child] = 1U;
            traversal.push_back(child);
        }
    }

    if (traversal.size() != node_count)
    {
        return fail("Rig hierarchy contains an unreachable node or a cycle.");
    }

    for (const auto& matrix : result.world_matrices)
    {
        for (float value : matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("Bind pose contains a non-finite world transform.");
            }
        }
    }

    result.success = true;
    return result;
}

GltfAnimationPoseResult blend_gltf_animation_poses(
    const GltfMeshData& mesh,
    const GltfAnimationPoseResult& first,
    const GltfAnimationPoseResult& second,
    float alpha)
{
    GltfAnimationPoseResult result{};
    const auto fail = [&result](std::string message)
    {
        result.local_matrices.clear();
        result.world_matrices.clear();
        result.local_translations.clear();
        result.local_rotations.clear();
        result.local_scales.clear();
        result.local_trs_enabled.clear();
        result.error = std::move(message);
        return result;
    };

    const std::size_t node_count = mesh.rig_nodes.size();
    if (!first.success || !second.success ||
        first.local_matrices.size() != node_count ||
        second.local_matrices.size() != node_count ||
        first.local_trs_enabled.size() != node_count ||
        second.local_trs_enabled.size() != node_count ||
        first.local_translations.size() != node_count ||
        second.local_translations.size() != node_count ||
        first.local_rotations.size() != node_count ||
        second.local_rotations.size() != node_count ||
        first.local_scales.size() != node_count ||
        second.local_scales.size() != node_count)
    {
        return fail("Animation blending requires two complete, compatible poses.");
    }
    if (!std::isfinite(alpha))
    {
        return fail("Animation blend alpha must be finite.");
    }
    alpha = std::clamp(alpha, 0.0F, 1.0F);

    const auto normalize_quaternion = [](
        std::array<float, 4>& quaternion) noexcept
    {
        const float length_squared =
            quaternion[0] * quaternion[0] +
            quaternion[1] * quaternion[1] +
            quaternion[2] * quaternion[2] +
            quaternion[3] * quaternion[3];
        if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F)
        {
            return false;
        }
        const float inverse_length = 1.0F / std::sqrt(length_squared);
        for (float& component : quaternion)
        {
            component *= inverse_length;
        }
        return true;
    };

    const auto slerp = [&](const std::array<float, 4>& from,
                           const std::array<float, 4>& to,
                           float weight,
                           std::array<float, 4>& output)
    {
        std::array<float, 4> left = from;
        std::array<float, 4> right = to;
        if (!normalize_quaternion(left) || !normalize_quaternion(right))
        {
            return false;
        }

        float cosine =
            left[0] * right[0] +
            left[1] * right[1] +
            left[2] * right[2] +
            left[3] * right[3];
        if (cosine < 0.0F)
        {
            cosine = -cosine;
            for (float& component : right)
            {
                component = -component;
            }
        }
        cosine = std::clamp(cosine, -1.0F, 1.0F);

        if (cosine > 0.9995F)
        {
            for (std::size_t component = 0; component < 4U; ++component)
            {
                output[component] =
                    left[component] +
                    weight * (right[component] - left[component]);
            }
        }
        else
        {
            const float angle = std::acos(cosine);
            const float sine = std::sin(angle);
            if (!std::isfinite(sine) || std::abs(sine) <= 1.0e-7F)
            {
                return false;
            }
            const float left_weight =
                std::sin((1.0F - weight) * angle) / sine;
            const float right_weight = std::sin(weight * angle) / sine;
            for (std::size_t component = 0; component < 4U; ++component)
            {
                output[component] =
                    left_weight * left[component] +
                    right_weight * right[component];
            }
        }
        return normalize_quaternion(output);
    };

    const auto compose_trs = [](
        const std::array<float, 3>& translation,
        const std::array<float, 4>& rotation,
        const std::array<float, 3>& scale,
        std::array<float, 16>& matrix)
    {
        std::array<float, 4> quaternion = rotation;
        const float length_squared =
            quaternion[0] * quaternion[0] +
            quaternion[1] * quaternion[1] +
            quaternion[2] * quaternion[2] +
            quaternion[3] * quaternion[3];
        if (!std::isfinite(length_squared) || length_squared <= 1.0e-12F)
        {
            return false;
        }
        const float inverse_length = 1.0F / std::sqrt(length_squared);
        for (float& component : quaternion)
        {
            component *= inverse_length;
        }

        const float x = quaternion[0];
        const float y = quaternion[1];
        const float z = quaternion[2];
        const float w = quaternion[3];
        const float xx = x * x;
        const float yy = y * y;
        const float zz = z * z;
        const float xy = x * y;
        const float xz = x * z;
        const float yz = y * z;
        const float wx = w * x;
        const float wy = w * y;
        const float wz = w * z;

        matrix = {
            (1.0F - 2.0F * (yy + zz)) * scale[0],
            (2.0F * (xy + wz)) * scale[0],
            (2.0F * (xz - wy)) * scale[0],
            0.0F,
            (2.0F * (xy - wz)) * scale[1],
            (1.0F - 2.0F * (xx + zz)) * scale[1],
            (2.0F * (yz + wx)) * scale[1],
            0.0F,
            (2.0F * (xz + wy)) * scale[2],
            (2.0F * (yz - wx)) * scale[2],
            (1.0F - 2.0F * (xx + yy)) * scale[2],
            0.0F,
            translation[0],
            translation[1],
            translation[2],
            1.0F
        };
        for (float value : matrix)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        return true;
    };

    result.local_matrices.resize(node_count);
    result.local_translations.resize(node_count);
    result.local_rotations.resize(node_count);
    result.local_scales.resize(node_count);
    result.local_trs_enabled.resize(node_count, 0U);

    constexpr float kMatrixBlendTolerance = 1.0e-5F;
    for (std::size_t index = 0; index < node_count; ++index)
    {
        const std::uint8_t first_trs = first.local_trs_enabled[index];
        const std::uint8_t second_trs = second.local_trs_enabled[index];
        if (first_trs > 1U || second_trs > 1U || first_trs != second_trs)
        {
            return fail("Animation poses disagree about a node's local transform representation.");
        }

        if (first_trs == 0U)
        {
            for (std::size_t component = 0; component < 16U; ++component)
            {
                const float left = first.local_matrices[index][component];
                const float right = second.local_matrices[index][component];
                if (!std::isfinite(left) || !std::isfinite(right) ||
                    std::abs(left - right) > kMatrixBlendTolerance)
                {
                    return fail("Matrix-authored nodes must be unchanged in both animation poses.");
                }
            }
            result.local_matrices[index] = first.local_matrices[index];
            continue;
        }

        result.local_trs_enabled[index] = 1U;
        for (std::size_t component = 0; component < 3U; ++component)
        {
            const float left_translation =
                first.local_translations[index][component];
            const float right_translation =
                second.local_translations[index][component];
            const float left_scale = first.local_scales[index][component];
            const float right_scale = second.local_scales[index][component];
            if (!std::isfinite(left_translation) ||
                !std::isfinite(right_translation) ||
                !std::isfinite(left_scale) ||
                !std::isfinite(right_scale))
            {
                return fail("An animation pose contains a non-finite translation or scale.");
            }
            result.local_translations[index][component] =
                left_translation + alpha * (right_translation - left_translation);
            result.local_scales[index][component] =
                left_scale + alpha * (right_scale - left_scale);
        }

        if (!slerp(
                first.local_rotations[index],
                second.local_rotations[index],
                alpha,
                result.local_rotations[index]))
        {
            return fail("Could not blend an invalid node rotation quaternion.");
        }

        if (!compose_trs(
                result.local_translations[index],
                result.local_rotations[index],
                result.local_scales[index],
                result.local_matrices[index]))
        {
            return fail("Blended node TRS produced an invalid local matrix.");
        }
    }

    const auto multiply_matrix = [](
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> output{};
        for (std::size_t column = 0; column < 4U; ++column)
        {
            for (std::size_t row = 0; row < 4U; ++row)
            {
                float value = 0.0F;
                for (std::size_t inner = 0; inner < 4U; ++inner)
                {
                    value += left[inner * 4U + row] *
                             right[column * 4U + inner];
                }
                output[column * 4U + row] = value;
            }
        }
        return output;
    };

    result.world_matrices.resize(node_count);
    std::vector<std::vector<std::uint32_t>> children(node_count);
    std::vector<std::uint32_t> traversal;
    traversal.reserve(node_count);
    std::vector<std::uint8_t> visited(node_count, 0U);

    for (std::size_t index = 0; index < node_count; ++index)
    {
        const std::uint32_t parent = mesh.rig_nodes[index].parent_index;
        if (parent == kNoGltfNode)
        {
            traversal.push_back(static_cast<std::uint32_t>(index));
            visited[index] = 1U;
        }
        else
        {
            if (parent >= node_count || parent == index)
            {
                return fail("Rig hierarchy contains an invalid parent-node index.");
            }
            children[parent].push_back(static_cast<std::uint32_t>(index));
        }
    }

    if (node_count != 0U && traversal.empty())
    {
        return fail("Rig hierarchy contains no root node.");
    }

    for (std::size_t cursor = 0; cursor < traversal.size(); ++cursor)
    {
        const std::uint32_t node_index = traversal[cursor];
        const std::uint32_t parent =
            mesh.rig_nodes[node_index].parent_index;
        result.world_matrices[node_index] =
            parent == kNoGltfNode
                ? result.local_matrices[node_index]
                : multiply_matrix(
                    result.world_matrices[parent],
                    result.local_matrices[node_index]);

        for (const std::uint32_t child : children[node_index])
        {
            if (visited[child] != 0U)
            {
                return fail("Rig hierarchy contains a repeated or cyclic node.");
            }
            visited[child] = 1U;
            traversal.push_back(child);
        }
    }

    if (traversal.size() != node_count)
    {
        return fail("Rig hierarchy contains an unreachable node or a cycle.");
    }

    for (const auto& matrix : result.world_matrices)
    {
        for (float value : matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("Blended animation produced a non-finite world transform.");
            }
        }
    }

    result.success = true;
    return result;
}

GltfSkinningPaletteResult build_gltf_skinning_palette(
    const GltfMeshData& mesh,
    std::size_t primitive_index,
    const GltfAnimationPoseResult& pose,
    const GltfAnimationPoseResult& bind_pose)
{
    GltfSkinningPaletteResult result{};
    const auto fail = [&result](std::string message)
    {
        result.matrices.clear();
        result.error = std::move(message);
        return result;
    };

    if (!pose.success ||
        pose.world_matrices.size() != mesh.rig_nodes.size())
    {
        return fail("A valid pose with one world matrix per rig node is required.");
    }
    if (primitive_index >= mesh.primitives.size())
    {
        return fail("Primitive index is outside the imported mesh.");
    }

    const GltfMeshPrimitive& primitive = mesh.primitives[primitive_index];
    if (primitive.skin_index == kNoGltfSkin ||
        primitive.skin_index >= mesh.skins.size())
    {
        return fail("The selected primitive does not reference an imported skin.");
    }
    if (primitive.mesh_node_index >= mesh.rig_nodes.size())
    {
        return fail("The skinned primitive has no valid mesh-node transform.");
    }

    const GltfMeshSkin& skin = mesh.skins[primitive.skin_index];
    if (skin.joint_node_indices.empty() ||
        skin.joint_node_indices.size() > 256U ||
        skin.inverse_bind_matrices.size() != skin.joint_node_indices.size())
    {
        return fail("The selected skin has an invalid joint or inverse-bind-matrix count.");
    }

    const auto multiply_matrix = [](
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> output{};
        for (std::size_t column = 0; column < 4U; ++column)
        {
            for (std::size_t row = 0; row < 4U; ++row)
            {
                float value = 0.0F;
                for (std::size_t inner = 0; inner < 4U; ++inner)
                {
                    value += left[inner * 4U + row] *
                             right[column * 4U + inner];
                }
                output[column * 4U + row] = value;
            }
        }
        return output;
    };

    const auto inverse_matrix = [](
        const std::array<float, 16>& input,
        std::array<float, 16>& output) noexcept
    {
        double augmented[4][8]{};
        for (std::size_t row = 0; row < 4U; ++row)
        {
            for (std::size_t column = 0; column < 4U; ++column)
            {
                augmented[row][column] =
                    static_cast<double>(input[column * 4U + row]);
            }
            augmented[row][row + 4U] = 1.0;
        }

        for (std::size_t pivot_column = 0;
             pivot_column < 4U; ++pivot_column)
        {
            std::size_t pivot_row = pivot_column;
            double pivot_magnitude =
                std::abs(augmented[pivot_row][pivot_column]);
            for (std::size_t row = pivot_column + 1U; row < 4U; ++row)
            {
                const double magnitude =
                    std::abs(augmented[row][pivot_column]);
                if (magnitude > pivot_magnitude)
                {
                    pivot_magnitude = magnitude;
                    pivot_row = row;
                }
            }

            if (!std::isfinite(pivot_magnitude) || pivot_magnitude <= 1.0e-12)
            {
                return false;
            }

            if (pivot_row != pivot_column)
            {
                for (std::size_t column = 0; column < 8U; ++column)
                {
                    std::swap(
                        augmented[pivot_row][column],
                        augmented[pivot_column][column]);
                }
            }

            const double pivot = augmented[pivot_column][pivot_column];
            for (std::size_t column = 0; column < 8U; ++column)
            {
                augmented[pivot_column][column] /= pivot;
            }

            for (std::size_t row = 0; row < 4U; ++row)
            {
                if (row == pivot_column)
                {
                    continue;
                }
                const double factor = augmented[row][pivot_column];
                for (std::size_t column = 0; column < 8U; ++column)
                {
                    augmented[row][column] -=
                        factor * augmented[pivot_column][column];
                }
            }
        }

        for (std::size_t row = 0; row < 4U; ++row)
        {
            for (std::size_t column = 0; column < 4U; ++column)
            {
                const double value = augmented[row][column + 4U];
                if (!std::isfinite(value) ||
                    std::abs(value) > std::numeric_limits<float>::max())
                {
                    return false;
                }
                output[column * 4U + row] = static_cast<float>(value);
            }
        }
        return true;
    };

    // Runtime vertex positions already have the original mesh-node world
    // transform baked in by the importer. Invert that bind-pose transform,
    // not the animated pose's current mesh-node matrix.
    if (!bind_pose.success ||
        bind_pose.world_matrices.size() != mesh.rig_nodes.size() ||
        primitive.mesh_node_index >= bind_pose.world_matrices.size())
    {
        return fail("A complete bind pose is required for skin palette construction.");
    }

    const std::array<float, 16>& mesh_bind_world =
        bind_pose.world_matrices[primitive.mesh_node_index];
    std::array<float, 16> inverse_mesh_bind_world{};
    if (!inverse_matrix(mesh_bind_world, inverse_mesh_bind_world))
    {
        return fail("The skinned mesh-node bind transform is singular.");
    }

    result.matrices.reserve(skin.joint_node_indices.size());
    for (std::size_t joint_index = 0;
         joint_index < skin.joint_node_indices.size(); ++joint_index)
    {
        const std::uint32_t joint_node = skin.joint_node_indices[joint_index];
        if (joint_node >= pose.world_matrices.size())
        {
            return fail("A skin joint references a node outside the current pose.");
        }

        const auto& inverse_bind = skin.inverse_bind_matrices[joint_index];
        for (float value : inverse_bind)
        {
            if (!std::isfinite(value))
            {
                return fail("A skin inverse bind matrix contains a non-finite value.");
            }
        }

        const auto joint_bind = multiply_matrix(
            pose.world_matrices[joint_node], inverse_bind);
        const auto palette_matrix = multiply_matrix(
            joint_bind, inverse_mesh_bind_world);
        for (float value : palette_matrix)
        {
            if (!std::isfinite(value))
            {
                return fail("A skin palette matrix contains a non-finite value.");
            }
        }
        result.matrices.push_back(palette_matrix);
    }

    result.success = true;
    return result;
}

GltfSkinningPaletteResult build_gltf_skinning_palette(
    const GltfMeshData& mesh,
    std::size_t primitive_index,
    const GltfAnimationPoseResult& pose)
{
    const GltfAnimationPoseResult bind_pose = build_gltf_bind_pose(mesh);
    if (!bind_pose.success)
    {
        GltfSkinningPaletteResult result{};
        result.error = bind_pose.error;
        return result;
    }
    return build_gltf_skinning_palette(
        mesh, primitive_index, pose, bind_pose);
}

} // namespace bg3::assets
