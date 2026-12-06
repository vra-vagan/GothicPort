#include "gp/graphics.h"

#include "gp/lens_flare.h"
#include "gp/sky_pfx.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cmath>
#include <vector>

namespace gp {

GraphicsSettings effective_graphics(const GraphicsSettings& settings) {
    if (!settings.enhanced) {
        GraphicsSettings classic;
        classic.enhanced = false;
        classic.view_distance = 1.0f;
        classic.smooth_lighting = false;
        classic.anisotropic = false;
        classic.smooth_light_animation = false;
        classic.smooth_texture_animation = false;
        classic.smooth_sky = false;
        classic.ground_blend = false;
        classic.round_objects = false;
        classic.interior_light = false;
        classic.bicubic_lightmaps = false;
        classic.ssao = false;
        classic.shadows = false;
        classic.heat_distortion = false;
        classic.replace_baked_shadows = false;
        classic.fire_shadows = false;
        classic.wind_sway = false;
        classic.ground_mist = false;
        classic.character_smoothing = false;
        classic.distance_blur = false;
        classic.foliage_translucency = false;
        classic.enhanced_sky = false;
        classic.cloud_lighting = false;
        classic.wet_surfaces = false;
        classic.lightning = false;
        classic.detail_texture = false;
        classic.triplanar = false;
        classic.normal_maps = false;
        classic.sun_model = false;
        classic.occlusion_culling = false;
        classic.msaa = false;
        classic.upscale = false;
        classic.lens_flare_rings = false;
        classic.shooting_star_trails = false;
        classic.soft_particles = false;
        classic.deferred_lighting = false;
        classic.toned_sky = false;
        classic.toned_fog = false;
        classic.hdr = false;
        classic.bloom = 0.0f;
        classic.atmosphere = false;
        classic.light_shafts = false;
        classic.light_halos = false;
        classic.color_grading = false;
        classic.water = false;
        classic.water_reflections = false;
        classic.water_ripples = false;
        classic.terrain_smoothing = false;
        return classic;
    }
    GraphicsSettings out = settings;
    out.view_distance = std::clamp(settings.view_distance, 1.0f, 4.0f);
    out.render_scale = std::clamp(settings.render_scale, 0.5f, 1.0f);
    out.bloom = out.hdr ? std::clamp(settings.bloom, 0.0f, 2.0f) : 0.0f;
    return out;
}

ColorGrade color_grade(const SkyState& sky, float rain_weight) {
    const float clear = 1.0f - std::clamp(rain_weight, 0.0f, 1.0f);
    const float e = sky.sun_direction.y;
    const float golden = std::clamp(sky.sun_alpha, 0.0f, 1.0f) * clear * std::clamp(1.0f - std::abs(e - 0.12f) / 0.18f, 0.0f, 1.0f);
    ColorGrade grade;
    grade.saturation = 1.08f - 0.05f * (1.0f - clear);
    grade.contrast = 0.10f;
    grade.warmth = 0.035f * golden;
    grade.vignette = 0.15f;
    return grade;
}

const std::vector<GraphicsItem>& graphics_items() {
    using G = GraphicsSettings;
    static const std::vector<GraphicsItem> items = {
        {"msaa", "Anti-aliasing", &G::msaa, false},
        {"upscale", "Upscaling", &G::upscale, false},
        {"aniso", "Anisotropic filtering", &G::anisotropic, false},
        {"hdr", "HDR", &G::hdr, false},
        {"bloom", "Bloom", nullptr, false},
        {"grading", "Colour grading", &G::color_grading, false},
        {"blur", "Distance blur", &G::distance_blur, false},
        {"ssao", "Ambient occlusion", &G::ssao, false},
        {"deferred", "Deferred lighting", &G::deferred_lighting, false},
        {"smooth", "Smooth lighting", &G::smooth_lighting, false},
        {"interior", "Interior light", &G::interior_light, false},
        {"bicubic", "Smooth lightmaps", &G::bicubic_lightmaps, false},
        {"flicker", "Smooth light flicker", &G::smooth_light_animation, false},
        {"sunlight", "Sunlight", &G::sun_model, false},
        {"shadows", "Shadows", &G::shadows, false},
        {"fire", "Fire shadows", &G::fire_shadows, false},
        {"baked", "Dynamic outdoor shadows", &G::replace_baked_shadows, false},
        {"halos", "Light halos", &G::light_halos, false},
        {"shafts", "Light shafts", &G::light_shafts, false},
        {"atmosphere", "Atmosphere", &G::atmosphere, false},
        {"sky", "Enhanced sky", &G::enhanced_sky, false},
        {"clouds", "Cloud lighting", &G::cloud_lighting, false},
        {"daynight", "Smooth day and night", &G::smooth_sky, false},
        {"tonedsky", "Remastered sky", &G::toned_sky, true},
        {"tonedfog", "Remastered fog", &G::toned_fog, true},
        {"mist", "Ground mist", &G::ground_mist, false},
        {"trails", "Shooting star trails", &G::shooting_star_trails, false},
        {"rings", "Lens flare", &G::lens_flare_rings, false},
        {"water", "Enhanced water", &G::water, false},
        {"ripples", "Water ripples", &G::water_ripples, false},
        {"wet", "Wet surfaces", &G::wet_surfaces, false},
        {"lightning", "Lightning", &G::lightning, false},
        {"heat", "Heat distortion", &G::heat_distortion, false},
        {"soft", "Soft particles", &G::soft_particles, false},
        {"terrain", "Terrain smoothing", &G::terrain_smoothing, false},
        {"blend", "Ground blending", &G::ground_blend, false},
        {"round", "Rounded objects", &G::round_objects, false},
        {"characters", "Character smoothing", &G::character_smoothing, false},
        {"relief", "Relief textures", &G::normal_maps, false},
        {"detail", "Detail textures", &G::detail_texture, false},
        {"triplanar", "Texture mapping", &G::triplanar, false},
        {"frames", "Smooth texture animation", &G::smooth_texture_animation, false},
        {"sway", "Wind sway", &G::wind_sway, false},
        {"leaves", "Foliage translucency", &G::foliage_translucency, false},
        {"occlusion", "Occlusion culling", &G::occlusion_culling, false},
    };
    return items;
}

bool graphics_item_on(const GraphicsSettings& settings, const GraphicsItem& item) {
    return item.flag ? settings.*item.flag : settings.bloom > 0.0f;
}

void set_graphics_item(GraphicsSettings& settings, const GraphicsItem& item, bool on) {
    if (item.flag) {
        settings.*item.flag = on;
    } else {
        settings.bloom = on ? 1.0f : 0.0f;
    }
}

void turn_graphics_items_off(GraphicsSettings& settings, std::string_view list) {
    size_t start = 0;
    while (start <= list.size()) {
        size_t end = list.find(',', start);
        if (end == std::string_view::npos) end = list.size();
        std::string_view token = list.substr(start, end - start);
        while (!token.empty() && token.front() == ' ') token.remove_prefix(1);
        while (!token.empty() && token.back() == ' ') token.remove_suffix(1);
        for (const GraphicsItem& item : graphics_items()) {
            if (token == item.key) set_graphics_item(settings, item, false);
        }
        if (token == "reflections") settings.water_reflections = false;
        start = end + 1;
    }
}

GraphicsSettings graphics_from_environment(bool enhanced, bool native_resolution, std::string_view off, float view_distance) {
    GraphicsSettings graphics;
    graphics.enhanced = enhanced;
    if (native_resolution) graphics.upscale = false;
    if (view_distance > 0.0f) graphics.view_distance = view_distance;
    turn_graphics_items_off(graphics, off);
    if (const char* value = std::getenv("GP_ENHANCED")) graphics.enhanced = std::strcmp(value, "0") != 0;
    if (std::getenv("GP_CLASSIC")) graphics.enhanced = false;
    if (const char* distance = std::getenv("GP_VIEW_DISTANCE")) graphics.view_distance = std::strtof(distance, nullptr);
    if (const char* scale = std::getenv("GP_UPSCALE")) {
        graphics.render_scale = std::strtof(scale, nullptr);
        graphics.upscale = true;
    }
    if (const char* list = std::getenv("GP_ENHANCED_OFF")) turn_graphics_items_off(graphics, list);
    return effective_graphics(graphics);
}

bool same_graphics(const GraphicsSettings& a, const GraphicsSettings& b) {
    if (a.enhanced != b.enhanced || a.view_distance != b.view_distance || a.render_scale != b.render_scale) return false;
    if (a.water_reflections != b.water_reflections) return false;
    for (const GraphicsItem& item : graphics_items()) {
        if (graphics_item_on(a, item) != graphics_item_on(b, item)) return false;
    }
    return true;
}

AtmosphereGlow atmosphere_glow(const SkyState& sky, float rain_weight) {
    auto smooth = [](float a, float b, float x) {
        const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const float clear = 1.0f - std::clamp(rain_weight, 0.0f, 1.0f);
    const float elevation = sky.sun_direction.y;
    const float high = smooth(0.0f, 0.45f, elevation);
    const Vec3 low_color{1.0f, 0.5f, 0.2f};
    const Vec3 high_color{1.0f, 0.92f, 0.78f};
    const float sun = kSunGlow * std::clamp(sky.sun_alpha, 0.0f, 1.0f) * clear * smooth(-0.05f, 0.1f, elevation);
    const float moon = kMoonGlow * std::clamp(sky.moon_alpha, 0.0f, 1.0f) * clear * smooth(-0.05f, 0.1f, sky.moon_direction.y);
    AtmosphereGlow glow;
    glow.sun = Vec3{(low_color.x + (high_color.x - low_color.x) * high) * sun,
                    (low_color.y + (high_color.y - low_color.y) * high) * sun,
                    (low_color.z + (high_color.z - low_color.z) * high) * sun};
    glow.moon = Vec3{0.55f * moon, 0.65f * moon, 0.85f * moon};
    return glow;
}

Image glow_texture(uint32_t size) {
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.resize(size_t(size) * size * 4);
    const float half = 0.5f * float(size);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float dx = (float(x) + 0.5f - half) / half;
            const float dy = (float(y) + 0.5f - half) / half;
            const float r2 = dx * dx + dy * dy;
            const float edge = std::clamp((1.0f - std::sqrt(r2)) / 0.3f, 0.0f, 1.0f);
            const uint8_t v = static_cast<uint8_t>(std::lround(255.0f * std::exp(-5.0f * r2) * edge * edge * (3.0f - 2.0f * edge)));
            uint8_t* px = &image.rgba[(size_t(y) * size + x) * 4];
            px[0] = v;
            px[1] = v;
            px[2] = v;
            px[3] = 255;
        }
    }
    return image;
}

Image water_normal_texture(uint32_t size) {
    struct Wave {
        int kx;
        int ky;
        float amplitude;
        float phase;
    };
    std::vector<Wave> waves;
    uint32_t seed = 0x9E3779B9u;
    auto next = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24);
    };
    while (waves.size() < 28) {
        const float angle = next() * 6.2831853f;
        const float wanted = 2.0f + next() * 10.0f;
        const int kx = int(std::lround(wanted * std::cos(angle)));
        const int ky = int(std::lround(wanted * std::sin(angle)));
        const float k = std::sqrt(float(kx * kx + ky * ky));
        if (k < 1.5f) continue;
        bool duplicate = false;
        for (const Wave& w : waves) duplicate = duplicate || (w.kx == kx && w.ky == ky) || (w.kx == -kx && w.ky == -ky);
        if (duplicate) continue;
        waves.push_back(Wave{kx, ky, 0.75f * std::pow(k, -1.3f), next() * 6.2831853f});
    }
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.resize(size_t(size) * size * 4);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = float(x) / float(size);
            const float v = float(y) / float(size);
            float du = 0;
            float dv = 0;
            for (const Wave& w : waves) {
                const float c = std::cos(6.2831853f * (float(w.kx) * u + float(w.ky) * v) + w.phase) * w.amplitude;
                du += c * float(w.kx);
                dv += c * float(w.ky);
            }
            const float nx = -du * 0.12f;
            const float nz = -dv * 0.12f;
            const float length = std::sqrt(nx * nx + 1.0f + nz * nz);
            auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
            uint8_t* px = &image.rgba[(size_t(y) * size + x) * 4];
            px[0] = byte(nx / length * 0.5f + 0.5f);
            px[1] = byte(nz / length * 0.5f + 0.5f);
            px[2] = byte(1.0f / length);
            px[3] = 255;
        }
    }
    return image;
}

Image water_ripple_texture(uint32_t size) {
    struct Wave {
        int kx;
        int ky;
        float amplitude;
        float phase;
    };
    std::vector<Wave> waves;
    uint32_t seed = 0x2545F491u;
    auto next = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / float(1u << 24);
    };
    while (waves.size() < 96) {
        const float angle = next() * 6.2831853f;
        const float wanted = 6.0f * std::pow(15.0f, next());
        const int kx = int(std::lround(wanted * std::cos(angle)));
        const int ky = int(std::lround(wanted * std::sin(angle)));
        const float k = std::sqrt(float(kx * kx + ky * ky));
        if (k < 5.0f) continue;
        bool duplicate = false;
        for (const Wave& w : waves) duplicate = duplicate || (w.kx == kx && w.ky == ky) || (w.kx == -kx && w.ky == -ky);
        if (duplicate) continue;
        waves.push_back(Wave{kx, ky, std::pow(k, -1.6f) * (0.6f + 0.8f * next()), next() * 6.2831853f});
    }
    const size_t count = size_t(size) * size;
    std::vector<float> du(count);
    std::vector<float> dv(count);
    std::vector<float> cu(size);
    std::vector<float> su(size);
    double sum = 0;
    for (const Wave& w : waves) {
        for (uint32_t x = 0; x < size; ++x) {
            const float a = 6.2831853f * float(w.kx) * float(x) / float(size) + w.phase;
            cu[x] = std::cos(a);
            su[x] = std::sin(a);
        }
        for (uint32_t y = 0; y < size; ++y) {
            const float b = 6.2831853f * float(w.ky) * float(y) / float(size);
            const float cb = std::cos(b);
            const float sb = std::sin(b);
            for (uint32_t x = 0; x < size; ++x) {
                const float c = (cu[x] * cb - su[x] * sb) * w.amplitude;
                du[size_t(y) * size + x] += c * float(w.kx);
                dv[size_t(y) * size + x] += c * float(w.ky);
            }
        }
    }
    for (size_t i = 0; i < count; ++i) sum += double(du[i]) * du[i] + double(dv[i]) * dv[i];
    const float scale = sum > 0 ? kWaterRippleSlope / float(std::sqrt(sum / double(count))) : 0.0f;
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.resize(count * 4);
    auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    for (size_t i = 0; i < count; ++i) {
        const float nx = -du[i] * scale;
        const float nz = -dv[i] * scale;
        const float length = std::sqrt(nx * nx + 1.0f + nz * nz);
        uint8_t* px = &image.rgba[i * 4];
        px[0] = byte(nx / length * 0.5f + 0.5f);
        px[1] = byte(nz / length * 0.5f + 0.5f);
        px[2] = byte(1.0f / length * 0.5f + 0.5f);
        px[3] = 255;
    }
    return image;
}

namespace {

struct Cells {
    int count = 8;
    std::vector<Vec2> points;

    Cells(int n, uint32_t seed) : count(n) {
        points.resize(size_t(n) * n);
        for (Vec2& p : points) {
            seed = seed * 1664525u + 1013904223u;
            const float x = float(seed >> 8) / float(1u << 24);
            seed = seed * 1664525u + 1013904223u;
            const float y = float(seed >> 8) / float(1u << 24);
            p = Vec2{x, y};
        }
    }

    void distances(float u, float v, float& f1, float& f2) const {
        const float x = u * float(count);
        const float y = v * float(count);
        const int cx = int(std::floor(x));
        const int cy = int(std::floor(y));
        f1 = 10.0f;
        f2 = 10.0f;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int gx = cx + dx;
                const int gy = cy + dy;
                const int wx = ((gx % count) + count) % count;
                const int wy = ((gy % count) + count) % count;
                const Vec2& p = points[size_t(wy) * count + wx];
                const float px = float(gx) + p.x - x;
                const float py = float(gy) + p.y - y;
                const float d = std::sqrt(px * px + py * py);
                if (d < f1) {
                    f2 = f1;
                    f1 = d;
                } else if (d < f2) {
                    f2 = d;
                }
            }
        }
    }
};

}

Image water_detail_texture(uint32_t size) {
    const Cells caustic(7, 0x1234567u);
    const Cells foam[3] = {Cells(5, 0x2345678u), Cells(10, 0x3456789u), Cells(20, 0x456789Au)};
    const Cells bubbles(24, 0x56789ABu);
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.resize(size_t(size) * size * 4);
    auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = (float(x) + 0.5f) / float(size);
            const float v = (float(y) + 0.5f) / float(size);
            float f1 = 0;
            float f2 = 0;
            caustic.distances(u, v, f1, f2);
            const float edge = std::clamp(1.0f - (f2 - f1) * 4.0f, 0.0f, 1.0f);
            const float c = edge * edge * edge * edge;
            float fbm = 0;
            const float weights[3] = {0.5f, 0.3f, 0.2f};
            for (int o = 0; o < 3; ++o) {
                foam[o].distances(u, v, f1, f2);
                const float cell = 1.0f - std::clamp(f1, 0.0f, 1.0f);
                fbm += cell * cell * weights[o];
            }
            bubbles.distances(u, v, f1, f2);
            const float bubble = std::clamp((0.35f - f1) / 0.35f, 0.0f, 1.0f);
            uint8_t* px = &image.rgba[(size_t(y) * size + x) * 4];
            px[0] = byte(c);
            px[1] = byte(fbm * 1.4f);
            px[2] = byte(std::sqrt(bubble));
            px[3] = 255;
        }
    }
    return image;
}

namespace {

constexpr float kPi = 3.14159265f;

float lattice(int x, int y, uint32_t seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return float(h & 0xFFFFFFu) / float(0xFFFFFF);
}

float wrapped_noise(float x, float y, int period, uint32_t seed) {
    const int x0 = int(std::floor(x));
    const int y0 = int(std::floor(y));
    const float fx = x - float(x0);
    const float fy = y - float(y0);
    const float sx = fx * fx * (3.0f - 2.0f * fx);
    const float sy = fy * fy * (3.0f - 2.0f * fy);
    auto at = [&](int ix, int iy) {
        return lattice(((ix % period) + period) % period, ((iy % period) + period) % period, seed);
    };
    const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * sx;
    const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * sx;
    return a + (b - a) * sy;
}

float wrapped_fbm(float u, float v, int base, uint32_t seed) {
    float sum = 0;
    float amplitude = 0.5f;
    float total = 0;
    int period = base;
    for (int octave = 0; octave < 5; ++octave) {
        sum += amplitude * wrapped_noise(u * float(period), v * float(period), period, seed + uint32_t(octave) * 101u);
        total += amplitude;
        amplitude *= 0.5f;
        period *= 2;
    }
    return sum / total;
}

}

Image milky_way_texture(uint32_t width, uint32_t height) {
    Image image;
    image.width = width;
    image.height = height;
    image.rgba.assign(size_t(width) * height * 4, 0);
    std::vector<float> value(size_t(width) * height);
    std::vector<Vec3> tint(size_t(width) * height);
    float peak = 0;
    for (uint32_t y = 0; y < height; ++y) {
        const float lat = (0.5f - (float(y) + 0.5f) / float(height)) * kPi;
        for (uint32_t x = 0; x < width; ++x) {
            const float u = (float(x) + 0.5f) / float(width);
            const float lon = (u - 0.5f) * 2.0f * kPi;
            const float v = lat / kPi + 0.5f;
            const float spread = 0.17f + 0.06f * std::cos(lon);
            const float band = std::exp(-(lat * lat) / (spread * spread));
            const float bulge = 0.3f * std::exp(-(lon * lon) / 0.35f - (lat * lat) / 0.04f);
            const float clouds = wrapped_fbm(u, v * 0.5f, 6, 11u);
            const float ridge = 1.0f - std::abs(2.0f * wrapped_fbm(u, v * 0.5f, 12, 53u) - 1.0f);
            const float fine = wrapped_fbm(u, v * 0.5f, 24, 23u);
            const float rift = std::clamp((wrapped_fbm(u, v * 0.5f, 10, 37u) - 0.36f) / 0.18f, 0.0f, 1.0f) *
                               std::exp(-(lat * lat) / 0.02f);
            const float lanes = std::clamp((wrapped_fbm(u, v * 0.5f, 20, 71u) - 0.5f) / 0.15f, 0.0f, 1.0f) *
                                std::exp(-(lat * lat) / 0.05f);
            float light = (band * (0.15f + 1.1f * clouds * clouds + 0.6f * ridge * ridge * ridge + 0.25f * fine) +
                           bulge * (0.6f + 0.6f * clouds)) *
                          (1.0f - 0.85f * rift) * (1.0f - 0.5f * lanes);
            const float star = lattice(int(x), int(y), 77u);
            if (star > 0.9965f - 0.004f * band) light += (star - 0.99f) * 60.0f * (0.3f + band);
            value[size_t(y) * width + x] = light;
            const float warm = std::clamp(bulge * 1.5f, 0.0f, 1.0f);
            tint[size_t(y) * width + x] = Vec3{0.82f + 0.18f * warm, 0.86f + 0.04f * warm, 1.0f - 0.25f * warm};
            peak = std::max(peak, light);
        }
    }
    std::vector<float> sorted = value;
    const size_t at = sorted.size() - 1 - sorted.size() / 400;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<long>(at), sorted.end());
    const float scale = sorted[at] > 0 ? 1.0f / sorted[at] : (peak > 0 ? 1.0f / peak : 0.0f);
    for (size_t i = 0; i < value.size(); ++i) {
        const float l = std::clamp(value[i] * scale, 0.0f, 1.0f);
        auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
        image.rgba[i * 4 + 0] = byte(l * tint[i].x);
        image.rgba[i * 4 + 1] = byte(l * tint[i].y);
        image.rgba[i * 4 + 2] = byte(l * tint[i].z);
        image.rgba[i * 4 + 3] = 255;
    }
    return image;
}

Image star_dust_texture(uint32_t size) {
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.assign(size_t(size) * size * 4, 0);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = (float(x) + 0.5f) / float(size);
            const float v = (float(y) + 0.5f) / float(size);
            const float cloud = wrapped_fbm(u, v, 8, 91u);
            image.rgba[(size_t(y) * size + x) * 4 + 3] =
                static_cast<uint8_t>(std::lround(std::clamp((cloud - 0.25f) * 2.0f, 0.0f, 1.0f) * 255.0f));
        }
    }
    const uint32_t count = size * size / 40;
    for (uint32_t i = 0; i < count; ++i) {
        const int x = int(lattice(int(i), 1, 101u) * float(size)) % int(size);
        const int y = int(lattice(int(i), 2, 101u) * float(size)) % int(size);
        const float brightness = std::pow(lattice(int(i), 3, 101u), 7.0f);
        const float warm = lattice(int(i), 4, 101u);
        const Vec3 color{0.78f + 0.22f * warm, 0.84f + 0.06f * warm, 1.0f - 0.3f * warm};
        auto put = [&](int px, int py, float weight) {
            const size_t at = (size_t((py + int(size)) % int(size)) * size + size_t((px + int(size)) % int(size))) * 4;
            const float b = std::clamp(0.08f + 0.92f * brightness, 0.0f, 1.0f) * weight;
            image.rgba[at + 0] = std::max(image.rgba[at + 0], static_cast<uint8_t>(std::lround(b * color.x * 255.0f)));
            image.rgba[at + 1] = std::max(image.rgba[at + 1], static_cast<uint8_t>(std::lround(b * color.y * 255.0f)));
            image.rgba[at + 2] = std::max(image.rgba[at + 2], static_cast<uint8_t>(std::lround(b * color.z * 255.0f)));
        };
        put(x, y, 1.0f);
        if (brightness > 0.35f) {
            put(x + 1, y, 0.3f);
            put(x - 1, y, 0.3f);
            put(x, y + 1, 0.3f);
            put(x, y - 1, 0.3f);
        }
    }
    return image;
}

Image detail_grain_texture(uint32_t size) {
    Image image;
    image.width = size;
    image.height = size;
    image.rgba.assign(size_t(size) * size * 4, 255);
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            const float u = (float(x) + 0.5f) / float(size);
            const float v = (float(y) + 0.5f) / float(size);
            const float coarse = wrapped_fbm(u, v, 8, 131u);
            const float fine = wrapped_fbm(u, v, 32, 137u);
            const float speck = lattice(int(x), int(y), 139u);
            const float g = std::clamp(0.5f + (coarse - 0.5f) * 2.2f + (fine - 0.5f) * 2.0f + (speck - 0.5f) * 0.3f, 0.0f, 1.0f);
            const uint8_t byte = static_cast<uint8_t>(std::lround(g * 255.0f));
            uint8_t* px = &image.rgba[(size_t(y) * size + x) * 4];
            px[0] = byte;
            px[1] = byte;
            px[2] = byte;
        }
    }
    return image;
}

Image relief_map(const Image& albedo, uint32_t max_size) {
    Image out;
    if (albedo.width < 4 || albedo.height < 4 || albedo.rgba.size() < size_t(albedo.width) * albedo.height * 4) return out;
    uint32_t step = albedo.width >= 16 && albedo.height >= 16 ? 2u : 1u;
    while (std::max(albedo.width, albedo.height) / step > std::max(max_size, 4u)) step *= 2;
    const uint32_t w = albedo.width / step;
    const uint32_t h = albedo.height / step;
    std::vector<float> lum(size_t(w) * h);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            float sum = 0;
            for (uint32_t dy = 0; dy < step; ++dy) {
                for (uint32_t dx = 0; dx < step; ++dx) {
                    const uint8_t* p = &albedo.rgba[(size_t(y * step + dy) * albedo.width + (x * step + dx)) * 4];
                    sum += 0.3f * p[0] + 0.55f * p[1] + 0.15f * p[2];
                }
            }
            lum[size_t(y) * w + x] = sum / (255.0f * float(step * step));
        }
    }
    auto wrap = [](int v, int n) { return ((v % n) + n) % n; };
    std::vector<double> line;
    auto box = [&](const std::vector<float>& in, int radius, bool horizontal) {
        std::vector<float> result(in.size());
        const float norm = 1.0f / float(2 * radius + 1);
        const int count = horizontal ? int(w) : int(h);
        const int lines = horizontal ? int(h) : int(w);
        const size_t stride = horizontal ? 1 : w;
        line.resize(size_t(count + 2 * radius));
        for (int l = 0; l < lines; ++l) {
            const size_t first = horizontal ? size_t(l) * w : size_t(l);
            for (int i = -radius; i < count + radius; ++i) line[size_t(i + radius)] = in[first + size_t(wrap(i, count)) * stride];
            double sum = 0;
            for (int k = 0; k < 2 * radius + 1; ++k) sum += line[size_t(k)];
            for (int i = 0; i < count; ++i) {
                result[first + size_t(i) * stride] = float(sum) * norm;
                if (i + 1 < count) sum += line[size_t(i + 2 * radius + 1)] - line[size_t(i)];
            }
        }
        return result;
    };
    const int radius = std::max(1, int(std::min(w, h) / 16));
    std::vector<float> low = box(box(box(box(lum, radius, true), radius, false), radius, true), radius, false);
    std::vector<float> high(lum.size());
    double energy = 0;
    for (size_t i = 0; i < lum.size(); ++i) {
        high[i] = lum[i] - low[i];
        energy += double(high[i]) * high[i];
    }
    const float sigma = float(std::sqrt(energy / double(high.size()))) + 1e-4f;
    for (float& v : high) v /= sigma;
    out.width = w;
    out.height = h;
    out.rgba.assign(size_t(w) * h * 4, 255);
    auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    for (int y = 0; y < int(h); ++y) {
        for (int x = 0; x < int(w); ++x) {
            const float dx = 0.5f * (high[size_t(y) * w + size_t(wrap(x + 1, int(w)))] - high[size_t(y) * w + size_t(wrap(x - 1, int(w)))]);
            const float dy = 0.5f * (high[size_t(wrap(y + 1, int(h))) * w + size_t(x)] - high[size_t(wrap(y - 1, int(h))) * w + size_t(x)]);
            const float nx = -dx * 0.6f;
            const float ny = -dy * 0.6f;
            const float length = std::sqrt(nx * nx + ny * ny + 1.0f);
            uint8_t* p = &out.rgba[(size_t(y) * w + size_t(x)) * 4];
            p[0] = byte(0.5f + 0.5f * nx / length);
            p[1] = byte(0.5f + 0.5f * ny / length);
            p[2] = byte(0.5f + 0.15f * high[size_t(y) * w + size_t(x)]);
        }
    }
    return out;
}

bool is_generated_texture(std::string_view name) { return !name.empty() && name.front() == '*'; }

bool generated_texture(std::string_view name, Image& out) {
    if (name == kLensFlareDiscTexture) {
        out = lens_flare_disc(kLensFlareDiscSize);
        return true;
    }
    if (name == kWaterDetailTexture) {
        out = water_detail_texture(kWaterDetailSize);
        return true;
    }
    if (name == kWaterRippleTexture) {
        out = water_ripple_texture(kWaterRippleSize);
        return true;
    }
    if (name == kWaterNormalTexture) {
        out = water_normal_texture(kWaterNormalSize);
        return true;
    }
    if (name == kGlowTexture) {
        out = glow_texture(kGlowTextureSize);
        return true;
    }
    if (name == kMilkyWayTexture) {
        out = milky_way_texture(kMilkyWayWidth, kMilkyWayHeight);
        return true;
    }
    if (name == kStarDustTexture) {
        out = star_dust_texture(kStarDustSize);
        return true;
    }
    if (name == kDetailGrainTexture) {
        out = detail_grain_texture(kDetailGrainSize);
        return true;
    }
    if (name == kShootingStarTrailTexture) {
        out = shooting_star_trail_texture(kShootingStarTrailWidth, kShootingStarTrailLength);
        return true;
    }
    return false;
}

}
