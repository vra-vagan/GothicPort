#include "test.h"

#include "gp/light.h"
#include "gp/rain.h"
#include "gp/sky.h"
#include "gp/wind.h"

#include <cmath>
#include <filesystem>
#include <fstream>

namespace {

void add_quad(gp::Mesh& mesh, float x0, float z0, float x1, float z1, float y) {
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    mesh.vertices.push_back({x0, y, z0});
    mesh.vertices.push_back({x1, y, z0});
    mesh.vertices.push_back({x1, y, z1});
    mesh.vertices.push_back({x0, y, z1});
    gp::MeshPolygon polygon;
    polygon.first_index = static_cast<uint32_t>(mesh.vertex_indices.size());
    polygon.index_count = 4;
    for (uint32_t i = 0; i < 4; ++i) mesh.vertex_indices.push_back(base + i);
    mesh.polygons.push_back(polygon);
}

gp::Mesh roofed_floor() {
    gp::Mesh mesh;
    add_quad(mesh, -20000, -20000, 20000, 20000, 0);
    add_quad(mesh, -20000, -20000, 0, 20000, 500);
    mesh.bbox_min = {-20000, 0, -20000};
    mesh.bbox_max = {20000, 500, 20000};
    return mesh;
}

}

GP_TEST(rain_window_and_weight) {
    const gp::RainWindow window{0.5f, 0.6f, false};
    GP_CHECK(gp::rain_weight(window, 0.4f) == 0 && gp::rain_weight(window, 0.61f) == 0);
    GP_CHECK(std::abs(gp::rain_weight(window, 0.51f) - 0.5f) < 0.01f);
    GP_CHECK(gp::rain_weight(window, 0.55f) == 1.0f);
    GP_CHECK(std::abs(gp::rain_weight(window, 0.59f) - 0.5f) < 0.01f);
    GP_CHECK(gp::rain_weight(gp::RainWindow{}, 0.0f) == 0);
    for (uint32_t day = 0; day < 200; ++day) {
        const gp::RainWindow w = gp::roll_rain_window(day, 0);
        GP_CHECK(w.start >= 0 && w.start <= 0.958f && w.stop <= 1.0f);
        GP_CHECK(w.stop - w.start >= std::min(0.042f, 1.0f - w.start) - 1e-5f && w.stop - w.start <= 0.1021f);
        GP_CHECK(!w.lightning);
        GP_CHECK(gp::roll_rain_window(day, 0).start == w.start);
    }
    int lightning = 0;
    for (uint32_t day = 0; day < 200; ++day) lightning += gp::roll_rain_window(day, 5).lightning ? 1 : 0;
    GP_CHECK(lightning > 40 && lightning < 120);
    GP_CHECK(std::abs(gp::rain_cloud_alpha(0.25f) - 128.0f / 255.0f) < 0.001f && gp::rain_cloud_alpha(0.6f) == 1.0f);

    gp::RainSchedule schedule;
    float peak = 0;
    for (int step = 0; step < 30 * 2000; ++step) {
        const float t = gp::sky_time(float(step % 2000) * 1440.0f / 2000.0f + 12 * 60 + 1);
        const float weight = schedule.update(t);
        GP_CHECK(weight >= 0 && weight <= 1);
        if (step < 2000 - 2) GP_CHECK(weight == 0);
        peak = std::max(peak, weight);
    }
    GP_CHECK(schedule.day() == 30 && schedule.rains() == 29 && peak == 1.0f);
}

GP_TEST(fog_state_with_rain_and_altitude) {
    const gp::SkySettings settings;
    const gp::SkyState noon = gp::sky_state(settings, 12 * 60);
    const gp::FogState clear = gp::fog_state(noon, 40000);
    GP_CHECK(std::abs(clear.end - 40000 * (0.4f + 0.6f * 0.95f)) < 0.5f);
    GP_CHECK(std::abs(clear.start - 0.3f * clear.end) < 0.5f);
    GP_CHECK(clear.color.z > clear.color.x);
    const gp::FogState rain = gp::fog_state(noon, 40000, 1.0f);
    GP_CHECK(rain.start == -2500.0f && rain.end == clear.end);
    GP_CHECK(rain.color.x == rain.color.y && rain.color.y == rain.color.z);
    GP_CHECK(std::abs(rain.color.x - std::min(noon.fog.x * 255.0f, 120.0f) / 255.0f) < 0.001f);
    const gp::FogState g1 = gp::fog_state(noon, 40000, 1.0f, 0, true);
    GP_CHECK(g1.start == 0 && g1.end == 7500.0f && g1.color.x == rain.color.x);
    const gp::FogState g1_half = gp::fog_state(noon, 40000, 0.5f, 0, true);
    GP_CHECK(std::abs(g1_half.end - (7500.0f + (clear.end - 7500.0f) * 0.5f)) < 0.5f);
    const gp::FogState high = gp::fog_state(noon, 40000, 0, 1.0f);
    GP_CHECK(std::abs(high.end - 16000.0f) < 0.5f);
    GP_CHECK(gp::fog_altitude(400, 0, 1000) == 0 && gp::fog_altitude(800, 0, 1000) == 1);
    GP_CHECK(std::abs(gp::fog_altitude(600, 0, 1000) - 0.5f) < 0.001f);

    const auto dir = std::filesystem::temp_directory_path() / "gp_rain_ini_test";
    std::filesystem::create_directories(dir / "System");
    {
        std::ofstream ini(dir / "System" / "Gothic.ini");
        ini << "[GAME]\nskyEffects=0\n[ENGINE]\nzWindEnabled=0\n[SKY_OUTDOOR]\nzSkyDome=1\n";
    }
    gp::SkySettings flags;
    GP_REQUIRE(gp::read_sky_settings(dir.string(), flags));
    GP_CHECK(!flags.weather && !flags.wind);
    std::filesystem::remove_all(dir);
}

GP_TEST(rain_effect_drops_and_splashes) {
    const gp::Mesh mesh = roofed_floor();
    const gp::StaticLight collision(mesh);
    gp::Vec3 hit;
    gp::Vec3 normal;
    GP_REQUIRE(collision.trace({-100, 20000, 50}, {-100, -1000, 50}, hit, normal));
    GP_CHECK(std::abs(hit.y - 500) < 0.01f && normal.y > 0.99f);
    GP_REQUIRE(collision.trace({100, 20000, 50}, {100, -1000, 50}, hit, normal));
    GP_CHECK(std::abs(hit.y) < 0.01f);
    GP_CHECK(!collision.trace({100, 20000, 50}, {100, 1000, 50}, hit, normal));

    const gp::RainParams g2 = gp::rain_params(false, true);
    GP_CHECK(g2.spawn_extent == 2500 && g2.speed == 1.5f);
    const gp::RainParams g1 = gp::rain_params(true, true);
    GP_CHECK(g1.spawn_extent == 1500 && g1.jump_distance == 2250 && g1.speed == 1.0f);

    gp::RainEffect rain(collision, g2);
    const gp::Vec3 camera{0, 200, 0};
    const gp::Vec3 forward{0, 0, 1};
    rain.update(16, 0.5f, camera, forward);
    GP_CHECK(rain.drops().size() == 512);
    bool scattered = false;
    for (const gp::RainDrop& drop : rain.drops()) {
        GP_CHECK(drop.time >= 0 && drop.time <= 1);
        if (drop.time < 0.9f) scattered = true;
        GP_CHECK(std::abs(drop.target.y - (drop.target.x < 0 ? 500.0f : 0.0f)) < 0.5f);
        GP_CHECK(drop.splash);
    }
    GP_CHECK(scattered);
    size_t most_splashes = 0;
    for (int frame = 0; frame < 120; ++frame) {
        rain.update(16, 0.5f, camera, forward);
        GP_CHECK(rain.drops().size() <= 512);
        most_splashes = std::max(most_splashes, rain.splashes().size());
    }
    GP_CHECK(rain.drops().size() > 480);
    GP_CHECK(most_splashes > 50);
    for (const gp::RainDrop& drop : rain.drops()) {
        GP_CHECK(drop.target.z > -2600 && drop.target.z < 1250 + 2600);
        GP_CHECK(rain.drop_position(drop).y >= drop.target.y);
    }
    GP_CHECK(rain.streak().y == 345.0f);
    rain.update(16, 0.0f, camera, forward);
    GP_CHECK(rain.drops().empty());
    for (int frame = 0; frame < 30; ++frame) rain.update(16, 0.0f, camera, forward);
    GP_CHECK(rain.splashes().empty());
}

GP_TEST(global_wind_cycles) {
    gp::SkySettings settings;
    gp::GlobalWind wind(settings);
    float peak = 0;
    float heading_changes = 0;
    gp::Vec3 last{};
    bool calm = false;
    for (int frame = 0; frame < 60 * 120; ++frame) {
        wind.update(1.0f / 60.0f);
        const gp::Vec3 v = wind.vector();
        GP_CHECK(v.y == 0);
        const float length = std::sqrt(v.x * v.x + v.z * v.z);
        GP_CHECK(length <= 90.0f + 0.01f);
        peak = std::max(peak, length);
        if (frame > 0 && std::abs(v.x * last.z - v.z * last.x) > 1e-3f) heading_changes += 1;
        if (wind.strength() < 40.0f) calm = true;
        GP_CHECK(wind.cycle_time() >= 3.0f && wind.cycle_time() <= 5.0f);
        last = v;
    }
    GP_CHECK(peak > 40.0f);
    GP_CHECK(heading_changes > 1000);
    GP_CHECK(calm);
    settings.wind = false;
    gp::GlobalWind still(settings);
    still.update(1.0f);
    GP_CHECK(still.vector().x == 0 && still.vector().z == 0);

    const gp::Mesh mesh = roofed_floor();
    const gp::StaticLight collision(mesh);
    gp::RainEffect rain(collision, gp::rain_params(false, true, 0.003f));
    rain.update(16, 0.5f, {5000, 200, 0}, {0, 0, 1}, gp::Vec3{100, 0, 0});
    GP_CHECK(rain.direction().x > 0.4f && rain.direction().y < -1.4f);
    GP_CHECK(std::abs(std::sqrt(rain.direction().x * rain.direction().x + rain.direction().y * rain.direction().y) - 1.5f) < 0.01f);
    for (const gp::RainDrop& drop : rain.drops()) GP_CHECK(rain.drop_position(drop).x <= drop.target.x + 0.01f);
    gp::RainEffect calm_rain(collision, gp::rain_params(true, true, 0.003f));
    calm_rain.update(16, 0.5f, {5000, 200, 0}, {0, 0, 1}, gp::Vec3{100, 0, 0});
    GP_CHECK(calm_rain.direction().x == 0 && calm_rain.direction().y == -1.0f);
}

GP_TEST(wetness_rises_in_rain_and_dries_after) {
    gp::Wetness wet;
    wet.update(2.0f, 1.0f, 1.0f);
    GP_CHECK(wet.ground > 0.6f && wet.ground < 0.7f && wet.puddles < 0.2f);
    wet.update(20.0f, 1.0f, 1.0f);
    GP_CHECK(wet.ground == 1.0f && wet.puddles == 1.0f);
    wet.update(30.0f, 0.0f, 1.0f);
    GP_CHECK(wet.ground == 0.0f && wet.puddles > 0.5f && wet.puddles < 0.6f);
    wet.update(-60.0f, 0.0f, 1.0f);
    GP_CHECK(wet.puddles > 0.5f);
    wet.update(120.0f, 0.0f, 0.0f);
    GP_CHECK(wet.puddles == 0.0f);
    gp::Wetness night;
    night.update(20.0f, 1.0f, 0.0f);
    night.update(30.0f, 0.0f, 0.0f);
    GP_CHECK(night.ground > 0.4f && night.ground < 0.5f);
}
