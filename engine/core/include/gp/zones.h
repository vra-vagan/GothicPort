#pragma once

#include "gp/geometry.h"
#include "gp/math.h"
#include "gp/vob.h"

#include <vector>

namespace gp {

struct FogZone {
    Aabb box;
    float range = 0;
    float inner = 0;
    Vec3 color;
    bool fade_sky = false;
    bool override_color = false;
};

struct FarPlaneZone {
    Aabb box;
    float far_z = 0;
    float inner = 0;
};

struct WorldZones {
    std::vector<FogZone> fog;
    std::vector<FarPlaneZone> far_planes;
    float default_fog_range = -1;
    float default_vob_far = -1;
};

struct ZoneState {
    float fog_range = 0;
    float vob_far = 0;
    bool override_color = false;
    Vec3 color;
    float sky_scale = 1;
};

constexpr float kSkyFarZ = 60000.0f;
constexpr float kWorldVobFarZ = 5000.0f;
constexpr float kCameraFarClipMargin = 500.0f;

WorldZones collect_zones(const std::vector<Vob>& vobs, bool gothic1 = false);
float zone_weight(const Aabb& box, const Vec3& camera);
float sinus_ease(float x);
ZoneState evaluate_zones(const WorldZones& zones, const Vec3& camera, const Vec3& background);
float approx_length(const Vec3& v);
float vob_size_factor(const Aabb& box);
float vob_render_alpha(float distance, float size_factor, float vob_scale, float camera_far, float vob_far, bool gothic1);
float sight_scale(int sight_value);
float vob_far_scale(float ini_value, bool gothic1);

}
