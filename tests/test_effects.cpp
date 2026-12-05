#include "test.h"

#include "gp/actor.h"
#include "gp/effects.h"
#include "gp/population.h"
#include "gp/sky_pfx.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>

GP_TEST(texture_variants) {
    GP_CHECK(gp::vary_texture("hum_body_naked_v0_c0.tga", 3, 1) == "HUM_BODY_NAKED_V3_C1.TGA");
    GP_CHECK(gp::vary_texture("HUM_HEAD_V0_C0.TGA", 0, 2) == "HUM_HEAD_V0_C2.TGA");
    GP_CHECK(gp::vary_texture("HUM_TEETH_V0.TGA", -1, -1) == "HUM_TEETH_V0.TGA");
}

GP_TEST(flame_extent_uses_visible_part) {
    gp::ParticleDef def;
    def.name = "FIRE_TEST";
    def.life = 1.0f;
    def.velocity = 100;
    def.direction_mode = "DIR";
    def.elevation = 90;
    def.size_start = gp::Vec2{10, 10};
    def.alpha_start = 255;
    def.alpha_end = 0;
    GP_CHECK(gp::is_flame_particle(def));
    gp::FlameExtent fading = gp::flame_extent(def);
    GP_CHECK(std::abs(fading.height - 80.0f) < 0.5f);
    GP_CHECK(std::abs(fading.width - 10.0f) < 0.5f);
    def.alpha_end = 255;
    gp::FlameExtent steady = gp::flame_extent(def);
    GP_CHECK(std::abs(steady.height - 105.0f) < 0.5f);
    def.elevation_variance = 30;
    GP_CHECK(gp::flame_extent(def).width > 60.0f);
    def.size_start = gp::Vec2{2, 2};
    GP_CHECK(!gp::is_flame_particle(def));
    def.size_start = gp::Vec2{40, 40};
    def.blend = gp::SpriteBlend::Blend;
    GP_CHECK(!gp::is_flame_particle(def));
}

GP_TEST(particle_simulator_emits_and_moves) {
    gp::EffectScene scene;
    gp::ParticleDef def;
    def.pps = 100;
    def.life = 1.0f;
    def.velocity = 100;
    def.direction_mode = "DIR";
    def.direction = gp::ParticleDirection::Dir;
    def.elevation = 90;
    def.box_min = gp::Vec3{0, 1, 0};
    def.looping = true;
    scene.definitions.push_back(def);
    scene.sprite_textures.push_back(gp::SpriteTexture{{0}});
    scene.emitters.push_back(gp::Emitter{0, gp::Transform{}});

    gp::ParticleSimulator simulator(scene);
    gp::ParticleFrame frame;
    frame.dt = 1.0f / 60.0f;
    frame.camera = gp::Vec3{0, 0, 100};
    frame.radius = 1000.0f;
    for (int step = 0; step < 30; ++step) simulator.update(frame);
    GP_CHECK(simulator.active_emitters().size() == 1);
    const size_t count = simulator.particle_count();
    GP_CHECK(count >= 45 && count <= 52);
    for (const auto& particle : simulator.particles(0)) {
        GP_REQUIRE(particle.position.y >= 0.0f);
        GP_REQUIRE(particle.age < def.life);
    }

    frame.camera = gp::Vec3{0, 0, 5000};
    simulator.update(frame);
    GP_CHECK(simulator.active_emitters().empty());
    GP_CHECK(simulator.particles(0).empty());
}

GP_TEST(integration_gothic2_effects) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "PARTICLEFX.DAT"));
    GP_REQUIRE(file != nullptr);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::EffectScene scene;
    gp::build_effects(world, vfs, &script, scene);
    GP_CHECK(scene.stats.emitters > 600);
    GP_CHECK(scene.stats.missing_effects == 0);
    GP_CHECK(scene.stats.decals > 1000);
    GP_CHECK(scene.stats.missing_textures <= 2);
    GP_REQUIRE(scene.sky_pfx >= 0);
    const gp::ParticleDef& sky = scene.definitions[static_cast<size_t>(scene.sky_pfx)];
    GP_CHECK(sky.name == "ZSKYNIGHT1" && sky.velocity == 250.0f && sky.life == 2.0f && !sky.looping);
    GP_CHECK(std::abs(scene.sky_pfx_head.x - 0.09f) < 0.03f && std::abs(scene.sky_pfx_head.y - 0.19f) < 0.03f);
    size_t grave = 0;
    for (const gp::Vob& vob : world.vobs) {
        if (vob.name == "EVT_TROLL_GRAVE_PFXCONTROLER_01") grave += vob.visual == "LIGHTCONE.PFX";
        if (vob.name == "EVT_ADDON_TROLLPORTAL_PFX_CONTROLLER_EDGES_01") GP_CHECK(vob.visual.empty());
    }
    GP_CHECK(grave == 1);
    for (const auto& def : scene.definitions) {
        GP_REQUIRE(def.texture < scene.sprite_textures.size());
        GP_REQUIRE(!scene.sprite_textures[def.texture].frames.empty());
    }
    GP_CHECK(scene.stats.fire_trees == 43 && scene.stats.missing_fire_trees == 0);
    GP_REQUIRE(scene.groups.size() == 1 && scene.groups[0] == "FIREPLACE");
    GP_CHECK(scene.lights.size() == 43);
    size_t lamp_decals = 0;
    for (const auto& decal : scene.decals) lamp_decals += decal.group == 0;
    GP_CHECK(lamp_decals == 43);

    auto gothic = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(gothic != nullptr);
    gp::DaedalusScript game_script;
    GP_REQUIRE(game_script.load(gothic->bytes()));
    gp::Population population;
    GP_REQUIRE(gp::populate_world(game_script, "NEWWORLD.ZEN", population));
    scene.mob_routines = population.mob_routines;
    GP_CHECK(scene.group_states(12 * 60)[0] == 0);
    GP_CHECK(scene.group_states(21 * 60)[0] == 1);
    GP_CHECK(scene.group_states(3 * 60)[0] == 1);
    GP_CHECK(scene.group_states(6 * 60)[0] == 0);
    std::vector<uint8_t> off(1, 0);
    gp::ParticleSimulator simulator(scene);
    gp::ParticleFrame frame;
    frame.dt = 0.5f;
    frame.camera = gp::Vec3{8279, 400, -4622};
    frame.radius = 100000.0f;
    frame.groups = &off;
    simulator.update(frame);
    for (uint32_t emitter : simulator.active_emitters()) GP_CHECK(simulator.emitter(emitter).group < 0);
}

GP_TEST(integration_gothic1_fire_trees) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world));
    gp::EffectScene scene;
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "PARTICLEFX.DAT"));
    gp::DaedalusScript script;
    const bool loaded = file && script.load(file->bytes());
    gp::build_effects(world, vfs, loaded ? &script : nullptr, scene);
    GP_CHECK(scene.stats.fire_trees == 193 && scene.stats.missing_fire_trees == 0);
    GP_CHECK(scene.lights.size() == 193);
    size_t fire_emitters = 0;
    for (const auto& emitter : scene.emitters) fire_emitters += emitter.group >= 0;
    GP_CHECK(fire_emitters > 300);
}

GP_TEST(mob_routine_state_wraps_day) {
    std::vector<gp::MobRoutine> routines{{0, "FIREPLACE", 1}, {20 * 60, "FIREPLACE", 1}, {5 * 60, "FIREPLACE", 0}};
    GP_CHECK(gp::mob_routine_state(routines, "FIREPLACE", 4 * 60) == 1);
    GP_CHECK(gp::mob_routine_state(routines, "FIREPLACE", 5 * 60) == 0);
    GP_CHECK(gp::mob_routine_state(routines, "FIREPLACE", 19 * 60 + 59) == 0);
    GP_CHECK(gp::mob_routine_state(routines, "FIREPLACE", 23 * 60) == 1);
    GP_CHECK(gp::mob_routine_state(routines, "BENCH", 12 * 60) == -1);
    std::vector<gp::MobRoutine> late{{22 * 60, "PC", 1}, {5 * 60, "PC", 0}};
    GP_CHECK(gp::mob_routine_state(late, "PC", 60) == 1);
}

GP_TEST(shooting_stars_follow_night_and_rain) {
    gp::ShootingStars stars;
    const gp::Vec3 forward{0, 0, 1};
    const gp::Vec3 right{1, 0, 0};
    GP_CHECK(!stars.update(0.016f, 0.0f, 0, forward, right));
    GP_CHECK(!stars.update(0.016f, 0.4f, 0.5f, forward, right));
    GP_REQUIRE(stars.update(0.016f, 0.4f, 0, forward, right));
    int spawned = 0;
    bool was_alive = true;
    for (int frame = 0; frame < 6000; ++frame) {
        const gp::ShootingStar& star = stars.star();
        if (stars.alive() && !was_alive) ++spawned;
        if (stars.alive()) {
            const gp::Vec3& p = star.position;
            const float distance = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
            if (star.age == 0) {
                GP_CHECK(std::abs(distance - gp::kShootingStarDistance) < 0.5f && p.y > 0 && p.z > 0);
                GP_CHECK(p.x / p.z >= -1.001f && p.x / p.z <= 1.0f / 3.0f + 0.001f);
                GP_CHECK(star.life >= 1.65f - 1e-4f && star.life <= 2.35f + 1e-4f);
                GP_CHECK(star.velocity.y <= 0);
            }
        }
        was_alive = stars.alive();
        stars.update(0.01f, 0.4f, 0, forward, right);
    }
    GP_CHECK(spawned >= 11 && spawned <= 25);
}

GP_TEST(flame_near_picks_closest_additive_effect) {
    gp::EffectScene scene;
    gp::ParticleDef fire;
    fire.blend = gp::SpriteBlend::Add;
    gp::ParticleDef smoke;
    smoke.blend = gp::SpriteBlend::Blend;
    scene.definitions = {fire, smoke};
    gp::Emitter near_smoke;
    near_smoke.definition = 1;
    near_smoke.transform.position = gp::Vec3{0, 10, 0};
    gp::Emitter flame;
    flame.definition = 0;
    flame.transform.position = gp::Vec3{0, 60, 0};
    scene.emitters = {near_smoke, flame};
    gp::Vec3 found;
    GP_REQUIRE(gp::flame_near(scene, gp::Vec3{0, 0, 0}, 150.0f, found));
    GP_CHECK(found.y == 60.0f);
    gp::Decal glow;
    glow.blend = gp::SpriteBlend::Add;
    glow.transform.position = gp::Vec3{20, 0, 0};
    scene.decals = {glow};
    GP_REQUIRE(gp::flame_near(scene, gp::Vec3{0, 0, 0}, 150.0f, found));
    GP_CHECK(found.x == 20.0f);
    GP_CHECK(!gp::flame_near(scene, gp::Vec3{1000, 0, 0}, 150.0f, found));
}
