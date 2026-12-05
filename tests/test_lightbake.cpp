#include "test.h"

#include "gp/lightbake.h"
#include "gp/rooms.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

gp::GeometryVertex floor_vertex(float x, float z, uint32_t room) {
    gp::GeometryVertex v{{x, 0, z}, {0, 0}, 0xFF808080u, {0, 0}, 0, uint16_t(room << gp::kRoomShift)};
    v.lightmap_uv[0] = uint16_t(std::lround(x / 400.0f * 65535.0f));
    v.lightmap_uv[1] = uint16_t(std::lround(z / 400.0f * 65535.0f));
    v.normal = gp::pack_normal(gp::Vec3{0, 1, 0});
    return v;
}

gp::SceneGeometry floor_scene() {
    gp::SceneGeometry scene;
    scene.world_vertices = {floor_vertex(0, 0, 1), floor_vertex(0, 400, 1), floor_vertex(400, 400, 1),
                            floor_vertex(0, 0, 1), floor_vertex(400, 400, 1), floor_vertex(400, 0, 1)};
    scene.world_indices = {0, 1, 2, 3, 4, 5};
    return scene;
}

gp::Image flat_page(uint32_t size, uint8_t value) {
    gp::Image image;
    image.width = image.height = size;
    image.rgba.assign(size_t(size) * size * 4, value);
    return image;
}

gp::Vec3 at(const std::vector<uint32_t>& texels, uint32_t x, uint32_t y) { return gp::unpack_rg11b10(texels[y * 8 + x]); }

bool near(float a, float b, float tolerance) { return std::abs(a - b) <= tolerance; }

}

GP_TEST(rg11b10_round_trip_keeps_relative_precision) {
    for (float v : {0.0f, 0.0004f, 0.003f, 0.1f, 0.5f, 1.0f, 2.7f, 40.0f}) {
        const gp::Vec3 c = gp::unpack_rg11b10(gp::pack_rg11b10(v, v * 0.5f, v * 0.25f));
        GP_CHECK(near(c.x, v, v * 0.01f + 1e-6f));
        GP_CHECK(near(c.y, v * 0.5f, v * 0.005f + 1e-6f));
        GP_CHECK(near(c.z, v * 0.25f, v * 0.005f + 1e-6f));
    }
    GP_CHECK(gp::pack_rg11b10(-1.0f, 0.0f, 0.0f) == 0);
}

GP_TEST(light_means_and_animation) {
    gp::LightInfo light;
    light.range = 1000;
    light.colors = {gp::Vec3{100, 0, 0}, gp::Vec3{200, 0, 0}};
    light.range_scale = {0.5f, 1.5f};
    GP_CHECK(near(gp::mean_light_color(light).x, 150, 0.01f));
    GP_CHECK(near(gp::mean_light_range(light), 1000, 0.01f));
    GP_CHECK(gp::animated_light(light));
    light.colors = {gp::Vec3{100, 0, 0}};
    light.range_scale = {1.0f, 1.0f};
    GP_CHECK(!gp::animated_light(light));
}

GP_TEST(uniform_lightmaps_resample_smaller_pages) {
    std::vector<gp::Image> pages = {flat_page(8, 10), flat_page(2, 200)};
    const std::vector<gp::Image> uniform = gp::uniform_lightmaps(pages);
    GP_REQUIRE(uniform.size() == 2);
    GP_CHECK(uniform[1].width == 8 && uniform[1].height == 8);
    GP_CHECK(uniform[1].rgba[0] == 200 && uniform[1].rgba[(8 * 8 - 1) * 4] == 200);
}

GP_TEST(baked_lightmaps_split_fire_and_daylight_by_room) {
    const gp::SceneGeometry scene = floor_scene();
    const std::vector<gp::Image> pages = {flat_page(8, 51)};
    std::vector<gp::BakeLight> lights = {
        gp::BakeLight{gp::Vec3{100, 100, 100}, gp::Vec3{255, 200, 100}, 200, 1, false},
        gp::BakeLight{gp::Vec3{300, 100, 300}, gp::Vec3{255, 255, 255}, 200, 1, true},
        gp::BakeLight{gp::Vec3{300, 100, 50}, gp::Vec3{255, 255, 255}, 200, 2, false},
    };
    const gp::BakedLightmaps baked = gp::bake_lightmaps(scene, pages, lights);
    GP_REQUIRE(baked.layers == 1 && baked.width == 8 && baked.height == 8);
    GP_CHECK(baked.covered_texels == 64);
    const float ambient = 0.2f * 0.5f;
    const gp::Vec3 fire_day = at(baked.day, 1, 1);
    const gp::Vec3 fire_night = at(baked.night, 1, 1);
    GP_CHECK(fire_day.x > ambient * 2 && fire_night.x > ambient * 2);
    GP_CHECK(near(fire_day.x, fire_night.x, fire_day.x * 0.02f));
    const gp::Vec3 sun_day = at(baked.day, 5, 5);
    const gp::Vec3 sun_night = at(baked.night, 5, 5);
    GP_CHECK(sun_day.z > ambient * 2);
    GP_CHECK(near(sun_night.z, ambient * 0.25f, 0.002f));
    const gp::Vec3 other_day = at(baked.day, 6, 0);
    GP_CHECK(near(other_day.x, ambient, 0.002f));
}

GP_TEST(baked_lightmaps_fill_the_gutter_around_triangles) {
    gp::SceneGeometry scene = floor_scene();
    scene.world_indices = {0, 1, 2};
    const std::vector<gp::Image> pages = {flat_page(8, 51)};
    const std::vector<gp::BakeLight> lights = {gp::BakeLight{gp::Vec3{200, 50, 200}, gp::Vec3{255, 255, 255}, 2000, 1, false}};
    const gp::BakedLightmaps baked = gp::bake_lightmaps(scene, pages, lights);
    GP_CHECK(baked.covered_texels > 36 && baked.covered_texels < 64);
    GP_CHECK(at(baked.day, 4, 3).x > 0.2f);
    GP_CHECK(near(at(baked.day, 7, 0).x, 0.1f, 0.002f));
}

GP_TEST(baked_lightmaps_respect_blockers) {
    const gp::SceneGeometry scene = floor_scene();
    const std::vector<gp::Image> pages = {flat_page(8, 51)};
    const std::vector<gp::BakeLight> lights = {gp::BakeLight{gp::Vec3{200, 100, 200}, gp::Vec3{255, 255, 255}, 2000, 1, false}};
    gp::BakeOptions options;
    options.blocked = [](const gp::Vec3& from, const gp::Vec3&) { return from.x < 200.0f; };
    const gp::BakedLightmaps baked = gp::bake_lightmaps(scene, pages, lights, options);
    GP_CHECK(near(at(baked.day, 1, 4).x, 0.1f, 0.002f));
    GP_CHECK(at(baked.day, 6, 4).x > 0.2f);
}

GP_TEST(integration_gothic2_lightmap_bake) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    gp::SceneGeometry scene = gp::build_scene(world, vfs);
    gp::assign_rooms(scene);
    const gp::RoomIndex rooms(scene);
    std::vector<gp::BakeLight> lights;
    for (const gp::Vob& vob : world.vobs) {
        if (!vob.light.present || !vob.light.is_static || !vob.light.turned_on || vob.light.range <= 0) continue;
        const uint32_t room = rooms.room_at(vob.transform.position, std::min(vob.light.range, 600.0f));
        if (room != 0) {
            lights.push_back(gp::BakeLight{vob.transform.position, gp::mean_light_color(vob.light),
                                           gp::mean_light_range(vob.light), room, false});
        }
    }
    const auto start = std::chrono::steady_clock::now();
    const gp::BakedLightmaps baked = gp::bake_lightmaps(scene, gp::uniform_lightmaps(world.mesh.lightmap_images), lights);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::printf("lightmap bake: %u pages %ux%u, %zu lights, %zu texels covered, %zu light samples, %.0f ms\n", baked.layers,
                baked.width, baked.height, lights.size(), baked.covered_texels, baked.light_samples, ms);
    GP_CHECK(baked.covered_texels > 0);
}
