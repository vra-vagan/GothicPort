#include "gp/ground_map.h"
#include "gp/terrain.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

void raise_cells(GroundMap& map, const float* a, const float* b, const float* c) {
    const float e0x = b[0] - a[0], e0y = b[1] - a[1], e0z = b[2] - a[2];
    const float e1x = c[0] - a[0], e1y = c[1] - a[1], e1z = c[2] - a[2];
    const float area = e0x * e1z - e1x * e0z;
    if (std::fabs(area) < 1e-6f) return;
    const float cell = map.cell;
    const int cx0 = std::max(0, int(std::floor((std::min({a[0], b[0], c[0]}) - map.origin_x) / cell - 0.5f)));
    const int cx1 = std::min(int(map.width) - 1, int(std::ceil((std::max({a[0], b[0], c[0]}) - map.origin_x) / cell - 0.5f)));
    const int cz0 = std::max(0, int(std::floor((std::min({a[2], b[2], c[2]}) - map.origin_z) / cell - 0.5f)));
    const int cz1 = std::min(int(map.height) - 1, int(std::ceil((std::max({a[2], b[2], c[2]}) - map.origin_z) / cell - 0.5f)));
    for (int cz = cz0; cz <= cz1; ++cz) {
        for (int cx = cx0; cx <= cx1; ++cx) {
            const float px = map.origin_x + (float(cx) + 0.5f) * cell - a[0];
            const float pz = map.origin_z + (float(cz) + 0.5f) * cell - a[2];
            const float s = (px * e1z - e1x * pz) / area;
            const float r = (e0x * pz - px * e0z) / area;
            if (s < -1e-4f || r < -1e-4f || s + r > 1.0001f) continue;
            float& h = map.heights[size_t(cz) * map.width + size_t(cx)];
            h = std::max(h, a[1] + e0y * s + e1y * r);
        }
    }
}

bool keeps_rain_out(const SceneGeometry& scene, uint32_t material) {
    if (material >= scene.materials.size()) return true;
    const Material& m = scene.materials[material];
    if (m.group == MaterialGroup::Water) return false;
    if (m.alpha_function == AlphaFunction::Blend || m.alpha_function == AlphaFunction::Add) return false;
    return !foliage_material(m);
}

}

GroundMap build_roof_map(const SceneGeometry& scene, float cell) {
    GroundMap map;
    map.cell = cell;
    float min_x = kNoGround, min_z = kNoGround, max_x = -kNoGround, max_z = -kNoGround;
    for (const GeometryVertex& v : scene.world_vertices) {
        min_x = std::min(min_x, v.position[0]);
        max_x = std::max(max_x, v.position[0]);
        min_z = std::min(min_z, v.position[2]);
        max_z = std::max(max_z, v.position[2]);
    }
    if (min_x > max_x) return map;
    map.origin_x = std::floor(min_x / cell) * cell;
    map.origin_z = std::floor(min_z / cell) * cell;
    map.width = uint32_t((max_x - map.origin_x) / cell) + 1;
    map.height = uint32_t((max_z - map.origin_z) / cell) + 1;
    map.heights.assign(size_t(map.width) * map.height, -kNoGround);
    for (const DrawRange& range : scene.world_ranges) {
        if (!keeps_rain_out(scene, range.material)) continue;
        for (uint32_t i = 0; i + 2 < range.index_count; i += 3) {
            const uint32_t* index = &scene.world_indices[range.first_index + i];
            raise_cells(map, scene.world_vertices[index[0]].position, scene.world_vertices[index[1]].position,
                        scene.world_vertices[index[2]].position);
        }
    }
    std::vector<bool> morph(scene.assets.size(), false);
    for (const MorphAsset& m : scene.morph_assets) {
        if (m.asset < morph.size()) morph[m.asset] = true;
    }
    for (const MeshInstance& instance : scene.instances) {
        if (instance.asset >= scene.assets.size() || morph[instance.asset]) continue;
        const MeshAsset& asset = scene.assets[instance.asset];
        if (instance.wind_mode != 0 || flexible_object(asset.name)) continue;
        const auto& m = instance.rows;
        auto place = [&](const float* p, float* out) {
            out[0] = m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3];
            out[1] = m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7];
            out[2] = m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11];
        };
        for (uint32_t r = 0; r < asset.range_count; ++r) {
            const DrawRange& range = scene.asset_ranges[asset.first_range + r];
            if (!keeps_rain_out(scene, range.material)) continue;
            for (uint32_t i = 0; i + 2 < range.index_count; i += 3) {
                const uint32_t* index = &scene.asset_indices[range.first_index + i];
                float a[3], b[3], c[3];
                place(scene.asset_vertices[asset.base_vertex + index[0]].position, a);
                place(scene.asset_vertices[asset.base_vertex + index[1]].position, b);
                place(scene.asset_vertices[asset.base_vertex + index[2]].position, c);
                raise_cells(map, a, b, c);
            }
        }
    }
    return map;
}

float GroundMap::at(float x, float z) const {
    if (width == 0 || height == 0) return kNoGround;
    const int cx = int(std::floor((x - origin_x) / cell));
    const int cz = int(std::floor((z - origin_z) / cell));
    if (cx < 0 || cz < 0 || cx >= int(width) || cz >= int(height)) return kNoGround;
    return heights[size_t(cz) * width + size_t(cx)];
}

GroundMap build_ground_map(const SceneGeometry& scene, float cell) {
    GroundMap map;
    map.cell = cell;
    const GeometryVertices& v = scene.world_vertices;
    const GeometryIndices& idx = scene.world_indices;
    float min_x = kNoGround, min_z = kNoGround, max_x = -kNoGround, max_z = -kNoGround;
    auto outdoor = [](const GeometryVertex& a) { return a.lightmap_layer == kNoLightmap && (a.reserved & kOutdoorVertex) != 0; };
    for (const GeometryVertex& a : v) {
        if (!outdoor(a)) continue;
        min_x = std::min(min_x, a.position[0]);
        max_x = std::max(max_x, a.position[0]);
        min_z = std::min(min_z, a.position[2]);
        max_z = std::max(max_z, a.position[2]);
    }
    if (min_x > max_x) return map;
    map.origin_x = std::floor(min_x / cell) * cell;
    map.origin_z = std::floor(min_z / cell) * cell;
    map.width = uint32_t((max_x - map.origin_x) / cell) + 1;
    map.height = uint32_t((max_z - map.origin_z) / cell) + 1;
    map.heights.assign(size_t(map.width) * map.height, kNoGround);
    for (size_t t = 0; t + 2 < idx.size(); t += 3) {
        const GeometryVertex& a = v[idx[t]];
        const GeometryVertex& b = v[idx[t + 1]];
        const GeometryVertex& c = v[idx[t + 2]];
        if (!outdoor(a) || !outdoor(b) || !outdoor(c)) continue;
        const float e0x = b.position[0] - a.position[0], e0y = b.position[1] - a.position[1], e0z = b.position[2] - a.position[2];
        const float e1x = c.position[0] - a.position[0], e1y = c.position[1] - a.position[1], e1z = c.position[2] - a.position[2];
        const float nx = e0y * e1z - e0z * e1y, ny = e0z * e1x - e0x * e1z, nz = e0x * e1y - e0y * e1x;
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length < 1e-6f || std::fabs(ny) / length < 0.5f) continue;
        const float area = e0x * e1z - e1x * e0z;
        if (std::fabs(area) < 1e-6f) continue;
        const float x0 = std::min({a.position[0], b.position[0], c.position[0]});
        const float x1 = std::max({a.position[0], b.position[0], c.position[0]});
        const float z0 = std::min({a.position[2], b.position[2], c.position[2]});
        const float z1 = std::max({a.position[2], b.position[2], c.position[2]});
        const int cx0 = std::max(0, int(std::floor((x0 - map.origin_x) / cell - 0.5f)));
        const int cx1 = std::min(int(map.width) - 1, int(std::ceil((x1 - map.origin_x) / cell - 0.5f)));
        const int cz0 = std::max(0, int(std::floor((z0 - map.origin_z) / cell - 0.5f)));
        const int cz1 = std::min(int(map.height) - 1, int(std::ceil((z1 - map.origin_z) / cell - 0.5f)));
        for (int cz = cz0; cz <= cz1; ++cz) {
            for (int cx = cx0; cx <= cx1; ++cx) {
                const float px = map.origin_x + (float(cx) + 0.5f) * cell - a.position[0];
                const float pz = map.origin_z + (float(cz) + 0.5f) * cell - a.position[2];
                const float s = (px * e1z - e1x * pz) / area;
                const float r = (e0x * pz - px * e0z) / area;
                if (s < -1e-4f || r < -1e-4f || s + r > 1.0001f) continue;
                const float y = a.position[1] + e0y * s + e1y * r;
                float& h = map.heights[size_t(cz) * map.width + size_t(cx)];
                h = std::min(h, y);
            }
        }
    }
    std::vector<float> next = map.heights;
    for (int pass = 0; pass < 6; ++pass) {
        bool changed = false;
        for (uint32_t z = 0; z < map.height; ++z) {
            for (uint32_t x = 0; x < map.width; ++x) {
                const size_t i = size_t(z) * map.width + x;
                if (map.heights[i] < kNoGround) continue;
                float sum = 0;
                int count = 0;
                const int dx[4] = {-1, 1, 0, 0};
                const int dz[4] = {0, 0, -1, 1};
                for (int k = 0; k < 4; ++k) {
                    const int nx = int(x) + dx[k], nz = int(z) + dz[k];
                    if (nx < 0 || nz < 0 || nx >= int(map.width) || nz >= int(map.height)) continue;
                    const float h = map.heights[size_t(nz) * map.width + size_t(nx)];
                    if (h >= kNoGround) continue;
                    sum += h;
                    ++count;
                }
                if (count > 0) {
                    next[i] = sum / float(count);
                    changed = true;
                }
            }
        }
        map.heights = next;
        if (!changed) break;
    }
    return map;
}

}
