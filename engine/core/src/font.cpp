#include "gp/font.h"

#include "gp/binary_reader.h"

#include <algorithm>
#include <array>

namespace gp {

namespace {

constexpr std::array<uint16_t, 128> kCp1252 = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D,
    0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A,
    0x0153, 0x009D, 0x017E, 0x0178, 0x00A0, 0x00A1, 0x00A2, 0x00A3, 0x00A4, 0x00A5, 0x00A6, 0x00A7, 0x00A8, 0x00A9,
    0x00AA, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x00AF, 0x00B0, 0x00B1, 0x00B2, 0x00B3, 0x00B4, 0x00B5, 0x00B6, 0x00B7,
    0x00B8, 0x00B9, 0x00BA, 0x00BB, 0x00BC, 0x00BD, 0x00BE, 0x00BF, 0x00C0, 0x00C1, 0x00C2, 0x00C3, 0x00C4, 0x00C5,
    0x00C6, 0x00C7, 0x00C8, 0x00C9, 0x00CA, 0x00CB, 0x00CC, 0x00CD, 0x00CE, 0x00CF, 0x00D0, 0x00D1, 0x00D2, 0x00D3,
    0x00D4, 0x00D5, 0x00D6, 0x00D7, 0x00D8, 0x00D9, 0x00DA, 0x00DB, 0x00DC, 0x00DD, 0x00DE, 0x00DF, 0x00E0, 0x00E1,
    0x00E2, 0x00E3, 0x00E4, 0x00E5, 0x00E6, 0x00E7, 0x00E8, 0x00E9, 0x00EA, 0x00EB, 0x00EC, 0x00ED, 0x00EE, 0x00EF,
    0x00F0, 0x00F1, 0x00F2, 0x00F3, 0x00F4, 0x00F5, 0x00F6, 0x00F7, 0x00F8, 0x00F9, 0x00FA, 0x00FB, 0x00FC, 0x00FD,
    0x00FE, 0x00FF,
};

constexpr std::array<uint16_t, 128> kCp1251 = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C,
    0x040B, 0x040F, 0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A,
    0x045A, 0x045C, 0x045B, 0x045F, 0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9,
    0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407, 0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7,
    0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457, 0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415,
    0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F, 0x0420, 0x0421, 0x0422, 0x0423,
    0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F, 0x0430, 0x0431,
    0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D,
    0x044E, 0x044F,
};

const std::array<uint16_t, 128>& code_page(TextEncoding encoding) {
    return encoding == TextEncoding::Windows1251 ? kCp1251 : kCp1252;
}

void append_utf8(std::string& out, uint32_t code) {
    if (code < 0x80) {
        out.push_back(char(code));
    } else if (code < 0x800) {
        out.push_back(char(0xC0 | (code >> 6)));
        out.push_back(char(0x80 | (code & 0x3F)));
    } else {
        out.push_back(char(0xE0 | (code >> 12)));
        out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(char(0x80 | (code & 0x3F)));
    }
}

uint32_t next_utf8(std::string_view text, size_t& at) {
    const uint8_t lead = uint8_t(text[at]);
    size_t extra = 0;
    uint32_t code = lead;
    if (lead >= 0xF0) {
        extra = 3;
        code = lead & 0x07u;
    } else if (lead >= 0xE0) {
        extra = 2;
        code = lead & 0x0Fu;
    } else if (lead >= 0xC0) {
        extra = 1;
        code = lead & 0x1Fu;
    } else if (lead >= 0x80) {
        ++at;
        return 0xFFFD;
    }
    if (at + extra >= text.size()) {
        at = text.size();
        return 0xFFFD;
    }
    for (size_t i = 1; i <= extra; ++i) {
        code = (code << 6) | (uint8_t(text[at + i]) & 0x3Fu);
    }
    at += extra + 1;
    return code;
}

const FontGlyph kMissingGlyph{};

}

const FontGlyph& Font::glyph(uint8_t code) const {
    return code < glyphs.size() ? glyphs[code] : kMissingGlyph;
}

int Font::advance(uint8_t code) const { return glyph(code).advance; }

float Font::cell_height(uint8_t code) const {
    const FontGlyph& item = glyph(code);
    if (texture_height == 0 || item.v1 <= item.v0) return float(height);
    return (item.v1 - item.v0) * float(texture_height);
}

int Font::text_width(std::string_view text) const {
    int width = 0;
    for (char c : text) {
        width += advance(uint8_t(c));
    }
    return width;
}

bool load_font(std::span<const std::byte> data, Font& font, std::string* error) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    const auto* chars = reinterpret_cast<const char*>(data.data());
    const std::string_view text(chars, data.size());
    const size_t version_end = text.find('\n');
    if (version_end == std::string_view::npos) return fail("no version line");
    if (text.substr(0, version_end) != "1") return fail("unsupported font version");
    const size_t name_end = text.find('\n', version_end + 1);
    if (name_end == std::string_view::npos) return fail("no texture line");

    BinaryReader reader(data);
    reader.seek(name_end + 1);
    const uint32_t height = reader.u32();
    const uint32_t count = reader.u32();
    if (!reader.ok()) return fail("truncated header");
    if (count == 0 || count > 256) return fail("bad glyph count");
    if (reader.remaining() < size_t(count) * 17) return fail("truncated glyph table");

    font.texture = to_upper_ascii(text.substr(version_end + 1, name_end - version_end - 1));
    font.height = height;
    font.glyphs.assign(count, FontGlyph{});
    for (uint32_t i = 0; i < count; ++i) {
        font.glyphs[i].advance = reader.u8();
    }
    for (uint32_t i = 0; i < count; ++i) {
        font.glyphs[i].u0 = reader.f32();
        font.glyphs[i].v0 = reader.f32();
    }
    for (uint32_t i = 0; i < count; ++i) {
        font.glyphs[i].u1 = reader.f32();
        font.glyphs[i].v1 = reader.f32();
    }
    return reader.ok() ? true : fail("truncated glyph table");
}

bool load_font(const Vfs& vfs, std::string_view name, Font& font, std::string* error) {
    std::string file = to_upper_ascii(name);
    if (file.size() < 4 || file.compare(file.size() - 4, 4, ".FNT") != 0) file += ".FNT";
    const auto data = vfs.read(file);
    if (data.empty()) {
        if (error) *error = file + " not found";
        return false;
    }
    if (!load_font(data, font, error)) return false;
    ZTexInfo info;
    if (read_ztex_info(vfs.read(compiled_texture_name(font.texture)), info)) {
        font.texture_width = info.width;
        font.texture_height = info.height;
    }
    return true;
}

TextLayout layout_text(const Font& font, std::string_view text, const TextStyle& style) {
    TextLayout out;
    if (font.empty()) return out;

    const float scale = style.scale;
    const float glyph_height = float(font.height) * scale;
    const float step = glyph_height * style.line_spacing;
    const float limit = style.max_width;

    size_t line_first = 0;
    size_t word_byte = 0;
    size_t word_glyph = 0;
    float word_x = 0;
    float x = 0;
    float trim = -1;

    const auto end_line = [&](size_t end, float line_width) {
        TextLine line;
        line.first = uint32_t(line_first);
        line.count = uint32_t(end - line_first);
        line.y = float(out.lines.size()) * step;
        line.width = line_width;
        out.lines.push_back(line);
        line_first = end;
        trim = -1;
    };

    size_t i = 0;
    while (i < text.size()) {
        const uint8_t code = uint8_t(text[i]);
        if (code == '\r') {
            ++i;
            continue;
        }
        if (code == '\n') {
            end_line(out.glyphs.size(), trim >= 0 ? trim : x);
            ++i;
            x = 0;
            word_byte = i;
            word_glyph = out.glyphs.size();
            word_x = 0;
            continue;
        }
        const FontGlyph& glyph = font.glyph(code);
        const float advance = float(glyph.advance) * scale;
        if (code != ' ' && limit > 0 && x + advance > limit && out.glyphs.size() > line_first) {
            if (word_glyph > line_first) {
                out.glyphs.resize(word_glyph);
                end_line(word_glyph, word_x);
                i = word_byte;
            } else {
                end_line(out.glyphs.size(), x);
                word_byte = i;
                word_glyph = out.glyphs.size();
            }
            x = 0;
            word_x = 0;
            continue;
        }
        if (code != ' ') {
            TextGlyph item;
            item.x = x;
            item.y = float(out.lines.size()) * step;
            item.width = advance;
            item.height = font.cell_height(code) * scale;
            item.u0 = glyph.u0;
            item.v0 = glyph.v0;
            item.u1 = glyph.u1;
            item.v1 = glyph.v1;
            item.code = code;
            item.line = uint32_t(out.lines.size());
            out.glyphs.push_back(item);
            trim = -1;
        } else if (trim < 0) {
            trim = x;
        }
        x += advance;
        ++i;
        if (code == ' ') {
            word_byte = i;
            word_glyph = out.glyphs.size();
            word_x = trim >= 0 ? trim : x;
        }
    }
    end_line(out.glyphs.size(), trim >= 0 ? trim : x);

    for (const TextLine& line : out.lines) {
        out.width = std::max(out.width, line.width);
    }
    out.height = float(out.lines.size() - 1) * step + glyph_height;
    const float box = limit > 0 ? limit : out.width;
    for (TextLine& line : out.lines) {
        line.x = style.align == TextAlign::Center  ? (box - line.width) * 0.5f
                 : style.align == TextAlign::Right ? box - line.width
                                                   : 0.0f;
        for (uint32_t g = 0; g < line.count; ++g) {
            out.glyphs[line.first + g].x += line.x;
        }
    }
    return out;
}

std::string decode_text(std::string_view text, TextEncoding encoding) {
    const auto& page = code_page(encoding);
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        const uint8_t byte = uint8_t(c);
        if (byte < 0x80) {
            out.push_back(char(byte));
        } else {
            append_utf8(out, page[byte - 0x80]);
        }
    }
    return out;
}

std::string encode_text(std::string_view utf8, TextEncoding encoding) {
    const auto& page = code_page(encoding);
    std::string out;
    out.reserve(utf8.size());
    size_t at = 0;
    while (at < utf8.size()) {
        const uint32_t code = next_utf8(utf8, at);
        if (code < 0x80) {
            out.push_back(char(code));
            continue;
        }
        const auto found = std::find(page.begin(), page.end(), uint16_t(code));
        out.push_back(found != page.end() && code <= 0xFFFF ? char(0x80 + (found - page.begin())) : '?');
    }
    return out;
}

}
