#include "test.h"

#include "gp/texture.h"

#include <cstring>
#include <initializer_list>

namespace {

void put32(std::vector<std::byte>& out, uint32_t v) {
    const auto* p = reinterpret_cast<const std::byte*>(&v);
    out.insert(out.end(), p, p + 4);
}

void put_bytes(std::vector<std::byte>& out, std::initializer_list<uint8_t> bytes) {
    for (uint8_t b : bytes) out.push_back(std::byte{b});
}

std::vector<std::byte> ztex_header(gp::TexFormat format, uint32_t w, uint32_t h, uint32_t mips) {
    std::vector<std::byte> out;
    put_bytes(out, {'Z', 'T', 'E', 'X'});
    put32(out, 0);
    put32(out, static_cast<uint32_t>(format));
    put32(out, w);
    put32(out, h);
    put32(out, mips);
    put32(out, w);
    put32(out, h);
    put32(out, 0);
    return out;
}

void put_color_block(std::vector<std::byte>& out, uint16_t c0, uint16_t c1, uint32_t indices) {
    put_bytes(out, {uint8_t(c0), uint8_t(c0 >> 8), uint8_t(c1), uint8_t(c1 >> 8)});
    put32(out, indices);
}

const uint8_t* pixel(const gp::Image& img, uint32_t x, uint32_t y) { return &img.rgba[(y * img.width + x) * 4]; }

bool is_rgba(const uint8_t* p, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

}

GP_TEST(dxt1_solid_color) {
    auto tex = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(tex, 0xF800, 0x0000, 0);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img));
    GP_CHECK(img.width == 4 && img.height == 4);
    GP_CHECK(is_rgba(pixel(img, 0, 0), 255, 0, 0, 255));
    GP_CHECK(is_rgba(pixel(img, 3, 3), 255, 0, 0, 255));
}

GP_TEST(dxt1_interpolates_four_colors) {
    auto tex = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(tex, 0xFFFF, 0x0000, 0xAAAAAAAA);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img));
    GP_CHECK(is_rgba(pixel(img, 1, 2), 170, 170, 170, 255));
}

GP_TEST(dxt1_punchthrough_alpha) {
    auto tex = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(tex, 0x0000, 0xFFFF, 0xFFFFFFFF);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img));
    GP_CHECK(is_rgba(pixel(img, 2, 2), 0, 0, 0, 0));
}

GP_TEST(dxt3_explicit_alpha) {
    auto tex = ztex_header(gp::TexFormat::DXT3, 4, 4, 1);
    put_bytes(tex, {0x8F, 0x8F, 0x8F, 0x8F, 0x8F, 0x8F, 0x8F, 0x8F});
    put_color_block(tex, 0xFFFF, 0x0000, 0);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img));
    GP_CHECK(is_rgba(pixel(img, 0, 0), 255, 255, 255, 255));
    GP_CHECK(is_rgba(pixel(img, 1, 0), 255, 255, 255, 136));
}

GP_TEST(dxt5_interpolated_alpha) {
    auto tex = ztex_header(gp::TexFormat::DXT5, 4, 4, 1);
    put_bytes(tex, {255, 0, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24});
    put_color_block(tex, 0x07E0, 0x0000, 0);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img));
    GP_CHECK(is_rgba(pixel(img, 0, 0), 0, 255, 0, 0));
    GP_CHECK(is_rgba(pixel(img, 3, 3), 0, 255, 0, 0));
}

GP_TEST(mips_are_stored_smallest_first) {
    auto tex = ztex_header(gp::TexFormat::DXT1, 8, 8, 4);
    put_color_block(tex, 0x001F, 0, 0);
    put_color_block(tex, 0x001F, 0, 0);
    put_color_block(tex, 0x07E0, 0, 0);
    for (int i = 0; i < 4; ++i) put_color_block(tex, 0xF800, 0, 0);
    gp::Image img;
    GP_REQUIRE(gp::decode_ztex(tex, img, 0));
    GP_CHECK(img.width == 8 && is_rgba(pixel(img, 7, 7), 255, 0, 0, 255));
    GP_REQUIRE(gp::decode_ztex(tex, img, 1));
    GP_CHECK(img.width == 4 && is_rgba(pixel(img, 0, 0), 0, 255, 0, 255));
    GP_REQUIRE(gp::decode_ztex(tex, img, 3));
    GP_CHECK(img.width == 1 && is_rgba(pixel(img, 0, 0), 0, 0, 255, 255));
    GP_CHECK(!gp::decode_ztex(tex, img, 4));
}

GP_TEST(rejects_truncated_texture) {
    auto tex = ztex_header(gp::TexFormat::DXT5, 4, 4, 1);
    put_color_block(tex, 0, 0, 0);
    gp::Image img;
    std::string error;
    GP_CHECK(!gp::decode_ztex(tex, img, 0, &error));
    GP_CHECK(error.find("truncated") != std::string::npos);
}

GP_TEST(compiled_texture_names) {
    GP_CHECK(gp::compiled_texture_name("wood.tga") == "WOOD-C.TEX");
    GP_CHECK(gp::compiled_texture_name("STARTSCREEN.TGA") == "STARTSCREEN-C.TEX");
    GP_CHECK(gp::compiled_texture_name("WOOD-C.TEX") == "WOOD-C.TEX");
    GP_CHECK(gp::compiled_texture_name("NOEXT") == "NOEXT-C.TEX");
}

GP_TEST(ztex_cutout_detection) {
    auto opaque = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(opaque, 0xF800, 0x0000, 0xFFFFFFFFu);
    GP_CHECK(!gp::ztex_has_cutout(opaque));
    auto three = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(three, 0x0000, 0xF800, 0x00000002u);
    GP_CHECK(!gp::ztex_has_cutout(three));
    auto holes = ztex_header(gp::TexFormat::DXT1, 4, 4, 1);
    put_color_block(holes, 0x0000, 0xF800, 0x000000C0u);
    GP_CHECK(gp::ztex_has_cutout(holes));
    auto dxt5 = ztex_header(gp::TexFormat::DXT5, 4, 4, 1);
    put_bytes(dxt5, {255, 200, 0, 0, 0, 0, 0, 0});
    put_color_block(dxt5, 0xF800, 0x0000, 0);
    GP_CHECK(!gp::ztex_has_cutout(dxt5));
    auto dxt5_holes = ztex_header(gp::TexFormat::DXT5, 4, 4, 1);
    put_bytes(dxt5_holes, {255, 0, 1, 0, 0, 0, 0, 0});
    put_color_block(dxt5_holes, 0xF800, 0x0000, 0);
    GP_CHECK(gp::ztex_has_cutout(dxt5_holes));
    auto rgba = ztex_header(gp::TexFormat::B8G8R8A8, 1, 1, 1);
    put_bytes(rgba, {10, 20, 30, 255});
    GP_CHECK(!gp::ztex_has_cutout(rgba));
    auto clear = ztex_header(gp::TexFormat::B8G8R8A8, 1, 1, 1);
    put_bytes(clear, {10, 20, 30, 0});
    GP_CHECK(gp::ztex_has_cutout(clear));
}
