#include "test.h"

#include "gp/scene.h"
#include "gp/sunlight.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

namespace {

uint32_t gray(float v) {
    const uint32_t c = uint32_t(std::lround(std::clamp(v, 0.0f, 255.0f)));
    return 0xFF000000u | (c << 16) | (c << 8) | c;
}

float level(uint32_t c) { return float((c >> 8) & 255u); }

gp::BakedSun overhead_sun() {
    gp::BakedSun sun;
    sun.valid = true;
    sun.direction = gp::Vec3{0, 1, 0};
    sun.ambient = gp::Vec3{80, 80, 80};
    sun.sun = gp::Vec3{120, 120, 120};
    return sun;
}

}

GP_TEST(baked_sun_fit_recovers_the_direction) {
    const gp::Vec3 d{-0.28f, 0.96f, 0.0f};
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    std::uniform_real_distribution<float> chance(0.0f, 1.0f);
    gp::Mesh mesh;
    for (int t = 0; t < 8000; ++t) {
        gp::MeshPolygon polygon;
        polygon.first_index = uint32_t(mesh.vertex_indices.size());
        polygon.index_count = 3;
        for (int k = 0; k < 3; ++k) {
            gp::Vec3 n{unit(rng), unit(rng) * 0.5f + 0.5f, unit(rng)};
            const float l = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
            n = gp::Vec3{n.x / l, n.y / l, n.z / l};
            const float facing = std::max(0.0f, n.x * d.x + n.y * d.y + n.z * d.z);
            const float visible = chance(rng) < 0.7f ? 1.0f : 0.0f;
            gp::MeshFeature feature;
            feature.normal = n;
            feature.light = gray(85.0f + 125.0f * facing * visible + unit(rng) * 3.0f);
            mesh.vertex_indices.push_back(uint32_t(mesh.vertices.size()));
            mesh.feature_indices.push_back(uint32_t(mesh.features.size()));
            mesh.vertices.push_back(gp::Vec3{0, 0, 0});
            mesh.features.push_back(feature);
        }
        mesh.polygons.push_back(polygon);
    }
    const gp::BakedSun sun = gp::fit_baked_sun(mesh);
    GP_REQUIRE(sun.valid);
    const float cosine = sun.direction.x * d.x + sun.direction.y * d.y + sun.direction.z * d.z;
    GP_CHECK(cosine > std::cos(3.0f * 3.14159265f / 180.0f));
    GP_CHECK(std::abs(sun.ambient.y - 85.0f) < 8.0f);
    GP_CHECK(std::abs(sun.sun.y - 125.0f) < 12.0f);
}

GP_TEST(restore_sunlight_fills_only_the_missing_sun) {
    const gp::BakedSun sun = overhead_sun();
    const gp::Vec3 up{0, 1, 0};
    GP_CHECK(std::abs(level(gp::restore_sunlight(gray(80), up, sun)) - 200.0f) <= 1.0f);
    GP_CHECK(gp::restore_sunlight(gray(200), up, sun) == gray(200));
    GP_CHECK(gp::restore_sunlight(gray(230), up, sun) == gray(230));
    GP_CHECK(std::abs(level(gp::restore_sunlight(gray(140), up, sun)) - 200.0f) <= 1.0f);
    GP_CHECK(std::abs(level(gp::restore_sunlight(gray(40), up, sun)) - 100.0f) <= 1.0f);
    GP_CHECK(gp::restore_sunlight(gray(80), gp::Vec3{1, 0, 0}, sun) == gray(80));
    GP_CHECK((gp::restore_sunlight(gray(80) & 0x7FFFFFFFu, up, sun) >> 24) == 0x7Fu);
}

GP_TEST(restore_scene_sunlight_keeps_interiors) {
    gp::SceneGeometry scene;
    gp::GeometryVertex outdoor{{0, 0, 0}, {0, 0}, gray(80), {0, 0}, gp::kNoLightmap, gp::kOutdoorVertex};
    outdoor.normal = gp::pack_normal(gp::Vec3{0, 1, 0});
    gp::GeometryVertex indoor = outdoor;
    indoor.reserved = 0;
    gp::GeometryVertex lightmapped = outdoor;
    lightmapped.lightmap_layer = 0;
    scene.world_vertices = {outdoor, indoor, lightmapped};
    gp::MeshInstance inside;
    inside.light = gray(80) & 0x00FFFFFFu;
    gp::MeshInstance outside;
    outside.light = gray(80);
    scene.instances = {inside, outside};
    GP_CHECK(gp::restore_scene_sunlight(scene, overhead_sun()) == 1);
    GP_CHECK(level(scene.world_vertices[0].sunlit) > 190.0f);
    GP_CHECK(scene.world_vertices[1].sunlit == scene.world_vertices[1].color);
    GP_CHECK(scene.world_vertices[2].sunlit == scene.world_vertices[2].color);
    GP_CHECK(scene.instances[0].sunlit == scene.instances[0].light);
    GP_CHECK(level(scene.instances[1].sunlit) > 190.0f);
    GP_CHECK(scene.baked_sun.valid);
}

GP_TEST(integration_gothic2_baked_sun) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    const gp::BakedSun sun = gp::fit_baked_sun(world.mesh);
    std::printf("baked sun: dir %.3f %.3f %.3f, ambient %.0f %.0f %.0f, sun %.0f %.0f %.0f, %zu samples\n",
                sun.direction.x, sun.direction.y, sun.direction.z, sun.ambient.x, sun.ambient.y, sun.ambient.z, sun.sun.x,
                sun.sun.y, sun.sun.z, sun.samples);
    GP_CHECK(sun.valid);
    GP_CHECK(sun.direction.y > 0.9f);
}
