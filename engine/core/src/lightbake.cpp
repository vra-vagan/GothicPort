#include "gp/lightbake.h"

#include "gp/rooms.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>
#include <unordered_map>

namespace gp {

namespace {

struct Texel {
    float distance = std::numeric_limits<float>::max();
    uint32_t triangle = UINT32_MAX;
    float b1 = 0;
    float b2 = 0;
};

uint32_t small_float(float v, int mantissa) {
    if (!(v > 0.0f)) return 0;
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    const int exponent = int((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t fraction = bits & 0x7FFFFFu;
    const uint32_t largest = (30u << mantissa) | ((1u << mantissa) - 1u);
    if (exponent >= 31) return largest;
    if (exponent <= 0) {
        const int shift = 23 - mantissa + 1 - exponent;
        if (shift > 24) return 0;
        fraction |= 0x800000u;
        return (fraction + (1u << (shift - 1))) >> shift;
    }
    const int shift = 23 - mantissa;
    uint32_t r = (uint32_t(exponent) << mantissa) | (fraction >> shift);
    r += (fraction >> (shift - 1)) & 1u;
    return std::min(r, largest);
}

float small_float_value(uint32_t bits, int mantissa) {
    const uint32_t exponent = bits >> mantissa;
    const uint32_t fraction = bits & ((1u << mantissa) - 1u);
    if (exponent == 0) return std::ldexp(float(fraction) / float(1u << mantissa), -14);
    return std::ldexp(1.0f + float(fraction) / float(1u << mantissa), int(exponent) - 15);
}

Vec3 sample_page(const Image& image, float u, float v) {
    if (image.width == 0 || image.height == 0) return Vec3{0, 0, 0};
    const float x = std::clamp(u * float(image.width) - 0.5f, 0.0f, float(image.width - 1));
    const float y = std::clamp(v * float(image.height) - 0.5f, 0.0f, float(image.height - 1));
    const uint32_t x0 = uint32_t(x);
    const uint32_t y0 = uint32_t(y);
    const uint32_t x1 = std::min(x0 + 1, image.width - 1);
    const uint32_t y1 = std::min(y0 + 1, image.height - 1);
    const float fx = x - float(x0);
    const float fy = y - float(y0);
    auto texel = [&](uint32_t tx, uint32_t ty, int c) { return float(image.rgba[(size_t(ty) * image.width + tx) * 4 + c]); };
    float rgb[3];
    for (int c = 0; c < 3; ++c) {
        const float top = texel(x0, y0, c) + (texel(x1, y0, c) - texel(x0, y0, c)) * fx;
        const float bottom = texel(x0, y1, c) + (texel(x1, y1, c) - texel(x0, y1, c)) * fx;
        rgb[c] = (top + (bottom - top) * fy) / 255.0f;
    }
    return Vec3{rgb[0], rgb[1], rgb[2]};
}

float luminance(const Vec3& c) { return 0.299f * c.x + 0.587f * c.y + 0.114f * c.z; }

Vec3 position_of(const GeometryVertex& v) { return Vec3{v.position[0], v.position[1], v.position[2]}; }

}

Vec3 mean_light_color(const LightInfo& light) {
    if (light.colors.empty()) return light.color;
    Vec3 sum{0, 0, 0};
    for (const Vec3& c : light.colors) sum = Vec3{sum.x + c.x, sum.y + c.y, sum.z + c.z};
    const float n = float(light.colors.size());
    return Vec3{sum.x / n, sum.y / n, sum.z / n};
}

float mean_light_range(const LightInfo& light) {
    if (light.range_scale.empty()) return light.range;
    float sum = 0;
    for (float s : light.range_scale) sum += s;
    return light.range * sum / float(light.range_scale.size());
}

bool animated_light(const LightInfo& light) {
    for (size_t i = 1; i < light.colors.size(); ++i) {
        const Vec3& a = light.colors[i];
        const Vec3& b = light.colors[0];
        if (a.x != b.x || a.y != b.y || a.z != b.z) return true;
    }
    for (size_t i = 1; i < light.range_scale.size(); ++i) {
        if (light.range_scale[i] != light.range_scale[0]) return true;
    }
    return false;
}

std::vector<Image> uniform_lightmaps(const std::vector<Image>& images) {
    uint32_t width = 0;
    uint32_t height = 0;
    for (const Image& image : images) {
        width = std::max(width, image.width);
        height = std::max(height, image.height);
    }
    std::vector<Image> out;
    out.reserve(images.size());
    for (const Image& image : images) {
        if (image.width == width && image.height == height) {
            out.push_back(image);
            continue;
        }
        Image resized;
        resized.width = width;
        resized.height = height;
        resized.rgba.resize(size_t(width) * height * 4, 255);
        for (uint32_t y = 0; y < height; ++y) {
            for (uint32_t x = 0; x < width; ++x) {
                const Vec3 c = sample_page(image, (float(x) + 0.5f) / float(width), (float(y) + 0.5f) / float(height));
                uint8_t* p = &resized.rgba[(size_t(y) * width + x) * 4];
                p[0] = uint8_t(std::lround(std::clamp(c.x, 0.0f, 1.0f) * 255.0f));
                p[1] = uint8_t(std::lround(std::clamp(c.y, 0.0f, 1.0f) * 255.0f));
                p[2] = uint8_t(std::lround(std::clamp(c.z, 0.0f, 1.0f) * 255.0f));
            }
        }
        out.push_back(std::move(resized));
    }
    return out;
}

uint32_t pack_rg11b10(float r, float g, float b) {
    return small_float(r, 6) | (small_float(g, 6) << 11) | (small_float(b, 5) << 22);
}

Vec3 unpack_rg11b10(uint32_t bits) {
    return Vec3{small_float_value(bits & 0x7FFu, 6), small_float_value((bits >> 11) & 0x7FFu, 6),
                small_float_value(bits >> 22, 5)};
}

BakedLightmaps bake_lightmaps(const SceneGeometry& scene, const std::vector<Image>& lightmaps,
                              const std::vector<BakeLight>& lights, const BakeOptions& options) {
    BakedLightmaps out;
    if (lightmaps.empty()) return out;
    for (const Image& image : lightmaps) {
        out.width = std::max(out.width, image.width);
        out.height = std::max(out.height, image.height);
    }
    out.layers = uint32_t(lightmaps.size());
    const uint32_t width = out.width;
    const uint32_t height = out.height;
    const size_t page = size_t(width) * height;
    out.day.assign(page * out.layers, 0);
    out.night.assign(page * out.layers, 0);

    const GeometryVertices& vertices = scene.world_vertices;
    const GeometryIndices& indices = scene.world_indices;
    std::vector<std::vector<uint32_t>> by_layer(out.layers);
    for (size_t t = 0; t + 2 < indices.size(); t += 3) {
        const uint16_t layer = vertices[indices[t]].lightmap_layer;
        if (layer == kNoLightmap || layer >= out.layers) continue;
        if (vertices[indices[t + 1]].lightmap_layer != layer || vertices[indices[t + 2]].lightmap_layer != layer) continue;
        by_layer[layer].push_back(uint32_t(t));
    }
    std::unordered_map<uint32_t, std::vector<uint32_t>> room_lights;
    for (uint32_t i = 0; i < lights.size(); ++i) {
        if (lights[i].room != 0 && lights[i].range > 0) room_lights[lights[i].room].push_back(i);
    }

    std::atomic<uint32_t> next{0};
    std::atomic<size_t> covered{0};
    std::atomic<size_t> samples{0};
    auto work = [&] {
        std::vector<Texel> texels(page);
        std::vector<uint32_t> pool;
        std::vector<uint8_t> seen;
        std::vector<std::pair<uint32_t, uint32_t>> lists;
        for (;;) {
            const uint32_t layer = next.fetch_add(1);
            if (layer >= out.layers) break;
            const Image& image = lightmaps[layer];
            std::fill(texels.begin(), texels.end(), Texel{});
            const std::vector<uint32_t>& triangles = by_layer[layer];
            for (uint32_t k = 0; k < triangles.size(); ++k) {
                float x[3];
                float y[3];
                for (int c = 0; c < 3; ++c) {
                    const GeometryVertex& v = vertices[indices[triangles[k] + c]];
                    x[c] = float(v.lightmap_uv[0]) / 65535.0f * float(width) - 0.5f;
                    y[c] = float(v.lightmap_uv[1]) / 65535.0f * float(height) - 0.5f;
                }
                const float e0x = x[1] - x[0], e0y = y[1] - y[0];
                const float e1x = x[2] - x[0], e1y = y[2] - y[0];
                const float area = e0x * e1y - e1x * e0y;
                if (std::fabs(area) < 1e-6f) continue;
                const int x0 = std::max(0, int(std::floor(std::min({x[0], x[1], x[2]}) - options.gutter)));
                const int y0 = std::max(0, int(std::floor(std::min({y[0], y[1], y[2]}) - options.gutter)));
                const int x1 = std::min(int(width) - 1, int(std::ceil(std::max({x[0], x[1], x[2]}) + options.gutter)));
                const int y1 = std::min(int(height) - 1, int(std::ceil(std::max({y[0], y[1], y[2]}) + options.gutter)));
                for (int ty = y0; ty <= y1; ++ty) {
                    for (int tx = x0; tx <= x1; ++tx) {
                        const float px = float(tx) - x[0];
                        const float py = float(ty) - y[0];
                        float b1 = (px * e1y - e1x * py) / area;
                        float b2 = (e0x * py - px * e0y) / area;
                        float distance = 0;
                        if (b1 < -1e-4f || b2 < -1e-4f || b1 + b2 > 1.0001f) {
                            distance = std::numeric_limits<float>::max();
                            const float corners[3][2] = {{0, 0}, {1, 0}, {0, 1}};
                            for (int e = 0; e < 3; ++e) {
                                const int a = e;
                                const int b = (e + 1) % 3;
                                const float ax = x[a], ay = y[a];
                                const float dx = x[b] - ax, dy = y[b] - ay;
                                const float len = dx * dx + dy * dy;
                                const float t = len > 0 ? std::clamp(((float(tx) - ax) * dx + (float(ty) - ay) * dy) / len, 0.0f, 1.0f) : 0.0f;
                                const float qx = ax + dx * t - float(tx);
                                const float qy = ay + dy * t - float(ty);
                                const float d = std::sqrt(qx * qx + qy * qy);
                                if (d < distance) {
                                    distance = d;
                                    b1 = corners[a][0] + (corners[b][0] - corners[a][0]) * t;
                                    b2 = corners[a][1] + (corners[b][1] - corners[a][1]) * t;
                                }
                            }
                            if (distance > options.gutter) continue;
                        }
                        Texel& texel = texels[size_t(ty) * width + size_t(tx)];
                        if (distance < texel.distance) texel = Texel{distance, k, b1, b2};
                    }
                }
            }
            pool.clear();
            seen.clear();
            lists.assign(triangles.size(), {UINT32_MAX, 0});
            size_t layer_covered = 0;
            size_t layer_samples = 0;
            uint32_t* day = &out.day[page * layer];
            uint32_t* night = &out.night[page * layer];
            for (size_t i = 0; i < page; ++i) {
                const float u = (float(i % width) + 0.5f) / float(width);
                const float v = (float(i / width) + 0.5f) / float(height);
                const Vec3 baked = sample_page(image, u, v);
                const Texel& texel = texels[i];
                if (texel.triangle == UINT32_MAX) {
                    day[i] = night[i] = pack_rg11b10(baked.x * options.ambient, baked.y * options.ambient, baked.z * options.ambient);
                    continue;
                }
                ++layer_covered;
                const uint32_t first = triangles[texel.triangle];
                const GeometryVertex& va = vertices[indices[first]];
                const GeometryVertex& vb = vertices[indices[first + 1]];
                const GeometryVertex& vc = vertices[indices[first + 2]];
                const Vec3 pa = position_of(va), pb = position_of(vb), pc = position_of(vc);
                std::pair<uint32_t, uint32_t>& list = lists[texel.triangle];
                if (list.first == UINT32_MAX) {
                    list.first = uint32_t(pool.size());
                    const auto found = room_lights.find(vertex_room(va));
                    if (found != room_lights.end()) {
                        const Vec3 center{(pa.x + pb.x + pc.x) / 3.0f, (pa.y + pb.y + pc.y) / 3.0f, (pa.z + pb.z + pc.z) / 3.0f};
                        float radius = 0;
                        for (const Vec3& p : {pa, pb, pc}) {
                            const float dx = p.x - center.x, dy = p.y - center.y, dz = p.z - center.z;
                            radius = std::max(radius, std::sqrt(dx * dx + dy * dy + dz * dz));
                        }
                        const Vec3 na = unpack_normal(va.normal), nb = unpack_normal(vb.normal), nc = unpack_normal(vc.normal);
                        Vec3 up{na.x + nb.x + nc.x, na.y + nb.y + nc.y, na.z + nb.z + nc.z};
                        const float up_length = std::sqrt(up.x * up.x + up.y * up.y + up.z * up.z);
                        up = up_length > 0.1f ? Vec3{up.x / up_length, up.y / up_length, up.z / up_length} : Vec3{0, 0, 0};
                        const Vec3 probes[4] = {
                            Vec3{pa.x * 0.8f + center.x * 0.2f, pa.y * 0.8f + center.y * 0.2f, pa.z * 0.8f + center.z * 0.2f},
                            Vec3{pb.x * 0.8f + center.x * 0.2f, pb.y * 0.8f + center.y * 0.2f, pb.z * 0.8f + center.z * 0.2f},
                            Vec3{pc.x * 0.8f + center.x * 0.2f, pc.y * 0.8f + center.y * 0.2f, pc.z * 0.8f + center.z * 0.2f},
                            center};
                        for (uint32_t index : found->second) {
                            const BakeLight& light = lights[index];
                            const float dx = light.position.x - center.x, dy = light.position.y - center.y,
                                        dz = light.position.z - center.z;
                            const float reach = light.range + radius;
                            if (dx * dx + dy * dy + dz * dz >= reach * reach) continue;
                            uint8_t visibility = 1;
                            if (options.blocked) {
                                int open = 0;
                                for (const Vec3& q : probes) {
                                    const Vec3 from{q.x + up.x * 5.0f, q.y + up.y * 5.0f, q.z + up.z * 5.0f};
                                    open += options.blocked(from, light.position) ? 0 : 1;
                                }
                                visibility = open == 4 ? 1 : (open == 0 ? 2 : 0);
                            }
                            if (visibility == 2) continue;
                            pool.push_back(index);
                            seen.push_back(visibility);
                        }
                    }
                    list.second = uint32_t(pool.size()) - list.first;
                }
                const float b0 = 1.0f - texel.b1 - texel.b2;
                const Vec3 p{pa.x * b0 + pb.x * texel.b1 + pc.x * texel.b2, pa.y * b0 + pb.y * texel.b1 + pc.y * texel.b2,
                             pa.z * b0 + pb.z * texel.b1 + pc.z * texel.b2};
                const Vec3 na = unpack_normal(va.normal), nb = unpack_normal(vb.normal), nc = unpack_normal(vc.normal);
                Vec3 n{na.x * b0 + nb.x * texel.b1 + nc.x * texel.b2, na.y * b0 + nb.y * texel.b1 + nc.y * texel.b2,
                       na.z * b0 + nb.z * texel.b1 + nc.z * texel.b2};
                float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                if (length < 0.25f) {
                    const Vec3 e0{pb.x - pa.x, pb.y - pa.y, pb.z - pa.z};
                    const Vec3 e1{pc.x - pa.x, pc.y - pa.y, pc.z - pa.z};
                    n = Vec3{e0.y * e1.z - e0.z * e1.y, e0.z * e1.x - e0.x * e1.z, e0.x * e1.y - e0.y * e1.x};
                    length = std::max(std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z), 1e-6f);
                }
                n = Vec3{n.x / length, n.y / length, n.z / length};
                Vec3 fire{0, 0, 0};
                Vec3 sun{0, 0, 0};
                for (uint32_t j = 0; j < list.second; ++j) {
                    const BakeLight& light = lights[pool[list.first + j]];
                    const bool test = seen[list.first + j] == 0;
                    const Vec3 to{light.position.x - p.x, light.position.y - p.y, light.position.z - p.z};
                    const float d2 = to.x * to.x + to.y * to.y + to.z * to.z;
                    if (d2 >= light.range * light.range) continue;
                    if (test && options.blocked) {
                        const Vec3 from{p.x + n.x * 5.0f, p.y + n.y * 5.0f, p.z + n.z * 5.0f};
                        if (options.blocked(from, light.position)) continue;
                    }
                    ++layer_samples;
                    const float linear = std::clamp(1.0f - std::sqrt(d2) / light.range, 0.0f, 1.0f);
                    const float falloff = linear * linear * (3.0f - 2.0f * linear);
                    const float inv = 1.0f / std::sqrt(std::max(d2, 1.0f));
                    const float facing = std::clamp((n.x * to.x + n.y * to.y + n.z * to.z) * inv * 0.9f + 0.1f, 0.0f, 1.0f);
                    const float w = falloff * facing / 255.0f;
                    Vec3& sum = light.daylight ? sun : fire;
                    sum = Vec3{sum.x + light.color.x * w, sum.y + light.color.y * w, sum.z + light.color.z * w};
                }
                const float level = std::max(luminance(baked), 0.01f);
                const float keep = std::clamp((luminance(fire) + 0.05f) / level, 0.15f, 1.0f);
                day[i] = pack_rg11b10(baked.x * options.ambient + (fire.x + sun.x) * options.direct,
                                      baked.y * options.ambient + (fire.y + sun.y) * options.direct,
                                      baked.z * options.ambient + (fire.z + sun.z) * options.direct);
                night[i] = pack_rg11b10(baked.x * options.ambient * keep + fire.x * options.direct,
                                        baked.y * options.ambient * keep + fire.y * options.direct,
                                        baked.z * options.ambient * keep + fire.z * options.direct);
            }
            covered += layer_covered;
            samples += layer_samples;
        }
    };
    const unsigned threads = options.threads ? options.threads : std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> workers;
    for (unsigned t = 1; t < threads; ++t) workers.emplace_back(work);
    work();
    for (std::thread& t : workers) t.join();
    out.covered_texels = covered;
    out.light_samples = samples;
    return out;
}

}
