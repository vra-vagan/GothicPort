#pragma once

#include "gp/texture.h"
#include "gp/vfs.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gp {

enum class TextEncoding : uint8_t { Windows1252, Windows1251 };

struct FontGlyph {
    float u0 = 0;
    float v0 = 0;
    float u1 = 0;
    float v1 = 0;
    uint8_t advance = 0;
};

struct Font {
    std::string texture;
    uint32_t height = 0;
    uint32_t texture_width = 0;
    uint32_t texture_height = 0;
    std::vector<FontGlyph> glyphs;

    const FontGlyph& glyph(uint8_t code) const;
    int advance(uint8_t code) const;
    float cell_height(uint8_t code) const;
    int text_width(std::string_view text) const;
    bool empty() const { return glyphs.empty() || height == 0; }
};

bool load_font(std::span<const std::byte> data, Font& font, std::string* error = nullptr);
bool load_font(const Vfs& vfs, std::string_view name, Font& font, std::string* error = nullptr);

enum class TextAlign : uint8_t { Left, Center, Right };

struct TextStyle {
    float scale = 1.0f;
    float max_width = 0;
    float line_spacing = 1.0f;
    TextAlign align = TextAlign::Left;
};

struct TextGlyph {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    float u0 = 0;
    float v0 = 0;
    float u1 = 0;
    float v1 = 0;
    uint8_t code = 0;
    uint32_t line = 0;
};

struct TextLine {
    uint32_t first = 0;
    uint32_t count = 0;
    float x = 0;
    float y = 0;
    float width = 0;
};

struct TextLayout {
    std::vector<TextGlyph> glyphs;
    std::vector<TextLine> lines;
    float width = 0;
    float height = 0;
};

TextLayout layout_text(const Font& font, std::string_view text, const TextStyle& style = {});

std::string decode_text(std::string_view text, TextEncoding encoding = TextEncoding::Windows1252);
std::string encode_text(std::string_view utf8, TextEncoding encoding = TextEncoding::Windows1252);

}
