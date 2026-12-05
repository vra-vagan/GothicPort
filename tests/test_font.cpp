#include "test.h"

#include "gp/font.h"
#include "gp/texture.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

void put_text(std::vector<std::byte>& out, const std::string& text) {
    for (char c : text) out.push_back(std::byte(c));
}

void put_u32(std::vector<std::byte>& out, uint32_t value) {
    const auto* p = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), p, p + 4);
}

void put_f32(std::vector<std::byte>& out, float value) {
    const auto* p = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), p, p + 4);
}

std::vector<std::byte> make_font(uint32_t height, uint32_t count, const std::vector<uint8_t>& widths) {
    std::vector<std::byte> out;
    put_text(out, "1\nTEST_FONT.TGA\n");
    put_u32(out, height);
    put_u32(out, count);
    for (uint32_t i = 0; i < count; ++i) out.push_back(std::byte(i < widths.size() ? widths[i] : 0));
    for (uint32_t i = 0; i < count; ++i) {
        put_f32(out, float(i) / float(count));
        put_f32(out, 0.25f);
    }
    for (uint32_t i = 0; i < count; ++i) {
        put_f32(out, float(i) / float(count) + 0.01f);
        put_f32(out, 0.5f);
    }
    return out;
}

gp::Font ascii_font(uint32_t height = 10) {
    std::vector<uint8_t> widths(128, 0);
    for (int c = 'a'; c <= 'z'; ++c) widths[size_t(c)] = 10;
    for (int c = 'A'; c <= 'Z'; ++c) widths[size_t(c)] = 10;
    widths[' '] = 5;
    widths[uint8_t('.')] = 4;
    gp::Font font;
    const bool loaded = gp::load_font(make_font(height, 128, widths), font);
    return loaded ? font : gp::Font{};
}

bool near(float a, float b, float eps = 0.01f) { return std::abs(a - b) < eps; }

std::string line_text(const gp::TextLayout& layout, size_t index) {
    std::string out;
    const gp::TextLine& line = layout.lines[index];
    for (uint32_t i = 0; i < line.count; ++i) out.push_back(char(layout.glyphs[line.first + i].code));
    return out;
}

}

GP_TEST(font_parses_header_widths_and_uvs) {
    gp::Font font;
    std::string error;
    GP_REQUIRE(gp::load_font(make_font(18, 256, {}), font, &error));
    GP_CHECK(font.texture == "TEST_FONT.TGA");
    GP_CHECK(font.height == 18);
    GP_CHECK(font.glyphs.size() == 256);
    GP_CHECK(near(font.glyph(64).u0, 0.25f) && near(font.glyph(64).v0, 0.25f));
    GP_CHECK(near(font.glyph(64).u1, 0.26f) && near(font.glyph(64).v1, 0.5f));
    GP_CHECK(font.advance(200) == 0);
}

GP_TEST(font_rejects_bad_files) {
    gp::Font font;
    std::string error;
    GP_CHECK(!gp::load_font(std::span<const std::byte>{}, font, &error));
    std::vector<std::byte> wrong_version;
    put_text(wrong_version, "2\nX.TGA\n");
    put_u32(wrong_version, 18);
    put_u32(wrong_version, 256);
    GP_CHECK(!gp::load_font(wrong_version, font, &error));
    auto truncated = make_font(18, 256, {});
    truncated.resize(truncated.size() - 8);
    GP_CHECK(!gp::load_font(truncated, font, &error));
    GP_CHECK(!error.empty());
}

GP_TEST(font_measures_text) {
    const gp::Font font = ascii_font();
    GP_REQUIRE(!font.empty());
    GP_CHECK(font.text_width("abc") == 30);
    GP_CHECK(font.text_width("a b") == 25);
    GP_CHECK(font.text_width("") == 0);
}

GP_TEST(layout_places_one_line) {
    const gp::Font font = ascii_font();
    const gp::TextLayout layout = gp::layout_text(font, "abc");
    GP_REQUIRE(layout.glyphs.size() == 3);
    GP_CHECK(layout.lines.size() == 1);
    GP_CHECK(near(layout.width, 30) && near(layout.height, 10));
    GP_CHECK(near(layout.glyphs[0].x, 0) && near(layout.glyphs[1].x, 10) && near(layout.glyphs[2].x, 20));
    GP_CHECK(near(layout.glyphs[0].width, 10) && near(layout.glyphs[0].height, 10));
    GP_CHECK(layout.glyphs[2].code == 'c');
}

GP_TEST(layout_skips_spaces_and_scales) {
    const gp::Font font = ascii_font();
    gp::TextStyle style;
    style.scale = 2.0f;
    const gp::TextLayout layout = gp::layout_text(font, "a b", style);
    GP_REQUIRE(layout.glyphs.size() == 2);
    GP_CHECK(near(layout.glyphs[1].x, 30));
    GP_CHECK(near(layout.height, 20));
    GP_CHECK(near(layout.width, 50));
}

GP_TEST(font_cell_height_follows_the_glyph_rect) {
    gp::Font font = ascii_font(32);
    GP_REQUIRE(!font.empty());
    GP_CHECK(near(font.cell_height('a'), 32));
    font.texture_height = 512;
    GP_CHECK(near(font.cell_height('a'), 128));
    gp::TextStyle style;
    style.scale = 0.5f;
    const gp::TextLayout layout = gp::layout_text(font, "a", style);
    GP_REQUIRE(layout.glyphs.size() == 1);
    GP_CHECK(near(layout.glyphs[0].height, 64));
    GP_CHECK(near(layout.height, 16));
}

GP_TEST(layout_breaks_on_newline) {
    const gp::Font font = ascii_font();
    gp::TextStyle style;
    style.line_spacing = 1.5f;
    const gp::TextLayout layout = gp::layout_text(font, "ab\ncde", style);
    GP_REQUIRE(layout.lines.size() == 2);
    GP_CHECK(line_text(layout, 0) == "ab" && line_text(layout, 1) == "cde");
    GP_CHECK(near(layout.lines[0].y, 0) && near(layout.lines[1].y, 15));
    GP_CHECK(near(layout.glyphs[2].y, 15));
    GP_CHECK(near(layout.height, 25));
    GP_CHECK(near(layout.width, 30));
}

GP_TEST(layout_wraps_on_spaces) {
    const gp::Font font = ascii_font();
    gp::TextStyle style;
    style.max_width = 65;
    const gp::TextLayout layout = gp::layout_text(font, "aaa bbb ccc", style);
    GP_REQUIRE(layout.lines.size() == 2);
    GP_CHECK(line_text(layout, 0) == "aaabbb" && line_text(layout, 1) == "ccc");
    GP_CHECK(near(layout.lines[0].width, 65) && near(layout.lines[1].width, 30));
    GP_CHECK(near(layout.glyphs[6].x, 0));
}

GP_TEST(layout_breaks_long_words) {
    const gp::Font font = ascii_font();
    gp::TextStyle style;
    style.max_width = 25;
    const gp::TextLayout layout = gp::layout_text(font, "aaaaa", style);
    GP_REQUIRE(layout.lines.size() == 3);
    GP_CHECK(line_text(layout, 0) == "aa" && line_text(layout, 2) == "a");
    GP_CHECK(layout.width <= 25);
}

GP_TEST(layout_aligns_inside_the_box) {
    const gp::Font font = ascii_font();
    gp::TextStyle style;
    style.max_width = 100;
    style.align = gp::TextAlign::Center;
    const gp::TextLayout centered = gp::layout_text(font, "ab", style);
    GP_REQUIRE(centered.glyphs.size() == 2);
    GP_CHECK(near(centered.lines[0].x, 40) && near(centered.glyphs[0].x, 40));
    style.align = gp::TextAlign::Right;
    const gp::TextLayout right = gp::layout_text(font, "ab", style);
    GP_CHECK(near(right.glyphs[0].x, 80));
    style.max_width = 0;
    const gp::TextLayout tight = gp::layout_text(font, "ab\nabc", style);
    GP_CHECK(near(tight.lines[0].x, 10) && near(tight.lines[1].x, 0));
}

GP_TEST(layout_handles_empty_text) {
    const gp::Font font = ascii_font(18);
    const gp::TextLayout layout = gp::layout_text(font, "");
    GP_CHECK(layout.glyphs.empty());
    GP_CHECK(layout.lines.size() == 1);
    GP_CHECK(near(layout.height, 18) && near(layout.width, 0));
}

GP_TEST(text_encoding_round_trips) {
    GP_CHECK(gp::decode_text("Status") == "Status");
    GP_CHECK(gp::decode_text("Gr\xfc\xdf" "e") == "Grüße");
    GP_CHECK(gp::encode_text("Grüße") == "Gr\xfc\xdf" "e");
    GP_CHECK(gp::encode_text(gp::decode_text("\x91\x92\x93\x94")) == "\x91\x92\x93\x94");
    GP_CHECK(gp::decode_text("\x80") == "€");
    GP_CHECK(gp::encode_text("☠") == "?");
    GP_CHECK(gp::decode_text("\xd0\xc0", gp::TextEncoding::Windows1251) == "РА");
    GP_CHECK(gp::encode_text("РА", gp::TextEncoding::Windows1251) == "\xd0\xc0");
}

GP_TEST(game_fonts_load_with_their_textures) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);

    const char* names[] = {"FONT_OLD_10_WHITE", "FONT_OLD_20_WHITE", "FONT_DEFAULT", "FONT_10_BOOK", "FONT_20_BOOK"};
    for (const char* name : names) {
        gp::Font font;
        std::string error;
        GP_REQUIRE(gp::load_font(vfs, name, font, &error));
        GP_CHECK(font.glyphs.size() == 256);
        GP_CHECK(font.height == 18 || font.height == 32);
        GP_CHECK(font.advance('A') > 0 && font.advance(' ') > 0);
        const auto texture = vfs.read(gp::compiled_texture_name(font.texture));
        GP_REQUIRE(!texture.empty());
        gp::ZTexInfo info;
        GP_REQUIRE(gp::read_ztex_info(texture, info, &error));
        GP_CHECK(info.width >= 512 && info.height >= 256);
        GP_CHECK(font.texture_width == info.width && font.texture_height == info.height);
        const gp::FontGlyph& a = font.glyph('A');
        GP_CHECK(a.u0 >= 0 && a.u1 > a.u0 && a.v1 > a.v0 && a.u1 <= 1 && a.v1 <= 1);
        GP_CHECK(near(std::round((a.u1 - a.u0) * float(info.width)), float(font.advance('A') - 1), 0.6f));
        GP_CHECK(font.cell_height('A') >= float(font.height));
        GP_CHECK(font.cell_height('A') <= float(font.height) + 6.5f);
    }

    gp::Font font;
    GP_REQUIRE(gp::load_font(vfs, "FONT_OLD_10_WHITE.FNT", font));
    GP_CHECK(font.texture == "FONT_OLD_10_WHITE.TGA");
    GP_CHECK(font.height == 18);
    GP_CHECK(font.advance('A') == 14 && font.advance(' ') == 10 && font.advance('!') == 3);
    gp::TextStyle style;
    style.max_width = 200;
    const gp::TextLayout layout = gp::layout_text(font, "Journal of the nameless hero", style);
    GP_CHECK(layout.lines.size() == 2);
    GP_CHECK(layout.width <= 200);
    for (const gp::TextGlyph& glyph : layout.glyphs) {
        GP_CHECK(glyph.code != ' ');
        GP_CHECK(glyph.x >= 0 && glyph.x + glyph.width <= 200.5f);
    }
}
