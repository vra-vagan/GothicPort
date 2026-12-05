#pragma once

#include "gp/math.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct SkySettings {
    std::array<Vec3, 4> day_colors{Vec3{82, 109, 198}, Vec3{255, 255, 0}, Vec3{18, 16, 60}, Vec3{134, 104, 125}};
    std::array<Vec3, 4> old_world_colors{Vec3{90, 80, 80}, Vec3{90, 80, 80}, Vec3{90, 80, 80}, Vec3{90, 80, 80}};
    bool sky_dome = true;
    std::string sun = "UNSUN5.TGA";
    std::string moon = "MOON.TGA";
    float sun_size = 200;
    float moon_size = 400;
    float sun_alpha = 230;
    float moon_alpha = 255;
    bool weather = true;
    bool wind = true;
    float wind_cycle_time = 4;
    float wind_cycle_time_var = 2;
    float wind_strength = 70;
    float wind_strength_var = 40;
    float wind_angle_velo = 0.9f;
    float wind_angle_velo_var = 0.8f;
    float rain_wind_scale = 0.003f;
    std::string env_map = "ZFLARE1.TGA";
    std::string water_env_map = "CLOUDENV_BRIGHT.TGA";
    int sight_value = 4;
    float vob_far_clip_scale = -1;
    float model_detail = 0.5f;
};

struct SkyState {
    Vec3 sky;
    Vec3 fog;
    Vec3 clouds{1, 1, 1};
    Vec3 light{1, 1, 1};
    float fog_distance = 0;
    float day_layers = 1;
    float night_layers = 0;
    float sun_alpha = 0;
    float moon_alpha = 0;
    Vec3 sun_direction{0, 1, 0};
    Vec3 sun_light{0, 1, 0};
    Vec3 moon_light{0, 1, 0};
    Vec3 moon_direction{0, -1, 0};
    Vec3 sun_color{1, 1, 1};
    Vec3 moon_color{1, 1, 1};
    float sun_material = 1;
    float moon_material = 1;
};

struct SkyPlanet {
    Vec3 direction;
    Vec3 color;
    float alpha = 0;
};

constexpr float kSkyPlanetHidden = -0.3f;
constexpr float kOldWorldSunAlpha = 50.0f;

SkyPlanet sky_planet(float sky_time, bool moon);

struct SunComposite {
    Vec3 light{1, 1, 1};
    float light_scale = 1;
    Vec3 min_shadow{1, 1, 1};
    float shadow_strength = 0.5f;
    float shadow_ao = 0.6f;
    float world_ao = 0.6f;
};

SunComposite sun_composite(float minutes_of_day, int variant, bool shadows);
float sun_strength(float rain_weight, float sun_height);

struct TonedSkySlot {
    Vec3 sky0;
    Vec3 sky1;
    Vec3 light0;
    Vec3 light1;
    float gradient[4] = {0, 0, 0, 0};
    float color[4] = {1, 1, 1, 1};
    float horizon = 1;
};

struct TonedSkyFrame {
    TonedSkySlot slots[3];
    Vec3 fog0;
    Vec3 fog1;
    float density = 0;
    float fog_distance = 0;
};

TonedSkyFrame toned_sky(float minutes_of_day, int variant, float rain_weight);

enum class SkyTexture : int { None = -1, Day0 = 0, Day1 = 1, Night0 = 2, Night1 = 3 };

using SkyTextureFrames = std::array<int, 4>;

struct SkyLayerFrame {
    SkyTexture texture = SkyTexture::None;
    int frame = 0;
    bool visible = false;
    Vec2 scroll_per_ms;
    Vec3 color{1, 1, 1};
};

struct SkyDomeFrame {
    std::array<SkyLayerFrame, 2> layers;
    Vec3 horizon;
    Vec3 zenith;
};

struct SkyDomeVertex {
    Vec3 position;
    Vec2 uv;
    float height = 0;
};

struct SkyDomeMesh {
    std::vector<SkyDomeVertex> vertices;
    std::vector<uint32_t> indices;
    std::array<float, 6> uv_map{};
};

std::array<float, 6> fit_dome_uv(const std::vector<SkyDomeVertex>& vertices);

struct SkyPlaneLayer {
    SkyTexture texture = SkyTexture::None;
    int frame = 0;
    bool visible = false;
    bool opaque = false;
    float alpha = 0;
    float tiling = 1;
    Vec2 offset;
    Vec3 color{1, 1, 1};
};

struct SkyPlaneFrame {
    std::array<SkyPlaneLayer, 2> layers;
    SkyPlaneLayer rain;
    float fog_start = 0;
    float fog_end = 0;
};

constexpr float kSkyPlaneHeight = 1000.0f;
constexpr float kSkyPlaneExtent = 50000.0f;
constexpr float kSkyPlaneTiling = 20.0f;
constexpr float kSkyRainTiling = 30.0f;
constexpr int kSkyMaxTextureFrames = 8;
constexpr float kSkyDomeRadius = 10.0f;
constexpr float kSkyColorLayerDrop = 5.0f;

bool load_sky_dome(std::span<const std::byte> data, SkyDomeMesh& mesh, float drop = 0, std::string* error = nullptr);

struct FogState {
    Vec3 color;
    float start = 0;
    float end = 0;
};

bool read_sky_settings(const std::string& game_dir, SkySettings& settings);
bool gothic_ini_value(const std::string& game_dir, const std::string& section, const std::string& key, std::string& value);
bool gothic_ini_bool(const std::string& game_dir, const std::string& section, const std::string& key, bool fallback);
bool set_gothic_ini_value(const std::string& game_dir, const std::string& section, const std::string& key,
                          const std::string& value, std::string* error = nullptr);
float sky_time(float minutes_of_day);
SkyState sky_state(const SkySettings& settings, float minutes_of_day, bool old_world = false, int day_variant = 0,
                   bool smooth = false);
std::string sky_layer_texture(const std::string& world_file, bool night, int layer, int frame = 0);
float fog_altitude(float camera_y, float world_min_y, float world_max_y);
int sky_texture_frame(bool night_source, uint32_t day, float sky_time, int frames);
int sky_day_variant(float minutes_of_day, uint32_t day, const SkyTextureFrames& frames);
SkyDomeFrame sky_dome_frame(const SkyState& sky, float minutes_of_day, const Vec3& background, uint32_t day = 0,
                            const SkyTextureFrames& frames = {1, 1, 1, 1}, bool smooth = false);
Vec3 sky_dome_gradient(const SkyDomeFrame& frame, float height);
float fog_density(const SkyState& sky, float altitude);
float planet_alpha(float alpha, float height, float density, float rain_weight, bool gothic1);
FogState fog_state(const SkyState& sky, float far_z, float rain_weight = 0, float altitude = 0, bool gothic1 = false,
                   const Vec3* override_color = nullptr);
SkyPlaneFrame sky_plane_frame(const SkyState& sky, float minutes_of_day, uint32_t day, const SkyTextureFrames& frames,
                              double time_ms, float rain_weight, const FogState& fog, float density, bool smooth = false);

}
