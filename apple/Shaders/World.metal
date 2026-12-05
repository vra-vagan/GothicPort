#include <metal_stdlib>
using namespace metal;

struct VertexIn {
    float3 position [[attribute(0)]];
    float2 uv [[attribute(1)]];
    float4 color [[attribute(2)]];
    float2 lightmap_uv [[attribute(3)]];
    ushort lightmap_layer [[attribute(4)]];
    ushort flags [[attribute(5)]];
    float4 normal [[attribute(6)]];
    float2 uv2 [[attribute(7)]];
    float4 sunlit [[attribute(8)]];
};

struct FrameUniforms {
    float4x4 view_projection;
    float4 camera_position;
    float4 fog_color;
    float4 fog_range;
    float4 light_scale;
    float4 camera_right;
    float4 camera_up;
    float4 camera_forward;
    float4 daylight;
    float4 wind;
    float4 enhanced;
    float4 sun_direction;
    float4 sun_glow;
    float4 sky_zenith;
    float4 moon_direction;
    float4 water_plane;
    float4 viewport;
    float4 underwater;
    float4x4 shadow_matrix[2];
    float4 shadow;
    float4 restore;
    float4 sway;
    float4 mist;
    float4 mist_map;
    float4 sky_params;
    float4 sky_low;
    float4 sky_high;
    float4 weather;
    float4 roof_map;
    float4 texturing;
    float4 sun_light;
    float4 sky_light;
    float4 baked_sun;
    float4 sun_aim;
    float4 water_deep;
    float4 water_light;
    float4 water_sun;
    float4 projection;
    float4 toned_fog0;
    float4 toned_fog1;
    float4 toned_fog_params;
    float4 toned_light;
    float4 pushers[16];
    float4 wave_area;
};

constant float3 kLuma = float3(0.299, 0.587, 0.114);
constant float kBakedGraze = 0.18;
constant float kSkyUp = 0.45;

static float3 split_baked(float3 color, float3 sunlit, float3 normal, constant FrameUniforms& frame,
                          thread float2& sun_mix) {
    const float amb_lum = frame.sky_light.w;
    const float sun_lum = frame.baked_sun.w;
    const float lum_s = dot(sunlit, kLuma);
    const float lum_c = dot(color, kLuma);
    const float sun_full = max(lum_s - amb_lum, 0.0);
    const float facing = max(dot(normal, frame.baked_sun.xyz), kBakedGraze);
    sun_mix.x = saturate(sun_full / max(sun_lum * facing, 0.001));
    sun_mix.y = sun_full > 0.001 ? saturate((lum_c - amb_lum) / sun_full) : 0.0;
    return sunlit * saturate(amb_lum / max(lum_s, 0.001));
}

static float3 sky_ambient(float3 normal, float actor, constant FrameUniforms& frame) {
    return frame.sky_light.rgb * (1.0 + kSkyUp * normal.y * actor);
}

static float3 baked_light(float3 color, float3 sunlit, float3 normal, float restored, constant FrameUniforms& frame,
                          thread float2& sun_mix) {
    const float3 ambient = split_baked(color, sunlit, normal, frame, sun_mix);
    return mix(mix(color, sunlit, restored), ambient, frame.sun_light.w) * frame.light_scale.x;
}

static float3 sun_lighting(float3 ambient, float2 sun_mix, float3 normal, float cover, float visible, float actor,
                           constant FrameUniforms& frame) {
    const float valid = frame.shadow.x > 0.0 ? cover : 0.0;
    const float lit = mix(sun_mix.y, visible, valid);
    const float facing = max(dot(normal, frame.sun_aim.xyz), 0.0);
    return ambient * sky_ambient(normal, actor, frame) + frame.sun_light.rgb * (facing * sun_mix.x * lit);
}

static float restore_weight(float d, constant FrameUniforms& frame) {
    return frame.restore.x * (1.0 - smoothstep(frame.restore.y, frame.restore.z, d));
}

constant float kWaterFogMix = 0.30;
constant float kWaterFogRain = 0.15;

static float water_classic_alpha(float3 world, float3 normal, constant FrameUniforms& frame) {
    const float3 to_camera = frame.camera_position.xyz - world;
    const float depth = dot(-to_camera, frame.camera_forward.xyz);
    const float reach = frame.water_deep.x;
    const float fade = depth < reach ? saturate(2.0 - 2.0 * depth / reach) : 0.0;
    const float angle = acos(saturate(abs(dot(normal, normalize(to_camera))))) * 57.2957795;
    return fade * clamp(3.0 * angle, 90.0, 255.0) / 255.0;
}

static float3 underwater_color(float3 view, constant FrameUniforms& frame) {
    const float day = saturate(dot(frame.daylight.rgb, float3(0.3, 0.59, 0.11)));
    return mix(float3(0.0, 0.05, 0.08), float3(0.10, 0.34, 0.40), smoothstep(-0.4, 0.9, view.y)) * (0.25 + 0.75 * day);
}

static float3 underwater_absorb(float3 rgb, float dist) {
    return rgb * exp(-float3(0.0006, 0.00025, 0.0002) * dist);
}

static float underwater_path(float3 origin, float3 dir, float dist, float surface) {
    return dir.y > 0.0001 ? min(dist, max(surface - origin.y, 0.0) / dir.y) : dist;
}


static float glow_angle(float3 dir, float3 axis) {
    return sqrt(max(2.0 * (1.0 - clamp(dot(dir, axis), -1.0, 1.0)), 0.0));
}

static float3 sun_scatter(float3 dir, float3 sun, float3 color) {
    const float angle = glow_angle(dir, sun);
    return color * (0.55 * exp(-angle / 0.12) + 0.45 * exp(-angle / 0.6));
}

constant float kSkyChroma = 0.75;
constant float kSkyKnee = 0.8;
constant float kSkyFogStructure = 0.6;

static float sky_gradient(float elevation, float band) {
    return 1.0 - exp(-max(elevation, 0.0) / max(band, 1e-3));
}

static float3 sky_relative_with(float3 dir, float4 params, texture2d<float> view, sampler s, float3 zenith,
                                float3 horizon) {
    const float elevation = asin(clamp(dir.y, 0.05, 1.0));
    const float azimuth = atan2(dir.z, dir.x) - params.x;
    const float2 uv = float2(fract(azimuth * 0.15915494 + 0.5), sqrt(elevation * 0.63661977));
    const float3 p = view.sample(s, uv).rgb;
    const float3 base = max(mix(horizon, zenith, sky_gradient(elevation, params.w)), float3(1e-12));
    const float3 luminance = float3(0.2126, 0.7152, 0.0722);
    const float ratio = max(dot(p, luminance), 1e-12) / max(dot(base, luminance), 1e-12);
    const float3 chroma = clamp(p / base / ratio, 0.25, 4.0);
    const float3 rel = ratio * (1.0 + kSkyKnee) / (ratio + kSkyKnee) * mix(float3(1.0), chroma, kSkyChroma);
    return mix(rel, float3(1.0), params.y);
}


constant float2 kSkyTableSize = float2(192.0, 160.0);
constant float kSkyRows = 128.0;
constant float kSkyFogCells = 32.0;
constant float kSkyBelow = 0.08;
constant float kSkyBelowElevation = 0.1;

static float sky_table_row(float elevation) {
    return elevation >= 0.0 ? kSkyBelow + (1.0 - kSkyBelow) * sqrt(elevation * 0.63661977)
                            : kSkyBelow * (1.0 - saturate(-elevation / kSkyBelowElevation));
}

static float sky_table_elevation(float row) {
    return row >= kSkyBelow ? pow((row - kSkyBelow) / (1.0 - kSkyBelow), 2.0) * 1.5707963
                            : -kSkyBelowElevation * (1.0 - row / kSkyBelow);
}

static float3 sky_fog_fast(float3 view_dir, constant FrameUniforms& frame, texture2d<float> table, sampler s) {
    const float2 flat = view_dir.xz * rsqrt(max(dot(view_dir.xz, view_dir.xz), 1e-8));
    const float2 cell = clamp(flat * 0.5 + 0.5, 0.5 / kSkyFogCells, 1.0 - 0.5 / kSkyFogCells);
    const float2 uv = float2(cell.x * kSkyFogCells, kSkyRows + cell.y * kSkyFogCells) / kSkyTableSize;
    return frame.fog_color.rgb * table.sample(s, uv).rgb;
}

static float3 sky_color(float3 dir, texture2d<float> table, sampler s) {
    const float row = sky_table_row(asin(clamp(dir.y, -1.0, 1.0)));
    const float v = clamp(row * kSkyRows, 0.5, kSkyRows - 0.5) / kSkyTableSize.y;
    return table.sample(s, float2(atan2(dir.z, dir.x) * 0.15915494 + 0.5, v)).rgb;
}

static float3 moon_halo(float3 dir, float3 moon, float half_size, float3 color) {
    const float angle = glow_angle(dir, moon);
    return color * (0.3 * exp(-angle / max(half_size * 2.0, 0.005)) + 0.12 * exp(-angle / 0.25));
}

constant int kMaxLights = 32;

struct DynamicLights {
    uint4 count;
    float4 position_range[kMaxLights];
    float4 color[kMaxLights];
};

struct PointShadows {
    float4 params;
    float4 strength;
    float4 light[2];
    float4 color[2];
    float4 actors[8];
};

static bool actor_between(float3 p, float3 light, constant PointShadows& points) {
    const float3 ray = light - p;
    const float length2 = max(dot(ray, ray), 1.0);
    const uint count = uint(points.params.w);
    for (uint i = 0; i < count; ++i) {
        const float4 a = points.actors[i];
        const float t = saturate(dot(a.xyz - p, ray) / length2);
        const float3 closest = p + ray * t - a.xyz;
        if (dot(closest, closest) < a.w * a.w) {
            return true;
        }
    }
    return false;
}

constant float kPointSoft = 600.0;

static float point_visibility(float3 p, float3 normal, float3 light, uint slot, constant PointShadows& points,
                              depth2d_array<float> map, sampler compare) {
    const float strength = slot == 1 ? points.strength.x : points.strength.y;
    if (strength <= 0.0) {
        return 1.0;
    }
    const float3 v = p - light;
    const float dist = length(v);
    const float texel = 2.0 * dist * points.params.y * points.params.x;
    const float3 q = p + normal * texel * 1.5 - v / max(dist, 1.0) * texel;
    const float3 d = q - light;
    const float3 a = abs(d);
    const bool x_axis = a.x >= a.y && a.x >= a.z;
    const bool y_axis = !x_axis && a.y >= a.z;
    const float sign = x_axis ? (d.x >= 0.0 ? 1.0 : -1.0) : (y_axis ? (d.y >= 0.0 ? 1.0 : -1.0) : (d.z >= 0.0 ? 1.0 : -1.0));
    const uint face = (x_axis ? 0u : (y_axis ? 2u : 4u)) + (sign > 0.0 ? 0u : 1u);
    const float3 axis = x_axis ? float3(sign, 0.0, 0.0) : (y_axis ? float3(0.0, sign, 0.0) : float3(0.0, 0.0, sign));
    const float3 up = y_axis ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
    const float3 right = normalize(cross(up, axis));
    const float3 above = cross(axis, right);
    const float depth = dot(axis, d);
    if (depth <= 0.0) {
        return 1.0;
    }
    const float far = slot == 1 ? points.strength.z : points.strength.w;
    const float near = points.params.z;
    const float z = far / (far - near) * (1.0 - near / depth);
    if (z >= 1.0) {
        return 1.0;
    }
    const float scale = 1.0 / (points.params.y * depth);
    const float2 uv = float2(dot(right, d) * scale * 0.5 + 0.5, 0.5 - dot(above, d) * scale * 0.5);
    const uint layer = (slot - 1) * 6 + face;
    const float3 n = float3(uv, z);
    if (dist > kPointSoft) {
        return mix(1.0, map.sample_compare(compare, n.xy, layer, n.z, level(0)), strength);
    }
    const float step = points.params.x * 1.2;
    float lit = 0.0;
    lit += map.sample_compare(compare, n.xy + float2(-step, -step), layer, n.z, level(0));
    lit += map.sample_compare(compare, n.xy + float2(step, -step), layer, n.z, level(0));
    lit += map.sample_compare(compare, n.xy + float2(-step, step), layer, n.z, level(0));
    lit += map.sample_compare(compare, n.xy + float2(step, step), layer, n.z, level(0));
    return mix(1.0, lit * 0.25, strength);
}

constant float kFlameNear = 30.0;
constant float kFlameFar = 3000.0;
constant float kFlameSpread = 1.08;
constant float kFlameTexel = 1.0 / 128.0;

static float flame_visibility(float3 p, float3 normal, float3 light, uint cube, depth2d_array<float> map, sampler compare) {
    const float3 v = p - light;
    const float dist = length(v);
    const float texel = 2.0 * dist * kFlameSpread * kFlameTexel;
    const float3 d = p + normal * texel * 1.5 - v / max(dist, 1.0) * texel - light;
    const float3 a = abs(d);
    const bool x_axis = a.x >= a.y && a.x >= a.z;
    const bool y_axis = !x_axis && a.y >= a.z;
    const float sign = x_axis ? (d.x >= 0.0 ? 1.0 : -1.0) : (y_axis ? (d.y >= 0.0 ? 1.0 : -1.0) : (d.z >= 0.0 ? 1.0 : -1.0));
    const uint face = (x_axis ? 0u : (y_axis ? 2u : 4u)) + (sign > 0.0 ? 0u : 1u);
    const float3 axis = x_axis ? float3(sign, 0.0, 0.0) : (y_axis ? float3(0.0, sign, 0.0) : float3(0.0, 0.0, sign));
    const float3 up = y_axis ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
    const float3 right = normalize(cross(up, axis));
    const float3 above = cross(axis, right);
    const float depth = dot(axis, d);
    if (depth <= kFlameNear) {
        return 1.0;
    }
    const float z = kFlameFar / (kFlameFar - kFlameNear) * (1.0 - kFlameNear / depth);
    const float scale = 1.0 / (kFlameSpread * depth);
    const float2 uv = float2(dot(right, d) * scale * 0.5 + 0.5, 0.5 - dot(above, d) * scale * 0.5);
    return map.sample_compare(compare, uv, cube * 6 + face, min(z, 1.0), level(0));
}

static float3 dynamic_light(float3 p, float3 normal, constant DynamicLights& lights, constant PointShadows& points,
                            depth2d_array<float> point_map, depth2d_array<float> flame_map, sampler compare, uint mask) {
    float3 sum = float3(0.0);
    while (mask != 0) {
        const uint i = ctz(mask);
        mask &= mask - 1;
        const float4 l = lights.position_range[i];
        const float3 to_light = l.xyz - p;
        const float d = length(to_light);
        const float facing = max(0.0, 0.9 * dot(normal, to_light / max(d, 0.001)));
        float3 c = lights.color[i].rgb * saturate(1.0 - d / l.w) * facing;
        const uint tag = uint(lights.color[i].w + 0.5);
        if (tag > 0 && max(c.r, max(c.g, c.b)) > 0.008) {
            c *= tag < 16 ? point_visibility(p, normal, l.xyz, tag, points, point_map, compare)
                          : flame_visibility(p, normal, l.xyz, tag - 16, flame_map, compare);
        }
        sum += c;
    }
    return sum;
}

constant float kDetailNear = 300.0;
constant float kDetailFar = 1800.0;
constant float kDetailRepeat = 7.0;

static float4 unstretch(float4 texel, float2 uv, float3 p, texture2d<float> image, sampler s, float sharpen) {
    const float3 dpx = dfdx(p) * sharpen;
    const float3 dpy = dfdy(p) * sharpen;
    const float2 dux = dfdx(uv) * sharpen;
    const float2 duy = dfdy(uv) * sharpen;
    const float3 n = normalize(cross(dpx, dpy) + float3(0.0, 1e-9, 0.0));
    const float3 t = normalize(dpx + float3(1e-9, 0.0, 0.0));
    const float3 b = cross(n, t);
    const float a00 = dot(dpx, t);
    const float a01 = dot(dpy, t);
    const float a10 = dot(dpx, b);
    const float a11 = dot(dpy, b);
    const float det = a00 * a11 - a01 * a10;
    if (abs(det) < 1e-10) {
        return texel;
    }
    const float2 jt = (dux * a11 - duy * a10) / det;
    const float2 jb = (duy * a00 - dux * a01) / det;
    const float e = dot(jt, jt);
    const float f = dot(jt, jb);
    const float g = dot(jb, jb);
    const float spread = sqrt(max((e - g) * (e - g) + 4.0 * f * f, 0.0));
    const float s1 = sqrt(0.5 * (e + g + spread));
    const float s2 = sqrt(max(0.5 * (e + g - spread), 0.0));
    const float weight = smoothstep(2.5, 4.0, s1 / max(s2, 1e-6));
    if (weight <= 0.0) {
        return texel;
    }
    const float3 m = pow(abs(n), float3(4.0));
    const float3 w = m / (m.x + m.y + m.z);
    const float4 tri = image.sample(s, p.zy * s1, gradient2d(dpx.zy * s1, dpy.zy * s1)) * w.x +
                       image.sample(s, p.xz * s1, gradient2d(dpx.xz * s1, dpy.xz * s1)) * w.y +
                       image.sample(s, p.xy * s1, gradient2d(dpx.xy * s1, dpy.xy * s1)) * w.z;
    return float4(mix(texel.rgb, tri.rgb, weight), texel.a);
}

constant bool kCutoutConstant [[function_constant(0)]];
constant bool kClipConstant [[function_constant(1)]];
constant bool kCutout = is_function_constant_defined(kCutoutConstant) ? kCutoutConstant : true;
constant bool kClip = is_function_constant_defined(kClipConstant) ? kClipConstant : true;
constant bool kDeferredConstant [[function_constant(2)]];
constant bool kDeferred = is_function_constant_defined(kDeferredConstant) ? kDeferredConstant : false;

constant float kLeafCrown = 3.0;
constant float kReliefNear = 1500.0;
constant float kReliefFar = 4000.0;
constant float kReliefTilt = 1.6;
constant float kReliefCavity = 0.5;
constant float kReliefSun = 1.1;

static float3x3 cotangent_frame(float3 n, float3 p, float2 uv) {
    const float3 dp1 = dfdx(p);
    const float3 dp2 = dfdy(p);
    const float2 duv1 = dfdx(uv);
    const float2 duv2 = dfdy(uv);
    const float3 dp2perp = cross(dp2, n);
    const float3 dp1perp = cross(n, dp1);
    const float3 t = dp2perp * duv1.x + dp1perp * duv2.x;
    const float3 b = dp2perp * duv1.y + dp1perp * duv2.y;
    const float scale = rsqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
    return float3x3(t * scale, b * scale, n);
}

constant float kWetSheen = 0.4;
constant float kPuddleSheen = 1.0;
constant float kWetSpecular = 1.6;
constant uint kWetLights = 8;
constant float kPuddleFar = 2500.0;
constant float kRippleFar = 1800.0;
constant float kWetSkyFar = 3000.0;
constant float3 kFlashColor = float3(0.75, 0.8, 1.0);
constant float kFlashLight = 0.9;

static float2 rain_ripple(float2 p, float t) {
    float2 sum = float2(0.0);
    for (int layer = 0; layer < 2; ++layer) {
        const float2 q = p / 24.0 + float2(float(layer) * 0.37, float(layer) * 0.61);
        const float2 cell = floor(q);
        const float h = fract(sin(dot(cell, float2(127.1, 311.7)) + float(layer) * 17.0) * 43758.5453);
        const float2 d = fract(q) - 0.5 - (float2(fract(h * 13.7), fract(h * 71.3)) - 0.5) * 0.5;
        const float phase = fract(t * 1.3 + h);
        const float dist = length(d);
        const float x = (dist - phase * 0.45) * 30.0;
        if (abs(x) < 3.14159) {
            sum += d / max(dist, 1e-3) * (sin(x) * (1.0 - phase));
        }
    }
    return sum * 0.5;
}

static float3 wet_highlights(float3 p, float3 normal, float3 to_eye, float shininess, constant DynamicLights& lights,
                             uint mask) {
    float3 sum = float3(0.0);
    const uint count = min(lights.count.x, kWetLights);
    for (uint i = 0; i < count; ++i) {
        if ((mask & (1u << i)) == 0u) {
            continue;
        }
        const float4 l = lights.position_range[i];
        const float3 to_light = l.xyz - p;
        const float d = length(to_light);
        const float reach = d / max(l.w * 0.6, 1.0);
        const float fall = (1.0 - smoothstep(2.5, 6.0, reach)) / (1.0 + reach * reach);
        if (fall <= 0.0) {
            continue;
        }
        const float3 h = normalize(to_light / max(d, 0.001) + to_eye);
        sum += lights.color[i].rgb * fall * pow(saturate(dot(normal, h)), shininess) * (shininess + 8.0) * 0.04;
    }
    return sum;
}

constant int kMaxSpills = 12;

struct RoomLights {
    uint4 count;
    float4 params;
    float4 spill_position_range[kMaxSpills];
    float4 spill_direction[kMaxSpills];
    float4 spill_color[kMaxSpills];
    float4 spill_side[kMaxSpills];
    float4 spill_up[kMaxSpills];
    float4 spill_lamp[kMaxSpills * 2];
    float4 spill_lamp_color[kMaxSpills * 2];
};

static float3 integrate_edge(float3 v1, float3 v2) {
    const float x = dot(v1, v2);
    const float y = abs(x);
    const float a = 0.8543985 + (0.4965155 + 0.0145206 * y) * y;
    const float b = 3.4175940 + (4.1616724 + y) * y;
    const float v = a / b;
    const float theta = x > 0.0 ? v : 0.5 * rsqrt(max(1.0 - x * x, 1e-7)) - v;
    return cross(v1, v2) * theta;
}

static float3 spill_light(float3 p, float3 normal, constant RoomLights& rooms, uint mask) {
    float3 sum = float3(0.0);
    while (mask != 0) {
        const uint i = ctz(mask);
        mask &= mask - 1;
        const float4 l = rooms.spill_position_range[i];
        const float3 v = p - l.xyz;
        const float d2 = dot(v, v);
        if (d2 >= l.w * l.w) {
            continue;
        }
        const float4 plane = rooms.spill_direction[i];
        if (dot(p, plane.xyz) - plane.w <= 0.0) {
            continue;
        }
        const float3 side = rooms.spill_side[i].xyz;
        const float3 up = rooms.spill_up[i].xyz;
        const float3 c0 = normalize(l.xyz - side - up - p);
        const float3 c1 = normalize(l.xyz + side - up - p);
        const float3 c2 = normalize(l.xyz + side + up - p);
        const float3 c3 = normalize(l.xyz - side + up - p);
        float3 f = integrate_edge(c0, c1) + integrate_edge(c1, c2) + integrate_edge(c2, c3) + integrate_edge(c3, c0);
        if (dot(f, -v) < 0.0) {
            f = -f;
        }
        const float form = max(dot(f, normal), 0.0);
        const float4 glow = rooms.spill_color[i];
        sum += glow.rgb * min(form * glow.w, 1.0) * (1.0 - smoothstep(0.7 * l.w, l.w, sqrt(d2)));
        for (uint j = 0; j < 2; ++j) {
            const float4 lamp = rooms.spill_lamp[i * 2 + j];
            if (lamp.w <= 0.0) {
                continue;
            }
            const float3 to_lamp = lamp.xyz - p;
            const float lamp_d2 = dot(to_lamp, to_lamp);
            const float across = dot(to_lamp, plane.xyz);
            if (lamp_d2 >= lamp.w * lamp.w || across >= -1.0) {
                continue;
            }
            const float3 hit = p + to_lamp * ((plane.w - dot(p, plane.xyz)) / across) - l.xyz;
            const float u = abs(dot(hit, side)) / max(dot(side, side), 1.0);
            const float w = abs(dot(hit, up)) / max(dot(up, up), 1.0);
            const float inside = (1.0 - smoothstep(0.8, 1.15, u)) * (1.0 - smoothstep(0.8, 1.15, w));
            const float lamp_d = sqrt(lamp_d2);
            const float linear = saturate(1.0 - lamp_d / lamp.w);
            const float facing = saturate(dot(normal, to_lamp / lamp_d));
            sum += rooms.spill_lamp_color[i * 2 + j].rgb * linear * linear * (3.0 - 2.0 * linear) * facing * inside;
        }
    }
    return sum;
}

static float3 sample_lightmap(texture2d_array<float> lightmaps, sampler s, float2 uv, uint layer, bool bicubic) {
    if (!bicubic) {
        return lightmaps.sample(s, uv, layer).rgb;
    }
    const float2 size = float2(lightmaps.get_width(), lightmaps.get_height());
    const float2 p = uv * size - 0.5;
    const float2 i = floor(p);
    const float2 f = p - i;
    const float2 f2 = f * f;
    const float2 f3 = f2 * f;
    const float2 w0 = (-f3 + 3.0 * f2 - 3.0 * f + 1.0) / 6.0;
    const float2 w1 = (3.0 * f3 - 6.0 * f2 + 4.0) / 6.0;
    const float2 w2 = (-3.0 * f3 + 3.0 * f2 + 3.0 * f + 1.0) / 6.0;
    const float2 w3 = f3 / 6.0;
    const float2 g0 = w0 + w1;
    const float2 g1 = w2 + w3;
    const float2 h0 = (i - 0.5 + w1 / g0) / size;
    const float2 h1 = (i + 1.5 + w3 / g1) / size;
    const float3 a = lightmaps.sample(s, float2(h0.x, h0.y), layer).rgb;
    const float3 b = lightmaps.sample(s, float2(h1.x, h0.y), layer).rgb;
    const float3 c = lightmaps.sample(s, float2(h0.x, h1.y), layer).rgb;
    const float3 d = lightmaps.sample(s, float2(h1.x, h1.y), layer).rgb;
    return g0.y * (g0.x * a + g1.x * b) + g1.y * (g0.x * c + g1.x * d);
}

struct MaterialUniforms {
    float4 tint;
    float4 params;
    float4 wave;
    float4 environment;
    float4 frame;
    float4 surface;
    float4 relief;
    float4 water;
};

static float3 apply_wave(float3 p, constant MaterialUniforms& material, float time) {
    const float amplitude = material.wave.x;
    if (amplitude == 0.0) {
        return p;
    }
    const float phase = (p.x + p.z) * material.wave.y + time * material.wave.z;
    const float offset = amplitude * sin(phase) * cos(phase * 0.7 + p.x * material.wave.y * 0.5);
    if (material.wave.w > 0.5) {
        return p + float3(offset, 0.0, offset * 0.5);
    }
    return p + float3(0.0, offset, 0.0);
}

struct InstanceData {
    float4 row0;
    float4 row1;
    float4 row2;
    float4 light;
    float4 wind_min;
    float4 wind_scale;
    float4 fade;
    float4 sunlit;
};

struct FragmentIn {
    float4 position [[position]];
    float2 uv;
    float3 light;
    float2 lightmap_uv;
    uint lightmap_layer [[flat]];
    float distance;
    float3 world;
    float outdoor;
    float fade [[flat]];
    float3 normal;
    float2 uv2;
    uint room [[flat]];
    float actor [[flat]];
    float plant [[flat]];
    float2 sun_mix;
    float baked;
    float3 stage;
};

static float3 leaf_flutter(float3 p, constant FrameUniforms& frame) {
    const float d = distance(p, frame.camera_position.xyz);
    const float reach = frame.wind.w;
    const float fade = 1.0 - smoothstep(0.45 * reach, 0.6 * reach, d);
    if (fade <= 0.0) {
        return float3(0.0);
    }
    const float t = frame.fog_range.z;
    const float2 dir = float2(sin(frame.sway.w), cos(frame.sway.w));
    const float2 across = float2(-dir.y, dir.x);
    const float k = dot(p, float3(0.031, 0.017, 0.023));
    const float cluster = dot(p, float3(0.0031, 0.0023, 0.0027)) * 6.2831853;
    const float gust = 0.5 + 0.5 * frame.sway.y / max(frame.sway.y + 40.0, 1.0);
    const float flutter = frame.sway.z * 0.6 * fade;
    const float crown = kLeafCrown * fade * (0.6 + gust);
    return flutter * float3(sin(t * 2.1 + k), 0.5 * sin(t * 2.7 + k * 1.3), cos(t * 1.9 + k * 0.7)) +
           crown * (float3(dir.x, 0.0, dir.y) * (0.7 * sin(t * 1.7 + cluster)) +
                    float3(across.x, 0.0, across.y) * (0.4 * sin(t * 1.3 + cluster * 1.37)) +
                    float3(0.0, 0.25 * sin(t * 1.1 + cluster * 0.7), 0.0));
}

vertex FragmentIn world_vertex(VertexIn in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant MaterialUniforms& material [[buffer(2)]]) {
    FragmentIn out;
    float3 position = apply_wave(in.position, material, frame.fog_range.z);
    if (frame.sway.x > 0.5 && material.frame.w > 0.5 && (in.flags & 1) != 0) {
        position += leaf_flutter(in.position, frame);
    }
    out.position = frame.view_projection * float4(position, 1.0);
    out.uv = in.uv;
    out.outdoor = (in.flags & 1) != 0 ? 1.0 : 0.0;
    out.distance = distance(position, frame.camera_position.xyz);
    out.sun_mix = float2(0.0);
    if (frame.baked_sun.w > 0.0 && out.outdoor > 0.5 && in.lightmap_layer == 0xFFFF) {
        out.light = baked_light(in.color.rgb, in.sunlit.rgb, in.normal.xyz, restore_weight(out.distance, frame), frame,
                                out.sun_mix);
    } else {
        const float3 baked = mix(in.color.rgb, in.sunlit.rgb, restore_weight(out.distance, frame));
        out.light = baked * frame.light_scale.x * mix(float3(1.0), frame.daylight.rgb, out.outdoor);
    }
    out.lightmap_uv = in.lightmap_uv;
    out.lightmap_layer = in.lightmap_layer;
    out.world = in.position;
    out.fade = 1.0;
    out.normal = in.normal.xyz;
    out.baked = saturate(in.color.r * frame.light_scale.x);
    out.stage = in.lightmap_layer == 0xFFFF ? saturate(in.color.rgb * frame.light_scale.x) : float3(1.0);
    out.uv2 = in.uv2;
    out.room = uint(in.flags) >> 1;
    out.actor = 0.0;
    out.plant = material.frame.w > 0.5 ? 1.0 : 0.0;
    return out;
}

constant float kGrassPartRadius = 90.0;
constant float kGrassPart = 0.55;
constant float kGrassDip = 0.2;
constant float kBushShakeRadius = 60.0;
constant float kBushShake = 0.06;
constant float kBushShakeRate = 17.0;

static float3 object_placed(VertexIn in, constant FrameUniforms& frame, constant MaterialUniforms& material,
                            InstanceData instance) {
    float4 local = float4(in.position, 1.0);
    if (instance.wind_min.w > 0.5) {
        const float3 origin = float3(instance.row0.w, instance.row1.w, instance.row2.w);
        const float range = frame.wind.w;
        const float d = distance(origin, frame.camera_position.xyz);
        float factor = 1.0;
        if (d >= 0.65 * range) {
            factor = 0.0;
        } else if (d >= 0.6 * range) {
            const float f = (d - 0.6 * range) / (0.05 * range);
            factor = saturate(1.0 - (sin(f * M_PI_F - M_PI_F * 0.5) + 1.0) * 0.5) * instance.wind_scale.w;
        }
        float3 w = frame.wind.xyz * factor;
        const float3 h = (in.position - instance.wind_min.xyz) * instance.wind_scale.xyz;
        const bool added = instance.wind_min.w > 2.5;
        if (frame.sway.x > 0.5 && factor > 0.0) {
            const float t = frame.fog_range.z;
            const float2 dir = float2(sin(frame.sway.w), cos(frame.sway.w));
            const float2 across = float2(-dir.y, dir.x);
            const float seed = fract(sin(dot(origin.xz, float2(0.0127, 0.0311))) * 43758.5453);
            const float phase = seed * 6.2831853;
            const float front = dot(origin.xz, float2(0.6, 0.8)) / 4000.0 - t * 0.08;
            const float gust = 0.9 + 0.1 * (0.7 * sin(front * 6.2831853) + 0.3 * sin(front * 10.68 + 1.3));
            const float along = 1.15 * (0.5 - 0.5 * cos(t * 6.2831853 / (8.0 * (0.85 + 0.3 * seed)) + phase));
            const float side = 0.06 * sin(t * 6.2831853 / (6.0 + 3.0 * fract(seed * 7.13)) + phase * 1.7);
            const float strength = frame.sway.y * factor * (added ? instance.wind_scale.w : 1.0);
            w = float3(dir.x, 0.0, dir.y) * (strength * along * gust) + float3(across.x, 0.0, across.y) * (strength * side);
            if (material.frame.z > 0.5) {
                const float height = saturate(h.y);
                const float k = dot(in.position, float3(0.031, 0.017, 0.023));
                const float flutter = frame.sway.z * factor * (0.4 + 0.6 * gust) * height;
                local.xyz += flutter * float3(sin(t * 2.1 + k + phase), 0.5 * sin(t * 2.7 + k * 1.3), cos(t * 1.9 + k * 0.7 + phase));
                const float cluster = dot(in.position, float3(0.0031, 0.0023, 0.0027)) * 6.2831853;
                const float crown = 6.0 * factor * (added ? instance.wind_scale.w : 1.0) * (0.5 + strength / max(frame.sway.y, 1.0) * 0.5 * gust) * height;
                const float sway_along = sin(t * 3.1 + cluster + phase);
                const float sway_up = sin(t * 2.3 + cluster * 1.37 + phase * 0.7);
                local.xyz += crown * (float3(dir.x, 0.0, dir.y) * (0.7 * sway_along) + float3(across.x, 0.0, across.y) * (0.4 * sway_up) +
                                      float3(0.0, 0.25 * sway_up, 0.0));
            }
        }
        if (instance.wind_min.w < 1.5 || added) {
            local.xyz += w * (1.0 - cos(h.y * M_PI_2_F));
        } else {
            const float3 bush = float3(w.x * 0.5, (w.x + w.y) * 0.4, w.z * 0.5);
            local.xyz += bush * (h.x * (1.0 - cos(h.y * M_PI_2_F)) * (1.0 - cos(h.z * M_PI_2_F)));
        }
        float3 world = float3(dot(instance.row0, local), dot(instance.row1, local), dot(instance.row2, local));
        const float bend = 1.0 - cos(saturate(h.y) * M_PI_2_F);
        if (bend > 0.0 && instance.fade.w > 1.5) {
            const float3 origin = float3(instance.row0.w, instance.row1.w, instance.row2.w);
            const float half_size = 0.5 * max(instance.wind_scale.x > 0.0 ? 1.0 / instance.wind_scale.x : 0.0,
                                              instance.wind_scale.z > 0.0 ? 1.0 / instance.wind_scale.z : 0.0);
            const float height = instance.wind_scale.y > 0.0 ? 1.0 / instance.wind_scale.y : 100.0;
            const bool grass = instance.fade.w > 2.5;
            const float t = frame.fog_range.z;
            for (int i = 0; i < 16; ++i) {
                const float4 pusher = frame.pushers[i];
                if (pusher.w <= 0.0) break;
                if (origin.y > pusher.y + 200.0 || origin.y + height < pusher.y - 50.0) continue;
                if (grass) {
                    const float2 away = world.xz - pusher.xz;
                    const float dist = length(away);
                    if (dist >= kGrassPartRadius) continue;
                    const float s = 1.0 - dist / kGrassPartRadius;
                    const float part = s * s * (3.0 - 2.0 * s);
                    world.xz += away / max(dist, 1.0) * part * kGrassPartRadius * kGrassPart * bend;
                    world.y -= part * min(height, 150.0) * kGrassDip * bend;
                } else {
                    const float reach = kBushShakeRadius + min(half_size, 150.0);
                    const float plant_dist = length(origin.xz - pusher.xz);
                    if (plant_dist >= reach) continue;
                    const float near = 1.0 - plant_dist / reach;
                    const float amount = near * near * pusher.w * min(height, 250.0) * kBushShake * bend;
                    const float k = dot(local.xyz, float3(0.043, 0.029, 0.037));
                    world.x += amount * sin(t * kBushShakeRate + k);
                    world.z += amount * cos(t * kBushShakeRate * 1.13 + k * 1.7);
                    world.y += amount * 0.3 * sin(t * kBushShakeRate * 0.87 + k * 2.3);
                }
            }
        }
        return world;
    }
    return float3(dot(instance.row0, local), dot(instance.row1, local), dot(instance.row2, local));
}

struct ShadowOut {
    float4 position [[position]];
    float2 uv;
};

vertex ShadowOut world_shadow_vertex(VertexIn in [[stage_in]],
                                     constant FrameUniforms& frame [[buffer(1)]],
                                     constant MaterialUniforms& material [[buffer(2)]]) {
    ShadowOut out;
    out.position = frame.view_projection * float4(apply_wave(in.position, material, frame.fog_range.z), 1.0);
    out.uv = in.uv;
    return out;
}

vertex ShadowOut object_shadow_vertex(VertexIn in [[stage_in]],
                                      constant FrameUniforms& frame [[buffer(1)]],
                                      constant MaterialUniforms& material [[buffer(2)]],
                                      const device InstanceData* instances [[buffer(3)]],
                                      uint instance_id [[instance_id]]) {
    const float3 placed = object_placed(in, frame, material, instances[instance_id]);
    ShadowOut out;
    out.position = frame.view_projection * float4(apply_wave(placed, material, frame.fog_range.z), 1.0);
    out.uv = in.uv;
    return out;
}

vertex FragmentIn object_vertex(VertexIn in [[stage_in]],
                                constant FrameUniforms& frame [[buffer(1)]],
                                constant MaterialUniforms& material [[buffer(2)]],
                                const device InstanceData* instances [[buffer(3)]],
                                uint instance_id [[instance_id]]) {
    const InstanceData instance = instances[instance_id];
    const float3 placed = object_placed(in, frame, material, instance);
    const float3 world = apply_wave(placed, material, frame.fog_range.z);
    FragmentIn out;
    out.position = frame.view_projection * float4(world, 1.0);
    out.uv = in.uv;
    out.outdoor = instance.light.a;
    out.normal = float3(dot(instance.row0.xyz, in.normal.xyz), dot(instance.row1.xyz, in.normal.xyz),
                        dot(instance.row2.xyz, in.normal.xyz));
    out.sun_mix = float2(0.0);
    if (frame.baked_sun.w > 0.0 && out.outdoor > 0.5) {
        const float unscale = 1.0 / max(frame.light_scale.x, 0.001);
        const float restored = restore_weight(distance(float3(instance.row0.w, instance.row1.w, instance.row2.w),
                                                       frame.camera_position.xyz), frame);
        out.light = baked_light(instance.light.rgb * unscale, instance.sunlit.rgb * unscale,
                                normalize(out.normal + float3(0.0, 1e-5, 0.0)), restored, frame, out.sun_mix);
    } else {
        const float near = restore_weight(distance(float3(instance.row0.w, instance.row1.w, instance.row2.w), frame.camera_position.xyz), frame);
        out.light = mix(instance.light.rgb, instance.sunlit.rgb, near) * mix(float3(1.0), frame.daylight.rgb, out.outdoor);
    }
    if (instance.fade.z > 0.0) out.light = max(out.light, mix(out.light, float3(1.0), instance.fade.z));
    out.lightmap_uv = float2(0.0);
    out.uv2 = float2(0.0);
    out.baked = saturate(instance.light.r);
    out.stage = float3(1.0);
    out.room = uint(instance.fade.y + 0.5);
    out.actor = 0.0;
    out.plant = (instance.fade.w > 0.5 && material.frame.z > 0.5) || material.frame.w > 0.5 ? 1.0 : 0.0;
    out.lightmap_layer = 0xFFFF;
    out.distance = distance(world, frame.camera_position.xyz);
    out.world = placed;
    out.fade = instance.fade.x;
    return out;
}

struct SkinnedIn {
    float4 p0 [[attribute(0)]];
    float4 p1 [[attribute(1)]];
    float4 p2 [[attribute(2)]];
    float4 p3 [[attribute(3)]];
    uchar4 nodes [[attribute(4)]];
    float2 uv [[attribute(5)]];
    uint4 normals [[attribute(6)]];
};

struct ActorUniforms {
    uint4 bone_offset;
    float4 light;
    float4 params;
    float4 sun;
};

static float3 skin(const device float4* bones, uint base, uint node, float4 p);
static float3 fat_offset(const device float4* bones, uint base, SkinnedIn in, float fatness);

vertex ShadowOut skinned_shadow_vertex(SkinnedIn in [[stage_in]],
                                       constant FrameUniforms& frame [[buffer(1)]],
                                       const device float4* bones [[buffer(4)]],
                                       constant ActorUniforms& actor [[buffer(5)]]) {
    const uint base = actor.bone_offset.x;
    const float3 world = skin(bones, base, in.nodes.x, in.p0) + skin(bones, base, in.nodes.y, in.p1) +
                         skin(bones, base, in.nodes.z, in.p2) + skin(bones, base, in.nodes.w, in.p3) +
                         fat_offset(bones, base, in, as_type<float>(actor.bone_offset.y));
    ShadowOut out;
    out.position = frame.view_projection * float4(world, 1.0);
    out.uv = in.uv;
    return out;
}

static float3 skin(const device float4* bones, uint base, uint node, float4 p) {
    const uint row = (base + node) * 3;
    const float4 q = float4(p.xyz, 1.0);
    return float3(dot(bones[row], q), dot(bones[row + 1], q), dot(bones[row + 2], q)) * p.w;
}

static float3 skin_normal(const device float4* bones, uint base, uint node, uint packed, float weight) {
    const int3 q = int3(int(packed << 22) >> 22, int(packed << 12) >> 22, int(packed << 2) >> 22);
    const float3 n = max(float3(q) / 511.0, -1.0);
    const uint row = (base + node) * 3;
    return float3(dot(bones[row].xyz, n), dot(bones[row + 1].xyz, n), dot(bones[row + 2].xyz, n)) * weight;
}

static float3 fat_offset(const device float4* bones, uint base, SkinnedIn in, float fatness) {
    if (fatness == 0.0) return float3(0.0);
    return (skin_normal(bones, base, in.nodes.x, in.normals.x, in.p0.w) + skin_normal(bones, base, in.nodes.y, in.normals.y, in.p1.w) +
            skin_normal(bones, base, in.nodes.z, in.normals.z, in.p2.w) + skin_normal(bones, base, in.nodes.w, in.normals.w, in.p3.w)) *
           fatness;
}

vertex FragmentIn skinned_vertex(SkinnedIn in [[stage_in]],
                                 constant FrameUniforms& frame [[buffer(1)]],
                                 const device float4* bones [[buffer(4)]],
                                 constant ActorUniforms& actor [[buffer(5)]]) {
    const uint base = actor.bone_offset.x;
    const float3 world = skin(bones, base, in.nodes.x, in.p0) + skin(bones, base, in.nodes.y, in.p1) +
                         skin(bones, base, in.nodes.z, in.p2) + skin(bones, base, in.nodes.w, in.p3) +
                         fat_offset(bones, base, in, as_type<float>(actor.bone_offset.y));
    FragmentIn out;
    out.position = frame.view_projection * float4(world, 1.0);
    out.uv = in.uv;
    out.outdoor = actor.light.a;
    out.sun_mix = actor.sun.xy;
    out.light = actor.light.rgb;
    if (frame.baked_sun.w <= 0.0 || out.outdoor <= 0.5) {
        out.light *= mix(float3(1.0), frame.daylight.rgb, out.outdoor);
    }
    if (actor.params.y > 0.0) out.light = max(out.light, mix(out.light, float3(1.0), actor.params.y));
    out.lightmap_uv = float2(0.0);
    out.uv2 = float2(0.0);
    out.room = 0;
    out.actor = 1.0;
    out.baked = saturate(actor.light.r);
    out.stage = float3(1.0);
    out.plant = 0.0;
    out.lightmap_layer = 0xFFFF;
    out.distance = distance(world, frame.camera_position.xyz);
    out.world = world;
    out.fade = actor.params.x;
    const float3 normal = skin_normal(bones, base, in.nodes.x, in.normals.x, in.p0.w) +
                          skin_normal(bones, base, in.nodes.y, in.normals.y, in.p1.w) +
                          skin_normal(bones, base, in.nodes.z, in.normals.z, in.p2.w) +
                          skin_normal(bones, base, in.nodes.w, in.normals.w, in.p3.w);
    out.normal = length_squared(normal) > 1e-6 ? normalize(normal) : float3(0.0);
    return out;
}

struct SpriteIn {
    float3 position [[attribute(0)]];
    float2 uv [[attribute(1)]];
    float4 color [[attribute(2)]];
    float soft [[attribute(3)]];
    float frame_mix [[attribute(4)]];
};

struct SpriteOut {
    float4 position [[position]];
    float2 uv;
    float4 color;
    float distance;
    float3 world;
    float soft [[flat]];
    float frame_mix [[flat]];
};

vertex SpriteOut sprite_vertex(SpriteIn in [[stage_in]], constant FrameUniforms& frame [[buffer(1)]]) {
    SpriteOut out;
    out.position = frame.view_projection * float4(in.position, 1.0);
    out.uv = in.uv;
    out.color = in.color;
    out.distance = distance(in.position, frame.camera_position.xyz);
    out.world = in.position;
    out.soft = in.soft;
    out.frame_mix = in.frame_mix;
    return out;
}

static float4 sprite_texel(SpriteOut in, texture2d<float> image, texture2d<float> next, sampler s) {
    float4 color = image.sample(s, in.uv);
    if (in.frame_mix > 0.0) {
        color = mix(color, next.sample(s, in.uv), in.frame_mix);
    }
    return color;
}

static float3 emissive(float3 rgb, float alpha, float boost) {
    return rgb * (1.0 + boost * smoothstep(0.4, 1.0, max(rgb.r, max(rgb.g, rgb.b)) * alpha));
}

static float soft_fade(SpriteOut in, float3 camera, half scene) {
    if (in.soft <= 0.0) {
        return 1.0;
    }
    return saturate((float(scene) - distance(in.world, camera)) / in.soft);
}

fragment float4 sprite_fragment_soft(SpriteOut in [[stage_in]],
                                     constant FrameUniforms& frame [[buffer(1)]],
                                     texture2d<float> image [[texture(0)]],
                                     texture2d<float> next [[texture(7)]],
                                     sampler image_sampler [[sampler(0)]],
                                     half scene [[color(1)]]) {
    float4 color = sprite_texel(in, image, next, image_sampler) * in.color;
    const float fog = saturate((in.distance - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
    color.a *= (1.0 - fog) * soft_fade(in, frame.camera_position.xyz, scene);
    return color;
}

fragment float4 sprite_fragment_unfogged_soft(SpriteOut in [[stage_in]],
                                              constant FrameUniforms& frame [[buffer(1)]],
                                              texture2d<float> image [[texture(0)]],
                                              texture2d<float> next [[texture(7)]],
                                              sampler image_sampler [[sampler(0)]],
                                              half scene [[color(1)]]) {
    float4 color = sprite_texel(in, image, next, image_sampler) * in.color;
    color.a *= soft_fade(in, frame.camera_position.xyz, scene);
    return color;
}

fragment float4 sprite_fragment_additive_soft(SpriteOut in [[stage_in]],
                                              constant FrameUniforms& frame [[buffer(1)]],
                                              texture2d<float> image [[texture(0)]],
                                              texture2d<float> next [[texture(7)]],
                                              sampler image_sampler [[sampler(0)]],
                                              half scene [[color(1)]]) {
    float4 color = sprite_texel(in, image, next, image_sampler) * in.color;
    color.rgb = emissive(color.rgb, color.a, frame.enhanced.z);
    color.a *= soft_fade(in, frame.camera_position.xyz, scene);
    if (frame.underwater.x > 0.5) {
        color.rgb = underwater_absorb(color.rgb, in.distance);
        color.a *= 1.0 - saturate((in.distance - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
    }
    return color;
}

fragment float4 sprite_fragment(SpriteOut in [[stage_in]],
                                constant FrameUniforms& frame [[buffer(1)]],
                                texture2d<float> image [[texture(0)]],
                                texture2d<float> next [[texture(7)]],
                                sampler image_sampler [[sampler(0)]]) {
    float4 color = sprite_texel(in, image, next, image_sampler) * in.color;
    const float fog = saturate((in.distance - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
    color.a *= 1.0 - fog;
    return color;
}

fragment float4 sprite_fragment_unfogged(SpriteOut in [[stage_in]],
                                         texture2d<float> image [[texture(0)]],
                                         texture2d<float> next [[texture(7)]],
                                         sampler image_sampler [[sampler(0)]]) {
    return sprite_texel(in, image, next, image_sampler) * in.color;
}

fragment float4 sprite_fragment_additive(SpriteOut in [[stage_in]],
                                         constant FrameUniforms& frame [[buffer(1)]],
                                         texture2d<float> image [[texture(0)]],
                                         texture2d<float> next [[texture(7)]],
                                         sampler image_sampler [[sampler(0)]]) {
    float4 color = sprite_texel(in, image, next, image_sampler) * in.color;
    color.rgb = emissive(color.rgb, color.a, frame.enhanced.z);
    if (frame.underwater.x > 0.5) {
        color.rgb = underwater_absorb(color.rgb, in.distance);
        color.a *= 1.0 - saturate((in.distance - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
    }
    return color;
}

constant float4 kShadowKernel[4] = {float4(0.4419417, 0.4419417, -0.4419417, 0.4419417),
                                     float4(-0.4419417, -0.4419417, 0.4419417, -0.4419417),
                                     float4(1.25, 0.0, 0.0, 1.25), float4(-1.25, 0.0, 0.0, -1.25)};

static float2 shadow_turn(float3 world) {
    uint2 p = uint2(int2(floor(world.xy)));
    uint h = p.x * 1664525u + p.y * 22695477u + 1013904223u;
    h ^= h >> 16;
    h *= 2246822519u;
    h ^= h >> 13;
    const float angle = float(h & 0xffffu) * (6.2831853 / 65536.0);
    return float2(cos(angle), sin(angle));
}

static float2 shadow_visibility(float3 world, float view_depth, constant FrameUniforms& frame,
                                depth2d_array<float> map, sampler compare) {
    uint cascade = 0;
    float4 c = frame.shadow_matrix[0] * float4(world, 1.0);
    if (any(abs(c.xy) > 1.0) || c.z < 0.0 || c.z > 1.0) {
        cascade = 1;
        c = frame.shadow_matrix[1] * float4(world, 1.0);
        if (any(abs(c.xy) > 1.0) || c.z < 0.0 || c.z > 1.0) {
            return float2(1.0, 0.0);
        }
    }
    const float2 uv = float2(c.x * 0.5 + 0.5, 0.5 - c.y * 0.5);
    const float z = c.z - mix(1e-4, 5e-4, view_depth * 0.001);
    const float2 width = float2(cascade == 0 ? frame.shadow.z : frame.shadow.w);
    const float2 n = shadow_turn(world);
    const float2 a = n.yx;
    const float2 b = float2(-n.x, n.y);
    float lit = map.sample_compare(compare, uv, cascade, z);
    for (int i = 0; i < 4; ++i) {
        const float4 k = kShadowKernel[i];
        lit += map.sample_compare(compare, uv + (k.x * a + k.y * b) * width, cascade, z);
        lit += map.sample_compare(compare, uv + (k.z * a + k.w * b) * width, cascade, z);
    }
    float fade = 1.0;
    if (cascade == 1) {
        const float edge = clamp(max(abs(c.x), abs(c.y)), 0.8, 1.0);
        fade = 1.0 - (edge - 0.8) / 0.2;
    }
    return float2(1.0 - saturate(fade) * (1.0 - lit / 9.0), fade);
}

struct CubeCaster {
    float4 light;
    int4 params;
};

struct CubeOut {
    float4 position [[position]];
    float3 rel;
    float2 uv;
    uint layer [[render_target_array_index]];
};

static void cube_axes(uint face, thread float3& axis, thread float3& right, thread float3& above) {
    const float sign = (face & 1u) == 0u ? 1.0 : -1.0;
    axis = face < 2u ? float3(sign, 0.0, 0.0) : (face < 4u ? float3(0.0, sign, 0.0) : float3(0.0, 0.0, sign));
    const float3 up = (face == 2u || face == 3u) ? float3(0.0, 0.0, 1.0) : float3(0.0, 1.0, 0.0);
    right = normalize(cross(up, axis));
    above = cross(axis, right);
}

static CubeOut cube_project(float3 world, float2 uv, uint face, constant CubeCaster& c) {
    float3 axis, right, above;
    cube_axes(face, axis, right, above);
    const float3 d = world - c.light.xyz;
    const float z = dot(axis, d);
    const float far = max(c.light.w, 2.0);
    CubeOut out;
    out.position = float4(dot(right, d), dot(above, d), (z - 1.0) * far / (far - 1.0), z);
    out.rel = d;
    out.uv = uv;
    out.layer = uint(c.params.x) + face;
    return out;
}

vertex CubeOut cube_world_vertex(VertexIn in [[stage_in]],
                                 constant FrameUniforms& frame [[buffer(1)]],
                                 constant MaterialUniforms& material [[buffer(2)]],
                                 constant CubeCaster& caster [[buffer(6)]],
                                 uint instance_id [[instance_id]]) {
    return cube_project(apply_wave(in.position, material, frame.fog_range.z), in.uv, instance_id % 6u, caster);
}

vertex CubeOut cube_object_vertex(VertexIn in [[stage_in]],
                                  constant FrameUniforms& frame [[buffer(1)]],
                                  constant MaterialUniforms& material [[buffer(2)]],
                                  const device InstanceData* instances [[buffer(3)]],
                                  constant CubeCaster& caster [[buffer(6)]],
                                  uint instance_id [[instance_id]],
                                  uint base_instance [[base_instance]]) {
    const uint local = instance_id - base_instance;
    const float3 placed = object_placed(in, frame, material, instances[base_instance + local / 6u]);
    return cube_project(apply_wave(placed, material, frame.fog_range.z), in.uv, local % 6u, caster);
}

vertex CubeOut cube_skinned_vertex(SkinnedIn in [[stage_in]],
                                   const device float4* bones [[buffer(4)]],
                                   constant ActorUniforms& actor [[buffer(5)]],
                                   constant CubeCaster& caster [[buffer(6)]],
                                   uint instance_id [[instance_id]]) {
    const uint base = actor.bone_offset.x;
    const float3 world = skin(bones, base, in.nodes.x, in.p0) + skin(bones, base, in.nodes.y, in.p1) +
                         skin(bones, base, in.nodes.z, in.p2) + skin(bones, base, in.nodes.w, in.p3) +
                         fat_offset(bones, base, in, as_type<float>(actor.bone_offset.y));
    return cube_project(world, in.uv, instance_id % 6u, caster);
}

struct CubeDepth {
    float depth [[depth(any)]];
};

fragment CubeDepth cube_caster_fragment(CubeOut in [[stage_in]],
                                        constant MaterialUniforms& material [[buffer(2)]],
                                        constant CubeCaster& caster [[buffer(6)]],
                                        texture2d<float> albedo [[texture(0)]],
                                        sampler albedo_sampler [[sampler(0)]]) {
    if (albedo.sample(albedo_sampler, in.uv).a < material.params.x) {
        discard_fragment();
    }
    const float range = max(caster.light.w, 1.0);
    const float r = length(in.rel) / range;
    const float bias = clamp(1.5 * max(abs(dfdx(r)), abs(dfdy(r))) + range * 6.66e-6, 0.0, 0.1);
    CubeDepth out;
    out.depth = r + bias;
    return out;
}

fragment void shadow_fragment(ShadowOut in [[stage_in]],
                              constant MaterialUniforms& material [[buffer(2)]],
                              texture2d<float> albedo [[texture(0)]],
                              sampler albedo_sampler [[sampler(0)]]) {
    if (albedo.sample(albedo_sampler, in.uv).a < material.params.x) {
        discard_fragment();
    }
}

static float hash12(float2 p) {
    float3 p3 = fract(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

static float value_noise(float2 p) {
    const float2 i = floor(p);
    const float2 f = fract(p);
    const float2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash12(i), hash12(i + float2(1, 0)), u.x), mix(hash12(i + float2(0, 1)), hash12(i + float2(1, 1)), u.x), u.y);
}

static float ground_noise(float2 xz) {
    const float n = 0.65 * value_noise(xz / 170.0) + 0.35 * value_noise(xz / 53.0);
    return clamp((n - 0.5) * 2.2, -0.5, 0.5);
}

static float mist_amount(float3 world, float distance, constant FrameUniforms& frame, texture2d<float> ground, sampler s) {
    if (frame.mist.x <= 0.0) {
        return 0.0;
    }
    const float floor_y = ground.sample(s, (world.xz - frame.mist_map.xy) * frame.mist_map.zw, level(0)).r;
    const float h0 = frame.mist.w;
    const float h1 = max(world.y - floor_y, 0.0);
    const float scale = frame.mist.y;
    const float e0 = exp(-h0 / scale);
    const float e1 = exp(-h1 / scale);
    const float layer = abs(h1 - h0) > 1.0 ? scale * (e0 - e1) / (h1 - h0) : e1;
    return 1.0 - exp(-frame.mist.x * max(layer, 0.0) * min(distance, frame.mist.z) / 1000.0);
}

static float3 baked_light_shadow(FragmentIn in, float3 face, constant PointShadows& points, depth2d_array<float> point_map,
                                 depth2d_array<float> point_static, sampler compare) {
    float3 removed = float3(0.0);
    for (uint s = 0; s < 2; ++s) {
        const float4 glow = points.color[s];
        if (glow.w < 0.5 || uint(glow.w + 0.5) != in.room) {
            continue;
        }
        const float4 l = points.light[s];
        const float3 to_light = l.xyz - in.world;
        const float d2 = dot(to_light, to_light);
        if (d2 >= l.w * l.w) {
            continue;
        }
        const float linear = saturate(1.0 - sqrt(d2) / l.w);
        const float falloff = linear * linear * (3.0 - 2.0 * linear);
        const float facing = saturate(dot(face, to_light * rsqrt(max(d2, 1.0))) * 0.9 + 0.1);
        const float3 share = glow.rgb * falloff * facing;
        if (max(share.r, max(share.g, share.b)) < 0.004 || !actor_between(in.world, l.xyz, points)) {
            continue;
        }
        const float all = point_visibility(in.world, face, l.xyz, s + 1, points, point_map, compare);
        if (all >= 0.999) {
            continue;
        }
        const float still = point_visibility(in.world, face, l.xyz, s + 1, points, point_static, compare);
        removed += share * saturate(still - all);
    }
    return removed;
}

constant float kDitherLevels[64] = {1.0, 37.0, 57.0, 29.0, 3.0, 39.0, 59.0, 31.0, 17.0, 53.0, 9.0, 45.0, 19.0, 55.0, 11.0, 47.0, 33.0, 5.0, 25.0, 61.0, 35.0, 7.0, 27.0, 63.0, 49.0, 21.0, 41.0, 13.0, 51.0, 23.0, 43.0, 15.0, 4.0, 40.0, 60.0, 32.0, 2.0, 38.0, 58.0, 30.0, 20.0, 56.0, 12.0, 48.0, 18.0, 54.0, 10.0, 46.0, 36.0, 8.0, 28.0, 64.0, 34.0, 6.0, 26.0, 62.0, 52.0, 24.0, 44.0, 16.0, 50.0, 22.0, 42.0, 14.0};

static float toned_noise(float2 p, float seed) {
    const float2 cell = floor(p * 128.0);
    const float2 f = fract(p * 128.0);
    auto value = [seed](float2 c) {
        const uint2 q = uint2(int2(c) & 127);
        uint h = q.x * 374761393u + q.y * 668265263u + uint(seed * 1013.0) * 2246822519u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return 0.05 + 0.9 * float(h & 0xffffu) / 65535.0;
    };
    const float2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(value(cell), value(cell + float2(1, 0)), u.x), mix(value(cell + float2(0, 1)), value(cell + float2(1, 1)), u.x), u.y);
}

static float3 toned_world_fog(float3 rgb, float3 world, float dist, constant FrameUniforms& frame) {
    const float rain = frame.toned_fog_params.y;
    const float a = 0.225;
    const float b = 0.46166;
    const float start = (1.0 - rain) * frame.fog_range.x * a;
    const float end = ((frame.fog_range.y - 22500.0) * (1.0 - rain) + 22500.0) * b;
    const float f = saturate((dist - start) / max(end - start, 1.0));
    const float t = frame.fog_range.z;
    const float2 p = float2((world.x + world.z) * 0.5, world.y);
    const float n1 = toned_noise(p * 4e-5 + t * float2(0.0056, -0.0049), 2.0);
    const float n3 = toned_noise(p * 6e-5 + t * float2(0.0, -0.0147), 1.0);
    const float n2 = toned_noise(p * 2e-5 + t * float2(0.0063, -0.0028), 2.0);
    const float3 r = world - frame.camera_position.xyz + float3(0.0, 1800.0, 0.0);
    float path = length(r) * exp(-0.00065);
    const float ramp = max(0.0, (start + 0.35 - end) * 16000.0);
    const float h = saturate((dist - ramp) / max(6400.0 - ramp, 1.0));
    if (abs(r.y) > 0.01) {
        const float w1 = saturate(pow(1.0 - n1, 2.0) * 0.5);
        const float c1 = (1.0 - w1) * 0.6 * max(0.0, 1.0 - abs(f - 0.2) * 5.0);
        const float c2 = pow(max(0.0, 1.0 - abs(f - 0.4) * 5.0) * n3, 1.5);
        const float c3 = pow(max(0.0, 1.0 - abs(f - 0.6) * 5.0) * n2, 1.5);
        const float w2 = saturate(pow(1.0 - n1, 2.0) * 1.5);
        const float c4 = (1.0 - w2) * max(0.0, 1.0 - abs(f - 0.8) * 5.0);
        const float m = mix((c3 + c2) * 2.0 + c1 + c4, 1.0, 0.7);
        const float g = r.y * 0.00065 * h * m;
        if (abs(g) > 1e-6) path = (1.0 - exp(-g)) * path / g;
    }
    const float height = 1.0 - exp(-h * frame.toned_fog1.w * path);
    float fog = (pow(height, 6.0) * 1.5 + (1.0 - exp(-2.0 * f)) * 1.05) * 0.5;
    fog = mix(fog, 1.0, saturate(mix(0.75, 2.0, rain) * f));
    fog = mix(fog, f, rain);
    return mix(rgb, mix(frame.toned_fog0.rgb, frame.toned_fog1.rgb, f), saturate(fog));
}

static float3 scene_fog(float3 rgb, float3 world, float dist, bool outdoor, constant FrameUniforms& frame,
                        texture2d<float> ground, texture2d<float> sky_view, sampler s) {
    const float fog = saturate((dist - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
    const float3 view = normalize(world - frame.camera_position.xyz);
    if (frame.underwater.x > 0.5) {
        const float path = underwater_path(frame.camera_position.xyz, view, dist, frame.underwater.y);
        const float water_fog = saturate((path - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x));
        return mix(underwater_absorb(rgb, path), underwater_color(view, frame), water_fog);
    }
    if (frame.toned_fog0.w > 0.5) {
        return toned_world_fog(rgb, world, dist, frame);
    }
    const float hazed = outdoor ? 1.0 - (1.0 - fog) * (1.0 - mist_amount(world, dist, frame, ground, s)) : fog;
    if (hazed > 0.0) {
        const float3 haze = frame.sky_params.z > 0.5 ? sky_fog_fast(view, frame, sky_view, s)
                                                     : frame.fog_color.rgb + sun_scatter(view, frame.sun_direction.xyz, frame.sun_glow.rgb);
        rgb = mix(rgb, haze, hazed);
    }
    return rgb;
}

static float4 shade_scene(FragmentIn in,
                          constant FrameUniforms& frame,
                          constant MaterialUniforms& material,
                          constant DynamicLights& lights,
                          texture2d<float> albedo,
                          texture2d_array<float> lightmaps,
                          texture2d<float> environment,
                          texture2d<float> water_environment,
                          sampler albedo_sampler,
                          sampler lightmap_sampler,
                          texture2d<float> detail,
                          texture2d<float> next,
                          texture2d<float> other,
                          constant RoomLights& rooms,
                          depth2d_array<float> shadow_map,
                          sampler shadow_sampler,
                          constant PointShadows& points,
                          depth2d_array<float> point_map,
                          depth2d_array<float> point_static,
                          depth2d_array<float> flame_map,
                          texture2d<float> ground,
                          texture2d<float> sky_view,
                          texture2d<float> roof,
                          texture2d<float> grain,
                          texture2d<float> relief_map,
                          const device uint* light_tiles,
                          thread float4& gbuffer_albedo,
                          thread float4& gbuffer_normal) {
    const float2 uv = in.uv + material.params.zw * frame.fog_range.z;
    const float mip_bias = frame.texturing.w;
    const float sharpen = exp2(mip_bias);
    float4 texel = albedo.sample(albedo_sampler, uv, bias(mip_bias));
    if (frame.texturing.y > 0.5 && material.relief.y > 0.5) {
        texel = unstretch(texel, uv, in.world, albedo, albedo_sampler, sharpen);
    }
    if (frame.texturing.x > 0.5 && material.surface.w > 0.0) {
        const float2 fine = uv * kDetailRepeat;
        const float2 gx = dfdx(fine) * sharpen;
        const float2 gy = dfdy(fine) * sharpen;
        if (in.distance < kDetailFar) {
            const float fade = 1.0 - smoothstep(kDetailNear, kDetailFar, in.distance);
            const float g = grain.sample(albedo_sampler, fine, gradient2d(gx, gy)).r;
            texel.rgb *= 1.0 + (g - 0.5) * 2.0 * material.surface.w * fade;
        }
    }
    if (material.frame.x > 0.0) {
        texel = mix(texel, next.sample(albedo_sampler, uv, bias(mip_bias)), material.frame.x);
    }
    const bool classic_water = material.water.x > 0.5;
    if (classic_water) {
        texel.rgb = mix(texel.rgb, frame.fog_color.rgb, kWaterFogMix + kWaterFogRain * frame.water_deep.y);
    }
    if (material.frame.y > 0.5) {
        const float side = in.lightmap_uv.y - 0.5;
        const float weight = smoothstep(0.25, 0.75, in.lightmap_uv.x + side * ground_noise(in.world.xz));
        texel = mix(texel, other.sample(albedo_sampler, in.uv2, bias(mip_bias)), weight);
    }
    float coverage = material.tint.a * in.fade;
    if (kCutout) {
        coverage *= texel.a;
        if (frame.enhanced.y > 0.5 && material.environment.w > 0.5) {
            coverage = saturate((texel.a - material.params.x) / max(fwidth(texel.a), 0.0001) + 0.5) * material.tint.a * in.fade;
            if (coverage <= 0.0) {
                discard_fragment();
            }
        } else if (texel.a < material.params.x) {
            discard_fragment();
        }
    }
    if (kDeferred && coverage < 1.0) {
        const uint2 cell = uint2(in.position.xy) & 7u;
        if (coverage * 64.0 < kDitherLevels[cell.x * 8u + cell.y]) {
            discard_fragment();
        }
    }
    if (kClip && frame.water_plane.x > 0.5) {
        if (in.world.y < frame.water_plane.y) {
            discard_fragment();
        }
        coverage = 1.0;
    }
    const bool unlit = material.params.y > 0.5;
    float3 light = unlit ? mix(float3(1.0), frame.daylight.rgb, in.outdoor) : (kDeferred ? float3(0.0) : in.light);
    float3 face = normalize(cross(dfdx(in.world), dfdy(in.world)));
    if (dot(face, in.world - frame.camera_position.xyz) > 0.0) {
        face = -face;
    }
    if (classic_water) {
        coverage = texel.a * water_classic_alpha(in.world, face, frame) * in.fade;
    }
    if (frame.enhanced.x > 0.5 && length_squared(in.normal) > 0.25) {
        float3 smooth = normalize(in.normal);
        if (dot(smooth, face) < 0.0) {
            smooth = -smooth;
        }
        face = smooth;
    }
    float sun_seen = 1.0;
    float shadow_cover = 0.0;
    const bool sun_model = !kDeferred && frame.baked_sun.w > 0.0 && !unlit && in.outdoor > 0.5;
    if (!kDeferred && frame.shadow.x > 0.0 && !unlit && in.outdoor > 0.5) {
        const float2 seen = shadow_visibility(in.world, dot(in.world - frame.camera_position.xyz, frame.camera_forward.xyz),
                                              frame, shadow_map, shadow_sampler);
        sun_seen = seen.x;
        shadow_cover = seen.y;
        const float legacy = sun_model ? 1.0 - frame.sun_light.w : 1.0;
        light *= 1.0 - frame.shadow.x * (1.0 - sun_seen) * legacy;
    }
    if (sun_model) {
        light = sun_lighting(light, in.sun_mix, face, shadow_cover, sun_seen, in.actor, frame);
    }
    float3 bump = face;
    float cavity = 1.0;
    if (frame.texturing.z > 0.5 && material.relief.x > 0.0) {
        const float3x3 tangents = cotangent_frame(face, in.world, uv);
        const float4 r = relief_map.sample(albedo_sampler, uv, bias(mip_bias));
        const float strength = material.relief.x * (1.0 - smoothstep(kReliefNear, kReliefFar, in.distance));
        bump = normalize(tangents * float3((r.xy * 2.0 - 1.0) * strength * kReliefTilt, 1.0));
        cavity = 1.0 - kReliefCavity * strength * saturate((0.5 - r.z) * 4.0);
        if (!kDeferred && in.outdoor > 0.5 && !unlit) {
            const bool day = frame.sun_direction.y > 0.02;
            const float3 to_light = day ? normalize(frame.sun_direction.xyz) : frame.moon_direction.xyz;
            const float direct = (day ? 1.0 : 0.5) * mix(0.35, 1.0, sun_seen);
            light *= max(0.0, 1.0 + kReliefSun * direct * (dot(bump, to_light) - dot(face, to_light)));
        }
    }
    const bool lightmapped = in.lightmap_layer != 0xFFFF;
    float3 removed = float3(0.0);
    float3 lightmap_factor = float3(1.0);
    if (!kDeferred && !unlit && in.room != 0 && (lightmapped || in.outdoor < 0.5) && points.color[0].w + points.color[1].w > 0.5) {
        removed = baked_light_shadow(in, face, points, point_map, point_static, shadow_sampler);
    }
    if (lightmapped && !unlit) {
        const bool bicubic = rooms.params.z > 0.5;
        float3 baked = sample_lightmap(lightmaps, lightmap_sampler, in.lightmap_uv, in.lightmap_layer, bicubic);
        if (rooms.count.z > 0 && rooms.params.w > 0.0) {
            const float3 night = sample_lightmap(lightmaps, lightmap_sampler, in.lightmap_uv, in.lightmap_layer + rooms.count.z, bicubic);
            baked = mix(baked, night, rooms.params.w);
        }
        if (kDeferred) {
            lightmap_factor = mix(float3(0.4), float3(1.0), saturate(baked));
        } else {
            light += max(baked - removed, baked * 0.2) * frame.light_scale.y;
        }
    } else if (!unlit && kDeferred) {
        lightmap_factor = mix(float3(0.4), float3(1.0), in.stage);
    } else if (!unlit && !kDeferred) {
        light = max(light - removed * frame.light_scale.y, light * 0.4);
    }
    if (!kDeferred && in.lightmap_layer == 0xFFFF && !unlit && rooms.count.y > 0) {
        const uint spills = rooms.count.y >= 32 ? 0xFFFFFFFFu : (1u << rooms.count.y) - 1u;
        const uint tile = (uint(in.position.y) >> lights.count.z) * lights.count.y + (uint(in.position.x) >> lights.count.z);
        const uint spill_mask = rooms.count.w > 0 && lights.count.w > 0 ? light_tiles[rooms.count.w + tile] & spills : spills;
        light += spill_light(in.world, face, rooms, spill_mask) * frame.light_scale.y;
    }
    uint light_mask = 0u;
    if (lights.count.x > 0) {
        const uint all = lights.count.x >= 32 ? 0xFFFFFFFFu : (1u << lights.count.x) - 1u;
        light_mask = lights.count.w > 0
                         ? light_tiles[(uint(in.position.y) >> lights.count.z) * lights.count.y + (uint(in.position.x) >> lights.count.z)] & all
                         : all;
    }
    if (!kDeferred && !unlit && lights.count.x > 0) {
        light += dynamic_light(in.world, bump, lights, points, point_map, flame_map, shadow_sampler, light_mask);
    }
    float exposed = 0.0;
    if ((frame.weather.x > 0.0 || frame.weather.y > 0.0 || frame.weather.z > 0.0) && in.outdoor > 0.5 && !unlit &&
        in.actor < 0.5) {
        const float top = roof.sample(lightmap_sampler, (in.world.xz - frame.roof_map.xy) * frame.roof_map.zw, level(0)).r;
        exposed = smoothstep(top - 60.0, top - 15.0, in.world.y);
        light += frame.weather.z * kFlashLight * kFlashColor * mix(0.35, 1.0, exposed);
    }
    light *= cavity;
    float3 rgb = texel.rgb * light * material.tint.rgb;
    float3 surface = texel.rgb * material.tint.rgb * cavity * lightmap_factor;
    if ((frame.weather.x > 0.0 || frame.weather.y > 0.0) && exposed > 0.0 && material.surface.x > 0.0) {
        const float3 view = normalize(in.world - frame.camera_position.xyz);
        const float wet = frame.weather.x * exposed * mix(0.35, 1.0, saturate(face.y));
        float puddle = 0.0;
        float3 normal = bump;
        const float2 wide_uv = in.world.xz / 900.0;
        const float2 tight_uv = in.world.xz / 260.0 + 0.37;
        const float2 wide_dx = dfdx(wide_uv);
        const float2 wide_dy = dfdy(wide_uv);
        const float2 tight_dx = dfdx(tight_uv);
        const float2 tight_dy = dfdy(tight_uv);
        const float level = smoothstep(0.93, 0.985, face.y);
        if (material.surface.y > 0.5 && frame.weather.y > 0.0 && level > 0.0 && in.distance < kPuddleFar) {
            const float noise =
                0.6 * detail.sample(albedo_sampler, wide_uv, gradient2d(wide_dx, wide_dy)).g +
                0.4 * detail.sample(albedo_sampler, tight_uv, gradient2d(tight_dx, tight_dy)).g;
            const float gap = 0.35 - dot(texel.rgb, float3(0.3, 0.5, 0.2));
            const float shape = saturate((noise - 0.42) / 0.5) + gap * 0.5;
            const float fill = 1.0 - frame.weather.y * 0.5;
            puddle = level * exposed * smoothstep(fill, fill + 0.05, shape) * saturate(frame.weather.y * 4.0);
            normal = normalize(mix(bump, face, puddle));
            if (puddle > 0.0 && frame.weather.w > 0.0 && in.distance < kRippleFar) {
                const float2 ripple = rain_ripple(in.world.xz, frame.fog_range.z) * frame.weather.w;
                normal = normalize(normal + float3(ripple.x, 0.0, ripple.y) * 0.5 * puddle);
            }
        }
        const float soaked = mix(mix(1.0, material.surface.x, wet), 0.3, puddle);
        rgb *= soaked;
        surface *= soaked;
        const float gloss = max(wet * material.surface.z, puddle);
        const float sheen = mix(kWetSheen * wet * material.surface.z, kPuddleSheen, puddle);
        const float3 r = reflect(view, normal);
        const float fresnel = 0.04 + 0.96 * pow(1.0 - saturate(dot(-view, normal)), 5.0);
        const float3 mirrored = frame.sky_params.z > 0.5 && in.distance < kWetSkyFar
                                    ? sky_color(float3(r.x, abs(r.y), r.z), sky_view, lightmap_sampler)
                                    : mix(frame.fog_color.rgb, frame.sky_zenith.rgb, saturate(r.y));
        rgb += (mirrored + frame.weather.z * kFlashColor) * fresnel * sheen;
        if (lights.count.x > 0) {
            rgb += wet_highlights(in.world, normal, -view, mix(30.0, 400.0, puddle), lights, light_mask) * gloss *
                   kWetSpecular * mix(0.5, 1.0, puddle);
        }
    }
    if (frame.sun_direction.w > 0.0 && in.plant > 0.5 && in.outdoor > 0.5 && !unlit) {
        const float3 to_sun = frame.sun_direction.xyz;
        const float3 view = normalize(in.world - frame.camera_position.xyz);
        const float behind = saturate(0.2 - 2.0 * dot(face, to_sun));
        const float toward = pow(saturate(dot(view, to_sun)), 2.0);
        const float through = behind * (0.25 + 0.75 * toward) * mix(0.5, 1.0, sun_seen);
        const float3 leaf = texel.rgb * material.tint.rgb;
        rgb += leaf * saturate(leaf * 1.5 + 0.4) * frame.daylight.rgb * through * frame.sun_direction.w;
    }
    if (material.environment.x > 0.0 && !classic_water) {
        const float3 normal = face;
        const float3 view = normalize(in.world - frame.camera_position.xyz);
        const float3 r = reflect(view, normal);
        float3 reflection;
        if (material.environment.y > 0.5) {
            reflection = water_environment.sample(albedo_sampler, r.xy).rgb;
        } else {
            const float3 eye = float3(dot(r, frame.camera_right.xyz), dot(r, frame.camera_up.xyz),
                                      dot(r, frame.camera_forward.xyz));
            reflection = environment.sample(albedo_sampler, 0.5 * (eye.xy + eye.z)).rgb;
        }
        const float background = dot(frame.fog_color.rgb, float3(0.299, 0.587, 0.114));
        rgb += reflection * material.environment.x * background;
    }
    if (frame.underwater.x > 0.5 && in.world.y < frame.underwater.y && !unlit) {
        const float depth = frame.underwater.y - in.world.y;
        const float2 xz = in.world.xz + in.world.y * float2(0.6, 0.45);
        const float time = frame.fog_range.z;
        const float c = min(detail.sample(albedo_sampler, xz / 170.0 + time * float2(0.015, 0.01)).r,
                            detail.sample(albedo_sampler, xz / 221.0 - time * float2(0.01, 0.018)).r);
        const float caustic = 1.0 + c * 2.0 * frame.underwater.z * smoothstep(0.3, 0.8, face.y) * (1.0 - smoothstep(200.0, 900.0, depth));
        rgb *= caustic;
        surface *= caustic;
    }
    if (!kDeferred && material.environment.z < 0.5) {
        rgb = scene_fog(rgb, in.world, in.distance, in.outdoor > 0.5, frame, ground, sky_view, lightmap_sampler);
    }
    if (kDeferred) {
        const float flags = 8.0 + (unlit ? 0.0 : 2.0) + (in.outdoor > 0.5 ? 1.0 : 0.0) + (material.environment.z < 0.5 ? 0.0 : 4.0);
        gbuffer_albedo = float4(unlit ? float3(0.0) : surface, flags / 16.0);
        gbuffer_normal = float4(bump * 0.5 + 0.5, saturate(in.baked));
    }
    return float4(rgb, coverage);
}


constant float kRippleCrest = 1.0;
constant float kWaveSlope = 1.2;
constant float kWaveCrest = 0.012;
constant float kWaveBorder = 12.0;
constant float kFoamActorNear = 80.0;
constant float kFoamActorFar = 160.0;
constant float kFoamActorHeight = 250.0;

static float foam_clear(constant FrameUniforms& frame, float3 p) {
    float clear = 1.0;
    for (int i = 0; i < 16; ++i) {
        const float4 pusher = frame.pushers[i];
        if (pusher.w <= 0.0) break;
        if (abs(pusher.y - p.y) > kFoamActorHeight) continue;
        clear = min(clear, smoothstep(kFoamActorNear, kFoamActorFar, distance(pusher.xz, p.xz)));
    }
    return clear;
}

static float wave_height(texture2d<float> wave, float2 p, constant FrameUniforms& frame) {
    constexpr sampler linear(filter::linear, address::clamp_to_zero);
    const float span = frame.wave_area.z * frame.wave_area.w;
    return wave.sample(linear, (p - frame.wave_area.xy) / span).r;
}

static float2 wave_slope(texture2d<float> wave, constant FrameUniforms& frame, float2 p, thread float& crest) {
    crest = 0.0;
    if (frame.wave_area.w <= 0.0) return float2(0.0);
    const float span = frame.wave_area.z * frame.wave_area.w;
    const float2 uv = (p - frame.wave_area.xy) / span;
    if (any(uv < 0.0) || any(uv > 1.0)) return float2(0.0);
    const float edge = smoothstep(0.0, 0.08, min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y)));
    const float c = frame.wave_area.z;
    const float h = wave_height(wave, p, frame);
    const float hx = wave_height(wave, p + float2(c, 0.0), frame) - wave_height(wave, p - float2(c, 0.0), frame);
    const float hz = wave_height(wave, p + float2(0.0, c), frame) - wave_height(wave, p - float2(0.0, c), frame);
    crest = max(h, 0.0) * kWaveCrest * edge;
    return float2(hx, hz) / (2.0 * c) * kWaveSlope * edge;
}

struct WaveStep {
    float2 origin;
    float cell;
    float damping;
    int2 shift_current;
    int2 shift_previous;
    float speed;
    uint count;
    float2 pad;
    float4 sources[16];
};

static float wave_read(texture2d<float, access::read> t, int2 g, int size) {
    if (g.x < 0 || g.y < 0 || g.x >= size || g.y >= size) return 0.0;
    return t.read(uint2(g)).r;
}

kernel void water_wave_step(texture2d<float, access::read> current [[texture(0)]],
                            texture2d<float, access::read> previous [[texture(1)]],
                            texture2d<float, access::write> next [[texture(2)]],
                            constant WaveStep& step [[buffer(0)]],
                            uint2 gid [[thread_position_in_grid]]) {
    const int size = int(next.get_width());
    if (int(gid.x) >= size || int(gid.y) >= size) return;
    const int2 g = int2(gid);
    const int2 a = g + step.shift_current;
    const int2 b = g + step.shift_previous;
    const float c = wave_read(current, a, size);
    const float l = wave_read(current, a - int2(1, 0), size);
    const float r = wave_read(current, a + int2(1, 0), size);
    const float u = wave_read(current, a - int2(0, 1), size);
    const float d = wave_read(current, a + int2(0, 1), size);
    float h = (2.0 * c - wave_read(previous, b, size) + step.speed * (l + r + u + d - 4.0 * c)) * step.damping;
    const float2 world = step.origin + (float2(g) + 0.5) * step.cell;
    for (uint i = 0; i < step.count; ++i) {
        const float4 source = step.sources[i];
        const float q = distance(world, source.xy) / source.z;
        if (q < 1.0) {
            const float k = 1.0 - q * q;
            h -= source.w * k * k;
        }
    }
    const float border = min(min(float(g.x), float(g.y)), min(float(size - 1 - g.x), float(size - 1 - g.y)));
    h *= smoothstep(0.0, kWaveBorder, border);
    next.write(float4(h, 0.0, 0.0, 0.0), gid);
}

fragment float4 scene_fragment(FragmentIn in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant MaterialUniforms& material [[buffer(2)]],
                               constant DynamicLights& lights [[buffer(6)]],
                               constant RoomLights& rooms [[buffer(7)]],
                               depth2d_array<float> shadow_map [[texture(9)]],
                               sampler shadow_sampler [[sampler(2)]],
                               constant PointShadows& points [[buffer(8)]],
                               depth2d_array<float> point_map [[texture(10)]],
                               depth2d_array<float> point_static [[texture(11)]],
                               depth2d_array<float> flame_map [[texture(12)]],
                               texture2d<float> ground [[texture(13)]],
                               texture2d<float> sky_view [[texture(14)]],
                               texture2d<float> roof [[texture(18)]],
                               texture2d<float> grain [[texture(19)]],
                               texture2d<float> relief_map [[texture(20)]],
                               const device uint* light_tiles [[buffer(9)]],
                               texture2d<float> albedo [[texture(0)]],
                               texture2d_array<float> lightmaps [[texture(1)]],
                               texture2d<float> environment [[texture(2)]],
                               texture2d<float> water_environment [[texture(3)]],
                               texture2d<float> detail [[texture(6)]],
                               texture2d<float> next [[texture(7)]],
                               texture2d<float> other [[texture(8)]],
                               sampler albedo_sampler [[sampler(0)]],
                               sampler lightmap_sampler [[sampler(1)]]) {
    float4 unused_albedo;
    float4 unused_normal;
    return shade_scene(in, frame, material, lights, albedo, lightmaps, environment, water_environment, albedo_sampler,
                       lightmap_sampler, detail, next, other, rooms, shadow_map, shadow_sampler, points, point_map, point_static, flame_map, ground, sky_view, roof, grain, relief_map, light_tiles,
                       unused_albedo, unused_normal);
}

struct SceneDistanceOut {
    float4 color [[color(0)]];
    half distance [[color(1)]];
};

constant float3 kWaterRefractTint = float3(0.2, 0.01, 0.005);
constant float kWaterNear = 10.0;
constant float kWaterRippleWeight = 0.3;
constant float kWaterLayerDrift = 4.0;
constant float kWaterSsrReach = 4000.0;
constant float kWaterSsrRipple = 0.2;

static float3 water_rgb_to_hsv(float3 c) {
    const float high = max(c.r, max(c.g, c.b));
    const float low = min(c.r, min(c.g, c.b));
    const float range = high - low;
    float h = 0.0;
    if (range > 1e-6) {
        if (high == c.r) {
            h = fmod((c.g - c.b) / range + 6.0, 6.0);
        } else if (high == c.g) {
            h = (c.b - c.r) / range + 2.0;
        } else {
            h = (c.r - c.g) / range + 4.0;
        }
    }
    return float3(h * 60.0, high > 1e-6 ? range / high : 0.0, high);
}

static float3 water_hsv_to_rgb(float3 hsv) {
    const float h = fmod(fmod(hsv.x, 360.0) + 360.0, 360.0) / 60.0;
    const float s = saturate(hsv.y);
    const float3 k = saturate(abs(fmod(h + float3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0);
    return hsv.z * mix(float3(1.0), k, s);
}

static float3 water_ripple(texture2d<float> ripple, sampler s, float2 uv) {
    const float3 t = ripple.sample(s, uv).rgb * 2.0 - 1.0;
    return float3(t.r, t.b, t.g);
}

static float water_view_z(float d, constant FrameUniforms& frame) {
    return d > 1e-7 ? frame.projection.y / max(d - frame.projection.x, 1e-9) : 1e9;
}

static float water_scene_z(depth2d<float> depth, float2 pixel, constant FrameUniforms& frame) {
    const uint2 p = uint2(clamp(pixel, float2(0.0), frame.projection.zw - 1.0));
    return water_view_z(depth.read(p), frame);
}

static float water_foam(float2 p, float thickness, float dist, float time, float2 warp, texture2d<float> detail, sampler s) {
    const float4 foam_a = detail.sample(s, p / 260.0 + warp + time * float2(0.012, 0.007));
    const float4 foam_b = detail.sample(s, p / 150.0 - warp * 0.7 + time * float2(-0.009, 0.013));
    const float fbm = foam_a.g * 0.6 + foam_b.g * 0.4;
    const float emergence = saturate(foam_a.g * 1.4 - 0.2);
    const float level = smoothstep(45.0, 0.0, thickness);
    const float bands = smoothstep(0.55, 0.95, sin(thickness * 0.09 - time * 1.2) * 0.5 + 0.5) *
                        smoothstep(150.0, 30.0, thickness);
    const float combined = fbm * mix(emergence, 1.0, level) + level * 0.45 + bands * 0.3;
    return smoothstep(0.95, 1.08, combined) * (0.7 + 0.3 * foam_b.b) * smoothstep(0.0, 3.0, thickness) *
           (1.0 - smoothstep(1500.0, 4000.0, dist));
}

static float3 water_world_fog(float3 rgb, FragmentIn in, float3 view, constant FrameUniforms& frame,
                              texture2d<float> ground, texture2d<float> sky_view, sampler clamped) {
    const float fog = 1.0 - (1.0 - saturate((in.distance - frame.fog_range.x) / (frame.fog_range.y - frame.fog_range.x))) *
                                (1.0 - mist_amount(in.world, in.distance, frame, ground, clamped));
    if (fog <= 0.0) {
        return rgb;
    }
    const float3 haze = frame.sky_params.z > 0.5 ? sky_fog_fast(view, frame, sky_view, clamped)
                                                 : frame.fog_color.rgb + sun_scatter(view, frame.sun_direction.xyz, frame.sun_glow.rgb);
    return mix(rgb, haze, fog);
}

static float4 water_ssr(float3 world, float3 r, float water_z, constant FrameUniforms& frame, depth2d<float> depth,
                        texture2d<float> scene) {
    const float4 c0 = frame.view_projection * float4(world, 1.0);
    const float4 c1 = frame.view_projection * float4(world + r * 15000.0, 1.0);
    if (c0.w <= kWaterNear || c1.w <= kWaterNear) {
        return float4(0.0);
    }
    const float2 n0 = c0.xy / c0.w;
    const float2 n1 = c1.xy / c1.w;
    const float span = length(n1 - n0);
    if (span < 1e-4) {
        return float4(0.0);
    }
    const float2 dir = (n1 - n0) / span;
    for (int i = 1; i <= 6; ++i) {
        const float step = float(i) / 60.0;
        const float2 ndc = n0 + dir * step;
        if (any(abs(ndc) > 1.0)) {
            break;
        }
        const float t = saturate(step / span);
        const float ray_z = 1.0 / mix(1.0 / c0.w, 1.0 / c1.w, t);
        const float2 pixel = (ndc * float2(0.5, -0.5) + 0.5) * frame.projection.zw;
        const uint2 p = uint2(clamp(pixel, float2(0.0), frame.projection.zw - 1.0));
        const float d = depth.read(p);
        if (d <= 1e-7) {
            continue;
        }
        const float scene_z = water_view_z(d, frame);
        if (ray_z > scene_z && scene_z > water_z) {
            return float4(scene.read(p).rgb * 0.5, 1.0);
        }
    }
    return float4(0.0);
}

struct WaterProbe {
    float4 rect;
    float4 center;
};

struct WaterProbeSet {
    WaterProbe probe[9];
};

static float4 water_probe_reflection(float3 p, float3 r, constant WaterProbeSet& probes, texturecube_array<float> cubes,
                                     sampler clamped) {
    float weights[9];
    float sum = 0.0;
    for (int i = 0; i < 9; ++i) {
        const float4 rect = probes.probe[i].rect;
        weights[i] = 0.0;
        if (rect.x == rect.z && rect.y == rect.w) continue;
        const float2 c = (rect.xy + rect.zw) * 0.5;
        const float2 size = rect.zw - rect.xy;
        const float r_in = min(size.x, size.y) * 0.5;
        const float r_out = length(size) * 0.5;
        weights[i] = 1.0 - saturate((length(p.xz - c) - r_in) / max(r_out - r_in, 0.001));
        sum += weights[i];
    }
    if (sum <= 0.0) {
        weights[0] = 1.0;
        sum = 1.0;
    }
    float4 result = float4(0.0);
    for (int i = 0; i < 9; ++i) {
        if (weights[i] <= 0.0) continue;
        const float4 rect = probes.probe[i].rect;
        const float layer = probes.probe[i].center.w;
        if (layer < 0.0) continue;
        const float3 c = float3((rect.x + rect.z) * 0.5, probes.probe[i].center.y, (rect.y + rect.w) * 0.5);
        const float radius = length(rect.zw - rect.xy);
        const float3 q = p - c;
        const float qr = dot(q, r);
        const float k = sqrt(max(radius * radius - dot(q, q) + qr * qr, 0.0));
        const float t = max(-(k + qr), k - qr);
        const float3 dir = q + t * r;
        result += weights[i] * cubes.sample(clamped, dir, uint(layer));
    }
    return result / (sum + 1e-5);
}

static float4 shade_water_deep(FragmentIn in, constant FrameUniforms& frame, constant MaterialUniforms& material,
                             texture2d<float> albedo, texture2d<float> next, texture2d<float> ripple,
                             texture2d<float> scene, depth2d<float> depth, constant WaterProbeSet& probes,
                             texturecube_array<float> cubes, texture2d<float> detail, texture2d<float> waves,
                             texture2d<float> ground, texture2d<float> sky_view, texture2d<float> wave, sampler s,
                             sampler clamped) {
    const float time = frame.fog_range.z;
    const float rain = frame.water_deep.y;
    const float3 to_point = in.world - frame.camera_position.xyz;
    const float dist = max(length(to_point), 0.001);
    const float3 view = to_point / dist;
    float3 face = normalize(cross(dfdx(in.world), dfdy(in.world)));
    if (dot(face, view) > 0.0) {
        face = -face;
    }
    float3 vertex_normal = face;
    if (length_squared(in.normal) > 0.25) {
        vertex_normal = normalize(in.normal);
        if (dot(vertex_normal, face) < 0.0) {
            vertex_normal = -vertex_normal;
        }
    }
    const float2 base = in.world.xz * float2(0.0024, 0.0016);
    const float travel = frame.water_deep.z;
    const float3 n1 = water_ripple(ripple, s, 0.5 * (base + float2(0.0, 0.0063 * kWaterLayerDrift) * travel));
    const float3 n2 = water_ripple(ripple, s, 0.5 * (in.world.xz * 0.0036 - float2(0.0, 0.0126 * kWaterLayerDrift) * travel));
    const float3 n = 0.5 * (n1 + n2);
    float crest = 0.0;
    const float2 rings = wave_slope(wave, frame, in.world.xz, crest);
    const float3 normal = normalize(normalize(kWaterRippleWeight * n + 0.5 * vertex_normal) - float3(rings.x, 0.0, rings.y));

    const float water_z = max(dot(to_point, frame.camera_forward.xyz), kWaterNear);
    const bool copied = frame.water_deep.w > 0.5;
    const float scene_z = copied ? water_scene_z(depth, in.position.xy, frame) : water_z + 1000.0;
    const float d1 = sqrt(saturate((scene_z - water_z) * 0.001));
    float3 refraction = float3(0.0);
    float d2 = d1;
    float2 refract_pixel = in.position.xy;
    if (copied) {
        const float2 offset = normal.xz * 0.05 * frame.projection.zw * saturate((d1 - 0.22) * 10.0);
        const float2 p1 = clamp(in.position.xy + offset, float2(0.0), frame.projection.zw - 1.0);
        const float z1 = water_scene_z(depth, p1, frame);
        refract_pixel = z1 < water_z ? in.position.xy : p1;
        const float z2 = water_scene_z(depth, refract_pixel, frame);
        d2 = sqrt(saturate((z2 - water_z) * 0.001));
        refraction = scene.read(uint2(refract_pixel)).rgb;
        const float tint = saturate(0.75 - 1.5 * (pow(1.0 - d1, 4.0) + 20.0 * kWaterNear / water_z));
        refraction = mix(refraction, refraction * kWaterRefractTint, tint);
    }

    const float3 diffuse = albedo.sample(s, in.uv, level(16.0)).rgb;

    const float above = frame.underwater.x > 0.5 ? 0.0 : 1.0;
    const float indoor = in.outdoor > 0.5 ? 0.0 : 1.0;
    const float3 fog = frame.fog_color.rgb;
    const float3 r = normalize(reflect(view, normal));
    const float mu = abs(dot(r, normal));
    const float4 light_pos = frame.water_light;
    const float3 to_light = normalize(light_pos.xyz + float3(0.0, 0.08, 0.0));
    const float lr = dot(to_light, r);
    const float sun_disc = saturate((mix(lr, 0.996, sqrt(saturate(-12.5 * light_pos.y))) - 0.998) * 1024.0);
    const float spec = saturate(2.9 * light_pos.w * light_pos.y);

    float4 mirrored = water_probe_reflection(in.world, r, probes, cubes, clamped);
    mirrored.a = saturate(mirrored.a);
    if (copied && dist >= kWaterSsrReach) {
        const float3 traced_r = normalize(reflect(view, normalize(mix(vertex_normal, normal, kWaterSsrRipple))));
        const float4 traced = water_ssr(in.world, traced_r, water_z, frame, depth, scene);
        mirrored = mix(mirrored, traced, traced.a);
    }
    const float sky_weight = mix(1.0, saturate(1.0 + 0.3 * rain - 2.0 * saturate(mirrored.a - 0.5)), above);
    const float3 light_color = frame.water_sun.rgb;
    const float3 sky = mix(fog, mix(sqrt(2.0 * fog), 0.5 * fog * fog, mu), above) +
                       0.5 * light_color * light_color * pow(saturate(lr), 3.0);
    const float3 reflected = mix(mix(mirrored.rgb, fog, 0.25), sky, 0.5 * sky_weight);

    const float x = 1.0 - mu;
    float3 hsv = water_rgb_to_hsv(diffuse);
    hsv.x += 40.0 * (0.087 - 1.048 * (x - 0.75) / (1.0 + 8.0 * abs(x - 0.75)));
    hsv.y -= 2.256 * (x - 0.85) / (1.0 + 8.0 * abs(x - 0.85)) + 0.046;
    hsv.z *= 0.3;
    const float3 body = mix(water_hsv_to_rgb(hsv), fog, 0.15 + 0.15 * rain);

    const float fresnel = above * (0.85 - 0.6 * indoor) * (1.0 - saturate(pow(mu, 1.5) + 0.75 * sky_weight));
    const float3 surface = mix(body, 0.6 * reflected, fresnel) * (0.5 + 0.5 * spec);
    const float near = saturate(2.0 - water_z / 500.0);
    const float grazing = (1.0 - max(0.85 * abs(dot(normal, view)), pow(saturate(2.857 * d2), 2.0))) * near;
    const float sparkle_mask = mix(1.0, waves.sample(s, in.world.xz * 0.007 - float2(0.05 * time, 0.0)).r, mix(0.95, 0.35, indoor));
    const float glint = mix(0.05, 1.0, light_pos.w) * 0.15 * sqrt(saturate(to_light.y)) * pow(saturate(grazing), 1.5) * sparkle_mask;
    const float3 sun = (1.0 - indoor) * (sky * (0.5 + 0.5 * spec) * (1.0 - mu) * (0.75 * sky_weight + 0.25) * mix(0.25, 0.5, above) +
                                         above * light_color * 0.75 * sky_weight * (1.0 - rain) * sun_disc * mix(sky, float3(1.0), 0.75));
    const float shore = saturate((d2 - 0.12) * 10.0);
    float3 total = (surface + glint + sun) / (0.9 * min(2.0 - to_light.y, 1.0 + shore));
    total += mix(float3(1.0), frame.daylight.rgb, in.outdoor) * (crest * kRippleCrest);
    const float opacity = copied ? mix(0.8, saturate((d2 - 0.1) * 3.333), above) : 1.0;
    float3 rgb = mix(refraction, total, opacity);

    if (copied) {
        const float path = max(scene_z - water_z, 0.0) / max(dot(view, frame.camera_forward.xyz), 0.05);
        const float thickness = path * abs(view.y);
        const float4 swell = waves.sample(s, in.world.xz / 1730.0 + time * float2(0.0078, 0.0052));
        const float flatness = smoothstep(0.6, 0.9, abs(face.y));
        const float foam = water_foam(in.world.xz, thickness, dist, time, (swell.rg - 0.5) * 0.3, detail, s) * flatness *
                           foam_clear(frame, in.world);
        const float3 light = mix(float3(1.0), frame.daylight.rgb, in.outdoor);
        const float day = smoothstep(0.15, 0.6, dot(light, float3(0.299, 0.587, 0.114)));
        rgb = mix(rgb, light * float3(0.92, 0.95, 0.95) * (0.35 + 0.65 * day), foam);
    }
    rgb = water_world_fog(rgb, in, view, frame, ground, sky_view, clamped);
    return float4(rgb, 1.0);
}

static float4 shade_waterfall_deep(FragmentIn in, constant FrameUniforms& frame, constant MaterialUniforms& material,
                                 texture2d<float> albedo, texture2d<float> next, texture2d<float> ground,
                                 texture2d<float> sky_view, sampler s, sampler clamped) {
    const float time = frame.fog_range.z;
    const float rain = frame.water_deep.y;
    const float3 to_point = in.world - frame.camera_position.xyz;
    const float3 view = to_point / max(length(to_point), 0.001);
    const float2 uv = in.uv + material.params.zw * time;
    float3 texel = albedo.sample(s, uv).rgb;
    if (material.frame.x > 0.0) {
        texel = mix(texel, next.sample(s, uv).rgb, material.frame.x);
    }
    const float3 light = mix(float3(1.0), frame.daylight.rgb, in.outdoor);
    const float up = abs(view.y);
    const float u = 1.0 - 2.0 * up;
    float3 hsv = water_rgb_to_hsv(texel * light);
    hsv.y -= 0.45 * u / (1.0 + abs(u)) - 0.05;
    hsv.x += 40.0 * (0.087 - 1.048 * (0.25 - up) / (1.0 + 8.0 * abs(0.25 - up)));
    hsv.z *= 0.3;
    float3 rgb = mix(water_hsv_to_rgb(hsv), frame.fog_color.rgb, 0.15 + 0.15 * rain);
    const float4 light_pos = frame.water_light;
    const float spec = saturate(2.9 * light_pos.w * light_pos.y);
    const float3 to_light = normalize(light_pos.xyz + float3(0.0, 0.08, 0.0));
    rgb = rgb * (0.5 + 0.5 * spec) / (0.9 * (2.0 - to_light.y));
    rgb = water_world_fog(rgb, in, view, frame, ground, sky_view, clamped);
    return float4(rgb, 1.0);
}

fragment float4 water_deep(FragmentIn in [[stage_in]],
                         constant FrameUniforms& frame [[buffer(1)]],
                         constant MaterialUniforms& material [[buffer(2)]],
                         constant WaterProbeSet& probes [[buffer(3)]],
                         texture2d<float> albedo [[texture(0)]],
                         texture2d<float> waves [[texture(4)]],
                         texturecube_array<float> cubes [[texture(21)]],
                         texture2d<float> detail [[texture(6)]],
                         texture2d<float> next [[texture(7)]],
                         texture2d<float> ground [[texture(13)]],
                         texture2d<float> sky_view [[texture(14)]],
                         texture2d<float> ripple [[texture(15)]],
                         texture2d<float> scene [[texture(16)]],
                         depth2d<float> depth [[texture(17)]],
                         texture2d<float> wave [[texture(22)]],
                         sampler albedo_sampler [[sampler(0)]],
                         sampler clamped [[sampler(1)]]) {
    return shade_water_deep(in, frame, material, albedo, next, ripple, scene, depth, probes, cubes, detail, waves, ground,
                          sky_view, wave, albedo_sampler, clamped);
}

fragment SceneDistanceOut water_deep_distance(FragmentIn in [[stage_in]],
                                            constant FrameUniforms& frame [[buffer(1)]],
                                            constant MaterialUniforms& material [[buffer(2)]],
                                            constant WaterProbeSet& probes [[buffer(3)]],
                                            texture2d<float> albedo [[texture(0)]],
                                            texture2d<float> waves [[texture(4)]],
                                            texturecube_array<float> cubes [[texture(21)]],
                                            texture2d<float> detail [[texture(6)]],
                                            texture2d<float> next [[texture(7)]],
                                            texture2d<float> ground [[texture(13)]],
                                            texture2d<float> sky_view [[texture(14)]],
                                            texture2d<float> ripple [[texture(15)]],
                                            texture2d<float> scene [[texture(16)]],
                                            depth2d<float> depth [[texture(17)]],
                         texture2d<float> wave [[texture(22)]],
                                            sampler albedo_sampler [[sampler(0)]],
                                            sampler clamped [[sampler(1)]]) {
    SceneDistanceOut out;
    out.color = shade_water_deep(in, frame, material, albedo, next, ripple, scene, depth, probes, cubes, detail, waves, ground,
                               sky_view, wave, albedo_sampler, clamped);
    out.distance = half(min(distance(in.world, frame.camera_position.xyz), 65000.0));
    return out;
}

fragment float4 waterfall_deep(FragmentIn in [[stage_in]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             constant MaterialUniforms& material [[buffer(2)]],
                             texture2d<float> albedo [[texture(0)]],
                             texture2d<float> next [[texture(7)]],
                             texture2d<float> ground [[texture(13)]],
                             texture2d<float> sky_view [[texture(14)]],
                             sampler albedo_sampler [[sampler(0)]],
                             sampler clamped [[sampler(1)]]) {
    return shade_waterfall_deep(in, frame, material, albedo, next, ground, sky_view, albedo_sampler, clamped);
}

fragment SceneDistanceOut waterfall_deep_distance(FragmentIn in [[stage_in]],
                                                constant FrameUniforms& frame [[buffer(1)]],
                                                constant MaterialUniforms& material [[buffer(2)]],
                                                texture2d<float> albedo [[texture(0)]],
                                                texture2d<float> next [[texture(7)]],
                                                texture2d<float> ground [[texture(13)]],
                                                texture2d<float> sky_view [[texture(14)]],
                                                sampler albedo_sampler [[sampler(0)]],
                                                sampler clamped [[sampler(1)]]) {
    SceneDistanceOut out;
    out.color = shade_waterfall_deep(in, frame, material, albedo, next, ground, sky_view, albedo_sampler, clamped);
    out.distance = half(min(distance(in.world, frame.camera_position.xyz), 65000.0));
    return out;
}


fragment SceneDistanceOut scene_fragment_distance(FragmentIn in [[stage_in]],
                                                  constant FrameUniforms& frame [[buffer(1)]],
                                                  constant MaterialUniforms& material [[buffer(2)]],
                                                  constant DynamicLights& lights [[buffer(6)]],
                                                  constant RoomLights& rooms [[buffer(7)]],
                                                  depth2d_array<float> shadow_map [[texture(9)]],
                                                  sampler shadow_sampler [[sampler(2)]],
                                                  constant PointShadows& points [[buffer(8)]],
                                                  depth2d_array<float> point_map [[texture(10)]],
                                                  depth2d_array<float> point_static [[texture(11)]],
                                                  depth2d_array<float> flame_map [[texture(12)]],
                                                  texture2d<float> ground [[texture(13)]],
                                                  texture2d<float> sky_view [[texture(14)]],
                                                  texture2d<float> roof [[texture(18)]],
                                                  texture2d<float> grain [[texture(19)]],
                                                  texture2d<float> relief_map [[texture(20)]],
                                                  const device uint* light_tiles [[buffer(9)]],
                                                  texture2d<float> albedo [[texture(0)]],
                                                  texture2d_array<float> lightmaps [[texture(1)]],
                                                  texture2d<float> environment [[texture(2)]],
                                                  texture2d<float> water_environment [[texture(3)]],
                                                  texture2d<float> detail [[texture(6)]],
                                                  texture2d<float> next [[texture(7)]],
                                                  texture2d<float> other [[texture(8)]],
                                                  sampler albedo_sampler [[sampler(0)]],
                                                  sampler lightmap_sampler [[sampler(1)]]) {
    SceneDistanceOut out;
    float4 unused_albedo;
    float4 unused_normal;
    out.color = shade_scene(in, frame, material, lights, albedo, lightmaps, environment, water_environment,
                            albedo_sampler, lightmap_sampler, detail, next, other, rooms, shadow_map, shadow_sampler, points, point_map, point_static, flame_map, ground, sky_view, roof, grain, relief_map, light_tiles,
                            unused_albedo, unused_normal);
    out.distance = half(min(distance(in.world, frame.camera_position.xyz), 65000.0));
    return out;
}

struct GBufferOut {
    float4 color [[color(0)]];
    half distance [[color(1)]];
    half4 albedo [[color(2)]];
    half4 normal [[color(3)]];
};

fragment GBufferOut scene_fragment_gbuffer(FragmentIn in [[stage_in]],
                                                  constant FrameUniforms& frame [[buffer(1)]],
                                                  constant MaterialUniforms& material [[buffer(2)]],
                                                  constant DynamicLights& lights [[buffer(6)]],
                                                  constant RoomLights& rooms [[buffer(7)]],
                                                  depth2d_array<float> shadow_map [[texture(9)]],
                                                  sampler shadow_sampler [[sampler(2)]],
                                                  constant PointShadows& points [[buffer(8)]],
                                                  depth2d_array<float> point_map [[texture(10)]],
                                                  depth2d_array<float> point_static [[texture(11)]],
                                                  depth2d_array<float> flame_map [[texture(12)]],
                                                  texture2d<float> ground [[texture(13)]],
                                                  texture2d<float> sky_view [[texture(14)]],
                                                  texture2d<float> roof [[texture(18)]],
                                                  texture2d<float> grain [[texture(19)]],
                                                  texture2d<float> relief_map [[texture(20)]],
                                                  const device uint* light_tiles [[buffer(9)]],
                                                  texture2d<float> albedo [[texture(0)]],
                                                  texture2d_array<float> lightmaps [[texture(1)]],
                                                  texture2d<float> environment [[texture(2)]],
                                                  texture2d<float> water_environment [[texture(3)]],
                                                  texture2d<float> detail [[texture(6)]],
                                                  texture2d<float> next [[texture(7)]],
                                                  texture2d<float> other [[texture(8)]],
                                                  sampler albedo_sampler [[sampler(0)]],
                                                  sampler lightmap_sampler [[sampler(1)]]) {
    GBufferOut out;
    float4 surface;
    float4 normal;
    out.color = shade_scene(in, frame, material, lights, albedo, lightmaps, environment, water_environment,
                            albedo_sampler, lightmap_sampler, detail, next, other, rooms, shadow_map, shadow_sampler, points, point_map, point_static, flame_map, ground, sky_view, roof, grain, relief_map, light_tiles,
                            surface, normal);
    out.albedo = half4(surface);
    out.normal = half4(normal);
    out.distance = half(min(distance(in.world, frame.camera_position.xyz), 65000.0));
    return out;
}

constant float kAtmGround = 6360.0;
constant float kAtmTop = 6460.0;
constant float kAtmView = 6360.2;
constant float2 kAtmTransmittanceSize = float2(256.0, 64.0);
constant float kAtmMultiSize = 32.0;
constant float2 kAtmViewSize = float2(192.0, 108.0);

struct AtmMedium {
    float3 rayleigh;
    float mie;
    float3 scatter;
    float3 extinction;
};

struct AtmosphereLights {
    float4 sun;
    float4 moon;
};

static float atm_ray_sphere(float3 o, float3 d, float radius) {
    const float b = dot(o, d);
    const float c = dot(o, o) - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0) {
        return -1.0;
    }
    const float root = sqrt(disc);
    const float near = -b - root;
    if (near > 0.0) {
        return near;
    }
    const float far = -b + root;
    return far > 0.0 ? far : -1.0;
}

static AtmMedium atm_medium(float height) {
    const float h = max(height, 0.0);
    const float mie = exp(-h / 1.2);
    AtmMedium m;
    m.rayleigh = float3(5.802e-3, 13.558e-3, 33.1e-3) * exp(-h / 8.0);
    m.mie = 3.996e-3 * mie;
    m.scatter = m.rayleigh + m.mie;
    const float ozone = max(0.0, 1.0 - abs(h - 25.0) / 15.0);
    m.extinction = m.rayleigh + 4.44e-3 * mie + float3(0.650e-3, 1.881e-3, 0.085e-3) * ozone;
    return m;
}

static float2 atm_transmittance_uv(float r, float mu) {
    const float H = sqrt(kAtmTop * kAtmTop - kAtmGround * kAtmGround);
    const float rho = sqrt(max(r * r - kAtmGround * kAtmGround, 0.0));
    const float disc = r * r * (mu * mu - 1.0) + kAtmTop * kAtmTop;
    const float d = max(0.0, -r * mu + sqrt(max(disc, 0.0)));
    const float dmin = kAtmTop - r;
    const float dmax = rho + H;
    return float2((d - dmin) / max(dmax - dmin, 1e-6), rho / H);
}

static float3 atm_transmittance(texture2d<float> lut, sampler s, float r, float mu) {
    return lut.sample(s, atm_transmittance_uv(r, mu)).rgb;
}

static float3 atm_light_transmittance(texture2d<float> lut, sampler s, float3 p, float r, float3 light) {
    if (atm_ray_sphere(p, light, kAtmGround) > 0.0) {
        return float3(0.0);
    }
    return atm_transmittance(lut, s, r, dot(p / r, light));
}

static float atm_rayleigh_phase(float c) {
    return 3.0 / (16.0 * M_PI_F) * (1.0 + c * c);
}

static float atm_mie_phase(float c) {
    const float g = 0.8;
    const float k = 3.0 / (8.0 * M_PI_F) * (1.0 - g * g) / (2.0 + g * g);
    return k * (1.0 + c * c) / pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5);
}

struct SkyUniforms {
    float4x4 inverse_view_projection;
    float4 camera;
    float4 horizon;
    float4 sun;
    float4 moon;
    float4 planets;
    float4 plane;
    float4 layer[3];
    float4 layer_color[3];
    float4 glow_sun;
    float4 glow_moon;
    float4 extra;
    float4 bolt[12];
    float4 bolt_info;
    float4 sun_color;
    float4 moon_color;
};

static float3 lightning_bolt(float3 dir, constant SkyUniforms& sky) {
    const uint count = uint(sky.bolt_info.x);
    float d = 1e9;
    for (uint i = 1; i < count; ++i) {
        if (sky.bolt[i].w < 0.5) {
            continue;
        }
        const float3 a = sky.bolt[i - 1].xyz;
        const float3 ab = sky.bolt[i].xyz - a;
        const float t = saturate(dot(dir - a, ab) / max(dot(ab, ab), 1e-8));
        d = min(d, length(dir - (a + ab * t)));
    }
    const float w = sky.bolt_info.z;
    return kFlashColor * sky.bolt_info.y * (5.0 * exp(-(d * d) / (w * w)) + 0.5 * exp(-d / (w * 12.0)));
}

static float3 milky_way(float3 dir, texture2d<float> image, texture2d<float> dust, sampler s) {
    const float3 pole = normalize(float3(0.3, 0.35, -0.89));
    const float3 across = normalize(cross(float3(0.0, 1.0, 0.0), pole));
    const float3 along = cross(pole, across);
    const float lat = asin(clamp(dot(dir, pole), -1.0, 1.0));
    const float lon = atan2(dot(dir, along), dot(dir, across));
    const float2 uv = float2(lon * 0.15915494 + 0.5, 0.5 - lat * 0.31830989);
    const float3 base = image.sample(s, uv).rgb;
    const float density = dot(base, float3(0.3, 0.5, 0.2));
    const float4 detail = dust.sample(s, uv * float2(14.0, 7.0));
    return (base * (0.25 + 1.1 * detail.a) + detail.rgb * (0.12 + 2.2 * density)) * smoothstep(-0.02, 0.2, dir.y);
}

static float3 sun_tint(float3 sun, texture2d<float> lut, sampler s) {
    const float3 t = atm_transmittance(lut, s, kAtmView, sun.y) / max(atm_transmittance(lut, s, kAtmView, 1.0), float3(1e-4));
    const float peak = max(t.r, max(t.g, t.b));
    return t / max(peak, 1e-4) * sqrt(peak);
}

static float3 sun_disc(float3 dir, float3 sun, float half_size) {
    const float radius = max(half_size * 0.2, 1e-5);
    const float x = glow_angle(dir, sun) / radius;
    if (x >= 1.0) {
        return float3(0.0);
    }
    return float3((1.0 - 0.55 * (1.0 - sqrt(1.0 - x * x))) * (1.0 - smoothstep(0.9, 1.0, x)));
}

static float3 sky_glow(float3 dir, constant SkyUniforms& sky) {
    return sun_scatter(dir, sky.sun.xyz, sky.glow_sun.rgb) + moon_halo(dir, sky.moon.xyz, sky.planets.w, sky.glow_moon.rgb);
}

struct DomeIn {
    float3 position [[attribute(0)]];
    float2 uv [[attribute(1)]];
    float height [[attribute(2)]];
};

struct DomeUniforms {
    float4x4 rotation_projection;
    float4 color;
    float4 offset;
    float4 horizon;
    float4 zenith;
    float4 params;
    float4 light;
    float4 light_color;
    float4 uv_map;
    float4 extra;
};

struct DomeOut {
    float4 position [[position]];
    float2 uv;
    float3 color;
    float3 dir;
    float3 light;
};

constant float kCloudStep = 0.012;
constant float kCloudOpacity = 0.35;
constant float kCloudThickness = 1.6;
constant float kCloudEdge = 0.004;
constant float kCloudEdgeGain = 8.0;
constant float kCloudAmbient = 0.6;
constant float kCloudDirect = 1.0;
constant float kCloudAltitude = 2.0;

static float cloud_phase(float c, float g) {
    return (1.0 - g * g) / pow(max(1.0 + g * g - 2.0 * g * c, 1e-4), 1.5);
}

vertex DomeOut dome_vertex(DomeIn in [[stage_in]],
                           constant DomeUniforms& dome [[buffer(1)]],
                           texture2d<float> transmittance [[texture(0)]],
                           sampler clamped [[sampler(0)]]) {
    DomeOut out;
    out.light = dome.light_color.rgb;
    if (dome.extra.x > 0.5 && dome.light_color.w > 0.5) {
        const float3 light = dome.light.xyz;
        const float r = kAtmGround + kCloudAltitude;
        const float horizon = -sqrt(max(0.0, 1.0 - (kAtmGround * kAtmGround) / (r * r)));
        const float3 t = atm_transmittance(transmittance, clamped, r, max(light.y, horizon + 1e-3));
        const float3 top = atm_transmittance(transmittance, clamped, r, 1.0);
        out.light *= t / max(top, float3(1e-4)) * smoothstep(horizon - 0.01, horizon + 0.02, light.y);
    }
    out.position = dome.rotation_projection * float4(in.position * 100.0, 1.0);
    out.position.z = 0.0;
    out.uv = in.uv + dome.offset.xy;
    out.dir = in.position;
    const float w = 1.0 - cos(saturate(in.height) * M_PI_2_F);
    out.color = dome.params.y > 0.5 ? mix(dome.horizon.rgb, dome.zenith.rgb, w) : dome.color.rgb;
    return out;
}

fragment float4 dome_fragment(DomeOut in [[stage_in]],
                              constant DomeUniforms& dome [[buffer(1)]],
                              texture2d<float> image [[texture(0)]],
                              sampler s [[sampler(0)]]) {
    if (dome.params.y > 0.5) {
        return float4(in.color, dome.params.x);
    }
    const float4 texel = image.sample(s, in.uv);
    float alpha = dome.params.z > 0.5 && dome.params.x >= 1.0 ? 1.0 : dome.params.x * texel.a;
    if (alpha < 0.004) {
        discard_fragment();
    }
    float3 rgb = texel.rgb * in.color;
    const float3 dir = normalize(in.dir);
    if (dome.extra.y > 0.5) {
        const float2 cell = floor(in.uv * 512.0);
        const float h = fract(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);
        rgb *= 0.7 + 0.3 * sin(dome.extra.z * (1.2 + 2.3 * h) + h * 40.0);
    }
    if (dome.extra.x > 0.5) {
        const float3 light = dome.light.xyz;
        const float2 toward = float2(dome.uv_map.x * light.x + dome.uv_map.y * light.z,
                                     dome.uv_map.z * light.x + dome.uv_map.w * light.z);
        const float span = length(toward);
        const float2 along = span > 1e-6 ? toward / span : float2(0.0);
        float optical = 0.0;
        for (int i = 1; i <= 4; ++i) {
            optical += image.sample(s, in.uv + along * (kCloudStep * float(i))).a;
        }
        const float density = texel.a;
        const float2 e = float2(kCloudEdge, 0.0);
        const float2 slope = float2(image.sample(s, in.uv + e.xy).a - image.sample(s, in.uv - e.xy).a,
                                    image.sample(s, in.uv + e.yx).a - image.sample(s, in.uv - e.yx).a);
        const float edge = saturate(-dot(slope, along) * kCloudEdgeGain);
        const float shade = exp(-optical * kCloudOpacity);
        const float body = exp(-density * kCloudThickness);
        const float c = dot(dir, light);
        const float phase = 0.6 * cloud_phase(c, 0.65) + 0.4 * cloud_phase(c, -0.15);
        const float silver = pow(saturate(c), 6.0) * (1.0 - density) * 3.0;
        const float direct = shade * ((0.35 + 0.65 * body) * phase + 0.8 * edge) + silver;
        rgb = texel.rgb * in.color * (kCloudAmbient * (0.6 + 0.4 * body) + kCloudDirect * dome.light.w * in.light * direct);
    }
    rgb += texel.rgb * dome.zenith.w * kFlashColor * 1.5;
    if (dome.extra.w > 0.5) {
        alpha *= smoothstep(-0.03, 0.1, dir.y);
    }
    return float4(rgb, alpha);
}

struct SkyOut {
    float4 position [[position]];
    float2 ndc;
};

vertex SkyOut sky_vertex(uint id [[vertex_id]]) {
    const float2 p = float2(float((id << 1) & 2), float(id & 2));
    SkyOut out;
    out.ndc = p * 2.0 - 1.0;
    out.position = float4(out.ndc, 0.0, 1.0);
    return out;
}

static float3 planet(float3 dir, float4 orientation, float half_size, texture2d<float> image, sampler s,
                     float halo = 1.0) {
    if (dot(dir, orientation.xyz) < cos(half_size * 1.5)) {
        return float3(0.0);
    }
    const float3 up = abs(orientation.y) > 0.99 ? float3(1.0, 0.0, 0.0) : float3(0.0, 1.0, 0.0);
    const float3 right = normalize(cross(up, orientation.xyz));
    const float3 top = cross(orientation.xyz, right);
    const float2 uv = float2(dot(dir, right), -dot(dir, top)) / (2.0 * half_size) + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0)) {
        return float3(0.0);
    }
    const float ring = smoothstep(0.45, 0.8, 2.0 * length(uv - 0.5));
    return image.sample(s, uv).rgb * mix(1.0, halo, ring);
}

static float3 sky_layer(float3 color, float2 span, float fog, float3 fog_color, float4 layer, float4 tint,
                        texture2d<float> image, sampler s) {
    if (layer.w <= 0.0) {
        return color;
    }
    const float4 texel = image.sample(s, layer.xy + span * layer.z);
    const float3 rgb = mix(texel.rgb * tint.rgb, fog_color, fog);
    const float alpha = tint.w > 0.5 ? 1.0 : layer.w * texel.a;
    return mix(color, rgb, alpha);
}

static float3 toned_regrade(float3 c, float3 dir, float3 light, constant float4* g) {
    const float4 grad = g[4];
    const float4 settings = g[5];
    const float3 contrast = saturate((1.0 - pow(1.0 - c, 2.0) * settings.x) * settings.y);
    const float3 flat_dir = float3(dir.x, 0.0, dir.z);
    const float elevation = length(flat_dir) > 1e-5 ? dot(dir, normalize(flat_dir)) : 0.0;
    const float height = 1.0 - pow(saturate(elevation), grad.x) * g[6].x;
    const float3 sky = mix(g[0].rgb, g[1].rgb, height);
    const float glow = max(0.0, 1.0 - pow(saturate(dot(dir, light)), grad.y));
    const float3 lit = mix(g[2].rgb, g[3].rgb, glow) * grad.z + sky;
    const float3 graded = mix(contrast, lit, grad.w);
    return saturate(pow(max(graded, 0.0), settings.z) * settings.w);
}

static float toned_sky_fog(float dist, constant FrameUniforms& frame) {
    const float rain = frame.toned_fog_params.y;
    const float end = (frame.fog_range.y - 22500.0) * (1.0 - rain) + 22500.0;
    const float near = max(30000.0, frame.fog_range.x * 1.5 * (1.0 - rain));
    const float far = min(120000.0, end * 1.5);
    const float range = mix(near, far, frame.toned_fog_params.x) * 0.5;
    const float start = range * 0.225 * mix(0.25, 0.1, rain);
    const float stop = range * 0.46166 * mix(1.0, 0.8, rain);
    return saturate((dist - start) / max(stop - start, 1.0));
}

fragment float4 sky_fragment(SkyOut in [[stage_in]],
                             constant SkyUniforms& sky [[buffer(0)]],
                             constant FrameUniforms& frame [[buffer(1)]],
                             constant float4* toned [[buffer(2)]],
                             texture2d<float> detail [[texture(6)]],
                             texture2d<float> layer0 [[texture(0)]],
                             texture2d<float> layer1 [[texture(1)]],
                             texture2d<float> rain [[texture(2)]],
                             texture2d<float> sun [[texture(4)]],
                             texture2d<float> moon [[texture(5)]],
                             texture2d<float> sky_view [[texture(14)]],
                             texture2d<float> milky [[texture(16)]],
                             texture2d<float> dust [[texture(17)]],
                             sampler s [[sampler(0)]],
                             sampler clamped [[sampler(3)]]) {
    const float4 point = sky.inverse_view_projection * float4(in.ndc, 0.5, 1.0);
    const float3 dir = normalize(point.xyz / point.w - sky.camera.xyz);
    if (frame.underwater.x > 0.5) {
        return float4(underwater_color(dir, frame), 1.0);
    }
    if (sky.camera.w > 0.5) {
        if (frame.sky_params.z > 0.5) {
            float3 color = sky_color(dir, sky_view, clamped);
            if (frame.sky_high.w > 0.0) {
                color += milky_way(dir, milky, dust, s) * frame.sky_high.w;
            }
            color += frame.sky_low.w * float3(0.25, 0.42, 0.36) * exp(-max(dir.y, 0.0) / 0.1);
            color += frame.weather.z * kFlashColor * 0.6;
            return float4(color, 1.0);
        }
        return float4(sky.horizon.rgb, 1.0);
    }
    if (frame.toned_fog_params.z > 0.5) {
        float3 color = frame.toned_fog1.rgb;
        if (dir.y > 0.0) {
            const float distance = sky.plane.z / dir.y;
            const float3 hit = dir * distance;
            if (max(abs(hit.x), abs(hit.z)) <= sky.plane.w) {
                const float2 span = (float2(hit.z, hit.x) + sky.plane.w) / (2.0 * sky.plane.w);
                const float fog = toned_sky_fog(distance, frame);
                const float3 light = frame.toned_light.xyz;
                for (int i = 0; i < 3; ++i) {
                    const float4 layer = sky.layer[i];
                    if (layer.w <= 0.0) {
                        continue;
                    }
                    const float4 texel = (i == 0 ? layer0 : (i == 1 ? layer1 : rain)).sample(s, layer.xy + span * layer.z);
                    float3 rgb = toned_regrade(texel.rgb * sky.layer_color[i].rgb, dir, light, toned + i * 7);
                    rgb = mix(rgb, frame.toned_fog1.rgb, fog);
                    const float alpha = sky.layer_color[i].w > 0.5 ? 1.0 : layer.w * texel.a;
                    color = mix(color, rgb, alpha);
                    if (i == 0 && frame.sky_high.w > 0.0) {
                        color += milky_way(dir, milky, dust, s) * frame.sky_high.w * (1.0 - fog);
                    }
                }
            }
        }
        const float3 sun_color = planet(dir, sky.sun, sky.planets.z, sun, s) * sky.planets.x * sky.sun_color.rgb;
        const float3 moon_color = planet(dir, sky.moon, sky.planets.w, moon, s, sky.moon.w) * sky.planets.y * sky.moon_color.rgb;
        return float4(color + emissive(sun_color, 1.0, sky.glow_moon.w) + moon_color, 1.0);
    }
    float3 color = sky.horizon.rgb;
    if (dir.y > 0.0) {
        const float distance = sky.plane.z / dir.y;
        const float3 hit = dir * distance;
        if (max(abs(hit.x), abs(hit.z)) <= sky.plane.w) {
            const float2 span = (float2(hit.z, hit.x) + sky.plane.w) / (2.0 * sky.plane.w);
            const float fog = saturate((distance - sky.plane.x) / max(sky.plane.y - sky.plane.x, 1.0));
            color = sky_layer(color, span, fog, sky.horizon.rgb, sky.layer[0], sky.layer_color[0], layer0, s);
            color = sky_layer(color, span, fog, sky.horizon.rgb, sky.layer[1], sky.layer_color[1], layer1, s);
            color = sky_layer(color, span, fog, sky.horizon.rgb, sky.layer[2], sky.layer_color[2], rain, s);
        }
    }
    const float3 sun_color = planet(dir, sky.sun, sky.planets.z, sun, s) * sky.planets.x * sky.sun_color.rgb;
    const float3 moon_color = planet(dir, sky.moon, sky.planets.w, moon, s, sky.moon.w) * sky.planets.y * sky.moon_color.rgb;
    return float4(color + emissive(sun_color, 1.0, sky.glow_moon.w) + moon_color + sky_glow(dir, sky), 1.0);
}

struct PlanetOut {
    float4 position [[position]];
    float2 ndc;
    float3 tint [[flat]];
};

vertex PlanetOut planet_vertex(uint id [[vertex_id]],
                               constant SkyUniforms& sky [[buffer(0)]],
                               texture2d<float> transmittance [[texture(0)]],
                               sampler clamped [[sampler(0)]]) {
    const float2 p = float2(float((id << 1) & 2), float(id & 2));
    PlanetOut out;
    out.ndc = p * 2.0 - 1.0;
    out.position = float4(out.ndc, 0.0, 1.0);
    out.tint = sky.extra.x > 0.5 ? sun_tint(sky.sun.xyz, transmittance, clamped) : float3(1.0);
    return out;
}

fragment float4 planet_fragment(PlanetOut in [[stage_in]],
                                constant SkyUniforms& sky [[buffer(0)]],
                                texture2d<float> sun [[texture(4)]],
                                texture2d<float> moon [[texture(5)]],
                                sampler s [[sampler(0)]]) {
    const float4 point = sky.inverse_view_projection * float4(in.ndc, 0.5, 1.0);
    const float3 dir = normalize(point.xyz / point.w - sky.camera.xyz);
    float3 sun_color = planet(dir, sky.sun, sky.planets.z, sun, s) * sky.planets.x;
    const float3 moon_color = planet(dir, sky.moon, sky.planets.w, moon, s, sky.moon.w) * sky.planets.y;
    if (sky.extra.x > 0.5) {
        sun_color = (sun_color + sun_disc(dir, sky.sun.xyz, sky.planets.z) * sky.extra.y * sky.planets.x) * in.tint;
        const float3 bolt = sky.bolt_info.y > 0.0 ? lightning_bolt(dir, sky) : float3(0.0);
        return float4(emissive(sun_color, 1.0, sky.glow_moon.w) + moon_color + bolt, 1.0);
    }
    const float3 bolt = sky.bolt_info.y > 0.0 ? lightning_bolt(dir, sky) : float3(0.0);
    return float4(emissive(sun_color * sky.sun_color.rgb, 1.0, sky.glow_moon.w) + moon_color * sky.moon_color.rgb +
                      sky_glow(dir, sky) + bolt,
                  1.0);
}

struct ScreenBlendOut {
    float4 position [[position]];
};

vertex ScreenBlendOut screen_blend_vertex(uint id [[vertex_id]]) {
    const float2 p = float2(float((id << 1) & 2), float(id & 2));
    ScreenBlendOut out;
    out.position = float4(p * 2.0 - 1.0, 0.0, 1.0);
    return out;
}

fragment float4 screen_blend_fragment(ScreenBlendOut in [[stage_in]], constant float4& color [[buffer(0)]]) {
    return color;
}

struct BarrierIn {
    float3 position [[attribute(0)]];
    float2 uv [[attribute(1)]];
    float alpha [[attribute(2)]];
};

struct BarrierUniforms {
    float4x4 view_projection;
    float4 camera;
    float4 fog_color;
    float4 fog_range;
    float4 params;
};

struct BarrierOut {
    float4 position [[position]];
    float2 uv;
    float alpha;
    float distance;
};

vertex BarrierOut barrier_vertex(BarrierIn in [[stage_in]], constant BarrierUniforms& barrier [[buffer(1)]]) {
    BarrierOut out;
    out.position = barrier.view_projection * float4(in.position, 1.0);
    out.position.z = 0.0;
    out.uv = in.uv;
    out.alpha = in.alpha;
    out.distance = distance(in.position, barrier.camera.xyz);
    return out;
}

fragment float4 barrier_fragment(BarrierOut in [[stage_in]],
                                 constant BarrierUniforms& barrier [[buffer(1)]],
                                 texture2d<float> image [[texture(0)]],
                                 sampler s [[sampler(0)]]) {
    const float4 texel = image.sample(s, in.uv);
    return float4(texel.rgb, texel.a * in.alpha * barrier.params.x);
}

struct PostOut {
    float4 position [[position]];
    float2 uv;
};

struct PostParams {
    float4 bloom;
    float4 tone;
    float4 shafts;
    float4 shaft_color;
    float4 grade;
    float4 underwater;
    float4 ao;
    float4 heat_params;
    float4 heat[8];
    float4 heat_depth[8];
    float4 far_blur;
    float4 glare;
    float4 picture;
};

static float3 picture_ramp(float3 c, float4 r) {
    return saturate(pow(saturate(c * r.x + r.y), float3(r.z)) + r.w);
}


constant float kHizWidth = 128.0;
constant float kHizHeight = 72.0;

static float3 grade_color(float3 c, float4 g, float2 uv) {
    const float l = dot(c, float3(0.299, 0.587, 0.114));
    c = max(mix(float3(l), c, g.x), 0.0);
    c = c + g.y * (c - 0.45) * c * (1.0 - c) * 4.0;
    c *= float3(1.0 + g.z, 1.0, 1.0 - g.z);
    const float2 d = uv - 0.5;
    c *= 1.0 - g.w * dot(d, d) * 2.0;
    return saturate(c);
}

struct LabelIn {
    float2 position [[attribute(0)]];
    float2 uv [[attribute(1)]];
};

struct LabelOut {
    float4 position [[position]];
    float2 uv;
};

vertex LabelOut label_vertex(LabelIn in [[stage_in]]) {
    LabelOut out;
    out.position = float4(in.position, 0.0, 1.0);
    out.uv = in.uv;
    return out;
}

fragment float4 label_fragment(LabelOut in [[stage_in]], texture2d<float> glyphs [[texture(0)]],
                               constant float4& tint [[buffer(0)]]) {
    constexpr sampler glyph_sampler(filter::linear, address::clamp_to_edge);
    const float4 texel = glyphs.sample(glyph_sampler, in.uv);
    return float4(tint.rgb * texel.rgb, texel.a * tint.a);
}

vertex PostOut post_vertex(uint vid [[vertex_id]]) {
    const float2 p = float2(float((vid << 1) & 2), float(vid & 2));
    PostOut out;
    out.position = float4(p * 2.0 - 1.0, 0.0, 1.0);
    out.uv = float2(p.x, 1.0 - p.y);
    return out;
}

struct CompositeUniforms {
    float4 ray_x;
    float4 ray_y;
    float4 ray_z;
    float4 light;
    float4 light_color;
    float4 min_shadow;
    float4 strength;
    float4 weather;
};

fragment float4 deferred_composite(PostOut in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant CompositeUniforms& c [[buffer(0)]],
                                   depth2d_array<float> shadow_map [[texture(9)]],
                                   sampler shadow_sampler [[sampler(2)]],
                                   texture2d<float> ground [[texture(13)]],
                                   texture2d<float> sky_view [[texture(14)]],
                                   sampler linear [[sampler(1)]],
                                   float4 lighting [[color(0)]],
                                   half stored_distance [[color(1)]],
                                   half4 albedo [[color(2)]],
                                   half4 normal [[color(3)]]) {
    const uint flags = uint(float(albedo.a) * 16.0 + 0.5);
    if ((flags & 8u) == 0u) {
        discard_fragment();
    }
    const float2 ndc = float2(in.uv.x * 2.0 - 1.0, 1.0 - in.uv.y * 2.0);
    const float3 ray = normalize(c.ray_z.xyz + c.ray_x.xyz * ndc.x + c.ray_y.xyz * ndc.y);
    const float dist = float(stored_distance);
    const float3 world = frame.camera_position.xyz + ray * dist;
    float3 rgb = lighting.rgb;
    if ((flags & 2u) != 0u) {
        const float3 a = float3(albedo.rgb);
        const float3 n = normalize(float3(normal.xyz) * 2.0 - 1.0);
        const float baked = float(normal.a);
        const float3 v = -ray;
        const float3 l = c.light.xyz;
        const bool shadows = c.weather.z > 0.5;
        float visible = baked;
        if (shadows) {
            visible = shadow_visibility(world, dist * dot(ray, frame.camera_forward.xyz), frame, shadow_map, shadow_sampler).x;
        }
        const float bright = saturate((a.r + a.g + a.b) * (1.0 / 15.0));
        const float shine = mix(160.0, 10.0, bright);
        const float3 h = normalize(l + v);
        const float nh = saturate(dot(n, h));
        const float tint = pow(dot(a, float3(1.0 / 3.0)), 2.0);
        const float3 light_color = mix(c.light_color.rgb, c.light_color.rgb * 0.8, c.weather.x);
        const float luminance = dot(light_color, float3(shadows ? 1.0 / 3.0 : 0.5));
        const float sun = saturate(visible * dot(l, n) * c.strength.w) * saturate(l.y * 20.0);
        const float3 highlight = sun * light_color * pow(nh, shine) * bright;
        const float3 specular = saturate(mix(highlight, highlight * a, tint));
        const float shadow_ao = mix(1.0, baked, c.strength.y);
        const float world_ao = mix(1.0, baked, c.strength.z);
        const float3 shadowed = c.strength.x * a * luminance * shadow_ao * (shadows ? c.min_shadow.rgb : float3(1.0));
        const float3 rain_light = mix(light_color, frame.fog_color.rgb, c.weather.y * 0.5);
        const float3 lit = c.light_color.w * a * world_ao * rain_light;
        float3 color = mix(shadowed, lit, sun) + specular;
        const float rim = pow(1.0 - max(0.0, dot(n, v)), 10.0);
        color += mix(color * 0.5 * rim, float3(0.0), sun);
        rgb += color;
    }
    if ((flags & 4u) == 0u) {
        rgb = scene_fog(rgb, world, dist, (flags & 1u) != 0u, frame, ground, sky_view, linear);
    }
    return float4(rgb, lighting.a);
}

struct PortalOut {
    float4 position [[position]];
    float3 world;
};

vertex PortalOut portal_vertex(uint vid [[vertex_id]],
                               const device packed_float3* points [[buffer(0)]],
                               constant FrameUniforms& frame [[buffer(1)]]) {
    PortalOut out;
    out.world = float3(points[vid]);
    out.position = frame.view_projection * float4(out.world, 1.0);
    return out;
}

fragment float4 portal_fragment(PortalOut in [[stage_in]],
                                constant FrameUniforms& frame [[buffer(1)]],
                                constant float4& color [[buffer(0)]],
                                texture2d<float> ground [[texture(13)]],
                                texture2d<float> sky_view [[texture(14)]],
                                sampler linear [[sampler(1)]]) {
    const float dist = distance(in.world, frame.camera_position.xyz);
    return float4(scene_fog(color.rgb, in.world, dist, true, frame, ground, sky_view, linear), color.a);
}

struct LightVolume {
    float4 position_range;
    float4 color;
    int4 params;
};

constant float kCubeBlurScale = 0.5;
constant float kCubeContrast = 0.2;
constant float kCubeReceiverBias = 0.004;

constant float3 kCubeBlur[8] = {float3(-0.8911, -0.8857, 0.1405), float3(-0.3420, -0.5518, 0.5386),
                                float3(0.8091, -0.8174, -0.9868), float3(0.8706, 0.2352, -0.7920),
                                float3(-0.1075, -0.6147, 0.4612), float3(-0.9829, 0.6641, -0.1215),
                                float3(-0.4285, 0.1420, -0.9810), float3(0.1163, 0.1877, -0.1125)};

vertex float4 light_volume_vertex(uint vid [[vertex_id]],
                                  const device packed_float3* sphere [[buffer(0)]],
                                  constant FrameUniforms& frame [[buffer(1)]],
                                  constant LightVolume& light [[buffer(3)]]) {
    const float3 p = light.position_range.xyz + float3(sphere[vid]) * light.position_range.w;
    return frame.view_projection * float4(p, 1.0);
}

fragment float4 deferred_point_light(float4 position [[position]],
                                     constant FrameUniforms& frame [[buffer(1)]],
                                     constant CompositeUniforms& c [[buffer(0)]],
                                     constant LightVolume& light [[buffer(3)]],
                                     depth2d_array<float> slots [[texture(22)]],
                                     depth2d_array<float> baked [[texture(23)]],
                                     sampler compare [[sampler(2)]],
                                     float4 lighting [[color(0)]],
                                     half stored_distance [[color(1)]],
                                     half4 albedo [[color(2)]],
                                     half4 normal [[color(3)]]) {
    const uint flags = uint(float(albedo.a) * 16.0 + 0.5);
    if ((flags & 8u) == 0u) {
        return lighting;
    }
    const float2 ndc = float2(position.x * frame.viewport.x * 2.0 - 1.0, 1.0 - position.y * frame.viewport.y * 2.0);
    const float3 ray = normalize(c.ray_z.xyz + c.ray_x.xyz * ndc.x + c.ray_y.xyz * ndc.y);
    const float dist = float(stored_distance);
    const float3 world = frame.camera_position.xyz + ray * dist;
    const float3 to_light = light.position_range.xyz - world;
    const float d = length(to_light);
    const float range = light.color.w;
    const float reach = d / range;
    const float attenuation = pow(saturate(1.0 - reach), 1.2);
    if (attenuation <= 0.0) {
        return lighting;
    }
    const float3 n = normalize(float3(normal.xyz) * 2.0 - 1.0);
    const float lambert = max(0.0, dot(to_light / d, n)) * attenuation;
    if (lambert <= 0.0) {
        return lighting;
    }
    float shadow = 1.0;
    if (light.params.y >= 0) {
        const int base = light.params.x == 2 ? 4 : 8;
        const float view_depth = dist * dot(ray, frame.camera_forward.xyz);
        const float near = 1.0 - saturate((view_depth - 400.0) / 1500.0);
        const int first = int(mix(float(base) * 0.5, float(base), near));
        const float facing = saturate(dot(-ray, n) * 1.7);
        const int taps = max(int(mix(float(first) * 0.5, float(first), facing)), 1);
        const float3 dir = normalize(world - light.position_range.xyz);
        const float radius = mix(0.020, 0.029, reach) * kCubeBlurScale;
        float sum = 0.0;
        for (int i = 0; i < taps; ++i) {
            const float3 d = dir + kCubeBlur[i] * radius;
            const float3 a = abs(d);
            const uint face = a.x >= a.y && a.x >= a.z ? (d.x >= 0.0 ? 0u : 1u)
                              : (a.y >= a.z ? (d.y >= 0.0 ? 2u : 3u) : (d.z >= 0.0 ? 4u : 5u));
            float3 axis, right, above;
            cube_axes(face, axis, right, above);
            const float z = dot(axis, d);
            const float2 uv = float2(dot(right, d) / z * 0.5 + 0.5, 0.5 - dot(above, d) / z * 0.5);
            const uint layer = uint(light.params.y) + face;
            sum += light.params.z == 0 ? slots.sample_compare(compare, uv, layer, reach - kCubeReceiverBias, level(0))
                                       : baked.sample_compare(compare, uv, layer, reach - kCubeReceiverBias, level(0));
        }
        shadow = smoothstep(kCubeContrast, 1.0 - kCubeContrast, sum / float(taps));
    }
    const float3 added = saturate(lambert * float3(albedo.rgb) * light.color.rgb * shadow);
    return float4(lighting.rgb + added, lighting.a);
}

fragment float4 atm_transmittance_lut(PostOut in [[stage_in]]) {
    const float2 uv = in.position.xy / kAtmTransmittanceSize;
    const float H = sqrt(kAtmTop * kAtmTop - kAtmGround * kAtmGround);
    const float rho = H * uv.y;
    const float r = sqrt(rho * rho + kAtmGround * kAtmGround);
    const float dmin = kAtmTop - r;
    const float dmax = rho + H;
    const float d = dmin + uv.x * (dmax - dmin);
    const float mu = d < 1e-4 ? 1.0 : clamp((H * H - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
    const float3 o = float3(0.0, r, 0.0);
    const float3 dir = float3(sqrt(max(0.0, 1.0 - mu * mu)), mu, 0.0);
    const float t_max = max(atm_ray_sphere(o, dir, kAtmTop), 0.0);
    const float dt = t_max / 40.0;
    float3 depth = float3(0.0);
    for (int i = 0; i < 40; ++i) {
        const float3 p = o + dir * ((float(i) + 0.5) * dt);
        depth += atm_medium(length(p) - kAtmGround).extinction * dt;
    }
    return float4(exp(-depth), 1.0);
}

fragment float4 atm_multiscatter_lut(PostOut in [[stage_in]],
                                     texture2d<float> transmittance [[texture(0)]],
                                     sampler s [[sampler(0)]]) {
    const float2 uv = in.position.xy / kAtmMultiSize;
    const float cos_sun = uv.x * 2.0 - 1.0;
    const float r = kAtmGround + 0.01 + uv.y * (kAtmTop - kAtmGround - 0.02);
    const float3 sun = float3(sqrt(max(0.0, 1.0 - cos_sun * cos_sun)), cos_sun, 0.0);
    const float3 o = float3(0.0, r, 0.0);
    float3 total = float3(0.0);
    float3 transfer = float3(0.0);
    for (int i = 0; i < 8; ++i) {
        for (int j = 0; j < 8; ++j) {
            const float z = 1.0 - 2.0 * (float(j) + 0.5) / 8.0;
            const float phi = 6.2831853 * (float(i) + 0.5) / 8.0;
            const float ring = sqrt(max(0.0, 1.0 - z * z));
            const float3 dir = float3(ring * cos(phi), z, ring * sin(phi));
            const float ground = atm_ray_sphere(o, dir, kAtmGround);
            const float t_max = ground > 0.0 ? ground : max(atm_ray_sphere(o, dir, kAtmTop), 0.0);
            const float dt = t_max / 20.0;
            float3 throughput = float3(1.0);
            for (int k = 0; k < 20; ++k) {
                const float3 p = o + dir * ((float(k) + 0.5) * dt);
                const float pr = length(p);
                const AtmMedium m = atm_medium(pr - kAtmGround);
                const float3 lit = atm_light_transmittance(transmittance, s, p, pr, sun);
                const float3 step_t = exp(-m.extinction * dt);
                const float3 ext = max(m.extinction, float3(1e-7));
                const float3 source = lit * m.scatter * (1.0 / (4.0 * M_PI_F));
                total += throughput * (source - source * step_t) / ext;
                transfer += throughput * (m.scatter - m.scatter * step_t) / ext;
                throughput *= step_t;
            }
            if (ground > 0.0) {
                const float3 p = o + dir * ground;
                const float mu = dot(normalize(p), sun);
                total += throughput * atm_transmittance(transmittance, s, kAtmGround, mu) * saturate(mu) * 0.3 / M_PI_F;
            }
        }
    }
    total /= 64.0;
    transfer /= 64.0;
    return float4(total / max(1.0 - transfer, float3(0.05)), 1.0);
}

fragment float4 atm_sky_view_lut(PostOut in [[stage_in]],
                                 texture2d<float> transmittance [[texture(0)]],
                                 texture2d<float> multiscatter [[texture(1)]],
                                 constant AtmosphereLights& lights [[buffer(0)]],
                                 sampler s [[sampler(0)]]) {
    const float2 uv = in.position.xy / kAtmViewSize;
    const float azimuth = (uv.x - 0.5) * 6.2831853;
    const float elevation = uv.y * uv.y * 1.5707963;
    const float3 dir = float3(cos(elevation) * cos(azimuth), sin(elevation), cos(elevation) * sin(azimuth));
    const float3 o = float3(0.0, kAtmView, 0.0);
    const float ground = atm_ray_sphere(o, dir, kAtmGround);
    const float t_max = ground > 0.0 ? ground : max(atm_ray_sphere(o, dir, kAtmTop), 0.0);
    const float3 sun = lights.sun.xyz;
    const float3 moon = lights.moon.xyz;
    const float sun_r = atm_rayleigh_phase(dot(dir, sun));
    const float sun_m = atm_mie_phase(dot(dir, sun));
    const float moon_r = atm_rayleigh_phase(dot(dir, moon));
    const float moon_m = atm_mie_phase(dot(dir, moon));
    float3 throughput = float3(1.0);
    float3 radiance = float3(0.0);
    const int steps = 30;
    for (int k = 0; k < steps; ++k) {
        const float a = float(k) / float(steps);
        const float b = float(k + 1) / float(steps);
        const float t0 = t_max * a * a;
        const float t1 = t_max * b * b;
        const float dt = t1 - t0;
        const float3 p = o + dir * (0.5 * (t0 + t1));
        const float pr = length(p);
        const float h = pr - kAtmGround;
        const AtmMedium m = atm_medium(h);
        const float3 up = p / pr;
        const float v = h / (kAtmTop - kAtmGround);
        float3 source = float3(0.0);
        if (lights.sun.w > 0.0) {
            const float3 lit = atm_light_transmittance(transmittance, s, p, pr, sun);
            const float3 multi = multiscatter.sample(s, float2(dot(up, sun) * 0.5 + 0.5, v)).rgb;
            source += lights.sun.w * (lit * (m.rayleigh * sun_r + m.mie * sun_m) + multi * m.scatter);
        }
        if (lights.moon.w > 0.0) {
            const float3 lit = atm_light_transmittance(transmittance, s, p, pr, moon);
            const float3 multi = multiscatter.sample(s, float2(dot(up, moon) * 0.5 + 0.5, v)).rgb;
            source += lights.moon.w * (lit * (m.rayleigh * moon_r + m.mie * moon_m) + multi * m.scatter);
        }
        const float3 step_t = exp(-m.extinction * dt);
        radiance += throughput * (source - source * step_t) / max(m.extinction, float3(1e-7));
        throughput *= step_t;
    }
    return float4(radiance, 1.0);
}

struct SkyComposite {
    float4 params;
    float4 low;
    float4 high;
    float4 fog;
};

fragment float4 atm_sky_color(PostOut in [[stage_in]],
                              texture2d<float> view [[texture(0)]],
                              texture2d<float> reference [[texture(1)]],
                              constant SkyComposite& c [[buffer(0)]],
                              sampler s [[sampler(0)]]) {
    const float3 zenith = reference.read(uint2(0, 0)).rgb;
    const float3 horizon = reference.read(uint2(1, 0)).rgb;
    if (in.position.y >= kSkyRows) {
        const float2 cell = float2(in.position.x, in.position.y - kSkyRows) / kSkyFogCells;
        if (cell.x > 1.0) {
            return float4(1.0);
        }
        const float2 flat = cell * 2.0 - 1.0;
        const float3 dir = normalize(float3(flat.x, 0.0, flat.y) + float3(1e-5, 0.0, 0.0));
        return float4(mix(float3(1.0), sky_relative_with(dir, c.params, view, s, zenith, horizon), kSkyFogStructure), 1.0);
    }
    const float azimuth = (in.position.x / kSkyTableSize.x - 0.5) * 6.2831853;
    const float elevation = sky_table_elevation(in.position.y / kSkyRows);
    const float up = max(elevation, 0.0);
    const float3 dir = float3(cos(up) * cos(azimuth), sin(up), cos(up) * sin(azimuth));
    float3 color = mix(c.low.rgb, c.high.rgb, sky_gradient(up, c.params.w)) *
                   sky_relative_with(dir, c.params, view, s, zenith, horizon);
    if (elevation < 0.0) {
        const float3 fog = c.fog.rgb * mix(float3(1.0), sky_relative_with(dir, c.params, view, s, zenith, horizon), kSkyFogStructure);
        color = mix(color, fog, smoothstep(0.0, 0.06, -elevation));
    }
    return float4(color, 1.0);
}

fragment float4 atm_reference(PostOut in [[stage_in]],
                              texture2d<float> view [[texture(0)]],
                              sampler s [[sampler(0)]]) {
    if (in.position.x < 1.0) {
        return float4(view.sample(s, float2(0.5, 1.0)).rgb, 1.0);
    }
    float3 horizon = float3(0.0);
    for (int i = 0; i < 32; ++i) {
        horizon += view.sample(s, float2((float(i) + 0.5) / 32.0, 0.18)).rgb;
    }
    return float4(horizon / 32.0, 1.0);
}

static float3 tent9(texture2d<float> src, sampler s, float2 uv) {
    const float2 t = 1.0 / float2(src.get_width(), src.get_height());
    float3 c = src.sample(s, uv).rgb * 4.0;
    c += (src.sample(s, uv + float2(-t.x, 0.0)).rgb + src.sample(s, uv + float2(t.x, 0.0)).rgb +
          src.sample(s, uv + float2(0.0, -t.y)).rgb + src.sample(s, uv + float2(0.0, t.y)).rgb) * 2.0;
    c += src.sample(s, uv - t).rgb + src.sample(s, uv + t).rgb + src.sample(s, uv + float2(t.x, -t.y)).rgb +
         src.sample(s, uv + float2(-t.x, t.y)).rgb;
    return c / 16.0;
}

struct PrefilterOut {
    float4 bloom [[color(0)]];
    float mask [[color(1)]];
};

fragment PrefilterOut bloom_prefilter(PostOut in [[stage_in]],
                                      constant PostParams& params [[buffer(0)]],
                                      texture2d<float> src [[texture(0)]],
                                      sampler s [[sampler(0)]]) {
    const float2 t = 1.0 / float2(src.get_width(), src.get_height());
    float3 sum = 0.0;
    float weight = 0.0;
    float alpha = 0.0;
    for (int i = 0; i < 4; ++i) {
        const float2 offset = float2((i & 1) ? 1.0 : -1.0, (i & 2) ? 1.0 : -1.0);
        const float4 texel = src.sample(s, in.uv + offset * t);
        const float3 c = min(texel.rgb, params.tone.x > 0.999 ? 1.0 : 64.0);
        const float w = 1.0 / (1.0 + max(c.r, max(c.g, c.b)));
        sum += c * w;
        weight += w;
        alpha += saturate(texel.a);
    }
    const float3 c = sum / weight;
    const float bright = max(c.r, max(c.g, c.b));
    const float knee = params.bloom.y;
    const float2 to_sun = (in.uv - params.glare.xy) * float2(params.tone.y, 1.0);
    const float near_sun = params.glare.z * (1.0 - smoothstep(0.03, 0.55, length(to_sun))) * (1.0 - saturate(alpha * 0.25));
    const float sky_threshold = mix(params.tone.w, 0.5, near_sun);
    const float threshold = mix(sky_threshold, params.bloom.x, saturate(alpha * 0.25));
    float soft = clamp(bright - threshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee + 0.0001);
    const float contribution = max(soft, bright - threshold) / max(bright, 0.0001);
    PrefilterOut out;
    const float3 glow = params.shaft_color.rgb / max(max(params.shaft_color.r, max(params.shaft_color.g, params.shaft_color.b)), 0.001);
    const float3 tint = mix(float3(1.0), glow, saturate(near_sun * 0.8));
    out.bloom = float4(c * (contribution * (1.8 + 4.2 * near_sun) * tint + params.bloom.w), 1.0);
    out.mask = 1.0 - alpha * 0.25;
    return out;
}

fragment float4 bloom_down(PostOut in [[stage_in]], texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]]) {
    const float2 t = 1.0 / float2(src.get_width(), src.get_height());
    const float3 c = src.sample(s, in.uv + float2(-t.x, -t.y)).rgb + src.sample(s, in.uv + float2(t.x, -t.y)).rgb +
                     src.sample(s, in.uv + float2(-t.x, t.y)).rgb + src.sample(s, in.uv + float2(t.x, t.y)).rgb;
    return float4(c * 0.25, 1.0);
}

fragment float4 bloom_up(PostOut in [[stage_in]], texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]]) {
    return float4(tent9(src, s, in.uv), 1.0);
}

fragment float4 god_ray_mask_fragment(PostOut in [[stage_in]],
                                      texture2d<float> scene [[texture(0)]],
                                      depth2d<float> depth [[texture(1)]],
                                      sampler s [[sampler(0)]]) {
    const uint2 size = uint2(depth.get_width(), depth.get_height());
    const uint2 coord = min(uint2(in.uv * float2(size)), size - 1);
    if (depth.read(coord) > 0.0) return float4(0.0);
    return float4(scene.sample(s, in.uv).rgb, 1.0);
}

fragment float4 god_ray_zoom_fragment(PostOut in [[stage_in]],
                                      constant PostParams& params [[buffer(0)]],
                                      texture2d<float> mask [[texture(0)]],
                                      sampler s [[sampler(0)]]) {
    constexpr int kTaps = 30;
    const float2 centre = params.shafts.xy;
    const float2 step = (in.uv - centre) * (params.shafts.w / float(kTaps));
    float2 uv = in.uv;
    float decay = 1.0;
    float3 sum = float3(0.0);
    for (int i = 0; i < kTaps; ++i) {
        uv -= step;
        sum += mask.sample(s, uv).rgb * params.shafts.z * decay;
        decay *= params.shaft_color.w;
    }
    return float4(sum * params.shaft_color.rgb / float(kTaps), 1.0);
}

fragment float4 shafts_fragment(PostOut in [[stage_in]],
                                constant PostParams& params [[buffer(0)]],
                                texture2d<float> mask [[texture(0)]],
                                sampler s [[sampler(0)]]) {
    constexpr int kSamples = 48;
    const float2 sun = params.shafts.xy;
    const float2 delta = (in.uv - sun) * (params.shafts.w / float(kSamples));
    float2 uv = in.uv;
    float decay = 1.0;
    float sum = 0.0;
    for (int i = 0; i < kSamples; ++i) {
        uv -= delta;
        const float2 offset = (uv - sun) * float2(params.tone.y, 1.0);
        sum += mask.sample(s, uv).r * exp(-length(offset) * params.underwater.w) * decay;
        decay *= params.tone.z;
    }
    return float4(params.shaft_color.rgb * (sum / float(kSamples)) * params.shafts.z, 1.0);
}

struct SsaoParams {
    float4 projection;
    float4 config;
    float4 texel;
    float4x4 to_world;
    float4x4 to_shadow;
    float4 sun;
};

static float ssao_depth(depth2d<float> depth, float2 uv, constant SsaoParams& p) {
    const uint2 size = uint2(depth.get_width(), depth.get_height());
    const uint2 coord = min(uint2(saturate(uv) * float2(size)), size - 1);
    const float d = depth.read(coord);
    return d <= 0.0 ? 1e9 : p.projection.y / max(d - p.projection.x, 1e-9);
}

static float3 ssao_position(float2 uv, float z, constant SsaoParams& p) {
    return float3((uv.x * 2.0 - 1.0) * z / p.projection.z, (1.0 - uv.y * 2.0) * z / p.projection.w, z);
}

fragment float ssao_fragment(PostOut in [[stage_in]],
                             constant SsaoParams& p [[buffer(0)]],
                             depth2d<float> depth [[texture(0)]],
                             depth2d_array<float> shadow_map [[texture(1)]],
                             sampler compare [[sampler(2)]]) {
    const float z = ssao_depth(depth, in.uv, p);
    if (z > p.config.z) {
        return 1.0;
    }
    const float3 center = ssao_position(in.uv, z, p);
    const float2 tx = float2(p.texel.x * 2.0, 0.0);
    const float2 ty = float2(0.0, p.texel.y * 2.0);
    const float3 right = ssao_position(in.uv + tx, ssao_depth(depth, in.uv + tx, p), p);
    const float3 left = ssao_position(in.uv - tx, ssao_depth(depth, in.uv - tx, p), p);
    const float3 down = ssao_position(in.uv + ty, ssao_depth(depth, in.uv + ty, p), p);
    const float3 up = ssao_position(in.uv - ty, ssao_depth(depth, in.uv - ty, p), p);
    const float3 dx = abs(right.z - z) < abs(z - left.z) ? right - center : center - left;
    const float3 dy = abs(down.z - z) < abs(z - up.z) ? down - center : center - up;
    float3 normal = normalize(cross(dx, dy));
    if (dot(normal, center) > 0.0) {
        normal = -normal;
    }
    const float3 helper = abs(normal.y) < 0.99 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    const float3 tangent = normalize(cross(helper, normal));
    const float3 bitangent = cross(normal, tangent);
    const float noise = fract(52.9829189 * fract(dot(in.position.xy, float2(0.06711056, 0.00583715))));
    const float radius = p.config.x;
    float occlusion = 0.0;
    for (int i = 0; i < 8; ++i) {
        const float t = (float(i) + 0.5) / 8.0;
        const float angle = float(i) * 2.399963 + noise * 6.2831853;
        const float r = sqrt(t);
        const float3 dir = tangent * (cos(angle) * r) + bitangent * (sin(angle) * r) + normal * sqrt(1.0 - t);
        const float3 sample = center + dir * radius * (0.25 + 0.75 * fract(t + noise));
        if (sample.z <= 1.0) {
            continue;
        }
        const float2 uv = float2(sample.x * p.projection.z / sample.z * 0.5 + 0.5, 0.5 - sample.y * p.projection.w / sample.z * 0.5);
        const float scene = ssao_depth(depth, uv, p);
        const float range = saturate(radius / max(abs(z - scene), 1.0));
        occlusion += (scene < sample.z - 4.0 ? 1.0 : 0.0) * range;
    }
    const float fade = 1.0 - smoothstep(p.config.z * 0.6, p.config.z, z);
    float ambient = 1.0;
    if (p.sun.w > 0.0) {
        const float3 world = (p.to_world * float4(center, 1.0)).xyz;
        const float3 face = (p.to_world * float4(normal, 0.0)).xyz;
        const float4 c = p.to_shadow * float4(world + face * p.config.w, 1.0);
        const float2 uv = float2(c.x * 0.5 + 0.5, 0.5 - c.y * 0.5);
        float visible = 1.0;
        if (uv.x > 0.0 && uv.x < 1.0 && uv.y > 0.0 && uv.y < 1.0 && c.z < 1.0) {
            visible = shadow_map.sample_compare(compare, uv, 0, c.z - 0.0006);
        }
        ambient = 1.0 - p.sun.w * visible * max(dot(face, p.sun.xyz), 0.0);
    }
    return 1.0 - occlusion / 8.0 * p.config.y * fade * ambient;
}

fragment float ssao_blur(PostOut in [[stage_in]],
                         constant SsaoParams& p [[buffer(0)]],
                         texture2d<float> ao [[texture(0)]],
                         depth2d<float> depth [[texture(1)]],
                         sampler s [[sampler(0)]]) {
    const float2 t = 1.0 / float2(ao.get_width(), ao.get_height());
    const float z = ssao_depth(depth, in.uv, p);
    float sum = 0.0;
    float weight = 0.0;
    for (int y = -1; y <= 1; y += 2) {
        for (int x = -1; x <= 1; x += 2) {
            const float2 uv = in.uv + float2(x, y) * t;
            const float w = 1.0 / (1.0 + abs(ssao_depth(depth, uv, p) - z) * 0.05);
            sum += ao.sample(s, uv).r * w;
            weight += w;
        }
    }
    return sum / weight;
}

static float view_distance(float d, constant PostParams& params) {
    return d <= 0.0 ? 1e9 : params.ao.z / max(d - params.ao.y, 1e-9);
}

fragment float hiz_fragment(PostOut in [[stage_in]], depth2d<float> depth [[texture(0)]]) {
    const uint2 size = uint2(depth.get_width(), depth.get_height());
    const float2 tile = float2(size) / float2(kHizWidth, kHizHeight);
    const uint2 base = uint2(float2(in.position.xy - 0.5) * tile);
    float nearest = 1.0;
    for (uint y = 0; y < 4; ++y) {
        for (uint x = 0; x < 4; ++x) {
            const uint2 at = min(base + uint2(float2(x, y) * (tile * 0.25)), size - 1);
            nearest = min(nearest, depth.read(at));
        }
    }
    return nearest;
}

fragment float4 far_prefilter(PostOut in [[stage_in]],
                              constant PostParams& params [[buffer(0)]],
                              texture2d<float> hdr [[texture(0)]],
                              depth2d<float> scene_depth [[texture(1)]],
                              sampler s [[sampler(0)]]) {
    const float2 t = 1.0 / float2(hdr.get_width(), hdr.get_height());
    float4 sum = float4(0.0);
    for (int i = 0; i < 4; ++i) {
        const float2 uv = in.uv + float2((i & 1) ? 0.5 : -0.5, (i & 2) ? 0.5 : -0.5) * t;
        const uint2 size = uint2(scene_depth.get_width(), scene_depth.get_height());
        const float d = scene_depth.read(min(uint2(uv * float2(size)), size - 1));
        const float w = smoothstep(params.far_blur.x, params.far_blur.y, view_distance(d, params));
        sum += float4(min(hdr.sample(s, uv).rgb, 16.0) * w, w);
    }
    return sum * 0.25;
}

fragment float4 far_down(PostOut in [[stage_in]], texture2d<float> src [[texture(0)]], sampler s [[sampler(0)]]) {
    const float2 t = 1.0 / float2(src.get_width(), src.get_height());
    return (src.sample(s, in.uv + float2(-t.x, -t.y) * 0.5) + src.sample(s, in.uv + float2(t.x, -t.y) * 0.5) +
            src.sample(s, in.uv + float2(-t.x, t.y) * 0.5) + src.sample(s, in.uv + float2(t.x, t.y) * 0.5)) * 0.25;
}

fragment float4 tonemap_fragment(PostOut in [[stage_in]],
                                 constant PostParams& params [[buffer(0)]],
                                 texture2d<float> hdr [[texture(0)]],
                                 texture2d<float> bloom [[texture(1)]],
                                 texture2d<float> shafts [[texture(2)]],
                                 texture2d<float> ambient_occlusion [[texture(3)]],
                                 depth2d<float> scene_depth [[texture(4)]],
                                 texture2d<float> far_field [[texture(5)]],
                                 sampler s [[sampler(0)]]) {
    float4 scene;
    if (params.underwater.x > 0.5) {
        const float t = params.underwater.y;
        const float2 wobble = float2(sin(in.uv.y * 23.0 + t * 1.9) + 0.5 * sin(in.uv.y * 41.0 - t * 2.7),
                                     cos(in.uv.x * 19.0 + t * 1.6) + 0.5 * cos(in.uv.x * 37.0 + t * 2.3));
        scene = hdr.sample(s, in.uv + wobble * params.underwater.z);
    } else {
        float2 offset = float2(0.0);
        const uint heat_count = uint(params.heat_params.x);
        if (heat_count > 0) {
            float view = 1e9;
            if (params.heat_params.w > 0.5) {
                const uint2 size = uint2(scene_depth.get_width(), scene_depth.get_height());
                const float d = scene_depth.read(min(uint2(in.uv * float2(size)), size - 1));
                view = d <= 0.0 ? 1e9 : params.ao.z / max(d - params.ao.y, 1e-9);
            }
            const float t = params.heat_params.y;
            for (uint i = 0; i < heat_count; ++i) {
                const float4 h = params.heat[i];
                if (view < params.heat_depth[i].x) {
                    continue;
                }
                const float2 rel = float2((in.uv.x - h.x) / h.z, (h.y - in.uv.y) / h.w);
                if (rel.y < -0.1 || rel.y > 1.0 || abs(rel.x) > 1.4) {
                    continue;
                }
                const float top = params.heat_depth[i].w;
                const float plume = smoothstep(-0.1, 0.3 * top, rel.y) *
                                    (1.0 - smoothstep(top + 0.4 * (1.0 - top), 1.0, rel.y)) *
                                    (1.0 - smoothstep(0.4, 1.4, abs(rel.x) / (0.6 + 0.6 * rel.y)));
                const float wave = sin(rel.y * 18.0 - t * 7.0 + rel.x * 3.0) * 0.6 + sin(rel.y * 31.0 - t * 11.0) * 0.4;
                offset += float2(wave, 0.25 * cos(rel.y * 23.0 - t * 9.0)) * plume * params.heat_depth[i].z * params.heat_depth[i].y;
            }
            offset *= params.heat_params.z;
        }
        scene = hdr.read(uint2(in.position.xy));
        if (length_squared(offset) > 0.0) {
            const float4 shifted = hdr.sample(s, in.uv + offset);
            const float bright = max(max(scene.r, max(scene.g, scene.b)), max(shifted.r, max(shifted.g, shifted.b)));
            scene = mix(scene, shifted, 1.0 - smoothstep(0.9, 1.6, bright));
        }
    }
    if (params.ao.x > 0.5) {
        scene.rgb *= ambient_occlusion.sample(s, in.uv).r;
    }
    if (params.far_blur.w > 0.5) {
        const uint2 size = uint2(scene_depth.get_width(), scene_depth.get_height());
        const float d = scene_depth.read(min(uint2(in.uv * float2(size)), size - 1));
        const float own = smoothstep(params.far_blur.x, params.far_blur.y, view_distance(d, params));
        const float4 far = far_field.sample(s, in.uv);
        if (own > 0.0 && far.a > 0.001) {
            const float amount = own * params.far_blur.z * saturate(far.a * 4.0);
            scene.rgb = mix(scene.rgb, far.rgb / far.a, amount);
        }
    }
    float3 c = (params.tone.x > 0.999 ? min(scene.rgb, 1.0) : scene.rgb) * (1.0 - params.bloom.w) + tent9(bloom, s, in.uv) * params.bloom.z;
    c += shafts.sample(s, in.uv).rgb * (params.underwater.x > 0.5 || params.shaft_color.w > 0.0 ? 1.0 : 0.15 + 0.85 * saturate(scene.a));
    const float knee = params.tone.x;
    const float3 over = max(c - knee, 0.0);
    c = min(c, knee) + (1.0 - knee) * (1.0 - exp(-over / (1.0 - knee)));
    return float4(picture_ramp(grade_color(c, params.grade, in.uv), params.picture), 1.0);
}

struct MotionUniforms {
    float4x4 inverse_jittered;
    float4x4 jittered;
    float4x4 current;
    float4x4 previous;
    float4 camera;
};

fragment float2 motion_fragment(PostOut in [[stage_in]],
                                constant MotionUniforms& m [[buffer(0)]],
                                depth2d<float> depth [[texture(0)]]) {
    const float2 size = float2(depth.get_width(), depth.get_height());
    const float d = depth.read(uint2(in.position.xy));
    const float2 ndc = float2(in.position.x / size.x * 2.0 - 1.0, 1.0 - in.position.y / size.y * 2.0);
    float4 current;
    float4 previous;
    if (d <= 0.0) {
        const float4 far_point = m.inverse_jittered * float4(ndc, 0.0, 1.0);
        const float3 direction = far_point.xyz / far_point.w - m.camera.xyz;
        current = m.current * float4(direction, 0.0);
        previous = m.previous * float4(direction, 0.0);
    } else {
        const float4 world = m.inverse_jittered * float4(ndc, d, 1.0);
        const float3 p = world.xyz / world.w;
        current = m.current * float4(p, 1.0);
        previous = m.previous * float4(p, 1.0);
    }
    if (current.w <= 0.0 || previous.w <= 0.0) {
        return float2(0.0);
    }
    return (previous.xy / previous.w - current.xy / current.w) * float2(0.5, -0.5);
}

struct ActorMotionOut {
    float4 position [[position]];
    float4 current;
    float4 previous;
};

vertex ActorMotionOut actor_motion_vertex(SkinnedIn in [[stage_in]],
                                          const device float4* bones [[buffer(4)]],
                                          constant ActorUniforms& actor [[buffer(5)]],
                                          constant MotionUniforms& m [[buffer(6)]]) {
    const uint base = actor.bone_offset.x;
    const float3 world = skin(bones, base, in.nodes.x, in.p0) + skin(bones, base, in.nodes.y, in.p1) +
                         skin(bones, base, in.nodes.z, in.p2) + skin(bones, base, in.nodes.w, in.p3) +
                         fat_offset(bones, base, in, as_type<float>(actor.bone_offset.y));
    ActorMotionOut out;
    out.position = m.jittered * float4(world, 1.0);
    out.current = m.current * float4(world, 1.0);
    out.previous = m.previous * float4(world + actor.params.yzw, 1.0);
    return out;
}

fragment float2 actor_motion_fragment(ActorMotionOut in [[stage_in]]) {
    return (in.previous.xy / in.previous.w - in.current.xy / in.current.w) * float2(0.5, -0.5);
}

fragment float4 picture_fragment(PostOut in [[stage_in]],
                                 texture2d<float> image [[texture(0)]],
                                 constant float4& ramp [[buffer(0)]]) {
    return float4(picture_ramp(image.read(uint2(in.position.xy)).rgb, ramp), 1.0);
}

fragment float4 stretch_fragment(PostOut in [[stage_in]],
                                 texture2d<float> image [[texture(0)]],
                                 sampler linear [[sampler(0)]]) {
    return float4(image.sample(linear, in.uv).rgb, 1.0);
}

fragment float4 sharpen_fragment(PostOut in [[stage_in]],
                                 texture2d<float> image [[texture(0)]],
                                 constant float4& params [[buffer(0)]]) {
    const int2 p = int2(in.position.xy);
    const int2 last = int2(image.get_width(), image.get_height()) - 1;
    const float3 c = image.read(uint2(p)).rgb;
    const float3 n = image.read(uint2(clamp(p + int2(0, -1), int2(0), last))).rgb;
    const float3 s = image.read(uint2(clamp(p + int2(0, 1), int2(0), last))).rgb;
    const float3 w = image.read(uint2(clamp(p + int2(-1, 0), int2(0), last))).rgb;
    const float3 e = image.read(uint2(clamp(p + int2(1, 0), int2(0), last))).rgb;
    const float3 low = min(c, min(min(n, s), min(w, e)));
    const float3 high = max(c, max(max(n, s), max(w, e)));
    const float3 room = min(low, 1.0 - high) / max(high, 1e-4);
    const float amount = params.x * sqrt(saturate(min(room.r, min(room.g, room.b))));
    const float k = -amount * 0.25;
    const float3 sharpened = (c + (n + s + w + e) * k) / (1.0 + 4.0 * k);
    return float4(clamp(sharpened, low, high), 1.0);
}
