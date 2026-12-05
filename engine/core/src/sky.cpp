#include "gp/sky.h"

#include "gp/proto_mesh.h"
#include "gp/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;

Vec3 scaled(const Vec3& c) { return Vec3{c.x / 255.0f, c.y / 255.0f, c.z / 255.0f}; }

Vec3 mix(const Vec3& a, const Vec3& b, float t) {
    return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

std::string trim(std::string text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(" \t\r");
    return text.substr(first, last - first + 1);
}

struct Preset {
    float time;
    Vec3 light;
    Vec3 fog;
    Vec3 clouds;
    float fog_distance;
    float sun;
    float day_layers;
    float night_layers;
    bool ini_fog;
};

constexpr Preset kPresets[] = {
    {0.00f, {255, 250, 235}, {120, 140, 180}, {255, 255, 255}, 0.05f, 1, 1, 0, true},
    {0.25f, {255, 250, 235}, {120, 140, 180}, {255, 255, 255}, 0.05f, 1, 1, 0, true},
    {0.30f, {255, 185, 170}, {170, 70, 50}, {255, 255, 255}, 0.20f, 1, 1, 0, false},
    {0.35f, {105, 105, 195}, {20, 20, 60}, {55, 55, 155}, 0.10f, 0, 0, 1, false},
    {0.50f, {40, 60, 210}, {5, 5, 20}, {55, 55, 155}, 0.05f, 0, 0, 1, false},
    {0.65f, {40, 60, 210}, {5, 5, 20}, {55, 55, 155}, 0.20f, 0, 1, 0, false},
    {0.70f, {190, 160, 255}, {80, 60, 105}, {255, 255, 255}, 0.50f, 1, 1, 0, false},
    {0.75f, {255, 250, 235}, {120, 140, 180}, {255, 255, 255}, 0.20f, 1, 1, 0, true},
};

struct LayerPreset {
    SkyTexture texture;
    float alpha;
    float speed;
    float scale;
};

constexpr LayerPreset kLayerPresets[8][2] = {
    {{SkyTexture::Day1, 215, 1, 1}, {SkyTexture::None, 255, 1, 1}},
    {{SkyTexture::None, 0, 1, 1}, {SkyTexture::None, 255, 1, 1}},
    {{SkyTexture::None, 128, 1, 1}, {SkyTexture::None, 128, 1, 1}},
    {{SkyTexture::Night0, 255, 0, 4}, {SkyTexture::Night1, 0, 1, 1}},
    {{SkyTexture::None, 255, 1, 1}, {SkyTexture::Night1, 215, 1, 1}},
    {{SkyTexture::None, 255, 1, 1}, {SkyTexture::Day0, 0, 1, 1}},
    {{SkyTexture::None, 128, 1, 1}, {SkyTexture::None, 128, 1, 1}},
    {{SkyTexture::Day1, 0, 1, 1}, {SkyTexture::Day0, 255, 0.2f, 1}},
};

constexpr Vec2 kLayerSpeedGothic1{0.9f, 1.1f};
constexpr Vec2 kLayerSpeedGothic2{1.0f, 0.0f};
constexpr Vec2 kRainCloudSpeed{0.8e-5f, 1.2e-5f};

constexpr int kLayerSearch[2][8] = {{0, 1, 1, 0, -1, -1, -1, 0}, {-1, -1, -1, 0, 0, 1, 1, 0}};

size_t preset_index(float t, float* fraction) {
    const size_t count = std::size(kPresets);
    size_t k = count - 1;
    for (size_t i = 0; i < count; ++i) {
        if (kPresets[i].time <= t) k = i;
    }
    const float next = k + 1 == count ? kPresets[0].time + 1.0f : kPresets[k + 1].time;
    const float span = next - kPresets[k].time;
    if (fraction) *fraction = std::clamp((t - kPresets[k].time) / std::max(span, 0.0001f), 0.0f, 1.0f);
    return k;
}

size_t texture_source(size_t state, int layer) {
    const int direction = kLayerSearch[layer][state];
    if (direction == 0) return state;
    const size_t count = std::size(kPresets);
    size_t i = state;
    for (size_t step = 0; step < count; ++step) {
        if (kLayerPresets[i][layer].texture != SkyTexture::None) return i;
        i = direction > 0 ? (i + 1) % count : (i + count - 1) % count;
    }
    return state;
}

float clamp_byte(float v) { return std::clamp(v, 0.0f, 255.0f); }

struct LayerChoice {
    SkyTexture texture = SkyTexture::None;
    int frame = 0;
    long alpha = 0;
    bool day_source = false;
    const LayerPreset* source = nullptr;
};

LayerChoice choose_layer(float t, size_t k, float f, int layer, uint32_t day, const SkyTextureFrames& frames) {
    const LayerPreset& a = kLayerPresets[k][layer];
    const LayerPreset& b = kLayerPresets[(k + 1) % std::size(kPresets)][layer];
    const size_t source = texture_source(k, layer);
    LayerChoice choice;
    choice.source = &kLayerPresets[source][layer];
    choice.texture = choice.source->texture;
    choice.alpha = std::lround(a.alpha + (b.alpha - a.alpha) * f);
    const float source_time = kPresets[source].time;
    choice.day_source = source_time < 0.35f || source_time > 0.65f;
    if (choice.texture != SkyTexture::None) {
        choice.frame = sky_texture_frame(!choice.day_source, day, t, frames[static_cast<size_t>(choice.texture)]);
    }
    return choice;
}

float smoothstep(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float window(float t, float from, float to, float blend) {
    return smoothstep(from - blend, from + blend, t) * (1.0f - smoothstep(to - blend, to + blend, t));
}

constexpr float kSkyBlend = 0.01f;

Vec3 layer_color(const Vec3& clouds, int layer, float t, bool smooth) {
    const Vec3 night = layer == 0 ? Vec3{1, 1, 1} : Vec3{(clouds.x + 1.0f) * 0.5f, (clouds.y + 1.0f) * 0.5f, (clouds.z + 1.0f) * 0.5f};
    const float from = layer == 0 ? 0.25f : 0.35f;
    const float to = layer == 0 ? 0.75f : 0.65f;
    if (smooth) return mix(clouds, night, window(t, from, to, kSkyBlend));
    return t >= from && t <= to ? night : clouds;
}

float soft_byte(float v) {
    if (v <= 200.0f) return std::max(v, 0.0f);
    return 200.0f + 55.0f * (1.0f - std::exp(-(v - 200.0f) / 55.0f));
}

float monotone_slope(float before, float after, float h_before, float h_after) {
    if (before == 0.0f || after == 0.0f || (before > 0.0f) != (after > 0.0f)) return 0.0f;
    const float w1 = 2.0f * h_after + h_before;
    const float w2 = h_after + 2.0f * h_before;
    return (w1 + w2) / (w1 / before + w2 / after);
}

template <typename Get>
float preset_curve(size_t k, float f, Get get) {
    const long n = static_cast<long>(std::size(kPresets));
    auto at = [&](long i, float& time) {
        long wrapped = i % n;
        long cycles = i / n;
        if (wrapped < 0) {
            wrapped += n;
            cycles -= 1;
        }
        time = kPresets[wrapped].time + float(cycles);
        return get(kPresets[wrapped]);
    };
    float t0 = 0, t1 = 0, tp = 0, tn = 0;
    const long i = static_cast<long>(k);
    const float p0 = at(i, t0);
    const float p1 = at(i + 1, t1);
    const float pp = at(i - 1, tp);
    const float pn = at(i + 2, tn);
    const float h = t1 - t0;
    const float d = (p1 - p0) / h;
    const float m0 = monotone_slope((p0 - pp) / (t0 - tp), d, t0 - tp, h);
    const float m1 = monotone_slope(d, (pn - p1) / (tn - t1), h, tn - t1);
    const float f2 = f * f;
    const float f3 = f2 * f;
    return (2 * f3 - 3 * f2 + 1) * p0 + (f3 - 2 * f2 + f) * h * m0 + (3 * f2 - 2 * f3) * p1 + (f3 - f2) * h * m1;
}

float wrap_offset(double time_ms, float speed) {
    const double v = time_ms * double(speed);
    return float(v - std::floor(v));
}

}

bool gothic_ini_value(const std::string& game_dir, const std::string& section, const std::string& key, std::string& value) {
    const auto system = find_child_ci(game_dir, "System");
    if (!system) return false;
    const auto ini = find_child_ci(*system, "Gothic.ini");
    if (!ini) return false;
    std::ifstream in(*ini);
    if (!in) return false;
    const std::string wanted_section = "[" + to_upper_ascii(section) + "]";
    const std::string wanted_key = to_upper_ascii(key);
    std::string line;
    std::string current;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') {
            current = to_upper_ascii(line);
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos || current != wanted_section) continue;
        if (to_upper_ascii(trim(line.substr(0, equals))) != wanted_key) continue;
        value = trim(line.substr(equals + 1));
        return true;
    }
    return false;
}

bool set_gothic_ini_value(const std::string& game_dir, const std::string& section, const std::string& key,
                          const std::string& value, std::string* error) {
    std::error_code ec;
    std::string system_dir = find_child_ci(game_dir, "System").value_or(game_dir + "/System");
    std::filesystem::create_directories(system_dir, ec);
    const std::string path = find_child_ci(system_dir, "Gothic.ini").value_or(system_dir + "/Gothic.ini");
    std::vector<std::string> lines;
    bool crlf = true;
    {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            std::stringstream buffer;
            buffer << in.rdbuf();
            const std::string text = buffer.str();
            crlf = text.empty() || text.find("\r\n") != std::string::npos;
            std::string line;
            std::istringstream lines_in(text);
            while (std::getline(lines_in, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                lines.push_back(line);
            }
        }
    }
    const std::string wanted_section = "[" + to_upper_ascii(section) + "]";
    const std::string wanted_key = to_upper_ascii(key);
    size_t section_line = lines.size();
    size_t insert_at = lines.size();
    bool replaced = false;
    std::string current;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string line = trim(lines[i]);
        if (!line.empty() && line[0] == '[') {
            current = to_upper_ascii(line);
            if (current == wanted_section) {
                section_line = i;
                insert_at = i + 1;
            }
            continue;
        }
        if (current != wanted_section) continue;
        if (!line.empty()) insert_at = i + 1;
        const auto equals = line.find('=');
        if (line.empty() || line[0] == ';' || equals == std::string::npos) continue;
        if (to_upper_ascii(trim(line.substr(0, equals))) != wanted_key) continue;
        lines[i] = trim(line.substr(0, equals)) + "=" + value;
        replaced = true;
        break;
    }
    if (!replaced) {
        if (section_line == lines.size()) {
            if (!lines.empty() && !trim(lines.back()).empty()) lines.emplace_back();
            lines.push_back("[" + section + "]");
            insert_at = lines.size();
        }
        lines.insert(lines.begin() + std::ptrdiff_t(insert_at), key + "=" + value);
    }
    const std::string temp = path + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "cannot write " + temp;
            return false;
        }
        const char* end = crlf ? "\r\n" : "\n";
        for (const std::string& line : lines) out << line << end;
        if (!out) {
            if (error) *error = "cannot write " + temp;
            return false;
        }
    }
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        if (error) *error = "cannot replace " + path;
        return false;
    }
    return true;
}

bool gothic_ini_bool(const std::string& game_dir, const std::string& section, const std::string& key, bool fallback) {
    std::string value;
    if (!gothic_ini_value(game_dir, section, key, value) || value.empty()) return fallback;
    const std::string upper = to_upper_ascii(value);
    if (upper == "TRUE") return true;
    if (upper == "FALSE") return false;
    return std::strtol(value.c_str(), nullptr, 10) != 0;
}

bool read_sky_settings(const std::string& game_dir, SkySettings& settings) {
    const auto system = find_child_ci(game_dir, "System");
    if (!system) return false;
    const auto ini = find_child_ci(*system, "Gothic.ini");
    if (!ini) return false;
    std::ifstream in(*ini);
    if (!in) return false;
    std::string line;
    std::string section;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';') continue;
        if (line[0] == '[') {
            section = to_upper_ascii(line);
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = to_upper_ascii(trim(line.substr(0, equals)));
        const std::string value = trim(line.substr(equals + 1));
        if (section == "[GAME]" && key == "SKYEFFECTS") settings.weather = std::strtol(value.c_str(), nullptr, 10) != 0;
        if (section == "[ENGINE]" && key == "ZWINDENABLED") settings.wind = std::strtol(value.c_str(), nullptr, 10) != 0;
        if (section == "[ENGINE]") {
            const std::pair<const char*, float*> floats[] = {
                {"ZWINDCYCLETIME", &settings.wind_cycle_time},   {"ZWINDCYCLETIMEVAR", &settings.wind_cycle_time_var},
                {"ZWINDSTRENGTH", &settings.wind_strength},      {"ZWINDSTRENGTHVAR", &settings.wind_strength_var},
                {"ZWINDANGLEVELO", &settings.wind_angle_velo},   {"ZWINDANGLEVELOVAR", &settings.wind_angle_velo_var}};
            for (const auto& [name, target] : floats) {
                if (key == name) *target = std::strtof(value.c_str(), nullptr);
            }
        }
        if (section == "[PERFORMANCE]" && key == "SIGHTVALUE") settings.sight_value = int(std::strtol(value.c_str(), nullptr, 10));
        if (section == "[PERFORMANCE]" && key == "MODELDETAIL") settings.model_detail = std::strtof(value.c_str(), nullptr);
        if (section == "[ENGINE]" && key == "ZVOBFARCLIPZSCALE") settings.vob_far_clip_scale = std::strtof(value.c_str(), nullptr);
        if (section == "[SKY_OUTDOOR]" && key == "ZRAINWINDSCALE") settings.rain_wind_scale = std::strtof(value.c_str(), nullptr);
        if (section == "[ENGINE]" && key == "ZENVMAPTEXTURENAME" && !value.empty()) settings.env_map = to_upper_ascii(value);
        if (section == "[ENGINE]" && key == "ZWATERENVMAPTEXTURENAME" && !value.empty()) {
            settings.water_env_map = to_upper_ascii(value);
        }
        if (section != "[SKY_OUTDOOR]") continue;
        for (int i = 0; i < 4; ++i) {
            const std::string name = "ZDAYCOLOR" + std::to_string(i);
            if (key != name && key != name + "_OW") continue;
            std::istringstream values(value);
            Vec3 color;
            if (!(values >> color.x >> color.y >> color.z)) continue;
            (key == name ? settings.day_colors : settings.old_world_colors)[i] = color;
        }
        if (key == "ZSKYDOME") settings.sky_dome = std::strtol(value.c_str(), nullptr, 10) != 0;
        if (key == "ZSUNNAME" && !value.empty()) settings.sun = to_upper_ascii(value);
        if (key == "ZMOONNAME" && !value.empty()) settings.moon = to_upper_ascii(value);
        if (key == "ZSUNSIZE") settings.sun_size = std::strtof(value.c_str(), nullptr);
        if (key == "ZMOONSIZE") settings.moon_size = std::strtof(value.c_str(), nullptr);
        if (key == "ZSUNALPHA") settings.sun_alpha = std::strtof(value.c_str(), nullptr);
        if (key == "ZMOONALPHA") settings.moon_alpha = std::strtof(value.c_str(), nullptr);
    }
    return true;
}

float sky_time(float minutes_of_day) {
    const float t = minutes_of_day / 1440.0f + 0.5f;
    return t - std::floor(t);
}

constexpr float kLightSteps = 180.0f;

struct CompositePreset {
    float time;
    Vec3 light[2];
    float light_scale[2];
    Vec3 poly;
    float poly_scale;
    Vec3 min_shadow[2];
    float shadow_strength[2];
    float shadow_ao;
    float world_ao;
};

constexpr CompositePreset kCompositePresets[] = {
    {0.0f, {{255, 255, 220}, {235, 255, 200}}, {1.3f, 1.2f}, {255, 250, 235}, 1.15f, {{200, 213, 250}, {185, 230, 250}}, {0.56f, 0.55f}, 0.6f, 0.6f},
    {0.125f, {{225, 210, 190}, {205, 200, 220}}, {1.4f, 1.4f}, {255, 250, 235}, 1.15f, {{215, 200, 235}, {195, 210, 235}}, {0.68f, 0.68f}, 0.6f, 0.6f},
    {0.25f, {{235, 175, 145}, {235, 175, 145}}, {1.8f, 1.8f}, {255, 250, 235}, 1.15f, {{230, 212, 344}, {230, 212, 344}}, {0.4f, 0.4f}, 0.6f, 0.6f},
    {0.3f, {{255, 125, 100}, {255, 125, 100}}, {1.5f, 1.5f}, {255, 185, 170}, 1.5f, {{166, 166, 306}, {166, 166, 306}}, {0.5f, 0.5f}, 0.5f, 0.6f},
    {0.35f, {{108, 90, 185}, {108, 90, 185}}, {1.3f, 1.3f}, {105, 105, 195}, 1.5f, {{191, 166, 344}, {191, 166, 344}}, {0.5f, 0.5f}, 0.4f, 0.6f},
    {0.5f, {{16, 75, 205}, {16, 75, 205}}, {0.85f, 0.85f}, {40, 60, 210}, 1.5f, {{153, 281, 638}, {153, 281, 638}}, {0.27f, 0.27f}, 0.4f, 0.6f},
    {0.65f, {{20, 55, 120}, {20, 55, 120}}, {2.5f, 2.5f}, {40, 60, 210}, 1.5f, {{255, 306, 255}, {255, 306, 255}}, {0.36f, 0.36f}, 0.4f, 0.6f},
    {0.7f, {{35, 50, 160}, {35, 50, 160}}, {1.8f, 1.8f}, {190, 160, 255}, 1.5f, {{255, 255, 434}, {255, 255, 434}}, {0.46f, 0.46f}, 0.5f, 0.6f},
    {0.75f, {{215, 182, 170}, {215, 182, 170}}, {1.8f, 1.8f}, {255, 250, 235}, 1.15f, {{179, 166, 281}, {179, 166, 281}}, {0.5f, 0.5f}, 0.6f, 0.6f},
    {0.875f, {{210, 200, 172}, {229, 240, 205}}, {1.25f, 1.25f}, {255, 250, 235}, 1.15f, {{190, 200, 220}, {190, 210, 240}}, {0.7f, 0.7f}, 0.6f, 0.6f},
};

SkyState sky_state(const SkySettings& settings, float minutes_of_day, bool old_world, int day_variant, bool smooth) {
    const Vec3 ini_fog = (old_world ? settings.old_world_colors : settings.day_colors)[std::clamp(day_variant, 0, 3)];
    const float t = sky_time(minutes_of_day);
    const size_t count = std::size(kPresets);
    size_t k = count - 1;
    for (size_t i = 0; i < count; ++i) {
        if (kPresets[i].time <= t) k = i;
    }
    const Preset& a = kPresets[k];
    const Preset& b = kPresets[(k + 1) % count];
    const float span = (k + 1 == count ? b.time + 1.0f : b.time) - a.time;
    const float f = std::clamp((t - a.time) / std::max(span, 0.0001f), 0.0f, 1.0f);
    auto fog_of = [&](const Preset& p) { return p.ini_fog ? ini_fog : p.fog; };
    auto value = [&](auto get) { return smooth ? preset_curve(k, f, get) : get(a) + (get(b) - get(a)) * f; };
    auto color = [&](auto get) {
        return Vec3{value([&](const Preset& p) { return get(p).x; }), value([&](const Preset& p) { return get(p).y; }),
                    value([&](const Preset& p) { return get(p).z; })};
    };
    SkyState state;
    state.light = scaled(color([](const Preset& p) { return p.light; }));
    state.sky = scaled(color(fog_of));
    const float dome = settings.sky_dome ? 0.8f : 1.0f;
    state.fog = Vec3{state.sky.x * dome, state.sky.y * dome, state.sky.z * dome};
    state.sky = state.fog;
    state.clouds = scaled(color([](const Preset& p) { return p.clouds; }));
    state.fog_distance = value([](const Preset& p) { return p.fog_distance; });
    state.day_layers = value([](const Preset& p) { return p.day_layers; });
    state.night_layers = value([](const Preset& p) { return p.night_layers; });
    const SkyPlanet sun = sky_planet(t, false);
    const SkyPlanet moon = sky_planet(t, true);
    state.sun_direction = sun.direction;
    state.moon_direction = moon.direction;
    const float step = std::floor(t * kLightSteps) / kLightSteps;
    const float stepped = step + std::max(0.0f, (t - step) * kLightSteps * 10.0f - 9.0f) / kLightSteps;
    state.sun_light = sky_planet(stepped, false).direction;
    state.moon_light = sky_planet(stepped, true).direction;
    state.sun_color = sun.color;
    state.moon_color = moon.color;
    state.sun_alpha = sun.alpha;
    state.moon_alpha = moon.alpha;
    state.sun_material = (old_world ? kOldWorldSunAlpha : settings.sun_alpha) / 255.0f;
    state.moon_material = settings.moon_alpha / 255.0f;
    return state;
}

SkyPlanet sky_planet(float sky_time, bool moon) {
    struct Planet {
        Vec3 start;
        float low[4];
        float high[4];
        float turn;
    };
    static constexpr Planet kPlanets[2] = {
        {{-60, 0, 100}, {255, 120, 0, 120}, {255, 200, 120, 255}, 0.5f},
        {{-30, 0, 80}, {255, 0, 0, -450}, {255, 255, 255, 255}, 0.0f},
    };
    const Planet& p = kPlanets[moon ? 1 : 0];
    const float length = std::sqrt(p.start.x * p.start.x + p.start.y * p.start.y + p.start.z * p.start.z);
    const Vec3 start{p.start.x / length, p.start.y / length, p.start.z / length};
    const float angle = ((sky_time - 0.3f) * 1.25f + p.turn) * 2.0f * kPi;
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    SkyPlanet out;
    out.direction = Vec3{start.x, start.y * c + start.z * s, start.z * c - start.y * s};
    const float y = out.direction.y;
    const float w = y > 0.2f ? 1.0f : 1.0f - 2.0f * (0.2f - y);
    float color[4];
    for (int i = 0; i < 4; ++i) color[i] = p.low[i] + (p.high[i] - p.low[i]) * w;
    out.color = Vec3{color[0] / 255.0f, color[1] / 255.0f, color[2] / 255.0f};
    out.alpha = y < kSkyPlanetHidden ? 0.0f : color[3] / 255.0f;
    return out;
}

std::string sky_layer_texture(const std::string& world_file, bool night, int layer, int frame) {
    std::string world = to_upper_ascii(world_file);
    if (const auto dot = world.rfind('.'); dot != std::string::npos) world.resize(dot);
    const std::string prefix = night ? "SKYNIGHT_" : "SKYDAY_";
    return prefix + (world.empty() ? std::string() : world + "_") + "LAYER" + std::to_string(layer) + "_A" + std::to_string(frame) + ".TGA";
}


struct TonedSkyRow {
    Vec3 sky0;
    Vec3 sky1;
    Vec3 light0;
    Vec3 light1;
    float gradient[4];
    float color[4];
    float horizon;
};

struct TonedFogRow {
    Vec3 fog0[2];
    Vec3 fog1[2];
    Vec3 rain0;
    Vec3 rain1;
    float density;
    float distance;
};

constexpr float kTonedSkyTimes[10] = {0.0f, 0.125f, 0.25f, 0.3f, 0.35f, 0.5f, 0.65f, 0.7f, 0.75f, 0.875f};
const std::array<TonedSkyRow, 10> kTonedSkySlot0[2] = {{{
        {{181, 175, 172}, {112, 76, 52}, {255, 255, 255}, {0, 0, 0}, {10, 0, 0, 0.5}, {1, 0.6, 1.2, 1.1}, 1.2},
        {{129, 123, 117}, {94, 97, 120}, {255, 255, 255}, {0, 0, 0}, {15, 0, 0, 0.6}, {1, 1, 1.4, 1.1}, 1.2},
        {{163, 121, 125}, {60, 76, 128}, {255, 255, 255}, {0, 0, 0}, {12, 1, 0.001, 0.47}, {1.4, 1.5, 1.2, 1}, 1},
        {{166, 111, 66}, {83, 34, 28}, {255, 223, 135}, {0, 0, 0}, {40, 10, 0.1, 0.55}, {1.2, 1.2, 1.1, 2.8}, 1},
        {{60, 54, 76}, {32, 23, 43}, {228, 218, 162}, {0, 0, 0}, {20.5, 7.75, 0.125, 0.6}, {1.2, 1, 1, 1.15}, 1},
        {{8, 28, 60}, {5, 6, 24}, {15, 35, 64}, {0, 0, 0}, {10, 1, 0.2, 0.65}, {1.33, 1, 1.1, 1}, 1},
        {{11, 21, 31}, {28, 90, 123}, {147, 201, 243}, {0, 0, 0}, {10, 15, 0.3, 0.4}, {1.33, 1, 1, 1}, 1},
        {{227, 161, 128}, {59, 63, 89}, {169, 140, 255}, {5, 12, 62}, {70, 10, 0.3, 0.55}, {1.7, 1.2, 1.65, 2.4}, 1},
        {{202, 154, 95}, {66, 58, 90}, {255, 255, 255}, {56, 72, 102}, {13, 1, 0.2, 0.7}, {1.6, 0.7, 1.19, 1.1}, 1},
        {{140, 132, 95}, {103, 95, 97}, {255, 255, 255}, {0, 0, 0}, {17, 0, 0, 0.5}, {1, 0.75, 1.4, 1.3}, 1.2}}},
{{
        {{122, 148, 153}, {150, 153, 138}, {255, 255, 255}, {0, 0, 0}, {10, 0, 0, 0.6}, {1, 0.6, 1.2, 1.23}, 1.2},
        {{149, 159, 166}, {112, 126, 153}, {255, 255, 255}, {0, 0, 0}, {10, 0, 0, 0.5}, {1.2, 1, 1.4, 1.05}, 1.2},
        {{163, 121, 125}, {60, 76, 128}, {255, 255, 255}, {0, 0, 0}, {12, 1, 0.001, 0.47}, {1.4, 1.5, 1.2, 1}, 1},
        {{166, 111, 66}, {83, 34, 28}, {255, 223, 135}, {0, 0, 0}, {40, 10, 0.1, 0.55}, {1.2, 1.2, 1.1, 2.8}, 1},
        {{60, 54, 76}, {32, 23, 43}, {228, 218, 162}, {0, 0, 0}, {20.5, 7.75, 0.125, 0.6}, {1.2, 1, 1, 1.15}, 1},
        {{8, 28, 60}, {5, 6, 24}, {15, 35, 64}, {0, 0, 0}, {10, 1, 0.2, 0.65}, {1.33, 1, 1.1, 1}, 1},
        {{11, 21, 31}, {28, 90, 123}, {147, 201, 243}, {0, 0, 0}, {10, 15, 0.3, 0.4}, {1.33, 1, 1, 1}, 1},
        {{227, 161, 128}, {59, 63, 89}, {169, 140, 255}, {5, 12, 62}, {70, 10, 0.3, 0.55}, {1.7, 1.2, 1.65, 2.4}, 1},
        {{202, 154, 95}, {66, 58, 90}, {255, 255, 255}, {56, 72, 102}, {13, 1, 0.2, 0.7}, {1.6, 0.7, 1.19, 1.1}, 1},
        {{179, 171, 143}, {75, 89, 115}, {255, 255, 255}, {0, 0, 0}, {10, 0, 0, 0.55}, {1.2, 0.75, 1.2, 1.3}, 1.2}}}};
const std::array<TonedSkyRow, 10> kTonedSkySlot1[2] = {{{
        {{181, 175, 172}, {142, 149, 158}, {255, 255, 255}, {0, 0, 0}, {9, 1, 0.001, 0.65}, {1.1, 1.1, 1.9, 0.95}, 1.2},
        {{153, 135, 129}, {115, 119, 128}, {255, 255, 255}, {0, 0, 0}, {25, 1, 0.001, 0.7}, {1.5, 1, 1.7, 1.25}, 1.2},
        {{163, 121, 125}, {60, 76, 128}, {255, 255, 255}, {0, 0, 0}, {12, 1, 0.001, 0.47}, {1.4, 1.5, 1.2, 1}, 1},
        {{188, 122, 58}, {42, 25, 22}, {255, 223, 135}, {0, 0, 0}, {40, 10, 0.1, 0.55}, {1.8, 1.2, 1.3, 1.8}, 1},
        {{60, 54, 76}, {32, 23, 43}, {228, 218, 162}, {0, 0, 0}, {20.5, 7.75, 0.125, 0.6}, {1.2, 1, 1, 1.15}, 1},
        {{5, 26, 51}, {3, 14, 30}, {15, 35, 64}, {0, 0, 0}, {20, 1, 0.2, 1}, {1, 1, 1, 1}, 1},
        {{11, 21, 31}, {28, 90, 123}, {147, 201, 243}, {0, 0, 0}, {10, 15, 0.3, 0.4}, {1.33, 1, 1, 1}, 1},
        {{227, 161, 128}, {59, 63, 89}, {169, 140, 255}, {5, 12, 62}, {70, 10, 0.3, 0.55}, {1.7, 1.2, 1.65, 2.4}, 1},
        {{202, 154, 95}, {66, 58, 90}, {255, 255, 255}, {56, 72, 102}, {13, 1, 0.2, 0.7}, {1.6, 0.7, 1.19, 1.1}, 1},
        {{156, 153, 140}, {103, 109, 115}, {255, 255, 255}, {0, 0, 0}, {17.5, 1, 0.001, 0.7}, {1.6, 1, 1.55, 1.25}, 1.2}}},
{{
        {{116, 147, 153}, {150, 153, 138}, {255, 255, 255}, {0, 0, 0}, {6, 1, 0.001, 0.7}, {1.3, 1, 1.3, 1.05}, 1.2},
        {{143, 156, 168}, {38, 55, 84}, {255, 255, 255}, {0, 0, 0}, {10, 1, 0.001, 0.75}, {1.1, 1, 1.2, 1.05}, 1.2},
        {{166, 94, 58}, {39, 34, 77}, {255, 255, 255}, {0, 0, 0}, {18, 1, 0.001, 0.6}, {0.8, 1, 1.2, 1}, 1},
        {{188, 122, 58}, {42, 25, 22}, {255, 223, 135}, {0, 0, 0}, {40, 10, 0.1, 0.55}, {1.8, 1.2, 1.3, 1.8}, 1},
        {{60, 54, 76}, {32, 23, 43}, {228, 218, 162}, {0, 0, 0}, {20.5, 7.75, 0.125, 0.6}, {1.2, 1, 1, 1.15}, 1},
        {{5, 26, 51}, {3, 14, 30}, {15, 35, 64}, {0, 0, 0}, {20, 1, 0.2, 1}, {1, 1, 1, 1}, 1},
        {{11, 21, 31}, {28, 90, 123}, {147, 201, 243}, {0, 0, 0}, {10, 15, 0.3, 0.4}, {1.33, 1, 1, 1}, 1},
        {{227, 161, 128}, {59, 63, 89}, {169, 140, 255}, {5, 12, 62}, {70, 10, 0.3, 0.55}, {1.7, 1.2, 1.65, 2.4}, 1},
        {{201, 178, 131}, {72, 69, 89}, {255, 255, 255}, {56, 72, 102}, {8, 1, 0.2, 0.7}, {1.3, 1, 1.3, 1.1}, 1},
        {{179, 175, 161}, {105, 117, 140}, {255, 255, 255}, {0, 0, 0}, {15, 1, 0.001, 0.75}, {1, 1, 1.5, 1}, 1.2}}}};
const std::array<TonedSkyRow, 10> kTonedSkySlot2 = {{
        {{82, 90, 97}, {125, 143, 153}, {0, 0, 0}, {0, 0, 0}, {10, 10.2, 0.2, 0.7}, {0.45, 1, 1.3, 1.05}, 0},
        {{82, 90, 97}, {125, 143, 153}, {0, 0, 0}, {0, 0, 0}, {10, 10.2, 0.2, 0.7}, {0.45, 1, 1.3, 1.05}, 0},
        {{82, 90, 97}, {125, 143, 153}, {0, 0, 0}, {0, 0, 0}, {10, 10.2, 0.2, 0.7}, {0.45, 1, 1.3, 1.05}, 0},
        {{62, 69, 75}, {89, 46, 40}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.85}, {0.2, 1, 1.3, 1.5}, 0},
        {{0, 11, 23}, {0, 11, 23}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.85}, {0.8, 0.8, 1.15, 1}, 0},
        {{0, 11, 23}, {0, 11, 23}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.85}, {0.8, 0.8, 1.15, 1}, 0},
        {{0, 11, 23}, {0, 11, 23}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.85}, {0.8, 0.8, 1.15, 1}, 0},
        {{0, 11, 23}, {0, 11, 23}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.85}, {0.8, 0.8, 1.15, 1}, 0},
        {{135, 121, 97}, {79, 84, 110}, {0, 0, 0}, {0, 0, 0}, {20, 10.2, 0.2, 0.87}, {0.3, 1, 1.3, 1.2}, 0},
        {{82, 90, 97}, {125, 143, 153}, {0, 0, 0}, {0, 0, 0}, {10, 10.2, 0.2, 0.7}, {0.45, 1, 1.3, 1.05}, 0}}};
const TonedFogRow kTonedFog[10] = {
    {{{112, 103, 94}, {92, 100, 102}}, {{89, 75, 71}, {66, 79, 77}}, {84, 100, 112}, {84, 100, 112}, 1.7e-05f, 0.05f},
    {{{99, 89, 81}, {119, 126, 140}}, {{92, 80, 82}, {82, 88, 102}}, {84, 100, 112}, {84, 100, 112}, 2e-05f, 0.05f},
    {{{112, 93, 79}, {128, 98, 83}}, {{83, 68, 68}, {84, 61, 65}}, {84, 100, 112}, {84, 100, 112}, 2e-05f, 0.05f},
    {{{118, 73, 60}, {118, 73, 60}}, {{88, 49, 45}, {88, 49, 45}}, {47, 45, 64}, {69, 52, 57}, 2.3e-05f, 0.2f},
    {{{45, 42, 54}, {45, 42, 54}}, {{35, 28, 44}, {35, 28, 44}}, {12, 20, 36}, {16, 25, 36}, 2.2e-05f, 0.1f},
    {{{4, 16, 33}, {4, 16, 33}}, {{4, 9, 18}, {4, 9, 18}}, {12, 20, 36}, {16, 25, 36}, 2.5e-05f, 0.05f},
    {{{11, 35, 50}, {11, 35, 50}}, {{9, 16, 24}, {9, 16, 24}}, {12, 20, 36}, {16, 25, 36}, 2.4e-05f, 0.2f},
    {{{72, 74, 98}, {72, 74, 98}}, {{55, 54, 84}, {55, 54, 84}}, {12, 20, 36}, {16, 25, 36}, 2.5e-05f, 0.5f},
    {{{84, 79, 90}, {92, 102, 99}}, {{80, 68, 82}, {89, 84, 79}}, {87, 71, 89}, {70, 64, 84}, 2e-05f, 0.2f},
    {{{126, 120, 108}, {100, 102, 95}}, {{92, 82, 75}, {84, 89, 92}}, {84, 100, 112}, {84, 100, 112}, 2e-05f, 0.125f}};

TonedSkyFrame toned_sky(float minutes_of_day, int variant, float rain_weight) {
    const float t = sky_time(minutes_of_day);
    int next = 10;
    for (int i = 0; i < 10; ++i) {
        if (t < kTonedSkyTimes[i]) {
            next = i;
            break;
        }
    }
    const int prev = next == 0 ? 9 : next - 1;
    next = (prev + 1) % 10;
    const float a = kTonedSkyTimes[prev];
    const float end = a > kTonedSkyTimes[next] ? kTonedSkyTimes[next] + 1.0f : kTonedSkyTimes[next];
    const float w = end > a ? (t - a) / (end - a) : 0.0f;
    const int v = variant == 1 ? 1 : 0;
    auto mix = [w](float x, float y) { return x + (y - x) * w; };
    auto mix3 = [&](const Vec3& x, const Vec3& y) { return Vec3{mix(x.x, y.x) / 255.0f, mix(x.y, y.y) / 255.0f, mix(x.z, y.z) / 255.0f}; };
    auto slot = [&](const TonedSkyRow& x, const TonedSkyRow& y) {
        TonedSkySlot out;
        out.sky0 = mix3(x.sky0, y.sky0);
        out.sky1 = mix3(x.sky1, y.sky1);
        out.light0 = mix3(x.light0, y.light0);
        out.light1 = mix3(x.light1, y.light1);
        for (int i = 0; i < 4; ++i) {
            out.gradient[i] = mix(x.gradient[i], y.gradient[i]);
            out.color[i] = mix(x.color[i], y.color[i]);
        }
        out.horizon = mix(x.horizon, y.horizon);
        return out;
    };
    TonedSkyFrame frame;
    frame.slots[0] = slot(kTonedSkySlot0[v][size_t(prev)], kTonedSkySlot0[v][size_t(next)]);
    frame.slots[1] = slot(kTonedSkySlot1[v][size_t(prev)], kTonedSkySlot1[v][size_t(next)]);
    frame.slots[2] = slot(kTonedSkySlot2[size_t(prev)], kTonedSkySlot2[size_t(next)]);
    const TonedFogRow& fa = kTonedFog[prev];
    const TonedFogRow& fb = kTonedFog[next];
    const float rain = std::clamp(rain_weight, 0.0f, 1.0f);
    auto toward = [rain](const Vec3& c, const Vec3& r) {
        return Vec3{c.x + (r.x - c.x) * rain, c.y + (r.y - c.y) * rain, c.z + (r.z - c.z) * rain};
    };
    frame.fog0 = toward(mix3(fa.fog0[v], fb.fog0[v]), mix3(fa.rain0, fb.rain0));
    frame.fog1 = toward(mix3(fa.fog1[v], fb.fog1[v]), mix3(fa.rain1, fb.rain1));
    frame.density = mix(fa.density, fb.density);
    frame.fog_distance = mix(fa.distance, fb.distance);
    return frame;
}

SunComposite sun_composite(float minutes_of_day, int variant, bool shadows) {
    const float t = sky_time(minutes_of_day);
    const int count = int(std::size(kCompositePresets));
    int next = count;
    for (int i = 0; i < count; ++i) {
        if (t < kCompositePresets[i].time) {
            next = i;
            break;
        }
    }
    const int prev = next == 0 ? count - 1 : next - 1;
    next = (prev + 1) % count;
    const CompositePreset& a = kCompositePresets[prev];
    const CompositePreset& b = kCompositePresets[next];
    const float end = a.time > b.time ? b.time + 1.0f : b.time;
    const float w = end > a.time ? (t < a.time ? t + 1.0f - a.time : t - a.time) / (end - a.time) : 0.0f;
    const int v = variant == 1 ? 1 : 0;
    auto mix = [&](float x, float y) { return x + (y - x) * w; };
    auto mix3 = [&](const Vec3& x, const Vec3& y) {
        return Vec3{mix(x.x, y.x) / 255.0f, mix(x.y, y.y) / 255.0f, mix(x.z, y.z) / 255.0f};
    };
    SunComposite c;
    c.light = shadows ? mix3(a.light[v], b.light[v]) : mix3(a.poly, b.poly);
    c.light_scale = shadows ? mix(a.light_scale[v], b.light_scale[v]) : mix(a.poly_scale, b.poly_scale);
    c.min_shadow = mix3(a.min_shadow[v], b.min_shadow[v]);
    c.shadow_strength = mix(a.shadow_strength[v], b.shadow_strength[v]);
    c.shadow_ao = mix(a.shadow_ao, b.shadow_ao);
    c.world_ao = mix(a.world_ao, b.world_ao);
    return c;
}

float sun_strength(float rain_weight, float sun_height) {
    const float r = std::clamp(rain_weight * 0.8333f, 0.0f, 1.0f);
    const float n = sun_height < 0.0f ? 0.6f : 1.0f;
    return (1.0f - r) * n + r * 0.4f;
}

int sky_texture_frame(bool night_source, uint32_t day, float sky_time, int frames) {
    const float value = float(day) - 1.0f + sky_time + (night_source ? 0.0f : 0.5f);
    const int frame = int(value) % std::max(frames, 1);
    return std::max(frame, 0);
}

int sky_day_variant(float minutes_of_day, uint32_t day, const SkyTextureFrames& frames) {
    const float t = sky_time(minutes_of_day);
    float f = 0;
    const size_t k = preset_index(t, &f);
    const LayerChoice choice = choose_layer(t, k, f, 1, day, frames);
    return choice.day_source && choice.texture != SkyTexture::None ? choice.frame : 0;
}

SkyDomeFrame sky_dome_frame(const SkyState& sky, float minutes_of_day, const Vec3& background, uint32_t day,
                            const SkyTextureFrames& frames, bool smooth) {
    const float t = sky_time(minutes_of_day);
    float f = 0;
    const size_t k = preset_index(t, &f);
    const bool night = t >= 0.25f && t <= 0.75f;
    SkyDomeFrame frame;
    for (int layer = 0; layer < 2; ++layer) {
        const LayerChoice choice = choose_layer(t, k, f, layer, day, frames);
        SkyLayerFrame& out = frame.layers[layer];
        out.texture = choice.texture;
        out.frame = choice.frame;
        out.visible = choice.alpha > 0 && choice.texture != SkyTexture::None;
        if (!night) {
            const float base = layer == 0 ? 0.0f : 0.1f;
            const float scale = layer == 0 ? 1.0e-6f : 1.0e-5f;
            const Vec2 speed{kLayerSpeedGothic2.x * choice.source->speed, kLayerSpeedGothic2.y * choice.source->speed};
            out.scroll_per_ms = Vec2{(base + speed.x) * scale, (base + speed.y) * scale};
        }
        out.color = layer_color(sky.clouds, layer, t, smooth);
    }
    const Vec3 bg{background.x * 255.0f, background.y * 255.0f, background.z * 255.0f};
    const bool dusk = t >= 0.25f && t <= 0.3f;
    const float dusk_weight = smooth ? window(t, 0.25f, 0.3f, kSkyBlend) : (dusk ? 1.0f : 0.0f);
    const Vec3 bottom = mix(Vec3{bg.x * 10.0f, bg.y * 10.0f, bg.z * 8.0f}, Vec3{bg.x * 20.0f, bg.y * 20.0f, bg.z * 2.0f}, dusk_weight);
    const Vec3 top{bg.x * 0.4f - 25.0f, bg.y * 0.7f - 25.0f, bg.z * 0.9f - 25.0f};
    auto horizon = [&](float v) { return smooth ? soft_byte(v) : clamp_byte(v); };
    frame.horizon = scaled(Vec3{horizon(bottom.x), horizon(bottom.y), horizon(bottom.z)});
    frame.zenith = scaled(Vec3{clamp_byte(top.x), clamp_byte(top.y), clamp_byte(top.z)});
    return frame;
}

bool load_sky_dome(std::span<const std::byte> data, SkyDomeMesh& mesh, float drop, std::string* error) {
    ProtoMesh proto;
    if (data.empty() || !parse_proto_mesh(data, proto, error) || proto.positions.empty()) {
        if (error && error->empty()) *error = "no sky dome mesh";
        return false;
    }
    Vec3 lo{1e30f, 1e30f, 1e30f};
    Vec3 hi{-1e30f, -1e30f, -1e30f};
    for (const Vec3& p : proto.positions) {
        lo = Vec3{std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = Vec3{std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    const float radius = 0.5f * std::min({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
    if (radius <= 0) {
        if (error) *error = "flat sky dome mesh";
        return false;
    }
    const float scale = kSkyDomeRadius / radius;
    const float height = hi.y - lo.y;
    mesh = SkyDomeMesh{};
    for (const ProtoSubmesh& sub : proto.submeshes) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (const ProtoWedge& wedge : sub.wedges) {
            const Vec3& p = proto.positions[wedge.vertex];
            mesh.vertices.push_back(SkyDomeVertex{Vec3{p.x * scale, p.y * scale - drop, p.z * scale}, wedge.uv,
                                                  (p.y - lo.y) / height});
        }
        for (const auto& triangle : sub.triangles) {
            for (uint16_t index : triangle) mesh.indices.push_back(base + index);
        }
    }
    mesh.uv_map = fit_dome_uv(mesh.vertices);
    return !mesh.indices.empty();
}

std::array<float, 6> fit_dome_uv(const std::vector<SkyDomeVertex>& vertices) {
    std::array<float, 6> map{};
    if (vertices.size() < 3) return map;
    double mx = 0, mz = 0, mu = 0, mv = 0;
    for (const SkyDomeVertex& v : vertices) {
        mx += v.position.x;
        mz += v.position.z;
        mu += v.uv.x;
        mv += v.uv.y;
    }
    const double n = double(vertices.size());
    mx /= n;
    mz /= n;
    mu /= n;
    mv /= n;
    double xx = 0, xz = 0, zz = 0, ux = 0, uz = 0, vx = 0, vz = 0;
    for (const SkyDomeVertex& v : vertices) {
        const double x = v.position.x - mx;
        const double z = v.position.z - mz;
        xx += x * x;
        xz += x * z;
        zz += z * z;
        ux += (v.uv.x - mu) * x;
        uz += (v.uv.x - mu) * z;
        vx += (v.uv.y - mv) * x;
        vz += (v.uv.y - mv) * z;
    }
    const double det = xx * zz - xz * xz;
    if (std::abs(det) < 1e-12) return map;
    const double a = (ux * zz - uz * xz) / det;
    const double b = (uz * xx - ux * xz) / det;
    const double d = (vx * zz - vz * xz) / det;
    const double e = (vz * xx - vx * xz) / det;
    map = {float(a), float(b), float(mu - a * mx - b * mz), float(d), float(e), float(mv - d * mx - e * mz)};
    return map;
}

Vec3 sky_dome_gradient(const SkyDomeFrame& frame, float height) {
    const float w = 1.0f - std::cos(std::clamp(height, 0.0f, 1.0f) * kPi * 0.5f);
    return mix(frame.horizon, frame.zenith, w);
}

float fog_altitude(float camera_y, float world_min_y, float world_max_y) {
    const float height = world_max_y - world_min_y;
    const float low = world_min_y + 0.5f * height;
    const float high = world_min_y + 0.7f * height;
    if (high <= low) return 0;
    return std::clamp((camera_y - low) / (high - low), 0.0f, 1.0f);
}

float fog_density(const SkyState& sky, float altitude) { return std::max(altitude, sky.fog_distance); }

float planet_alpha(float alpha, float height, float density, float rain_weight, bool gothic1) {
    (void)gothic1;
    const float faded = alpha - (1.0f - height) * density;
    return std::max(faded * (1.0f - std::clamp(rain_weight, 0.0f, 1.0f)), 0.0f);
}

FogState fog_state(const SkyState& sky, float far_z, float rain_weight, float altitude, bool gothic1,
                   const Vec3* override_color) {
    const float density = fog_density(sky, altitude);
    const float w = std::clamp(rain_weight, 0.0f, 1.0f);
    FogState fog;
    fog.end = far_z * (0.4f + 0.6f * (1.0f - density));
    fog.start = 0.3f * fog.end;
    if (gothic1) {
        fog.start *= 1.0f - w;
        if (fog.end > 7500.0f) fog.end = 7500.0f + (fog.end - 7500.0f) * (1.0f - w);
    } else {
        fog.start += (-2500.0f - fog.start) * w;
    }
    const Vec3 color = override_color ? *override_color : Vec3{sky.fog.x * 255.0f, sky.fog.y * 255.0f, sky.fog.z * 255.0f};
    const float grey = std::min(override_color ? color.x * 0.299f + color.y * 0.587f + color.z * 0.114f : color.x, 120.0f);
    const Vec3 tinted = mix(color, Vec3{grey, grey, grey}, 0.5f * density);
    fog.color = scaled(mix(tinted, Vec3{grey, grey, grey}, w));
    return fog;
}

SkyPlaneFrame sky_plane_frame(const SkyState& sky, float minutes_of_day, uint32_t day, const SkyTextureFrames& frames,
                              double time_ms, float rain_weight, const FogState& fog, float density, bool smooth) {
    const float t = sky_time(minutes_of_day);
    float f = 0;
    const size_t k = preset_index(t, &f);
    const float rain = std::clamp(rain_weight, 0.0f, 1.0f);
    const long rain_alpha = std::min(2 * std::lround(rain * 255.0f), 255L);
    SkyPlaneFrame frame;
    for (int layer = 0; layer < 2; ++layer) {
        const LayerChoice choice = choose_layer(t, k, f, layer, day, frames);
        SkyPlaneLayer& out = frame.layers[layer];
        out.texture = choice.texture;
        out.frame = choice.frame;
        out.visible = choice.alpha > 0 && choice.texture != SkyTexture::None && rain_alpha < 255;
        out.alpha = float(choice.alpha) / 255.0f;
        out.opaque = choice.alpha >= 255;
        out.tiling = choice.source->scale * kSkyPlaneTiling;
        if (layer != 0 || t < 0.25f || t > 0.75f) {
            const float speed = choice.source->speed * 1.0e-5f;
            out.offset = Vec2{wrap_offset(time_ms, kLayerSpeedGothic1.x * speed), wrap_offset(time_ms, kLayerSpeedGothic1.y * speed)};
        }
        out.color = layer_color(sky.clouds, layer, t, smooth);
    }
    frame.rain.visible = rain_alpha > 0;
    frame.rain.alpha = float(rain_alpha) / 255.0f;
    frame.rain.opaque = rain_alpha >= 255;
    frame.rain.tiling = kSkyRainTiling;
    frame.rain.offset = Vec2{wrap_offset(time_ms, kRainCloudSpeed.x), wrap_offset(time_ms, kRainCloudSpeed.y)};
    frame.rain.color = sky.clouds;
    const float a = 0.5f * std::min(1.5f * fog.end, 40000.0f);
    const float b = 0.5f * std::max(1.5f * fog.start, 10000.0f);
    const float x = b + (a - b) * (1.0f - density);
    frame.fog_start = rain > 0 ? 0.1f * x : 0.25f * x;
    frame.fog_end = rain > 0 ? 0.8f * x : x;
    return frame;
}

}
