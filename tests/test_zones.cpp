#include "test.h"

#include "gp/sky.h"
#include "gp/vfs.h"
#include "gp/world.h"
#include "gp/zones.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace {

gp::Aabb box(gp::Vec3 min, gp::Vec3 max) {
    gp::Aabb b;
    b.extend(min);
    b.extend(max);
    return b;
}

bool near(float a, float b, float eps = 0.01f) { return std::abs(a - b) < eps; }

}

GP_TEST(zone_weight_and_ease) {
    const gp::Aabb b = box({-100, -100, -100}, {100, 100, 100});
    GP_CHECK(gp::zone_weight(b, {0, 0, 0}) == 0);
    GP_CHECK(near(gp::zone_weight(b, {100, 0, 0}), 0.9375f));
    GP_CHECK(near(gp::zone_weight(b, {50, 50, 0}), 0.5f * 0.9375f + 0.5f * 0.375f));
    GP_CHECK(gp::zone_weight(b, {100, 100, 100}) == 1);
    GP_CHECK(gp::zone_weight(box({0, 0, 0}, {10, 0, 10}), {5, 0, 5}) == 0);
    GP_CHECK(near(gp::sinus_ease(0), 0) && near(gp::sinus_ease(0.5f), 0.5f) && near(gp::sinus_ease(1), 1));
}

GP_TEST(zones_average_ranges_and_colors) {
    gp::WorldZones zones;
    zones.default_fog_range = 11000;
    zones.default_vob_far = 11500;
    zones.fog.push_back(gp::FogZone{box({-1000, -1000, -1000}, {1000, 1000, 1000}), 4500, 0.5f, {50, 50, 25}, true, true});
    zones.far_planes.push_back(gp::FarPlaneZone{box({-1000, -1000, -1000}, {1000, 1000, 1000}), 6500, 0.7f});
    const gp::Vec3 background{120, 140, 180};

    const gp::ZoneState center = gp::evaluate_zones(zones, {0, 0, 0}, background);
    GP_CHECK(center.fog_range == 4500 && center.vob_far == 6500);
    GP_CHECK(center.override_color && near(center.color.x, 50) && near(center.color.z, 25));
    GP_CHECK(center.sky_scale == 0);

    const gp::ZoneState outside = gp::evaluate_zones(zones, {5000, 0, 0}, background);
    GP_CHECK(outside.fog_range == 11000 && outside.vob_far == 11500);
    GP_CHECK(!outside.override_color && outside.sky_scale == 1);

    const float w = (gp::zone_weight(zones.fog[0].box, {750, 0, 0}) - 0.5f) / 0.5f;
    const gp::ZoneState edge = gp::evaluate_zones(zones, {750, 0, 0}, background);
    GP_CHECK(near(edge.fog_range, 4500 + (11000 - 4500) * w, 0.5f));
    GP_CHECK(near(edge.sky_scale, gp::sinus_ease(w)));
    const float t = gp::sinus_ease(1 - w);
    GP_CHECK(near(edge.color.x, 120 + (50 * (1 - w) - 120) * t, 0.05f));

    const gp::ZoneState dark = gp::evaluate_zones(zones, {0, 0, 0}, gp::Vec3{10, 10, 10});
    GP_CHECK(near(dark.color.x, 50 * 3 * 10 / 255.0f, 0.01f));

    gp::WorldZones empty;
    const gp::ZoneState fallback = gp::evaluate_zones(empty, {0, 0, 0}, background);
    GP_CHECK(fallback.fog_range == gp::kSkyFarZ && fallback.vob_far == gp::kWorldVobFarZ);
}

GP_TEST(zone_scales_from_ini) {
    GP_CHECK(near(gp::sight_scale(4), 1.0f) && near(gp::sight_scale(6), 1.4f));
    GP_CHECK(near(gp::sight_scale(0), 0.2f) && near(gp::sight_scale(14), 3.0f) && near(gp::sight_scale(30), 3.0f));
    GP_CHECK(near(gp::vob_far_scale(4, false), 0.4f + 4 * 0.22142857f, 0.0001f));
    GP_CHECK(gp::vob_far_scale(-1, false) == gp::vob_far_scale(4, false));
    GP_CHECK(gp::vob_far_scale(-1, true) == 1 && gp::vob_far_scale(2, true) == 2);

    const auto dir = std::filesystem::temp_directory_path() / "gp_zone_ini_test";
    std::filesystem::create_directories(dir / "System");
    {
        std::ofstream ini(dir / "System" / "Gothic.ini");
        ini << "[PERFORMANCE]\nsightValue=6\n[ENGINE]\nzVobFarClipZScale=3\n";
    }
    gp::SkySettings settings;
    GP_REQUIRE(gp::read_sky_settings(dir.string(), settings));
    GP_CHECK(settings.sight_value == 6 && settings.vob_far_clip_scale == 3);
    std::filesystem::remove_all(dir);

    const gp::SkyState noon = gp::sky_state(gp::SkySettings{}, 12 * 60);
    const gp::Vec3 green{50, 100, 25};
    const gp::FogState fog = gp::fog_state(noon, 11000, 1.0f, 0, false, &green);
    const float grey = std::min(50 * 0.299f + 100 * 0.587f + 25 * 0.114f, 120.0f) / 255.0f;
    GP_CHECK(near(fog.color.x, grey, 0.001f) && near(fog.color.y, grey, 0.001f));
    const gp::FogState clear = gp::fog_state(noon, 11000, 0, 0, false, &green);
    GP_CHECK(clear.color.y > clear.color.x && clear.color.x > clear.color.z);
}

GP_TEST(integration_gothic2_zones) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    const gp::WorldZones zones = gp::collect_zones(world.vobs);
    GP_CHECK(zones.default_fog_range == 11000 && zones.default_vob_far == 11500);
    GP_CHECK(zones.fog.size() == 6 && zones.far_planes.size() == 1);
    const gp::ZoneState valley = gp::evaluate_zones(zones, {26345, 376, -16219}, {120, 140, 180});
    GP_CHECK(valley.fog_range == 4500 && valley.sky_scale == 0 && valley.override_color);
    const gp::ZoneState market = gp::evaluate_zones(zones, {9977, 520, 3035}, {120, 140, 180});
    GP_CHECK(market.fog_range == 11000 && market.vob_far == 11500 && !market.override_color);
}

GP_TEST(integration_gothic1_zones) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world));
    const gp::WorldZones zones = gp::collect_zones(world.vobs, true);
    GP_CHECK(zones.default_fog_range == 15000 && zones.default_vob_far == 15500);
    GP_CHECK(zones.fog.size() == 1 && zones.far_planes.size() == 2);
    GP_CHECK(!zones.fog[0].override_color && !zones.fog[0].fade_sky);
}

GP_TEST(vob_render_alpha_from_size_and_distance) {
    GP_CHECK(gp::vob_size_factor(box({0, 0, 0}, {40, 40, 40})) == 0.5f);
    GP_CHECK(gp::vob_size_factor(box({0, 0, 0}, {1000, 1000, 1000})) == 1.0f);
    const float mid = gp::vob_size_factor(box({0, 0, 0}, {1000, 1000, 500}));
    GP_CHECK(near(mid, 0.5f + 0.5f * (5.0e8f - 125000.0f) / (1.0e9f - 125000.0f), 0.0001f));
    GP_CHECK(near(gp::approx_length({100, 0, 0}), 93.75f) && near(gp::approx_length({0, 30, -40}), 48.75f));

    const float camera = 10000;
    const float vobs = 14786;
    GP_CHECK(gp::vob_render_alpha(4400, 0.5f, 1, camera, vobs, false) == 1);
    GP_CHECK(near(gp::vob_render_alpha(4750, 0.5f, 1, camera, vobs, false), 0.5f));
    GP_CHECK(gp::vob_render_alpha(5001, 0.5f, 1, camera, vobs, false) == 0);
    GP_CHECK(gp::vob_render_alpha(9500, 1, 2, camera, vobs, false) > 0);
    GP_CHECK(gp::vob_render_alpha(9500, 1, 1, 20000, 9000, false) == 0);
    GP_CHECK(gp::vob_render_alpha(17000, 1, 2, 20000, 9000, false) > 0);
    GP_CHECK(gp::vob_render_alpha(6900, 0.5f, 1, 1000, 15500, true) == 1);
    GP_CHECK(gp::vob_render_alpha(7800, 0.5f, 1, 1000, 15500, true) == 0);
}

GP_TEST(integration_gothic2_vob_far_scale) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    size_t scaled = 0;
    size_t unit = 0;
    for (const gp::Vob& vob : world.vobs) {
        if (vob.visual.empty()) continue;
        scaled += vob.far_clip_scale > 1.0f;
        unit += vob.far_clip_scale == 1.0f;
    }
    GP_CHECK(scaled > 500 && scaled < 1000);
    GP_CHECK(unit > 10000);
}
