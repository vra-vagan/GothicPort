#include "test.h"

#include "gp/light.h"
#include "gp/terrain.h"

#include <cmath>
#include <memory>

namespace {

gp::GeometryVertex corner(float x, float y, float z) {
    gp::GeometryVertex v{{x, y, z}, {0, 0}, 0xFF808080u, {0, 0}, gp::kNoLightmap, gp::kOutdoorVertex};
    v.normal = gp::pack_normal(gp::Vec3{0, 1, 0});
    return v;
}

void add_quad(gp::SceneGeometry& scene, uint32_t material, float y, float size) {
    const uint32_t first = uint32_t(scene.world_indices.size());
    const uint32_t base = uint32_t(scene.world_vertices.size());
    scene.world_vertices.push_back(corner(0, y, 0));
    scene.world_vertices.push_back(corner(0, y, size));
    scene.world_vertices.push_back(corner(size, y, size));
    scene.world_vertices.push_back(corner(size, y, 0));
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) scene.world_indices.push_back(base + i);
    scene.world_ranges.push_back(gp::DrawRange{material, first, 6});
}

gp::SceneGeometry layered(float ground, float ledge) {
    gp::SceneGeometry scene;
    gp::Material grass;
    grass.texture = "NW_NATURE_GRASS_01.TGA";
    gp::Material bridge;
    bridge.texture = "NW_CITY_BRIDGE_01.TGA";
    scene.materials = {grass, bridge};
    add_quad(scene, 0, ground, 1000);
    add_quad(scene, 0, ledge, 1000);
    return scene;
}

bool near(float a, float b) { return std::abs(a - b) < 0.01f; }

}

GP_TEST(scene_ground_finds_the_top_surface_and_the_nearest_one) {
    const gp::SceneGeometry scene = layered(0, 200);
    const gp::SceneGround ground(scene);
    gp::GroundHit hit;
    GP_REQUIRE(ground.ground(gp::Vec3{500, 300, 500}, 1000, hit));
    GP_CHECK(near(hit.height, 200) && hit.natural);
    GP_REQUIRE(ground.ground(gp::Vec3{500, 150, 500}, 1000, hit));
    GP_CHECK(near(hit.height, 0));
    GP_REQUIRE(ground.nearest(gp::Vec3{500, 60, 500}, 120, hit));
    GP_CHECK(near(hit.height, 0));
    GP_CHECK(!ground.ground(gp::Vec3{1500, 300, 500}, 1000, hit));
}

GP_TEST(surface_shift_follows_the_moved_terrain_and_ignores_other_surfaces) {
    const gp::SceneGeometry before = layered(0, 600);
    const gp::SceneGeometry after = layered(-25, 600);
    const gp::SceneGround a(before);
    const gp::SceneGround b(after);
    float delta = 0;
    GP_REQUIRE(gp::point_shift(a, b, gp::Vec3{500, 10, 500}, 100, 300, delta));
    GP_CHECK(near(delta, -25));
    gp::Aabb box;
    box.extend(gp::Vec3{400, -20, 400});
    box.extend(gp::Vec3{600, 100, 600});
    const gp::SurfaceShift shift = gp::footprint_shift(a, b, box);
    GP_CHECK(shift.samples == 5 && shift.terrain == 5);
    GP_CHECK(near(shift.min, -25) && near(shift.max, -25));

    gp::SceneGeometry paved = layered(0, 600);
    paved.world_ranges[0].material = 1;
    const gp::SceneGround c(paved);
    GP_CHECK(!gp::point_shift(c, b, gp::Vec3{500, 10, 500}, 100, 300, delta));
}

GP_TEST(static_surface_from_the_scene_matches_the_drawn_triangles) {
    auto scene = std::make_shared<gp::SceneGeometry>(layered(-30, 600));
    scene->materials[1].group = gp::MaterialGroup::Water;
    scene->world_ranges[1].material = 1;
    for (gp::GeometryVertex& v : scene->world_vertices) v.color = 0xFF402010u;
    const gp::Mesh mesh;
    const gp::StaticLight surface(mesh, scene);
    float height = 0;
    uint32_t light = 0;
    bool water = false;
    gp::Vec3 normal;
    GP_REQUIRE(surface.ground(gp::Vec3{500, 50, 500}, 300, height, light, &water, &normal));
    GP_CHECK(near(height, -30) && !water && near(normal.y, 1));
    GP_CHECK(light == 0xFF402010u);
    GP_REQUIRE(surface.ground(gp::Vec3{500, 700, 500}, 300, height, light, &water));
    GP_CHECK(near(height, 600) && water);
    GP_CHECK(surface.segment_hits(gp::Vec3{500, 50, 500}, gp::Vec3{500, -100, 500}));
    GP_CHECK(!surface.segment_hits(gp::Vec3{500, 500, 500}, gp::Vec3{500, 700, 500}));
    gp::Vec3 hit;
    GP_REQUIRE(surface.trace(gp::Vec3{500, 50, 500}, gp::Vec3{500, -100, 500}, hit, normal));
    GP_CHECK(near(hit.y, -30));
    for (gp::GeometryVertex& v : scene->world_vertices) v.reserved = 0;
    const gp::StaticLight indoor(mesh, scene);
    GP_REQUIRE(indoor.ground(gp::Vec3{500, 50, 500}, 300, height, light));
    GP_CHECK(light == (0xFF402010u & gp::kIndoorLightMask));
}

GP_TEST(weld_merges_identical_vertices_within_a_material_only) {
    gp::SceneGeometry scene = layered(0, 600);
    const size_t before = scene.world_vertices.size();
    for (int k = 0; k < 6; ++k) scene.world_vertices.push_back(scene.world_vertices[scene.world_indices[k]]);
    for (uint32_t k = 0; k < 6; ++k) scene.world_indices.push_back(uint32_t(before) + k);
    scene.world_ranges.push_back(gp::DrawRange{1, 12, 6});
    const size_t merged = gp::weld_world(scene);
    GP_CHECK(merged == 2);
    GP_CHECK(scene.world_vertices.size() == 4 + 4 + 4);
    for (uint32_t index : scene.world_indices) GP_CHECK(index < scene.world_vertices.size());
    const gp::SceneGround ground(scene);
    gp::GroundHit hit;
    GP_REQUIRE(ground.ground(gp::Vec3{500, 700, 500}, 1000, hit));
    GP_CHECK(near(hit.height, 600));
}
