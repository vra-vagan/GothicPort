#include "gp/mesh_lod.h"

#include "gp/geometry.h"

#include <algorithm>
#include <cmath>

namespace gp {

float lod_strength_modifier(float model_detail) {
    const float detail = std::clamp(model_detail, 0.0f, 1.0f);
    return (1.0f - detail) * 0.6f - 0.45f + 1.0f;
}

LodShape lod_shape(const ProtoMesh& mesh) {
    LodShape shape;
    if (!mesh.progressive || mesh.positions.empty()) return shape;
    Aabb bounds;
    for (const Vec3& p : mesh.positions) bounds.extend(p);
    const Vec3 size = bounds.extent();
    shape.vertices = static_cast<uint32_t>(mesh.positions.size());
    shape.radius = std::max({size.x, size.y, size.z}) * 0.5f;
    shape.params = mesh.lod;
    return shape;
}

float lod_vertex_fraction(const LodShape& shape, const Vec3& position, const LodView& view) {
    if (shape.vertices == 0) return 0.0f;
    const float k = float(shape.vertices + 1) * view.strength_modifier * shape.params.strength * kLodVertexScale;
    const float dx = position.x - view.eye.x;
    const float dy = position.y - view.eye.y;
    const float dz = position.z - view.eye.z;
    const float d2 = dx * dx + dy * dy + dz * dz - shape.params.z_displace2 - shape.radius * shape.radius;
    if (!(d2 > 0.0f) || !(k > 0.0f) || !(view.fov_y_degrees > 0.0f)) return kLodCloseFraction;
    return view.viewport_height * shape.radius / (std::sqrt(d2) * k * view.fov_y_degrees) * kLodProjectionScale;
}

uint32_t lod_vertex_count(const LodShape& shape, float fraction) {
    if (shape.vertices == 0) return 0;
    const float steps = float(shape.vertices);
    float target = steps * std::min(fraction, 1.0f);
    if (!(target > float(shape.params.min_vertices))) target = float(shape.params.min_vertices);
    if (!(target > kLodMinVertices)) return 0;
    float count = std::nearbyint(target);
    const float n = steps + 1.0f;
    const float step = n * shape.params.morph_percent;
    if (shape.params.morph_percent > 0.0f && step > 1.0f) {
        count = std::nearbyint(std::ceil(target * n / (step * steps)) * step);
        if (count >= n) count = steps;
    }
    return static_cast<uint32_t>(std::clamp(count, 0.0f, steps));
}

std::vector<std::array<uint16_t, 3>> lod_triangles(const ProtoSubmesh& sub, uint32_t vertex_count) {
    std::vector<std::array<uint16_t, 3>> out;
    if (sub.vertex_updates.empty() || sub.wedge_map.size() != sub.wedges.size()) return out;
    const ProtoVertexUpdate& update = sub.vertex_updates[std::min<size_t>(vertex_count, sub.vertex_updates.size() - 1)];
    const size_t triangles = std::min<size_t>(update.triangles, sub.triangles.size());
    const uint32_t wedges = std::min<uint32_t>(update.wedges, uint32_t(sub.wedges.size()));
    auto remap = [&](uint32_t w) {
        for (size_t step = 0; w >= wedges && step < sub.wedge_map.size(); ++step) {
            const uint32_t next = sub.wedge_map[w];
            if (next >= w) return UINT32_MAX;
            w = next;
        }
        return w < wedges ? w : UINT32_MAX;
    };
    out.reserve(triangles);
    for (size_t t = 0; t < triangles; ++t) {
        const uint32_t a = remap(sub.triangles[t][0]);
        const uint32_t b = remap(sub.triangles[t][1]);
        const uint32_t c = remap(sub.triangles[t][2]);
        if (a == UINT32_MAX || b == UINT32_MAX || c == UINT32_MAX || a == b || b == c || a == c) continue;
        out.push_back({uint16_t(a), uint16_t(b), uint16_t(c)});
    }
    return out;
}

std::vector<uint32_t> lod_level_vertices(uint32_t vertices) {
    std::vector<uint32_t> levels;
    uint32_t v = vertices;
    while (levels.size() < kLodMaxLevels) {
        const auto next = static_cast<uint32_t>(std::ceil(float(v) * kLodLevelRatio));
        if (next >= v || float(next) <= kLodMinVertices) break;
        levels.push_back(next);
        v = next;
    }
    return levels;
}

uint32_t select_lod(std::span<const MeshLod> levels, uint32_t full_vertices, uint32_t vertex_count) {
    if (vertex_count == 0) return kLodHidden;
    if (vertex_count >= full_vertices) return 0;
    uint32_t chosen = 0;
    for (size_t i = 0; i < levels.size(); ++i) {
        if (levels[i].vertices < vertex_count) break;
        chosen = uint32_t(i + 1);
    }
    return chosen;
}

}
