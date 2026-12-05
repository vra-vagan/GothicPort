#include "gp/lens_flare.h"

#include "gp/archive.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;

std::string as_string(std::span<const std::byte> v) { return std::string(reinterpret_cast<const char*>(v.data()), v.size()); }

float as_float(std::span<const std::byte> v) {
    float f = 0;
    if (v.size() >= 4) std::memcpy(&f, v.data(), 4);
    return f;
}

uint32_t as_uint(std::span<const std::byte> v) {
    uint32_t u = 0;
    if (v.size() >= 4) std::memcpy(&u, v.data(), 4);
    return u;
}

void finish_flare(LensFlareDef& flare) {
    if (flare.type == LensFlareType::Glow) {
        flare.size *= 100.0f;
    } else if (flare.size != 0) {
        flare.size = 250.0f / flare.size;
    }
}

void finish_fx(LensFlareFxDef& fx) {
    bool glow = false;
    bool other = false;
    for (const LensFlareDef& flare : fx.flares) {
        if (flare.type == LensFlareType::Glow) {
            glow = true;
        } else {
            other = true;
        }
    }
    fx.visibility = !other ? LensFlareVisibility::GlowOnly : (glow ? LensFlareVisibility::Mixed : LensFlareVisibility::Always);
}

}

bool parse_lens_flares(std::span<const std::byte> data, std::vector<LensFlareFxDef>& fx, std::string* error) {
    auto archive = ArchiveReader::open(data, error);
    if (!archive) return false;
    ArchiveObject list;
    if (!archive->read_object_begin(list)) {
        if (error) *error = "lens flare archive is empty";
        return false;
    }
    ArchiveEntry entry;
    int depth = 0;
    while (archive->read_entry(entry)) {
        switch (entry.kind) {
            case ArchiveEntry::Kind::ObjectBegin:
                ++depth;
                if (depth == 1) {
                    fx.emplace_back();
                } else if (depth == 2 && !fx.empty()) {
                    fx.back().flares.emplace_back();
                }
                break;
            case ArchiveEntry::Kind::ObjectEnd:
                if (depth == 0) return true;
                if (depth == 2 && !fx.empty() && !fx.back().flares.empty()) finish_flare(fx.back().flares.back());
                if (depth == 1 && !fx.empty()) finish_fx(fx.back());
                --depth;
                break;
            case ArchiveEntry::Kind::Value:
                if (fx.empty()) break;
                if (depth == 1 && entry.key == "name") {
                    fx.back().name = to_upper_ascii(as_string(entry.value));
                } else if (depth == 2 && !fx.back().flares.empty()) {
                    LensFlareDef& flare = fx.back().flares.back();
                    if (entry.key == "texName") flare.texture = to_upper_ascii(as_string(entry.value));
                    if (entry.key == "type") flare.type = static_cast<LensFlareType>(std::min<uint32_t>(as_uint(entry.value), 2));
                    if (entry.key == "size") flare.size = as_float(entry.value);
                    if (entry.key == "alpha") flare.alpha = as_float(entry.value);
                    if (entry.key == "rangeMin") flare.range_min = as_float(entry.value);
                    if (entry.key == "rangeMax") flare.range_max = as_float(entry.value);
                    if (entry.key == "posScale") flare.pos_scale = as_float(entry.value);
                }
                break;
        }
    }
    return depth == 0;
}

bool read_lens_flares(const std::string& game_dir, std::vector<LensFlareFxDef>& fx, std::string* error) {
    std::string dir = game_dir;
    for (const char* part : {"_work", "Data", "Presets"}) {
        const auto child = find_child_ci(dir, part);
        if (!child) {
            if (error) *error = "no _work/Data/Presets folder";
            return false;
        }
        dir = *child;
    }
    const auto path = find_child_ci(dir, "Lensflare.zen");
    if (!path) {
        if (error) *error = "no Lensflare.zen";
        return false;
    }
    std::ifstream in(*path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return parse_lens_flares(std::as_bytes(std::span(bytes)), fx, error);
}

float sun_flare_alpha(float facing, float sun_alpha, float rain_weight) {
    if (sun_alpha * 255.0f <= 50.0f) return 0;
    return std::clamp(250.0f * (facing - 0.6f), 0.0f, 255.0f) * (1.0f - std::clamp(rain_weight, 0.0f, 1.0f));
}

float lens_flare_alpha(const LensFlareDef& flare, float depth) {
    if (depth < flare.range_min || depth >= flare.range_max || flare.range_max <= flare.range_min) return 0;
    const float t = (depth - flare.range_min) / (flare.range_max - flare.range_min);
    return std::min(2.0f * std::sin(t * kPi) * flare.alpha, 255.0f);
}

bool has_flare_rings(const LensFlareFxDef& fx) {
    for (const LensFlareDef& flare : fx.flares) {
        if (flare.pos_scale >= 0.25f) return true;
    }
    return false;
}

LensFlareFxDef sun_flare_with_rings(const LensFlareFxDef& fx) {
    LensFlareFxDef out = fx;
    if (has_flare_rings(fx)) return out;
    struct Ring {
        const char* texture;
        float size;
        float pos_scale;
        Vec3 color;
    };
    constexpr Vec3 kWhite{255, 255, 255};
    constexpr Vec3 kYellow{82, 81, 33};
    constexpr Vec3 kBlue{16, 16, 99};
    const Ring rings[] = {
        {kLensFlareDiscTexture, 0.7f, 0.3f, kYellow}, {kLensFlareDiscTexture, 0.5f, 0.5f, kBlue},
        {"SUN_03.TGA", 0.7f, 0.9f, kWhite},           {"SUN_05.TGA", 1.3f, 1.1f, kWhite},
        {"SUN_03.TGA", 0.5f, 1.3f, kWhite},           {kLensFlareDiscTexture, 0.3f, 1.8f, kBlue},
        {"SUN_04.TGA", 2.0f, 2.1f, kWhite},
    };
    for (const Ring& ring : rings) {
        LensFlareDef flare;
        flare.texture = ring.texture;
        flare.type = LensFlareType::Flare;
        flare.size = 250.0f / ring.size;
        flare.alpha = 60;
        flare.pos_scale = ring.pos_scale;
        flare.color = ring.color;
        out.flares.push_back(flare);
    }
    finish_fx(out);
    return out;
}

Image lens_flare_disc(uint32_t size) {
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.resize(size_t(size) * size * 4);
    const float half = 0.5f * float(size);
    const float edge = 2.0f / half;
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float dx = (float(x) + 0.5f - half) / half;
            const float dy = (float(y) + 0.5f - half) / half;
            const float r = std::sqrt(dx * dx + dy * dy);
            const float rim = std::clamp((r - 0.55f) / 0.4f, 0.0f, 1.0f);
            const float body = 0.42f + 0.58f * rim * rim * rim;
            const float cut = std::clamp((1.0f - r) / edge, 0.0f, 1.0f);
            const uint8_t v = static_cast<uint8_t>(std::lround(255.0f * body * cut));
            uint8_t* px = &image.rgba[(size_t(y) * size + x) * 4];
            px[0] = v;
            px[1] = v;
            px[2] = v;
            px[3] = 255;
        }
    }
    return image;
}

}
