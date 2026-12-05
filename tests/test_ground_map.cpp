#include "test.h"

#include "gp/ground_map.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {

gp::GeometryVertex at(float x, float y, float z) {
    return gp::GeometryVertex{{x, y, z}, {0, 0}, 0xFF808080u, {0, 0}, gp::kNoLightmap, gp::kOutdoorVertex};
}

}

GP_TEST(ground_map_takes_the_lowest_open_surface) {
    gp::SceneGeometry scene;
    scene.world_vertices = {at(0, 100, 0), at(0, 100, 2000), at(2000, 100, 0),
                            at(0, 500, 0), at(0, 500, 1000), at(1000, 500, 0),
                            at(0, -50, 0), at(0, -50, 400), at(400, 0, 0)};
    scene.world_vertices[8].reserved = 0;
    scene.world_indices = {0, 1, 2, 3, 4, 5, 6, 7, 8};
    const gp::GroundMap map = gp::build_ground_map(scene, 400.0f);
    GP_REQUIRE(map.width >= 5 && map.height >= 5);
    GP_CHECK(std::abs(map.at(450, 450) - 100.0f) < 0.5f);
    GP_CHECK(std::abs(map.at(1300, 300) - 100.0f) < 0.5f);
    GP_CHECK(map.at(1900, 1900) < gp::kNoGround);
    GP_CHECK(map.at(-5000, 0) >= gp::kNoGround);
}

GP_TEST(integration_gothic2_ground_map) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    const gp::SceneGeometry scene = gp::build_scene(world, vfs);
    const auto start = std::chrono::steady_clock::now();
    const gp::GroundMap map = gp::build_ground_map(scene);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    size_t empty = 0;
    for (float h : map.heights) empty += h >= gp::kNoGround;
    std::printf("ground map: %u x %u cells of %.0f cm, %zu empty, %.0f ms; market %.0f, farm %.0f\n", map.width, map.height,
                map.cell, empty, ms, map.at(9977, 3035), map.at(15694, -14432));
    GP_CHECK(map.at(9977, 3035) < 1000.0f);
}

GP_TEST(roof_map_keeps_the_topmost_surface) {
    gp::SceneGeometry scene;
    gp::Material ground;
    ground.texture = "NW_NATURE_GRASS_01.TGA";
    ground.group = gp::MaterialGroup::Earth;
    gp::Material roof;
    roof.texture = "NW_CITY_ROOF_01.TGA";
    roof.group = gp::MaterialGroup::Wood;
    gp::Material leaves;
    leaves.texture = "NW_NATURE_TREE_04.TGA";
    scene.materials = {ground, roof, leaves};
    auto quad = [&](float x0, float z0, float x1, float z1, float y, uint32_t material) {
        const uint32_t base = uint32_t(scene.world_vertices.size());
        for (auto [x, z] : {std::pair{x0, z0}, std::pair{x1, z0}, std::pair{x1, z1}, std::pair{x0, z1}}) {
            scene.world_vertices.push_back(gp::GeometryVertex{{x, y, z}, {0, 0}, 0, {0, 0}, gp::kNoLightmap, gp::kOutdoorVertex});
        }
        const uint32_t first = uint32_t(scene.world_indices.size());
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) scene.world_indices.push_back(base + i);
        scene.world_ranges.push_back(gp::DrawRange{material, first, 6});
    };
    quad(0, 0, 1000, 1000, 0, 0);
    quad(200, 200, 500, 500, 400, 1);
    quad(600, 600, 900, 900, 600, 2);
    const gp::GroundMap map = gp::build_roof_map(scene, 100.0f);
    GP_REQUIRE(map.width >= 10 && map.height >= 10);
    GP_CHECK(std::abs(map.at(350, 350) - 400.0f) < 1.0f);
    GP_CHECK(std::abs(map.at(50, 50)) < 1.0f);
    GP_CHECK(std::abs(map.at(750, 750)) < 1.0f);
}
