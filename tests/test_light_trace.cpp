#include "test.h"

#include "gp/light.h"

#include <cmath>
#include <cstdint>
#include <limits>

namespace {

struct Random {
    uint32_t state = 0x12345678u;
    float next(float lo, float hi) {
        state = state * 1664525u + 1013904223u;
        return lo + (hi - lo) * float(state >> 8) / float(1u << 24);
    }
};

gp::Mesh random_mesh(Random& random) {
    gp::Mesh mesh;
    gp::Material water;
    water.group = gp::MaterialGroup::Water;
    mesh.materials.push_back(gp::Material{});
    mesh.materials.push_back(water);
    for (int i = 0; i < 600; ++i) {
        const gp::Vec3 c{random.next(-6000, 6000), random.next(-500, 500), random.next(-6000, 6000)};
        const float size = random.next(20, 1800);
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        for (int k = 0; k < 3; ++k) {
            mesh.vertices.push_back({c.x + random.next(-size, size), c.y + random.next(-size, size) * 0.3f, c.z + random.next(-size, size)});
        }
        gp::MeshPolygon polygon;
        polygon.material = i % 7 == 0 ? 1 : 0;
        polygon.first_index = static_cast<uint32_t>(mesh.vertex_indices.size());
        polygon.index_count = 3;
        for (uint32_t k = 0; k < 3; ++k) mesh.vertex_indices.push_back(base + k);
        mesh.polygons.push_back(polygon);
    }
    mesh.bbox_min = {-5000, -600, -5000};
    mesh.bbox_max = {5000, 600, 5000};
    return mesh;
}

bool reference_hit(const gp::Mesh& mesh, const gp::Vec3& from, const gp::Vec3& to, bool skip_water, float& best) {
    const gp::Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    best = 2.0f;
    for (const gp::MeshPolygon& polygon : mesh.polygons) {
        if (skip_water && polygon.material == 1) continue;
        const gp::Vec3& a = mesh.vertices[mesh.vertex_indices[polygon.first_index]];
        const gp::Vec3& b = mesh.vertices[mesh.vertex_indices[polygon.first_index + 1]];
        const gp::Vec3& c = mesh.vertices[mesh.vertex_indices[polygon.first_index + 2]];
        const gp::Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
        const gp::Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
        const gp::Vec3 h{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
        const float det = e1.x * h.x + e1.y * h.y + e1.z * h.z;
        if (std::fabs(det) < 1e-6f) continue;
        const float inv = 1.0f / det;
        const gp::Vec3 s{from.x - a.x, from.y - a.y, from.z - a.z};
        const float u = (s.x * h.x + s.y * h.y + s.z * h.z) * inv;
        if (u < 0 || u > 1) continue;
        const gp::Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
        const float v = (d.x * q.x + d.y * q.y + d.z * q.z) * inv;
        if (v < 0 || u + v > 1) continue;
        const float t = (e2.x * q.x + e2.y * q.y + e2.z * q.z) * inv;
        if (t >= 0 && t <= 1 && t < best) best = t;
    }
    return best <= 1.0f;
}

}

GP_TEST(static_light_segment_walk_matches_brute_force) {
    Random random;
    const gp::Mesh mesh = random_mesh(random);
    const gp::StaticLight light(mesh);
    int hits = 0;
    int mismatches = 0;
    for (int i = 0; i < 4000; ++i) {
        const gp::Vec3 from{random.next(-7000, 7000), random.next(-800, 800), random.next(-7000, 7000)};
        gp::Vec3 to{random.next(-7000, 7000), random.next(-800, 800), random.next(-7000, 7000)};
        if (i % 5 == 0) to = gp::Vec3{from.x, to.y, from.z};
        if (i % 5 == 1) to = gp::Vec3{to.x, to.y, from.z};
        if (i % 5 == 2) to = gp::Vec3{from.x + (to.x - from.x) * 0.05f, to.y, from.z + (to.z - from.z) * 0.05f};
        float best = 0;
        const bool expected = reference_hit(mesh, from, to, false, best);
        gp::Vec3 hit;
        gp::Vec3 normal;
        const bool traced = light.trace(from, to, hit, normal);
        if (traced != expected) ++mismatches;
        if (traced && expected) {
            const gp::Vec3 at{from.x + (to.x - from.x) * best, from.y + (to.y - from.y) * best, from.z + (to.z - from.z) * best};
            if (std::fabs(at.x - hit.x) + std::fabs(at.y - hit.y) + std::fabs(at.z - hit.z) > 0.01f) ++mismatches;
            ++hits;
        }
        if (light.occluded(from, to) != expected) ++mismatches;
        float dry = 0;
        if (light.segment_hits(from, to) != reference_hit(mesh, from, to, true, dry)) ++mismatches;
    }
    GP_CHECK(mismatches == 0);
    GP_CHECK(hits > 400);
}

GP_TEST(no_collision_materials_block_light_but_not_movement) {
    gp::Mesh mesh;
    gp::Material solid;
    solid.group = gp::MaterialGroup::Stone;
    gp::Material leaves;
    leaves.group = gp::MaterialGroup::Earth;
    leaves.disable_collision = true;
    mesh.materials.push_back(solid);
    mesh.materials.push_back(leaves);
    auto quad = [&mesh](uint16_t material, const gp::Vec3& a, const gp::Vec3& b, const gp::Vec3& c, const gp::Vec3& d) {
        const auto base = static_cast<uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back(a);
        mesh.vertices.push_back(b);
        mesh.vertices.push_back(c);
        mesh.vertices.push_back(d);
        gp::MeshPolygon polygon;
        polygon.material = material;
        polygon.first_index = static_cast<uint32_t>(mesh.vertex_indices.size());
        polygon.index_count = 4;
        for (uint32_t k = 0; k < 4; ++k) {
            mesh.vertex_indices.push_back(base + k);
            mesh.feature_indices.push_back(static_cast<uint32_t>(mesh.features.size()));
            gp::MeshFeature feature;
            feature.light = 0xFF808080u;
            feature.normal = gp::Vec3{0, 1, 0};
            mesh.features.push_back(feature);
        }
        mesh.polygons.push_back(polygon);
    };
    quad(0, {-500, 0, -500}, {500, 0, -500}, {500, 0, 500}, {-500, 0, 500});
    quad(0, {200, 0, -200}, {200, 200, -200}, {200, 200, 200}, {200, 0, 200});
    quad(1, {-200, 0, -200}, {-200, 200, -200}, {-200, 200, 200}, {-200, 0, 200});
    quad(1, {-100, 20, -100}, {100, 20, -100}, {100, 20, 100}, {-100, 20, 100});
    mesh.bbox_min = {-600, -10, -600};
    mesh.bbox_max = {600, 300, 600};
    const gp::StaticLight light(mesh);

    GP_CHECK(light.segment_hits({150, 100, 0}, {250, 100, 0}));
    GP_CHECK(!light.segment_hits({-250, 100, 0}, {-150, 100, 0}));
    GP_CHECK(light.occluded({-250, 100, 0}, {-150, 100, 0}));
    gp::Vec3 hit;
    gp::Vec3 normal;
    GP_CHECK(!light.trace({-250, 100, 0}, {-150, 100, 0}, hit, normal));
    GP_CHECK(light.trace({150, 100, 0}, {250, 100, 0}, hit, normal));

    float height = 0;
    uint32_t colour = 0;
    GP_REQUIRE(light.ground({0, 100, 0}, 300, height, colour));
    GP_CHECK(std::fabs(height - 20.0f) < 0.1f);
    GP_CHECK(light.material_at({0, 100, 0}, 300) == gp::MaterialGroup::Earth);
    GP_REQUIRE(light.floor({0, 100, 0}, 300, height, colour));
    GP_CHECK(std::fabs(height) < 0.1f);
    GP_CHECK(!light.floor({0, 100, 0}, 50, height, colour));
}
