#include "gp/sunlight.h"

#include "gp/scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace gp {

namespace {

constexpr int kBins = 20;
constexpr size_t kMaxSamples = 20000;

struct Sample {
    Vec3 normal;
    uint8_t rgb[3];
    uint8_t level;
};

using Histograms = std::array<std::array<uint32_t, 256>, kBins>;

struct Line {
    float a = 0;
    float b = 0;
    float error = 1e30f;
    bool ok = false;
};

float luminance(float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; }

float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 direction(float elevation, float azimuth) {
    const float e = elevation * 3.14159265f / 180.0f;
    const float a = azimuth * 3.14159265f / 180.0f;
    return Vec3{std::cos(e) * std::sin(a), std::sin(e), std::cos(e) * std::cos(a)};
}

Line envelope(const std::vector<Sample>& samples, const Vec3& d, int channel, Histograms& bins) {
    for (auto& bin : bins) bin.fill(0);
    std::array<uint32_t, kBins> counts{};
    for (const Sample& s : samples) {
        const float k = dot(s.normal, d);
        if (k < 0) continue;
        const int b = std::min(kBins - 1, int(k * kBins));
        ++bins[b][channel < 0 ? s.level : s.rgb[channel]];
        ++counts[b];
    }
    const size_t minimum = std::max<size_t>(30, samples.size() / 2000);
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    std::vector<std::pair<float, float>> points;
    for (int b = 0; b < kBins; ++b) {
        if (counts[b] < minimum) continue;
        const uint32_t rank = counts[b] * 9 / 10;
        uint32_t seen = 0;
        int value = 255;
        for (int v = 0; v < 256; ++v) {
            seen += bins[b][v];
            if (seen > rank) {
                value = v;
                break;
            }
        }
        const float x = (float(b) + 0.5f) / kBins;
        const float y = float(value);
        points.emplace_back(x, y);
        sx += x;
        sy += y;
        sxx += double(x) * x;
        sxy += double(x) * y;
    }
    Line line;
    if (points.size() < 10) return line;
    const double n = double(points.size());
    const double denominator = n * sxx - sx * sx;
    if (std::fabs(denominator) < 1e-9) return line;
    line.b = float((n * sxy - sx * sy) / denominator);
    line.a = float((sy - line.b * sx) / n);
    double error = 0;
    for (const auto& [x, y] : points) {
        const double r = y - (line.a + line.b * x);
        error += r * r;
    }
    line.error = float(error / n / std::max(double(line.b), 1.0));
    line.ok = line.b > 0;
    return line;
}

}

BakedSun fit_baked_sun(const Mesh& mesh) {
    BakedSun result;
    size_t total = 0;
    for (const MeshPolygon& polygon : mesh.polygons) {
        if (polygon.lightmap < 0 && !polygon.flags.sector && !polygon.flags.portal) total += polygon.index_count;
    }
    const size_t stride = std::max<size_t>(1, total / kMaxSamples);
    std::vector<Sample> samples;
    samples.reserve(total / stride + 1);
    size_t counter = 0;
    for (const MeshPolygon& polygon : mesh.polygons) {
        if (polygon.lightmap >= 0 || polygon.flags.sector || polygon.flags.portal) continue;
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            if (counter++ % stride != 0) continue;
            const MeshFeature& f = mesh.features[mesh.feature_indices[polygon.first_index + i]];
            const uint8_t r = uint8_t((f.light >> 16) & 255u);
            const uint8_t g = uint8_t((f.light >> 8) & 255u);
            const uint8_t b = uint8_t(f.light & 255u);
            const float level = std::round(luminance(float(r), float(g), float(b)));
            samples.push_back(Sample{f.normal, {r, g, b}, uint8_t(std::clamp(level, 0.0f, 255.0f))});
        }
    }
    result.samples = samples.size();
    if (samples.size() < 5000) return result;
    Histograms bins;
    Line best;
    float best_elevation = 90;
    float best_azimuth = 0;
    auto consider = [&](float elevation, float azimuth) {
        const Line line = envelope(samples, direction(elevation, azimuth), -1, bins);
        if (line.ok && line.error < best.error) {
            best = line;
            best_elevation = elevation;
            best_azimuth = azimuth;
        }
    };
    for (int elevation = 10; elevation <= 90; elevation += 10) {
        for (int azimuth = 0; azimuth < 360; azimuth += 10) consider(float(elevation), float(azimuth));
    }
    for (const float step : {2.0f, 0.5f}) {
        const float center_elevation = best_elevation;
        const float center_azimuth = best_azimuth;
        for (int de = -5; de <= 5; ++de) {
            const float elevation = center_elevation + float(de) * step;
            if (elevation < 2 || elevation > 90) continue;
            for (int da = -5; da <= 5; ++da) consider(elevation, center_azimuth + float(da) * step);
        }
    }
    if (!best.ok || best.b < 20.0f) return result;
    result.direction = direction(best_elevation, best_azimuth);
    float ambient[3];
    float sun[3];
    for (int c = 0; c < 3; ++c) {
        const Line line = envelope(samples, result.direction, c, bins);
        ambient[c] = line.ok ? line.a : best.a;
        sun[c] = line.ok ? line.b : best.b;
    }
    result.ambient = Vec3{ambient[0], ambient[1], ambient[2]};
    result.sun = Vec3{sun[0], sun[1], sun[2]};
    result.valid = true;
    return result;
}

uint32_t restore_sunlight(uint32_t color, const Vec3& normal, const BakedSun& sun) {
    if (!sun.valid) return color;
    const float k = dot(normal, sun.direction);
    if (k <= 0.05f) return color;
    float c[3] = {float((color >> 16) & 255u), float((color >> 8) & 255u), float(color & 255u)};
    const float level = luminance(c[0], c[1], c[2]);
    const float ambient = std::max(luminance(sun.ambient.x, sun.ambient.y, sun.ambient.z), 1.0f);
    const float direct = luminance(sun.sun.x, sun.sun.y, sun.sun.z) * k;
    if (direct < 1.0f) return color;
    const float visible = std::clamp((level - ambient) / direct, 0.0f, 1.0f);
    const float open = std::clamp(level / ambient, 0.0f, 1.0f);
    const float missing = (1.0f - visible) * open * k;
    if (missing <= 0.004f) return color;
    const float add[3] = {sun.sun.x * missing, sun.sun.y * missing, sun.sun.z * missing};
    uint32_t out = color & 0xFF000000u;
    for (int i = 0; i < 3; ++i) {
        const uint32_t v = uint32_t(std::lround(std::clamp(c[i] + add[i], 0.0f, 255.0f)));
        out |= v << (16 - 8 * i);
    }
    return out;
}

size_t restore_scene_sunlight(SceneGeometry& scene, const BakedSun& sun) {
    size_t changed = 0;
    for (GeometryVertex& v : scene.world_vertices) {
        v.sunlit = v.color;
        if (!sun.valid || v.lightmap_layer != kNoLightmap || (v.reserved & kOutdoorVertex) == 0) continue;
        v.sunlit = restore_sunlight(v.color, unpack_normal(v.normal), sun);
        changed += v.sunlit != v.color;
    }
    for (MeshInstance& instance : scene.instances) {
        instance.sunlit = instance.light;
        if (!sun.valid || (instance.light >> 24) < 128u) continue;
        instance.sunlit = restore_sunlight(instance.light, Vec3{0, 1, 0}, sun);
    }
    scene.baked_sun = sun;
    return changed;
}

}
