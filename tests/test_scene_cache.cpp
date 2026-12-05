#include "test.h"

#include "gp/rooms.h"
#include "gp/scene_cache.h"
#include "gp/smooth.h"
#include "gp/sunlight.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace {

gp::SceneGeometry small_scene() {
    gp::SceneGeometry scene;
    gp::Material ground;
    ground.texture = "NW_NATURE_GRASS_01.TGA";
    scene.materials.push_back(ground);
    for (int i = 0; i < 3; ++i) {
        gp::GeometryVertex v{{float(i) * 100.0f, 0, float(i % 2) * 100.0f}, {0, 0}, 0xFF505050u, {0, 0}, gp::kNoLightmap,
                             gp::kOutdoorVertex};
        scene.world_vertices.push_back(v);
        scene.world_indices.push_back(uint32_t(i));
    }
    scene.world_ranges.push_back(gp::DrawRange{0, 0, 3});
    gp::WorldCell cell;
    cell.range_count = 1;
    scene.cells.push_back(cell);
    gp::MeshAsset asset;
    asset.name = "ROCK.3DS";
    scene.assets.push_back(asset);
    gp::MeshInstance instance;
    instance.light = 0xFF606060u;
    scene.instances.push_back(instance);
    return scene;
}

std::string temporary(const char* name) { return (std::filesystem::temp_directory_path() / name).string(); }

}

GP_TEST(scene_hash_changes_with_content) {
    gp::SceneGeometry a = small_scene();
    gp::SceneGeometry b = small_scene();
    GP_CHECK(gp::scene_input_hash(a) == gp::scene_input_hash(b));
    b.world_vertices[1].position[1] = 1.0f;
    GP_CHECK(gp::scene_input_hash(a) != gp::scene_input_hash(b));
    gp::SceneGeometry c = small_scene();
    c.instances[0].rows[3] = 5.0f;
    GP_CHECK(gp::scene_input_hash(a) != gp::scene_input_hash(c));
    gp::SceneGeometry d = small_scene();
    d.materials[0].texture = "NW_CITY_WALL_01.TGA";
    GP_CHECK(gp::scene_input_hash(a) != gp::scene_input_hash(d));
    GP_CHECK(gp::hash_bytes("abcdefghij", 10) != gp::hash_bytes("abcdefghik", 10));
}

GP_TEST(scene_cache_round_trip_and_rejects_other_keys) {
    gp::SceneGeometry processed = small_scene();
    processed.world_vertices.push_back(processed.world_vertices[0]);
    processed.world_vertices.back().sunlit = 0xFFC0C0C0u;
    processed.world_indices = {0, 1, 2, 3, 1, 2};
    processed.world_ranges.push_back(gp::DrawRange{0, 3, 3, 0});
    processed.assets[0].base_vertex = 7;
    processed.instances[0].sunlit = 0xFFA0A0A0u;
    processed.baked_sun.valid = true;
    processed.baked_sun.direction = gp::Vec3{0, 1, 0};
    const std::string path = temporary("gp_scene_cache_test.bin");
    GP_REQUIRE(gp::write_scene_cache(path, 42, processed));
    gp::SceneGeometry loaded = small_scene();
    GP_CHECK(!gp::read_scene_cache(path, 43, loaded));
    GP_CHECK(loaded.world_vertices.size() == 3);
    GP_REQUIRE(gp::read_scene_cache(path, 42, loaded));
    GP_CHECK(loaded.world_vertices.size() == 4 && loaded.world_vertices[3].sunlit == 0xFFC0C0C0u);
    GP_CHECK(loaded.world_indices.size() == 6 && loaded.world_ranges.size() == 2);
    GP_CHECK(loaded.world_ranges[1].blend_material == 0);
    GP_CHECK(loaded.assets[0].base_vertex == 7 && loaded.assets[0].name == "ROCK.3DS");
    GP_CHECK(loaded.instances[0].sunlit == 0xFFA0A0A0u);
    GP_CHECK(loaded.baked_sun.valid && loaded.baked_sun.direction.y == 1.0f);
    gp::SceneGeometry other = small_scene();
    other.instances.push_back(other.instances[0]);
    GP_CHECK(!gp::read_scene_cache(path, 42, other));
    std::remove(path.c_str());
}

GP_TEST(integration_gothic2_scene_cache) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    gp::SceneGeometry scene = gp::build_scene(world, vfs);
    auto start = std::chrono::steady_clock::now();
    auto ms = [&] {
        const auto now = std::chrono::steady_clock::now();
        const double v = std::chrono::duration<double, std::milli>(now - start).count();
        start = now;
        return v;
    };
    const uint64_t key = gp::scene_input_hash(scene);
    const double hash_ms = ms();
    gp::SceneGeometry fresh = gp::build_scene(world, vfs);
    gp::SmoothOptions options;
    options.boundary_edge = 200.0f;
    gp::smooth_world(scene, options);
    gp::blend_ground(scene);
    gp::assign_rooms(scene);
    gp::restore_scene_sunlight(scene, gp::fit_baked_sun(world.mesh));
    ms();
    const std::string path = temporary("gp_scene_cache_g2.bin");
    GP_REQUIRE(gp::write_scene_cache(path, key, scene));
    const double write_ms = ms();
    GP_REQUIRE(gp::read_scene_cache(path, key, fresh));
    const double read_ms = ms();
    GP_CHECK(fresh.world_vertices.size() == scene.world_vertices.size());
    GP_CHECK(fresh.world_ranges.size() == scene.world_ranges.size());
    std::printf("scene cache: hash %.0f ms, write %.0f ms, read %.0f ms, %.0f MB\n", hash_ms, write_ms, read_ms,
                double(std::filesystem::file_size(path)) / 1048576.0);
    std::remove(path.c_str());
}
