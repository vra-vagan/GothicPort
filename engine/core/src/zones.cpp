#include "gp/zones.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kVisualFarClip = 50000.0f;
constexpr float kVisualFadeStart = 49000.0f;
constexpr float kSmallVolume = 125000.0f;
constexpr float kLargeVolume = 1.0e9f;

bool contains(const Aabb& box, const Vec3& p) {
    return !box.empty() && p.x >= box.min.x && p.x <= box.max.x && p.y >= box.min.y && p.y <= box.max.y &&
           p.z >= box.min.z && p.z <= box.max.z;
}

float active_weight(const Aabb& box, float inner, const Vec3& camera) {
    const float w = zone_weight(box, camera);
    if (w < inner) return 0;
    return (w - inner) / (1.0f - inner);
}

float luminance(const Vec3& c) { return c.x * 0.299f + c.y * 0.587f + c.z * 0.114f; }

}

WorldZones collect_zones(const std::vector<Vob>& vobs, bool gothic1) {
    WorldZones zones;
    for (const Vob& vob : vobs) {
        const ZoneInfo& z = vob.zone;
        if (vob.class_name.starts_with("zCZoneZFogDefault")) {
            if (zones.default_fog_range < 0) zones.default_fog_range = z.fog_range;
        } else if (vob.class_name.starts_with("zCZoneZFog")) {
            FogZone fog{vob.bbox, z.fog_range, z.inner_range, z.fog_color, false, false};
            if (!gothic1) {
                fog.fade_sky = z.fade_out_sky;
                fog.override_color = z.override_color;
            }
            zones.fog.push_back(fog);
        } else if (vob.class_name.starts_with("zCZoneVobFarPlaneDefault")) {
            if (zones.default_vob_far < 0) zones.default_vob_far = std::max(z.vob_far_plane, 0.0f);
        } else if (vob.class_name.starts_with("zCZoneVobFarPlane")) {
            zones.far_planes.push_back(FarPlaneZone{vob.bbox, z.vob_far_plane, z.inner_range});
        }
    }
    return zones;
}

float approx_length(const Vec3& v) {
    float d[3] = {std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)};
    std::sort(d, d + 3);
    return d[2] * 0.9375f + (d[0] + d[1]) * 0.375f;
}

float zone_weight(const Aabb& box, const Vec3& camera) {
    if (box.empty()) return 0;
    const Vec3 center = box.center();
    const Vec3 half{(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f, (box.max.z - box.min.z) * 0.5f};
    if (half.x <= 0 || half.y <= 0 || half.z <= 0) return 0;
    const Vec3 d{(camera.x - center.x) / half.x, (camera.y - center.y) / half.y, (camera.z - center.z) / half.z};
    return std::min(approx_length(d), 1.0f);
}

float vob_size_factor(const Aabb& box) {
    if (box.empty()) return 0.5f;
    const Vec3 e = box.extent();
    const float volume = e.x * e.y * e.z;
    if (volume >= kLargeVolume) return 1.0f;
    const float t = volume < kSmallVolume ? 0.0f : (volume - kSmallVolume) / (kLargeVolume - kSmallVolume);
    return (t + 1.0f) * 0.5f;
}

float vob_render_alpha(float distance, float size_factor, float vob_scale, float camera_far, float vob_far, bool gothic1) {
    float far = 0;
    float fade = 0;
    if (gothic1) {
        far = std::min(vob_far * size_factor, kVisualFarClip);
        fade = std::min(far * 0.9f, kVisualFadeStart);
    } else if (vob_scale == 1.0f) {
        far = std::min({camera_far * size_factor, vob_far * size_factor, kVisualFarClip});
        fade = std::min(far * 0.9f, kVisualFadeStart);
    } else {
        far = std::min(camera_far * size_factor, vob_far * vob_scale * size_factor);
        fade = far * 0.9f;
    }
    if (distance > far) return 0;
    if (distance <= fade) return 1;
    return (far - distance) / (far - fade);
}

float sinus_ease(float x) { return (std::sin(x * kPi - kPi * 0.5f) + 1.0f) * 0.5f; }

ZoneState evaluate_zones(const WorldZones& zones, const Vec3& camera, const Vec3& background) {
    ZoneState state;
    const float brightness = std::clamp(luminance(background) / 255.0f * 3.0f, 0.1f, 1.0f);
    const float fog_default = zones.default_fog_range >= 0 ? zones.default_fog_range : kSkyFarZ;
    float range_sum = 0;
    int count = 0;
    float fade_sum = 0;
    int fade_count = 0;
    Vec3 color_sum;
    float color_weight = 0;
    int override_count = 0;
    for (const FogZone& zone : zones.fog) {
        if (!contains(zone.box, camera)) continue;
        const float w = active_weight(zone.box, zone.inner, camera);
        range_sum += zone.range + (fog_default - zone.range) * w;
        ++count;
        if (zone.fade_sky) {
            fade_sum += w;
            ++fade_count;
        }
        if (zone.override_color) {
            const float k = 1.0f - w;
            color_sum = Vec3{color_sum.x + zone.color.x * k, color_sum.y + zone.color.y * k,
                             color_sum.z + zone.color.z * k};
            color_weight += k;
            ++override_count;
        }
    }
    state.fog_range = count > 0 ? range_sum / float(count) : fog_default;
    if (override_count > 0) {
        const float n = float(override_count);
        const Vec3 target{color_sum.x * brightness / n, color_sum.y * brightness / n, color_sum.z * brightness / n};
        const float t = sinus_ease(color_weight / n);
        state.override_color = true;
        state.color = Vec3{background.x + (target.x - background.x) * t, background.y + (target.y - background.y) * t,
                           background.z + (target.z - background.z) * t};
    }
    state.sky_scale = fade_count > 0 ? sinus_ease(fade_sum / float(fade_count)) : 1.0f;

    const float far_default = zones.default_vob_far >= 0 ? zones.default_vob_far : kWorldVobFarZ;
    float far_sum = 0;
    int far_count = 0;
    for (const FarPlaneZone& zone : zones.far_planes) {
        if (!contains(zone.box, camera)) continue;
        const float w = active_weight(zone.box, zone.inner, camera);
        far_sum += zone.far_z + (far_default - zone.far_z) * w;
        ++far_count;
    }
    state.vob_far = std::max(far_count > 0 ? far_sum / float(far_count) : far_default, 0.0f);
    return state;
}

float sight_scale(int sight_value) {
    const int percent = std::clamp((sight_value * 5 + 5) * 4, 20, 300);
    return float(percent) * 0.01f;
}

float vob_far_scale(float ini_value, bool gothic1) {
    const float value = std::clamp(ini_value < 0 ? (gothic1 ? 1.0f : 4.0f) : ini_value, 0.0001f, 1.0e7f);
    return gothic1 ? value : 0.4f + value * 0.22142857f;
}

}
