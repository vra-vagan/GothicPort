#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gp {

enum class TexFormat : uint32_t {
    B8G8R8A8 = 0,
    R8G8B8A8 = 1,
    A8B8G8R8 = 2,
    A8R8G8B8 = 3,
    B8G8R8 = 4,
    R8G8B8 = 5,
    A4R4G4B4 = 6,
    A1R5G5B5 = 7,
    R5G6B5 = 8,
    P8 = 9,
    DXT1 = 10,
    DXT2 = 11,
    DXT3 = 12,
    DXT4 = 13,
    DXT5 = 14,
};

const char* to_string(TexFormat format);
bool is_block_compressed(TexFormat format);
size_t tex_level_size(TexFormat format, uint32_t width, uint32_t height);

struct ZTexInfo {
    TexFormat format = TexFormat::DXT1;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t mip_count = 0;
    uint32_t ref_width = 0;
    uint32_t ref_height = 0;
    uint32_t average_color = 0;
    size_t data_size = 0;
};

struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

bool read_ztex_info(std::span<const std::byte> data, ZTexInfo& info, std::string* error = nullptr);
bool decode_ztex(std::span<const std::byte> data, Image& out, uint32_t mip = 0, std::string* error = nullptr);
std::span<const std::byte> ztex_level_data(std::span<const std::byte> data, const ZTexInfo& info, uint32_t level);
bool ztex_has_cutout(std::span<const std::byte> data);

std::string compiled_texture_name(std::string_view source_name);

}
