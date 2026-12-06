#pragma once

#include "gp/math.h"
#include "gp/sky.h"
#include "gp/texture.h"

#include <string_view>
#include <vector>

namespace gp {

constexpr float kBloomThreshold = 0.85f;
constexpr float kBloomKnee = 0.3f;
constexpr float kBloomHaze = 0.075f;
constexpr float kBloomSkyThreshold = 1.4f;
constexpr float kToneShoulder = 0.9f;
constexpr float kEmissiveBoost = 1.0f;
constexpr float kSunGlow = 0.35f;
constexpr float kMoonGlow = 0.22f;
constexpr float kShaftStrength = 1.4f;
constexpr float kShaftDecay = 0.97f;
constexpr float kShaftDensity = 1.0f;
constexpr const char* kGlowTexture = "*GLOW";
constexpr const char* kMilkyWayTexture = "*MILKYWAY";
constexpr uint32_t kMilkyWayWidth = 1024;
constexpr uint32_t kMilkyWayHeight = 512;
constexpr const char* kStarDustTexture = "*STARDUST";
constexpr uint32_t kStarDustSize = 512;
constexpr const char* kDetailGrainTexture = "*DETAILGRAIN";
constexpr uint32_t kDetailGrainSize = 256;
constexpr uint32_t kGlowTextureSize = 64;
constexpr float kHaloAlpha = 0.35f;
constexpr float kLeafTranslucency = 1.5f;
constexpr float kHaloFlameRadius = 150.0f;
constexpr const char* kWaterNormalTexture = "*WATERNORMAL";
constexpr uint32_t kWaterNormalSize = 256;
constexpr const char* kWaterDetailTexture = "*WATERDETAIL";
constexpr uint32_t kWaterDetailSize = 256;
constexpr const char* kWaterRippleTexture = "*WATERRIPPLE";
constexpr uint32_t kWaterRippleSize = 512;
constexpr float kWaterRippleSlope = 0.4f;

struct GraphicsSettings {
    bool enhanced = true;
    float view_distance = 1.5f;
    bool smooth_lighting = true;
    bool anisotropic = true;
    bool smooth_light_animation = true;
    bool msaa = true;
    bool upscale = true;
    float render_scale = 0.67f;
    bool lens_flare_rings = true;
    bool shooting_star_trails = true;
    bool soft_particles = true;
    bool deferred_lighting = true;
    bool toned_sky = true;
    bool toned_fog = true;
    bool hdr = true;
    float bloom = 1.0f;
    bool atmosphere = true;
    bool light_shafts = true;
    bool light_halos = true;
    bool color_grading = true;
    bool water = true;
    bool water_reflections = true;
    bool water_ripples = true;
    bool terrain_smoothing = true;
    bool smooth_texture_animation = true;
    bool smooth_sky = true;
    bool ground_blend = true;
    bool round_objects = true;
    bool interior_light = true;
    bool bicubic_lightmaps = true;
    bool ssao = true;
    bool shadows = true;
    bool heat_distortion = true;
    bool replace_baked_shadows = true;
    bool fire_shadows = true;
    bool wind_sway = true;
    bool ground_mist = true;
    bool character_smoothing = true;
    bool distance_blur = true;
    bool foliage_translucency = true;
    bool enhanced_sky = true;
    bool cloud_lighting = true;
    bool wet_surfaces = true;
    bool lightning = true;
    bool detail_texture = true;
    bool triplanar = true;
    bool normal_maps = true;
    bool sun_model = true;
    bool occlusion_culling = true;
};

struct GraphicsItem {
    const char* key;
    const char* label;
    bool GraphicsSettings::* flag;
    bool gothic1_only;
};

const std::vector<GraphicsItem>& graphics_items();
bool graphics_item_on(const GraphicsSettings& settings, const GraphicsItem& item);
void set_graphics_item(GraphicsSettings& settings, const GraphicsItem& item, bool on);
void turn_graphics_items_off(GraphicsSettings& settings, std::string_view list);
GraphicsSettings effective_graphics(const GraphicsSettings& settings);
GraphicsSettings graphics_from_environment(bool enhanced = false, bool native_resolution = false,
                                           std::string_view off = {}, float view_distance = 0.0f);
bool same_graphics(const GraphicsSettings& a, const GraphicsSettings& b);
struct ColorGrade {
    float saturation = 1;
    float contrast = 0;
    float warmth = 0;
    float vignette = 0;
};

ColorGrade color_grade(const SkyState& sky, float rain_weight);

struct AtmosphereGlow {
    Vec3 sun;
    Vec3 moon;
};

AtmosphereGlow atmosphere_glow(const SkyState& sky, float rain_weight);
Image glow_texture(uint32_t size);
Image milky_way_texture(uint32_t width, uint32_t height);
Image star_dust_texture(uint32_t size);
Image detail_grain_texture(uint32_t size);
constexpr uint32_t kReliefMaxSize = 128;
Image relief_map(const Image& albedo, uint32_t max_size = kReliefMaxSize);
Image water_normal_texture(uint32_t size);
Image water_detail_texture(uint32_t size);
Image water_ripple_texture(uint32_t size);
bool is_generated_texture(std::string_view name);
bool generated_texture(std::string_view name, Image& out);

}
