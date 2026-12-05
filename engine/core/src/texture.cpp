#include "gp/texture.h"

#include "gp/binary_reader.h"
#include "gp/vfs.h"

#include <algorithm>
#include <array>

namespace gp {

namespace {

constexpr uint32_t kZTexSignature = 0x5845545A;
constexpr uint32_t kMaxDimension = 16384;
constexpr uint32_t kMaxMips = 16;
constexpr size_t kPaletteSize = 256 * 4;
constexpr size_t kHeaderSize = 36;

using Rgba = std::array<uint8_t, 4>;

uint32_t level_dim(uint32_t dim, uint32_t level) { return std::max(1u, dim >> level); }

uint8_t expand5(uint32_t v) { return static_cast<uint8_t>((v << 3) | (v >> 2)); }
uint8_t expand6(uint32_t v) { return static_cast<uint8_t>((v << 2) | (v >> 4)); }
uint8_t expand4(uint32_t v) { return static_cast<uint8_t>(v * 17); }

Rgba from_565(uint16_t v) { return {expand5((v >> 11) & 31), expand6((v >> 5) & 63), expand5(v & 31), 255}; }

uint16_t load_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
uint32_t load_u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

void decode_color_block(const uint8_t* block, bool allow_punchthrough, std::array<Rgba, 16>& out) {
    const uint16_t c0 = load_u16(block);
    const uint16_t c1 = load_u16(block + 2);
    const uint32_t indices = load_u32(block + 4);

    std::array<Rgba, 4> palette{from_565(c0), from_565(c1), Rgba{}, Rgba{}};
    if (c0 > c1 || !allow_punchthrough) {
        for (int k = 0; k < 3; ++k) {
            palette[2][k] = static_cast<uint8_t>((2 * palette[0][k] + palette[1][k]) / 3);
            palette[3][k] = static_cast<uint8_t>((palette[0][k] + 2 * palette[1][k]) / 3);
        }
        palette[2][3] = palette[3][3] = 255;
    } else {
        for (int k = 0; k < 3; ++k) {
            palette[2][k] = static_cast<uint8_t>((palette[0][k] + palette[1][k]) / 2);
        }
        palette[2][3] = 255;
        palette[3] = {0, 0, 0, 0};
    }
    for (int i = 0; i < 16; ++i) {
        out[i] = palette[(indices >> (2 * i)) & 3];
    }
}

void decode_explicit_alpha(const uint8_t* block, std::array<Rgba, 16>& out) {
    for (int i = 0; i < 16; ++i) {
        const uint8_t byte = block[i / 2];
        out[i][3] = expand4((i & 1) ? (byte >> 4) : (byte & 15));
    }
}

void decode_interpolated_alpha(const uint8_t* block, std::array<Rgba, 16>& out) {
    const uint32_t a0 = block[0];
    const uint32_t a1 = block[1];
    std::array<uint8_t, 8> ramp{static_cast<uint8_t>(a0), static_cast<uint8_t>(a1)};
    if (a0 > a1) {
        for (uint32_t k = 1; k <= 6; ++k) {
            ramp[k + 1] = static_cast<uint8_t>(((7 - k) * a0 + k * a1) / 7);
        }
    } else {
        for (uint32_t k = 1; k <= 4; ++k) {
            ramp[k + 1] = static_cast<uint8_t>(((5 - k) * a0 + k * a1) / 5);
        }
        ramp[6] = 0;
        ramp[7] = 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) {
        bits |= uint64_t(block[2 + i]) << (8 * i);
    }
    for (int i = 0; i < 16; ++i) {
        out[i][3] = ramp[(bits >> (3 * i)) & 7];
    }
}

void decode_block_compressed(TexFormat format, const uint8_t* src, uint32_t width, uint32_t height, uint8_t* dst) {
    const uint32_t blocks_x = std::max(1u, (width + 3) / 4);
    const uint32_t blocks_y = std::max(1u, (height + 3) / 4);
    const size_t block_size = format == TexFormat::DXT1 ? 8 : 16;
    std::array<Rgba, 16> pixels{};

    for (uint32_t by = 0; by < blocks_y; ++by) {
        for (uint32_t bx = 0; bx < blocks_x; ++bx) {
            const uint8_t* block = src + (size_t(by) * blocks_x + bx) * block_size;
            switch (format) {
                case TexFormat::DXT1:
                    decode_color_block(block, true, pixels);
                    break;
                case TexFormat::DXT2:
                case TexFormat::DXT3:
                    decode_color_block(block + 8, false, pixels);
                    decode_explicit_alpha(block, pixels);
                    break;
                default:
                    decode_color_block(block + 8, false, pixels);
                    decode_interpolated_alpha(block, pixels);
                    break;
            }
            for (uint32_t py = 0; py < 4; ++py) {
                const uint32_t y = by * 4 + py;
                if (y >= height) break;
                for (uint32_t px = 0; px < 4; ++px) {
                    const uint32_t x = bx * 4 + px;
                    if (x >= width) break;
                    const Rgba& p = pixels[py * 4 + px];
                    std::copy(p.begin(), p.end(), dst + (size_t(y) * width + x) * 4);
                }
            }
        }
    }
}

Rgba decode_pixel(TexFormat format, const uint8_t* p, const uint8_t* palette) {
    switch (format) {
        case TexFormat::B8G8R8A8: return {p[2], p[1], p[0], p[3]};
        case TexFormat::R8G8B8A8: return {p[0], p[1], p[2], p[3]};
        case TexFormat::A8B8G8R8: return {p[3], p[2], p[1], p[0]};
        case TexFormat::A8R8G8B8: return {p[1], p[2], p[3], p[0]};
        case TexFormat::B8G8R8: return {p[2], p[1], p[0], 255};
        case TexFormat::R8G8B8: return {p[0], p[1], p[2], 255};
        case TexFormat::A4R4G4B4: {
            const uint16_t v = load_u16(p);
            return {expand4((v >> 8) & 15), expand4((v >> 4) & 15), expand4(v & 15), expand4(v >> 12)};
        }
        case TexFormat::A1R5G5B5: {
            const uint16_t v = load_u16(p);
            return {expand5((v >> 10) & 31), expand5((v >> 5) & 31), expand5(v & 31),
                    static_cast<uint8_t>((v >> 15) ? 255 : 0)};
        }
        case TexFormat::R5G6B5: return from_565(load_u16(p));
        case TexFormat::P8: {
            const uint8_t* e = palette + size_t(p[0]) * 4;
            return {e[2], e[1], e[0], e[3]};
        }
        default: return {255, 0, 255, 255};
    }
}

size_t bytes_per_pixel(TexFormat format) {
    switch (format) {
        case TexFormat::B8G8R8A8:
        case TexFormat::R8G8B8A8:
        case TexFormat::A8B8G8R8:
        case TexFormat::A8R8G8B8: return 4;
        case TexFormat::B8G8R8:
        case TexFormat::R8G8B8: return 3;
        case TexFormat::A4R4G4B4:
        case TexFormat::A1R5G5B5:
        case TexFormat::R5G6B5: return 2;
        case TexFormat::P8: return 1;
        default: return 0;
    }
}

}

const char* to_string(TexFormat format) {
    static constexpr const char* kNames[] = {"B8G8R8A8", "R8G8B8A8", "A8B8G8R8", "A8R8G8B8", "B8G8R8",
                                             "R8G8B8",   "A4R4G4B4", "A1R5G5B5", "R5G6B5",   "P8",
                                             "DXT1",     "DXT2",     "DXT3",     "DXT4",     "DXT5"};
    const auto index = static_cast<uint32_t>(format);
    return index < std::size(kNames) ? kNames[index] : "unknown";
}

bool is_block_compressed(TexFormat format) {
    return format >= TexFormat::DXT1 && format <= TexFormat::DXT5;
}

size_t tex_level_size(TexFormat format, uint32_t width, uint32_t height) {
    if (is_block_compressed(format)) {
        const size_t blocks = size_t(std::max(1u, (width + 3) / 4)) * std::max(1u, (height + 3) / 4);
        return blocks * (format == TexFormat::DXT1 ? 8 : 16);
    }
    return size_t(width) * height * bytes_per_pixel(format);
}

bool read_ztex_info(std::span<const std::byte> data, ZTexInfo& info, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    BinaryReader r(data);
    const uint32_t signature = r.u32();
    r.u32();
    const uint32_t format = r.u32();
    info.width = r.u32();
    info.height = r.u32();
    info.mip_count = r.u32();
    info.ref_width = r.u32();
    info.ref_height = r.u32();
    info.average_color = r.u32();
    if (!r.ok()) return fail("truncated ZTEX header");
    if (signature != kZTexSignature) return fail("not a ZTEX texture");
    if (format > static_cast<uint32_t>(TexFormat::DXT5)) return fail("unknown pixel format " + std::to_string(format));
    if (info.width == 0 || info.height == 0 || info.width > kMaxDimension || info.height > kMaxDimension) {
        return fail("bad dimensions");
    }
    if (info.mip_count == 0 || info.mip_count > kMaxMips) return fail("bad mip count");
    info.format = static_cast<TexFormat>(format);

    size_t size = r.position() + (info.format == TexFormat::P8 ? kPaletteSize : 0);
    for (uint32_t level = 0; level < info.mip_count; ++level) {
        size += tex_level_size(info.format, level_dim(info.width, level), level_dim(info.height, level));
    }
    info.data_size = size;
    if (size > data.size()) return fail("truncated texture data");
    return true;
}

std::span<const std::byte> ztex_level_data(std::span<const std::byte> data, const ZTexInfo& info, uint32_t level) {
    if (level >= info.mip_count || info.data_size > data.size()) {
        return {};
    }
    size_t offset = kHeaderSize + (info.format == TexFormat::P8 ? kPaletteSize : 0);
    for (uint32_t smaller = info.mip_count - 1; smaller > level; --smaller) {
        offset += tex_level_size(info.format, level_dim(info.width, smaller), level_dim(info.height, smaller));
    }
    const size_t size = tex_level_size(info.format, level_dim(info.width, level), level_dim(info.height, level));
    return data.subspan(offset, size);
}

bool ztex_has_cutout(std::span<const std::byte> data) {
    ZTexInfo info;
    if (!read_ztex_info(data, info) || info.mip_count == 0) return true;
    const std::span<const std::byte> level = ztex_level_data(data, info, 0);
    if (level.empty()) return true;
    const auto* p = reinterpret_cast<const uint8_t*>(level.data());
    const size_t n = level.size();
    auto u16 = [&](size_t i) { return uint16_t(p[i] | (p[i + 1] << 8)); };
    auto dxt5_alpha = [&](size_t i) {
        const uint8_t a0 = p[i];
        const uint8_t a1 = p[i + 1];
        uint8_t palette[8] = {a0, a1};
        if (a0 > a1) {
            for (int k = 1; k < 7; ++k) palette[k + 1] = uint8_t(((7 - k) * a0 + k * a1) / 7);
        } else {
            for (int k = 1; k < 5; ++k) palette[k + 1] = uint8_t(((5 - k) * a0 + k * a1) / 5);
            palette[6] = 0;
            palette[7] = 255;
        }
        uint64_t bits = 0;
        for (int k = 0; k < 6; ++k) bits |= uint64_t(p[i + 2 + k]) << (8 * k);
        for (int t = 0; t < 16; ++t) {
            if (palette[(bits >> (3 * t)) & 7] < 128) return true;
        }
        return false;
    };
    switch (info.format) {
        case TexFormat::DXT1:
            for (size_t i = 0; i + 8 <= n; i += 8) {
                if (u16(i) > u16(i + 2)) continue;
                const uint32_t indices = uint32_t(p[i + 4]) | uint32_t(p[i + 5]) << 8 | uint32_t(p[i + 6]) << 16 | uint32_t(p[i + 7]) << 24;
                for (int t = 0; t < 16; ++t) {
                    if (((indices >> (2 * t)) & 3) == 3) return true;
                }
            }
            return false;
        case TexFormat::DXT2:
        case TexFormat::DXT3:
            for (size_t i = 0; i + 16 <= n; i += 16) {
                for (int k = 0; k < 8; ++k) {
                    if ((p[i + k] & 0x0F) < 8 || (p[i + k] >> 4) < 8) return true;
                }
            }
            return false;
        case TexFormat::DXT4:
        case TexFormat::DXT5:
            for (size_t i = 0; i + 16 <= n; i += 16) {
                if (dxt5_alpha(i)) return true;
            }
            return false;
        case TexFormat::B8G8R8A8:
        case TexFormat::R8G8B8A8:
            for (size_t i = 3; i < n; i += 4) {
                if (p[i] < 128) return true;
            }
            return false;
        case TexFormat::A8B8G8R8:
        case TexFormat::A8R8G8B8:
            for (size_t i = 0; i < n; i += 4) {
                if (p[i] < 128) return true;
            }
            return false;
        case TexFormat::A4R4G4B4:
            for (size_t i = 0; i + 2 <= n; i += 2) {
                if ((u16(i) >> 12) < 8) return true;
            }
            return false;
        case TexFormat::A1R5G5B5:
            for (size_t i = 0; i + 2 <= n; i += 2) {
                if ((u16(i) & 0x8000) == 0) return true;
            }
            return false;
        case TexFormat::B8G8R8:
        case TexFormat::R8G8B8:
        case TexFormat::R5G6B5:
            return false;
        case TexFormat::P8:
            return true;
    }
    return true;
}

bool decode_ztex(std::span<const std::byte> data, Image& out, uint32_t mip, std::string* error) {
    ZTexInfo info;
    if (!read_ztex_info(data, info, error)) return false;
    if (mip >= info.mip_count) {
        if (error) *error = "mip level out of range";
        return false;
    }

    const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
    const uint8_t* palette = info.format == TexFormat::P8 ? bytes + kHeaderSize : nullptr;

    out.width = level_dim(info.width, mip);
    out.height = level_dim(info.height, mip);
    out.rgba.assign(size_t(out.width) * out.height * 4, 0);
    const uint8_t* src = reinterpret_cast<const uint8_t*>(ztex_level_data(data, info, mip).data());

    if (is_block_compressed(info.format)) {
        decode_block_compressed(info.format, src, out.width, out.height, out.rgba.data());
    } else {
        const size_t bpp = bytes_per_pixel(info.format);
        const size_t pixel_count = size_t(out.width) * out.height;
        for (size_t i = 0; i < pixel_count; ++i) {
            const Rgba p = decode_pixel(info.format, src + i * bpp, palette);
            std::copy(p.begin(), p.end(), out.rgba.data() + i * 4);
        }
    }
    return true;
}

std::string compiled_texture_name(std::string_view source_name) {
    std::string name = to_upper_ascii(source_name);
    if (name.size() >= 6 && name.ends_with("-C.TEX")) {
        return name;
    }
    if (const auto dot = name.rfind('.'); dot != std::string::npos) {
        name.resize(dot);
    }
    return name + "-C.TEX";
}

}
