#include "test.h"

#include "gp/barrier.h"
#include "gp/sky.h"
#include "gp/underwater.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

GP_TEST(sky_settings_from_ini) {
    const auto dir = std::filesystem::temp_directory_path() / "gp_sky_test";
    std::filesystem::create_directories(dir / "System");
    {
        std::ofstream ini(dir / "System" / "Gothic.ini");
        ini << "[GAME]\nzDayColor0=1 2 3\n[SKY_OUTDOOR]\r\nzDayColor0=10 20 30\r\nzDayColor2 = 5 6 7\n"
               "zDayColor1_OW=11 12 13\nzSkyDome=0\n; comment\nzSunName=sun_x.tga\nzMoonSize=321\n[ENGINE]\n"
               "zDayColor1=9 9 9\n";
    }
    gp::SkySettings settings;
    GP_REQUIRE(gp::read_sky_settings(dir.string(), settings));
    GP_CHECK(settings.day_colors[0].x == 10 && settings.day_colors[0].y == 20 && settings.day_colors[0].z == 30);
    GP_CHECK(settings.day_colors[1].x == 255 && settings.day_colors[1].z == 0);
    GP_CHECK(settings.day_colors[2].x == 5 && settings.day_colors[2].z == 7);
    GP_CHECK(settings.sun == "SUN_X.TGA");
    GP_CHECK(settings.moon_size == 321);
    GP_CHECK(settings.old_world_colors[1].x == 11 && settings.old_world_colors[1].z == 13);
    GP_CHECK(!settings.sky_dome);
    std::filesystem::remove_all(dir);
}

GP_TEST(sky_state_day_and_night) {
    const gp::SkySettings settings;
    GP_CHECK(gp::sky_time(12 * 60) == 0.0f && gp::sky_time(0) == 0.5f && gp::sky_time(6 * 60) == 0.75f);
    const gp::SkyState noon = gp::sky_state(settings, 12 * 60);
    GP_CHECK(noon.light.x == 1 && std::abs(noon.light.y - 250.0f / 255.0f) < 0.001f);
    GP_CHECK(std::abs(noon.fog.z - 0.8f * 198.0f / 255.0f) < 0.001f);
    GP_CHECK(noon.sun_alpha > 0.5f && noon.moon_alpha == 0);
    GP_CHECK(noon.day_layers == 1 && noon.night_layers == 0 && noon.fog_distance == 0.05f);
    const gp::SkyState midnight = gp::sky_state(settings, 0);
    GP_CHECK(std::abs(midnight.light.x - 40.0f / 255.0f) < 0.001f && std::abs(midnight.light.z - 210.0f / 255.0f) < 0.001f);
    GP_CHECK(midnight.sun_alpha == 0 && midnight.night_layers == 1);
    const gp::SkyState evening = gp::sky_state(settings, 19 * 60 + 12);
    GP_CHECK(std::abs(evening.light.y - 185.0f / 255.0f) < 0.001f);
    const gp::SkyState dawn = gp::sky_state(settings, 4 * 60 + 48);
    GP_CHECK(std::abs(dawn.light.z - 1.0f) < 0.001f && dawn.fog_distance == 0.5f);
    const gp::SkyState late = gp::sky_state(settings, 24 * 60 - 0.01f);
    GP_CHECK(std::abs(late.light.x - midnight.light.x) < 0.01f);
    for (int minute = 0; minute < 24 * 60; minute += 5) {
        const gp::SkyState a = gp::sky_state(settings, float(minute));
        const gp::SkyState b = gp::sky_state(settings, float(minute + 5));
        GP_CHECK(std::abs(a.light.x - b.light.x) < 0.1f && std::abs(a.sky.z - b.sky.z) < 0.1f);
    }
    gp::SkySettings flat = settings;
    flat.sky_dome = false;
    GP_CHECK(std::abs(gp::sky_state(flat, 12 * 60).fog.z - 198.0f / 255.0f) < 0.001f);
    GP_CHECK(gp::sky_layer_texture("NEWWORLD.ZEN", true, 1) == "SKYNIGHT_NEWWORLD_LAYER1_A0.TGA");
    GP_CHECK(gp::sky_layer_texture("", false, 0) == "SKYDAY_LAYER0_A0.TGA");
}

GP_TEST(integration_gothic2_lights) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    size_t lights = 0, dynamic = 0, animated = 0;
    for (const auto& vob : world.vobs) {
        if (!vob.light.present) continue;
        ++lights;
        if (!vob.light.is_static) ++dynamic;
        if (!vob.light.colors.empty() && vob.light.color_fps > 0) ++animated;
    }
    GP_CHECK(lights > 3000);
    GP_CHECK(dynamic > 500 && dynamic < lights);
    GP_CHECK(animated > 100);
    gp::SkySettings sky;
    GP_CHECK(gp::read_sky_settings(dir, sky));
    GP_CHECK(vfs.find(gp::compiled_texture_name(gp::sky_layer_texture("NEWWORLD.ZEN", false, 0))));
    GP_CHECK(vfs.find(gp::compiled_texture_name(sky.sun)));
}

GP_TEST(planet_alpha_fades_with_fog_and_rain) {
    GP_CHECK(gp::planet_alpha(0.9f, 1.0f, 0.5f, 0, false) == 0.9f);
    GP_CHECK(std::abs(gp::planet_alpha(0.9f, 0.5f, 0.4f, 0, false) - 0.7f) < 0.0001f);
    GP_CHECK(std::abs(gp::planet_alpha(0.9f, 1.0f, 0, 0.5f, false) - 0.45f) < 0.0001f);
    GP_CHECK(gp::planet_alpha(0.2f, 0.0f, 1.0f, 0, false) == 0);
    GP_CHECK(gp::planet_alpha(0.9f, 0.0f, 1.0f, 1.0f, true) == 0);
    GP_CHECK(gp::planet_alpha(0.9f, 0.5f, 0.4f, 0.25f, true) == gp::planet_alpha(0.9f, 0.5f, 0.4f, 0.25f, false));
}

GP_TEST(sky_dome_layers_follow_presets) {
    const gp::SkySettings settings;
    const gp::Vec3 bg{0.4f, 0.5f, 0.7f};
    const gp::SkyDomeFrame noon = gp::sky_dome_frame(gp::sky_state(settings, 12 * 60), 12 * 60, bg);
    GP_CHECK(noon.layers[0].texture == gp::SkyTexture::Day1 && noon.layers[0].visible);
    GP_CHECK(noon.layers[1].texture == gp::SkyTexture::Day0 && noon.layers[1].visible);
    GP_CHECK(std::abs(noon.layers[1].scroll_per_ms.x - 3.0e-6f) < 1e-9f && std::abs(noon.layers[1].scroll_per_ms.y - 1.0e-6f) < 1e-9f);
    GP_CHECK(std::abs(noon.layers[0].scroll_per_ms.x - 1.0e-6f) < 1e-9f);
    GP_CHECK(noon.horizon.x == 1.0f && std::abs(noon.zenith.x - (0.4f * 102.0f - 25.0f) / 255.0f) < 0.001f);

    const gp::SkyDomeFrame midnight = gp::sky_dome_frame(gp::sky_state(settings, 0), 0, bg);
    GP_CHECK(midnight.layers[0].texture == gp::SkyTexture::Night0 && midnight.layers[0].visible);
    GP_CHECK(midnight.layers[1].texture == gp::SkyTexture::Night1 && midnight.layers[1].visible);
    GP_CHECK(midnight.layers[0].scroll_per_ms.x == 0 && midnight.layers[0].color.x == 1.0f);

    const gp::SkyDomeFrame evening = gp::sky_dome_frame(gp::sky_state(settings, 18 * 60 + 30), 18 * 60 + 30, bg);
    GP_CHECK(evening.layers[0].texture == gp::SkyTexture::Night0 && evening.layers[1].texture == gp::SkyTexture::Day0);
    GP_CHECK(evening.horizon.z == std::min(0.7f * 2.0f, 1.0f));

    const gp::SkyDomeFrame six = gp::sky_dome_frame(gp::sky_state(settings, 6 * 60), 6 * 60, bg);
    GP_CHECK(!six.layers[0].visible && six.layers[1].visible);
    GP_CHECK(std::abs(gp::sky_dome_gradient(noon, 0).x - noon.horizon.x) < 1e-6f);
    GP_CHECK(std::abs(gp::sky_dome_gradient(noon, 1).x - noon.zenith.x) < 1e-6f);
}

GP_TEST(sky_texture_frames_follow_days) {
    GP_CHECK(gp::sky_texture_frame(false, 0, 0.75f, 2) == 0);
    GP_CHECK(gp::sky_texture_frame(false, 1, 0.0f, 2) == 0);
    GP_CHECK(gp::sky_texture_frame(false, 1, 0.75f, 2) == 1);
    GP_CHECK(gp::sky_texture_frame(false, 2, 0.1f, 2) == 1);
    GP_CHECK(gp::sky_texture_frame(true, 1, 0.65f, 2) == 0);
    GP_CHECK(gp::sky_texture_frame(false, 5, 0.3f, 1) == 0);
    const gp::SkyTextureFrames g1{2, 2, 1, 1};
    GP_CHECK(gp::sky_day_variant(10 * 60, 0, g1) == 0);
    GP_CHECK(gp::sky_day_variant(10 * 60, 1, g1) == 1);
    GP_CHECK(gp::sky_day_variant(14 * 60, 2, g1) == 1);
    GP_CHECK(gp::sky_day_variant(0, 3, g1) == 0);
    GP_CHECK(gp::sky_day_variant(10 * 60, 1, gp::SkyTextureFrames{1, 1, 1, 1}) == 0);
}

GP_TEST(sky_plane_layers_follow_gothic1) {
    const gp::SkySettings settings;
    gp::FogState fog;
    fog.start = 3000;
    fog.end = 10000;
    const gp::SkyTextureFrames frames{2, 2, 1, 1};
    auto near = [](float a, float b) { return std::abs(a - b) < 1e-4f; };

    const gp::SkyPlaneFrame noon = gp::sky_plane_frame(gp::sky_state(settings, 12 * 60), 12 * 60, 1, frames, 100000.0, 0, fog, 0.05f);
    const gp::SkyPlaneLayer& clouds = noon.layers[0];
    GP_CHECK(clouds.texture == gp::SkyTexture::Day1 && clouds.visible && !clouds.opaque && near(clouds.alpha, 215.0f / 255.0f));
    GP_CHECK(near(clouds.offset.x, 0.9f) && near(clouds.offset.y, 0.1f) && clouds.tiling == 20.0f && clouds.frame == 0);
    const gp::SkyPlaneLayer& cover = noon.layers[1];
    GP_CHECK(cover.texture == gp::SkyTexture::Day0 && cover.visible && cover.opaque);
    GP_CHECK(near(cover.offset.x, 0.18f) && near(cover.offset.y, 0.22f));
    GP_CHECK(!noon.rain.visible && near(noon.fog_start, 1843.75f) && near(noon.fog_end, 7375.0f));

    const gp::SkyState night = gp::sky_state(settings, 0);
    const gp::SkyPlaneFrame midnight = gp::sky_plane_frame(night, 0, 1, frames, 100000.0, 0, fog, 0.05f);
    GP_CHECK(midnight.layers[0].texture == gp::SkyTexture::Night0 && midnight.layers[0].opaque);
    GP_CHECK(midnight.layers[0].tiling == 80.0f && midnight.layers[0].offset.x == 0 && midnight.layers[0].color.x == 1.0f);
    GP_CHECK(midnight.layers[1].texture == gp::SkyTexture::Night1 && near(midnight.layers[1].alpha, 215.0f / 255.0f));
    GP_CHECK(near(midnight.layers[1].color.x, (night.clouds.x + 1.0f) * 0.5f));

    const gp::SkyPlaneFrame storm = gp::sky_plane_frame(gp::sky_state(settings, 12 * 60), 12 * 60, 1, frames, 0.0, 1.0f, fog, 0.05f);
    GP_CHECK(storm.rain.visible && storm.rain.opaque && !storm.layers[0].visible && !storm.layers[1].visible);
    GP_CHECK(near(storm.fog_start, 737.5f) && near(storm.fog_end, 5900.0f) && storm.rain.tiling == 30.0f);
    const gp::SkyPlaneFrame drizzle = gp::sky_plane_frame(gp::sky_state(settings, 12 * 60), 12 * 60, 1, frames, 0.0, 0.25f, fog, 0.05f);
    GP_CHECK(drizzle.rain.visible && !drizzle.rain.opaque && near(drizzle.rain.alpha, 128.0f / 255.0f) && drizzle.layers[1].visible);
}

GP_TEST(integration_gothic2_sky_domes) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::SkyDomeMesh layer;
    GP_REQUIRE(gp::load_sky_dome(vfs.read("SKYDOME_LAYER1.MRM"), layer));
    GP_CHECK(layer.vertices.size() == 196 && layer.indices.size() == 360 * 3);
    float top = -1e9f;
    float wide = 0;
    for (const auto& v : layer.vertices) {
        top = std::max(top, v.position.y);
        wide = std::max(wide, std::abs(v.position.x));
    }
    GP_CHECK(std::abs(top - 677.0f * 10.0f / 612.5f) < 0.2f && wide > 150.0f);
    gp::SkyDomeMesh color;
    GP_REQUIRE(gp::load_sky_dome(vfs.read("SKYDOME_COLORLAYER.MRM"), color, gp::kSkyColorLayerDrop));
    float low = 1e9f;
    for (const auto& v : color.vertices) low = std::min(low, v.position.y);
    GP_CHECK(std::abs(low - (-2023.3f * 10.0f / 4500.0f - 5.0f)) < 0.05f);
}

GP_TEST(barrier_cycle_fades_holds_and_waits) {
    gp::BarrierCycle cycle;
    double time = 0;
    auto step = [&](float ms) {
        time += ms;
        return cycle.update(ms, time);
    };
    bool shown = false;
    for (int i = 0; i < 600 && !shown; ++i) shown = step(16.0f);
    GP_CHECK(shown && time >= 7999.0 && time <= 8020.0);
    int frames = 0;
    while (!cycle.holding() && frames < 1000) {
        step(16.0f);
        ++frames;
    }
    GP_CHECK(frames >= 119 && frames <= 122 && cycle.alpha() == gp::kBarrierMaxAlpha);
    const double hold_start = time;
    while (cycle.holding()) step(16.0f);
    GP_CHECK(time - hold_start >= 25000.0 && time - hold_start < 25100.0);
    frames = 0;
    while (step(16.0f)) ++frames;
    GP_CHECK(frames >= 118 && frames <= 122);
    const double hidden_at = time;
    while (!step(1000.0f)) {
    }
    GP_CHECK(time - hidden_at >= 1.2e6 && time - hidden_at <= 1.5e6 + 1000.0);
}

GP_TEST(integration_gothic1_barrier_mesh) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::BarrierMesh mesh;
    GP_REQUIRE(gp::load_barrier_mesh(vfs.read("MAGICFRONTIER_OUT.MSH"), mesh));
    GP_CHECK(mesh.positions.size() == 1680 && mesh.uvs.size() == 1680 && mesh.alphas.size() == 1680);
    float top = -1e9f;
    for (const gp::Vec3& p : mesh.positions) top = std::max(top, p.y);
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const float y = mesh.positions[i].y;
        if (y <= 0) GP_CHECK(mesh.alphas[i] == 0);
        if (y >= 8000 && y <= top * 0.925f) GP_CHECK(mesh.alphas[i] == 255);
        if (y >= top - 1) GP_CHECK(mesh.alphas[i] <= 1);
    }
    std::vector<gp::BarrierVertex> layer;
    gp::barrier_layer_vertices(mesh, 1, 2000.0, layer);
    GP_REQUIRE(layer.size() == mesh.positions.size());
    const gp::Vec3& p = mesh.positions[7];
    const float expected = mesh.uvs[7].y + std::sin(p.y * 0.147f + 0.63f + 2.0f) * 0.1575f + 1.5f;
    GP_CHECK(std::abs(layer[7].uv.y - expected) < 1e-3f);
    for (const gp::BarrierVertex& v : layer) GP_CHECK(v.alpha >= 0 && v.alpha <= 1.0f);

    GP_CHECK(mesh.vertices.size() == 301 && mesh.neighbours.size() == 301);
    GP_CHECK(mesh.sectors[0].size() == 4 && mesh.sectors[1].size() == 5 && mesh.sectors[2].size() == 3 &&
             mesh.sectors[3].size() == 4);
    gp::BarrierThunder thunder;
    double time = 0;
    int spawned = 0;
    int peak = 0;
    std::vector<bool> was(gp::kBarrierBoltSlots, false);
    for (int frame = 0; frame < 1600; ++frame) {
        time += 16.0;
        thunder.update(mesh, 16.0f, time, frame < 1500);
        int active = 0;
        for (size_t i = 0; i < thunder.bolts().size(); ++i) {
            const gp::BarrierBolt& bolt = thunder.bolts()[i];
            if (bolt.active && !was[i] && bolt.parent < 0) {
                ++spawned;
                GP_CHECK(bolt.points.size() == size_t(gp::kBarrierBoltSegments) && bolt.points.front().y > 30000.0f);
                GP_CHECK(bolt.points.back().y < bolt.points.front().y);
            }
            was[i] = bolt.active;
            active += bolt.active;
        }
        peak = std::max(peak, active);
    }
    int still = 0;
    for (const gp::BarrierBolt& bolt : thunder.bolts()) still += bolt.active;
    GP_CHECK(spawned >= 10 && peak <= gp::kBarrierBoltSlots && still == 0);
}

GP_TEST(underwater_fog_and_fov_wobble) {
    const gp::UnderwaterFog g1 = gp::underwater_fog(true);
    const gp::UnderwaterFog g2 = gp::underwater_fog(false);
    GP_CHECK(g1.color.y == 80 && g1.color.z == 120 && g1.end == 2500 && g1.sky_end == 10000);
    GP_CHECK(g2.color.y == 50 && g2.color.z == 50 && g2.end == 3500 && g2.sky_end == 1000);
    const gp::Vec2 start = gp::underwater_fov(gp::Vec2{90, 60}, 0);
    GP_CHECK(std::abs(start.x - (90 + std::sin(3.14159265f * 2.05f) * 53.0f)) < 1e-3f);
    GP_CHECK(std::abs(start.y - (60 + std::sin(4.71238898f * 2.05f) * 39.75f)) < 1e-3f);
    const gp::Vec2 settled = gp::underwater_fov(gp::Vec2{90, 60}, 2000);
    GP_CHECK(std::abs(settled.x - (90 + std::sin((2.0f + 3.14159265f) * 1.05f) * 5.0f)) < 1e-3f);
    gp::UnderwaterSpecks specks;
    specks.update(0.016f, gp::Vec3{100, 200, 300}, 500, gp::Vec3{500, 500, 500}, gp::Vec2{5, 5}, 100);
    GP_REQUIRE(specks.specks().size() == 500);
    for (const auto& s : specks.specks()) {
        GP_CHECK(std::abs(s.position.x - 100) <= 250 && std::abs(s.position.y - 200) <= 250 && s.size.x <= 7.5f);
    }
}

GP_TEST(dome_uv_fit_recovers_planar_mapping) {
    std::vector<gp::SkyDomeVertex> vertices;
    for (int i = 0; i < 40; ++i) {
        const float x = float((i * 37) % 300) - 150.0f;
        const float z = float((i * 91) % 280) - 140.0f;
        vertices.push_back(gp::SkyDomeVertex{gp::Vec3{x, 5.0f - 0.001f * (x * x + z * z), z},
                                             gp::Vec2{0.02f * x - 0.03f * z + 1.0f, -0.015f * x + 0.01f * z - 2.0f}, 0});
    }
    const auto map = gp::fit_dome_uv(vertices);
    GP_CHECK(std::abs(map[0] - 0.02f) < 1e-4f && std::abs(map[1] + 0.03f) < 1e-4f && std::abs(map[2] - 1.0f) < 1e-3f);
    GP_CHECK(std::abs(map[3] + 0.015f) < 1e-4f && std::abs(map[4] - 0.01f) < 1e-4f && std::abs(map[5] + 2.0f) < 1e-3f);
}
