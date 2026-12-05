#include "test.h"

#include "gp/geometry.h"
#include "gp/graphics.h"
#include "gp/lens_flare.h"
#include "gp/sky_pfx.h"

#include <algorithm>
#include <cmath>

namespace {

float unpack(uint32_t bits) {
    const int32_t v = static_cast<int32_t>(bits << 22) >> 22;
    return std::max(float(v) / 511.0f, -1.0f);
}

}

GP_TEST(graphics_classic_turns_everything_off) {
    gp::GraphicsSettings settings;
    settings.view_distance = 9.0f;
    const gp::GraphicsSettings enhanced = gp::effective_graphics(settings);
    GP_CHECK(enhanced.enhanced && enhanced.view_distance == 4.0f && enhanced.msaa && enhanced.smooth_lighting);
    settings.enhanced = false;
    const gp::GraphicsSettings classic = gp::effective_graphics(settings);
    GP_CHECK(!classic.msaa && !classic.smooth_lighting && !classic.anisotropic && !classic.smooth_light_animation);
    GP_CHECK(classic.view_distance == 1.0f);
    GP_CHECK(!classic.foliage_translucency && enhanced.foliage_translucency);
    GP_CHECK(!classic.enhanced_sky && enhanced.enhanced_sky);
    GP_CHECK(!classic.cloud_lighting && enhanced.cloud_lighting);
    GP_CHECK(!classic.wet_surfaces && !classic.lightning && enhanced.wet_surfaces && enhanced.lightning);
    GP_CHECK(!classic.detail_texture && !classic.triplanar && enhanced.detail_texture && enhanced.triplanar);
    GP_CHECK(!classic.normal_maps && enhanced.normal_maps);
    GP_CHECK(!classic.sun_model && enhanced.sun_model);
    GP_CHECK(!classic.occlusion_culling && enhanced.occlusion_culling);
    GP_CHECK(!classic.upscale && enhanced.upscale && enhanced.render_scale >= 0.5f && enhanced.render_scale <= 1.0f);
    settings.enhanced = true;
    settings.render_scale = 0.2f;
    GP_CHECK(gp::effective_graphics(settings).render_scale == 0.5f);
    gp::GraphicsSettings defaults;
    settings.view_distance = 0.5f;
    settings.enhanced = true;
    GP_CHECK(defaults.view_distance == 1.5f && gp::effective_graphics(settings).view_distance == 1.0f);
}

GP_TEST(packed_normals_round_trip) {
    const gp::Vec3 n{0.6f, -0.8f, 0.0f};
    const uint32_t packed = gp::pack_normal(n);
    GP_CHECK(std::abs(unpack(packed) - 0.6f) < 0.003f);
    GP_CHECK(std::abs(unpack(packed >> 10) + 0.8f) < 0.003f);
    GP_CHECK(std::abs(unpack(packed >> 20)) < 0.003f);
}

GP_TEST(sun_flare_rings_added_once) {
    gp::LensFlareFxDef halo;
    halo.name = "ZSUN_FLARE";
    for (float pos : {0.01f, 0.02f}) {
        gp::LensFlareDef flare;
        flare.texture = "SUN_02.TGA";
        flare.type = gp::LensFlareType::Flare;
        flare.size = 100;
        flare.pos_scale = pos;
        halo.flares.push_back(flare);
    }
    GP_CHECK(!gp::has_flare_rings(halo));
    const gp::LensFlareFxDef rings = gp::sun_flare_with_rings(halo);
    GP_REQUIRE(rings.flares.size() == 9);
    GP_CHECK(gp::has_flare_rings(rings));
    GP_CHECK(rings.flares[2].texture == gp::kLensFlareDiscTexture && rings.flares[2].pos_scale == 0.3f);
    GP_CHECK(std::abs(rings.flares[8].size - 125.0f) < 0.01f && rings.flares[8].texture == "SUN_04.TGA");
    GP_CHECK(gp::sun_flare_with_rings(rings).flares.size() == 9);

    const gp::Image disc = gp::lens_flare_disc(64);
    GP_REQUIRE(disc.rgba.size() == 64 * 64 * 4);
    auto at = [&](int x, int y) { return disc.rgba[(size_t(y) * 64 + x) * 4]; };
    GP_CHECK(at(0, 0) == 0 && at(32, 32) > 90 && at(32, 32) < 130 && at(32, 2) > 200);
}

GP_TEST(shooting_star_trail_texture_and_head) {
    const gp::Image trail = gp::shooting_star_trail_texture(32, 128);
    auto at = [&](uint32_t x, uint32_t y) { return trail.rgba[(size_t(y) * 32 + x) * 4]; };
    GP_CHECK(at(16, 0) < at(16, 6) && at(16, 6) > 200 && at(16, 64) < at(16, 6) && at(16, 127) < 5 && at(0, 6) < 20);

    gp::ShootingStar star;
    star.velocity = gp::Vec3{0, -300, 400};
    star.age = 0.2f;
    GP_CHECK(std::abs(gp::shooting_star_trail_length(star) - 100.0f) < 0.01f);
    star.age = 3.0f;
    GP_CHECK(std::abs(gp::shooting_star_trail_length(star) - 500.0f * gp::kShootingStarTrailSeconds) < 0.01f);

    gp::Image spark;
    spark.width = 8;
    spark.height = 8;
    spark.rgba.assign(8 * 8 * 4, 0);
    for (uint32_t x : {1u, 2u}) {
        uint8_t* px = &spark.rgba[(size_t(2) * 8 + x) * 4];
        px[0] = px[1] = px[2] = px[3] = 255;
    }
    const gp::Vec2 head = gp::brightest_point(spark);
    GP_CHECK(std::abs(head.x - 0.25f) < 0.001f && std::abs(head.y - 2.5f / 8.0f) < 0.001f);
}

GP_TEST(atmosphere_glow_follows_sun_moon_and_rain) {
    gp::SkyState sky;
    sky.sun_alpha = 1.0f;
    sky.sun_direction = gp::Vec3{0.9f, 0.05f, 0.35f};
    sky.moon_alpha = 0.0f;
    sky.moon_direction = gp::Vec3{-0.9f, -0.05f, -0.35f};
    const gp::AtmosphereGlow low = gp::atmosphere_glow(sky, 0.0f);
    GP_CHECK(low.sun.x > 0.0f && low.sun.x > low.sun.y && low.sun.y > low.sun.z);
    GP_CHECK(low.moon.x == 0.0f);
    sky.sun_direction = gp::Vec3{0.2f, 0.9f, 0.35f};
    const gp::AtmosphereGlow high = gp::atmosphere_glow(sky, 0.0f);
    GP_CHECK(high.sun.x > low.sun.x && high.sun.z / high.sun.x > 0.7f);
    GP_CHECK(gp::atmosphere_glow(sky, 1.0f).sun.x == 0.0f);
    sky.sun_alpha = 0.0f;
    sky.moon_alpha = 1.0f;
    sky.moon_direction = gp::Vec3{0.0f, 0.8f, 0.6f};
    const gp::AtmosphereGlow night = gp::atmosphere_glow(sky, 0.0f);
    GP_CHECK(night.sun.x == 0.0f && night.moon.z > night.moon.x && night.moon.z > 0.1f);
}

GP_TEST(water_ripple_texture_tiles_and_keeps_the_ripple_tilt) {
    const uint32_t size = 128;
    const gp::Image ripple = gp::water_ripple_texture(size);
    GP_REQUIRE(ripple.rgba.size() == size_t(size) * size * 4);
    auto at = [&](uint32_t x, uint32_t y, uint32_t c) { return int(ripple.rgba[(size_t(y) * size + x) * 4 + c]); };
    long sum[3] = {0, 0, 0};
    for (uint32_t y = 0; y < size; ++y) {
        for (uint32_t x = 0; x < size; ++x) {
            for (uint32_t c = 0; c < 3; ++c) sum[c] += at(x, y, c);
        }
    }
    const long n = long(size) * size;
    GP_CHECK(std::abs(int(sum[0] / n) - 128) < 4);
    GP_CHECK(std::abs(int(sum[1] / n) - 128) < 4);
    GP_CHECK(sum[2] / n > 236 && sum[2] / n < 250);
    GP_CHECK(std::abs(at(0, 40, 0) - at(size - 1, 40, 0)) < 60 && std::abs(at(40, 0, 1) - at(40, size - 1, 1)) < 60);
}

GP_TEST(water_normal_texture_tiles_and_points_up) {
    const gp::Image waves = gp::water_normal_texture(64);
    GP_REQUIRE(waves.rgba.size() == 64 * 64 * 4);
    auto at = [&](uint32_t x, uint32_t y, uint32_t c) { return int(waves.rgba[(size_t(y) * 64 + x) * 4 + c]); };
    int min_up = 255;
    long sum_x = 0;
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            min_up = std::min(min_up, at(x, y, 2));
            sum_x += at(x, y, 0);
        }
    }
    GP_CHECK(min_up > 150);
    GP_CHECK(std::abs(int(sum_x / (64 * 64)) - 128) < 6);
    GP_CHECK(std::abs(at(0, 10, 0) - at(63, 10, 0)) < 40 && std::abs(at(10, 0, 1) - at(10, 63, 1)) < 40);
}

GP_TEST(milky_way_is_a_band) {
    const gp::Image image = gp::milky_way_texture(256, 128);
    GP_REQUIRE(image.width == 256 && image.height == 128 && image.rgba.size() == 256u * 128u * 4u);
    auto row_mean = [&](uint32_t y) {
        double sum = 0;
        for (uint32_t x = 0; x < image.width; ++x) sum += image.rgba[(size_t(y) * image.width + x) * 4 + 1];
        return sum / image.width;
    };
    GP_CHECK(row_mean(64) > 4.0 * row_mean(8) && row_mean(64) > 4.0 * row_mean(120));
    GP_CHECK(row_mean(64) > 20.0);
}

GP_TEST(star_dust_has_stars_and_clouds) {
    const gp::Image image = gp::star_dust_texture(128);
    GP_REQUIRE(image.width == 128 && image.rgba.size() == 128u * 128u * 4u);
    size_t stars = 0;
    size_t cloudy = 0;
    for (size_t i = 0; i < size_t(128) * 128; ++i) {
        if (image.rgba[i * 4] > 0) ++stars;
        if (image.rgba[i * 4 + 3] > 128) ++cloudy;
    }
    GP_CHECK(stars > 200 && stars < 2000);
    GP_CHECK(cloudy > 1000 && cloudy < 15000);
}

GP_TEST(relief_map_raises_bright_detail) {
    gp::Image albedo;
    albedo.width = 64;
    albedo.height = 64;
    albedo.rgba.assign(64u * 64u * 4u, 40);
    for (uint32_t y = 24; y < 40; ++y) {
        for (uint32_t x = 24; x < 40; ++x) {
            for (int c = 0; c < 3; ++c) albedo.rgba[(size_t(y) * 64 + x) * 4 + c] = 220;
        }
    }
    const gp::Image relief = gp::relief_map(albedo);
    GP_REQUIRE(relief.width == 32 && relief.height == 32 && relief.rgba.size() == 32u * 32u * 4u);
    auto at = [&](uint32_t x, uint32_t y, int c) { return int(relief.rgba[(size_t(y) * 32 + x) * 4 + c]); };
    GP_CHECK(at(16, 16, 2) > at(2, 2, 2) + 20);
    GP_CHECK(at(12, 16, 0) < 118);
    GP_CHECK(at(19, 16, 0) > 138);
    GP_CHECK(std::abs(at(2, 2, 0) - 128) < 4 && std::abs(at(2, 2, 1) - 128) < 4);
}

GP_TEST(relief_map_is_flat_for_uniform_and_tiles_without_seams) {
    gp::Image albedo;
    albedo.width = 64;
    albedo.height = 32;
    albedo.rgba.assign(64u * 32u * 4u, 150);
    const gp::Image flat = gp::relief_map(albedo);
    GP_REQUIRE(flat.width == 32 && flat.height == 16);
    for (size_t i = 0; i < flat.rgba.size(); i += 4) {
        GP_CHECK(flat.rgba[i] == 128 && flat.rgba[i + 1] == 128 && flat.rgba[i + 2] == 128);
    }
    for (uint32_t y = 0; y < 32; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            const uint8_t v = static_cast<uint8_t>(150 + 60 * std::sin(float(x) * 6.2831853f / 16.0f));
            for (int c = 0; c < 3; ++c) albedo.rgba[(size_t(y) * 64 + x) * 4 + c] = v;
        }
    }
    const gp::Image wave = gp::relief_map(albedo);
    auto red = [&](uint32_t x) { return int(wave.rgba[(size_t(5) * 32 + x) * 4]); };
    GP_CHECK(std::abs(red(0) - red(8)) <= 1 && std::abs(red(31) - red(7)) <= 1);
}
