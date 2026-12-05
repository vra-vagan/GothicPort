#include "test.h"

#include "gp/actor.h"
#include "gp/animation.h"
#include "gp/collision.h"
#include "gp/daedalus.h"
#include "gp/hero.h"
#include "gp/hero_world.h"
#include "gp/light.h"
#include "gp/mapped_file.h"
#include "gp/model_script.h"
#include "gp/npc_ai.h"
#include "gp/population.h"
#include "gp/scene.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

namespace {

void put_bytes(std::vector<std::byte>& out, uint32_t value, int count) {
    for (int i = 0; i < count; ++i) out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFF));
}

void put_text(std::vector<std::byte>& out, const std::string& text) {
    for (char c : text) out.push_back(static_cast<std::byte>(c));
    out.push_back(static_cast<std::byte>('\n'));
}

void put_float(std::vector<std::byte>& out, float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    put_bytes(out, bits, 4);
}

gp::Animation single_pose(const gp::Quaternion& rotation) {
    gp::Animation animation;
    animation.frame_count = 1;
    animation.node_indices = {0};
    animation.samples = {gp::AnimationSample{rotation, {0, 0, 0}}};
    return animation;
}

struct Market {
    gp::Vfs vfs;
    gp::World world;
    gp::Population population;
    std::shared_ptr<gp::DaedalusScript> script = std::make_shared<gp::DaedalusScript>();
    std::unique_ptr<gp::DaedalusVm> vm;
    gp::ActorScene scene;
    std::unique_ptr<gp::NpcSimulation> simulation;
    std::unique_ptr<gp::HeroController> hero;
    std::shared_ptr<const gp::StaticHeroWorld> surface;
    std::unique_ptr<gp::ActorHeroWorld> ground;
    size_t hero_actor = 0;
};

bool open_market(const char* dir, Market& market) {
    if (market.vfs.mount_game(dir) == 0) return false;
    if (!gp::load_world(market.vfs.read("NEWWORLD.ZEN"), market.world)) return false;
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    if (!file || !market.script->load(file->bytes())) return false;
    market.vm = std::make_unique<gp::DaedalusVm>(*market.script);
    if (!gp::populate_world(*market.vm, "NEWWORLD.ZEN", market.population)) return false;
    if (market.population.hero == gp::kNoHero) return false;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(market.population, market.world, market.vfs, 10 * 60, market.scene, nullptr, &actor_npcs);
    const gp::GuildMovement movement = market.population.movement_of(market.population.npcs[market.population.hero]);
    const auto items = gp::item_vobs(market.population, market.world);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(market.world, market.vfs, items));
    auto light = std::make_shared<const gp::StaticLight>(market.world.mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    market.surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);
    market.simulation = std::make_unique<gp::NpcSimulation>(market.script, std::move(market.vm),
                                                            std::move(market.population), std::move(actor_npcs),
                                                            market.world, market.vfs, market.scene, 10 * 60.0f, light);
    market.simulation->set_collision(objects);
    market.hero_actor = market.simulation->hero_actor();
    if (market.hero_actor >= market.scene.actors.size()) return false;
    gp::Actor& body = market.scene.actors[market.hero_actor];
    market.hero = std::make_unique<gp::HeroController>(market.scene.assets[body.asset], market.vfs, movement, body.scale);
    market.ground = std::make_unique<gp::ActorHeroWorld>(
        market.surface, std::shared_ptr<const gp::ActorScene>(&market.scene, [](const gp::ActorScene*) {}),
        market.hero_actor, market.hero->radius());
    market.simulation->set_hero(market.hero.get(), market.hero_actor);
    market.simulation->set_focus(gp::Vec3{9977, 420, 3035}, 3000.0f, 3500.0f);
    return true;
}

void place_hero(Market& market, const gp::Vec3& at, float yaw) {
    gp::Actor& body = market.scene.actors[market.hero_actor];
    body.transform.position = at;
    market.hero->place(body, *market.ground, yaw);
}

struct Watch {
    bool observing = false;
    bool looked = false;
    bool pointed = false;
    bool ended = false;
    bool saw = false;
};

Watch walk(Market& market, size_t guard, gp::Vec2 move, bool sneak, bool run, float seconds, float leg = 3.0f) {
    Watch watch;
    gp::HeroInput input;
    input.sneak = sneak;
    input.run = run;
    const float dt = 1.0f / 30.0f;
    watch.observing = market.simulation->agent_state(guard) == "ZS_OBSERVEPLAYER";
    for (float t = 0; t < seconds; t += dt) {
        const float sign = std::fmod(t, 2.0f * leg) < leg ? 1.0f : -1.0f;
        input.move = gp::Vec2{move.x * sign, move.y * sign};
        market.hero->update(market.scene.actors[market.hero_actor], input, *market.ground, dt);
        market.simulation->update(dt, 14.4f);
        const bool now = market.simulation->agent_state(guard) == "ZS_OBSERVEPLAYER";
        if (watch.observing && !now) watch.ended = true;
        watch.observing = watch.observing || now;
        watch.looked = watch.looked || market.simulation->agent_look_target(guard) == market.hero_actor;
        watch.pointed = watch.pointed || market.simulation->agent_pointing(guard);
        watch.saw = watch.saw || market.simulation->sees(guard, uint32_t(market.hero_actor));
    }
    return watch;
}

}

GP_TEST(model_script_combined_animations) {
    std::vector<std::byte> data;
    std::vector<std::byte> body;
    put_text(body, "t_Look");
    put_bytes(body, 9, 4);
    put_text(body, "t_Look");
    put_float(body, 0.3f);
    put_float(body, 0.3f);
    put_text(body, "M.");
    put_text(body, "c_Look_");
    put_bytes(body, 9, 4);
    put_bytes(data, 0xF570, 2);
    put_bytes(data, uint32_t(body.size()), 4);
    data.insert(data.end(), body.begin(), body.end());
    gp::ModelScript script;
    GP_REQUIRE(gp::parse_model_script(data, script));
    const gp::ScriptAnimation* look = script.find("T_LOOK");
    GP_REQUIRE(look != nullptr);
    GP_CHECK(look->layer == 9 && look->combine_base == "C_LOOK_" && look->combine_count == 9);
    GP_CHECK(std::fabs(look->blend_in - 0.3f) < 1e-6f && std::fabs(look->blend_out - 0.3f) < 1e-6f);

    const std::string text = "aniComb (\"T_POINT\" 11 \"T_POINT\" 0.3 0.3 M. \"C_POINT_\" 9)\n";
    gp::ModelScript parsed;
    gp::parse_model_script_text(std::as_bytes(std::span(text.data(), text.size())), parsed);
    const gp::ScriptAnimation* point = parsed.find("T_POINT");
    GP_REQUIRE(point != nullptr);
    GP_CHECK(point->layer == 11 && point->combine_base == "C_POINT_" && point->combine_count == 9);
}

GP_TEST(combine_layer_moves_and_fades_like_the_original) {
    gp::ActorAsset asset;
    for (int i = 0; i < 9; ++i) asset.animations.push_back(single_pose({}));
    gp::ActorCombine combine;
    for (int i = 0; i < 9; ++i) combine.poses[size_t(i)] = i;
    combine.blend_in = 0.3f;
    combine.blend_out = 0.3f;
    gp::aim_combine(combine, 1.5f, 0.5f);
    GP_CHECK(combine.target_x == 1.0f);
    for (int i = 0; i < 6; ++i) gp::advance_combine(combine, 0.05f);
    GP_CHECK(std::fabs(combine.x - 1.0f) < 1e-5f && combine.running);
    GP_CHECK(std::fabs(combine.weight - 1.0f) < 1e-5f);
    gp::CombinePose pose = gp::combine_pose(asset, combine);
    GP_CHECK(pose.corners[0] == &asset.animations[4] && pose.corners[1] == &asset.animations[5]);
    GP_CHECK(pose.corners[2] == &asset.animations[7] && pose.corners[3] == &asset.animations[8]);
    GP_CHECK(std::fabs(pose.u - 1.0f) < 1e-5f && std::fabs(pose.v) < 1e-5f);

    combine.x = 0.25f;
    combine.y = 0.75f;
    pose = gp::combine_pose(asset, combine);
    GP_CHECK(pose.corners[0] == &asset.animations[3] && pose.corners[3] == &asset.animations[7]);
    GP_CHECK(std::fabs(pose.u - 0.5f) < 1e-5f && std::fabs(pose.v - 0.5f) < 1e-5f);
    combine.x = 1.0f;
    combine.y = 0.5f;

    gp::aim_combine(combine, 0.5f, 0.5f);
    for (int i = 0; i < 5; ++i) gp::advance_combine(combine, 0.05f);
    GP_CHECK(combine.x == 0.5f && !combine.running);
    for (int i = 0; i < 6; ++i) gp::advance_combine(combine, 0.05f);
    GP_CHECK(combine.weight == 0.0f);

    gp::aim_combine(combine, 0.0f, 0.5f);
    for (int i = 0; i < 4; ++i) gp::advance_combine(combine, 0.05f);
    gp::stop_combine(combine);
    for (int i = 0; i < 10; ++i) gp::advance_combine(combine, 0.05f, false);
    GP_CHECK(combine.weight == 0.0f && !combine.running);
}

GP_TEST(combine_pose_blends_over_the_base_pose) {
    gp::ModelHierarchy hierarchy;
    hierarchy.nodes.resize(1);
    const float half = 0.70710678f;
    const gp::Quaternion tilted{0.5f, 0, 0, 0.8660254f};
    const gp::Quaternion turned{0, half, 0, half};
    const gp::Animation base = single_pose(tilted);
    const gp::Animation side = single_pose(turned);
    const gp::PoseTrack track{&base, 0, 1.0f, false, {}, false};
    gp::CombinePose combine;
    for (const gp::Animation*& corner : combine.corners) corner = &side;
    auto close = [](const gp::Matrix4& a, const gp::Matrix4& b) {
        for (int i : {0, 1, 2, 4, 5, 6, 8, 9, 10}) {
            if (std::fabs(a.m[size_t(i)] - b.m[size_t(i)]) > 1e-4f) return false;
        }
        return true;
    };
    for (const float weight : {0.0f, 0.5f, 1.0f}) {
        combine.weight = weight;
        const auto pose = gp::blended_pose(hierarchy, std::span(&track, 1), {}, {}, {}, std::span(&combine, 1));
        const gp::Matrix4 expected = gp::rotation_matrix(gp::slerp(tilted, turned, gp::blend_curve(weight)), {0, 0, 0});
        GP_CHECK(close(pose[0], expected));
    }
}

GP_TEST(integration_gothic2_look_poses_turn_the_head) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::ActorAsset asset;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_PONY", "S_RUN", asset));
    gp::ActorCombine look;
    GP_REQUIRE(gp::prepare_combine(asset, vfs, "T_LOOK", look));
    GP_CHECK(std::fabs(look.blend_in - 0.3f) < 1e-5f);
    gp::ActorCombine point;
    GP_CHECK(gp::prepare_combine(asset, vfs, "T_POINT", point));
    const int head = asset.hierarchy.find("BIP01 HEAD");
    GP_REQUIRE(head >= 0);
    auto facing = [&](float x, float y) {
        gp::Actor actor;
        actor.look = look;
        actor.look.x = x;
        actor.look.y = y;
        actor.look.weight = 1.0f;
        actor.look.running = true;
        const auto pose = gp::actor_pose(asset, actor);
        return gp::Vec3{pose[size_t(head)].m[2], pose[size_t(head)].m[6], pose[size_t(head)].m[10]};
    };
    const gp::Vec3 ahead = facing(0.5f, 0.5f);
    const gp::Vec3 positive = facing(1.0f, 0.5f);
    const gp::Vec3 negative = facing(0.0f, 0.5f);
    const gp::Vec3 up = facing(0.5f, 0.0f);
    const gp::Vec3 down = facing(0.5f, 1.0f);
    GP_CHECK(ahead.z > 0.9f);
    GP_CHECK(positive.x > 0.9f && negative.x < -0.9f);
    GP_CHECK(up.y > ahead.y && down.y < ahead.y);
}

GP_TEST(integration_gothic2_sneaking_hero_is_observed) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::NpcSimulation& simulation = *market.simulation;
    gp::Vec3 post;
    bool found = false;
    for (const gp::Vob& vob : market.world.vobs) {
        if (gp::to_upper_ascii(vob.name) != "FP_STAND_GUARDING_MARKT_01") continue;
        post = vob.transform.position;
        found = true;
    }
    GP_REQUIRE(found);
    walk(market, 0, {0, 0}, false, true, 4.0f);
    const size_t guard = simulation.nearest_agent(post);
    GP_REQUIRE(guard < simulation.agent_count());
    const gp::Actor& guard_body = market.scene.actors[simulation.agent_actor(guard)];
    const gp::Vec3 at = guard_body.transform.position;
    GP_REQUIRE(std::hypot(at.x - post.x, at.z - post.z) < 100.0f);
    GP_CHECK(simulation.agent_state(guard) == "ZS_STAND_GUARDING");
    const float yaw = std::atan2(guard_body.transform.rotation[2], guard_body.transform.rotation[8]);
    const gp::Vec2 ahead{std::sin(yaw), std::cos(yaw)};
    const gp::Vec2 side{std::cos(yaw), -std::sin(yaw)};
    const gp::Vec3 front{at.x + ahead.x * 500.0f, at.y + 100.0f, at.z + ahead.y * 500.0f};
    const gp::Vec3 back{at.x - ahead.x * 450.0f, at.y + 100.0f, at.z - ahead.y * 450.0f};

    place_hero(market, front, yaw + 3.14159265f);
    const Watch running = walk(market, guard, side, false, true, 1.5f, 100.0f);
    GP_CHECK(running.saw);
    GP_CHECK(!running.observing);
    GP_CHECK(simulation.hero_body_state() == 3);

    place_hero(market, front, yaw + 3.14159265f);
    const Watch seen = walk(market, guard, side, true, false, 8.0f, 1.5f);
    GP_CHECK(simulation.hero_body_state() == 32770);
    GP_CHECK(seen.observing);
    GP_CHECK(seen.looked);
    GP_CHECK(seen.pointed);
    GP_CHECK(!seen.ended);

    place_hero(market, gp::Vec3{15694, 2300, -14432}, 0);
    const Watch left = walk(market, guard, {0, 0}, false, true, 3.0f);
    GP_CHECK(left.ended);
    GP_CHECK(simulation.agent_state(guard) != "ZS_OBSERVEPLAYER");
    GP_CHECK(simulation.agent_look_target(guard) != uint32_t(market.hero_actor));

    walk(market, guard, {0, 0}, false, true, 3.0f);
    GP_CHECK(simulation.agent_state(guard) == "ZS_STAND_GUARDING");
    place_hero(market, back, yaw);
    const Watch hidden = walk(market, guard, side, true, false, 6.0f, 1.5f);
    GP_CHECK(!hidden.saw);
}

namespace {

size_t agent_named(gp::NpcSimulation& simulation, const std::string& name) {
    for (size_t i = 0; i < simulation.agent_count(); ++i) {
        if (simulation.agent_name(i) == name) return i;
    }
    return simulation.agent_count();
}

bool wait_for_state(Market& market, size_t agent, const std::string& state, float seconds, gp::Vec2 move = {0.3f, 0.3f}) {
    gp::HeroInput input;
    const float dt = 1.0f / 30.0f;
    for (float t = 0; t < seconds; t += dt) {
        const float sign = std::fmod(t, 2.0f) < 1.0f ? 1.0f : -1.0f;
        input.move = gp::Vec2{move.x * sign, move.y * sign};
        market.hero->update(market.scene.actors[market.hero_actor], input, *market.ground, dt);
        market.simulation->update(dt, 14.4f);
        if (market.simulation->agent_state(agent) == state) return true;
    }
    return false;
}

}

GP_TEST(integration_gothic2_rooms_theft_and_fight_sounds) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::NpcSimulation& simulation = *market.simulation;
    GP_CHECK(market.world.sectors.size() > 100);
    bool assigned = false;
    for (const gp::RoomAssignment& room : simulation.population().rooms) {
        if (room.name == "SCHMIED") assigned = room.guild == 3;
    }
    GP_CHECK(assigned);
    simulation.set_focus(gp::Vec3{7000, 400, -2500}, 6000.0f, 6500.0f);
    place_hero(market, gp::Vec3{9977, 420, 3035}, 0);
    walk(market, 0, {0, 0}, false, true, 2.0f);
    GP_CHECK(simulation.hero_sector() < 0);

    const size_t harad = agent_named(simulation, "Harad");
    GP_REQUIRE(harad < simulation.agent_count());
    place_hero(market, gp::Vec3{5548, 450, -596}, 0);
    GP_CHECK(wait_for_state(market, harad, "ZS_CLEARROOM", 4.0f));
    GP_CHECK(simulation.sector_name(simulation.hero_sector()) == "SCHMIED");
    GP_CHECK(simulation.room_guild(simulation.hero_sector()) == 3);

    const size_t matteo = agent_named(simulation, "Matteo");
    GP_REQUIRE(matteo < simulation.agent_count());
    place_hero(market, gp::Vec3{6196, 320, -4673}, 0);
    walk(market, matteo, {0, 0}, false, false, 1.0f);
    GP_CHECK(simulation.sector_name(simulation.hero_sector()) == "MATTEO");
    GP_CHECK(simulation.room_guild(simulation.hero_sector()) == 15);
    GP_CHECK(simulation.agent_state(matteo) == "ZS_OBSERVEPLAYER" ||
             wait_for_state(market, matteo, "ZS_OBSERVEPLAYER", 3.0f));
    simulation.hero_took_item(market.script->index_of("ITFO_APPLE"), false);
    GP_CHECK(wait_for_state(market, matteo, "ZS_ATTACK", 3.0f));

    std::vector<std::string> before(simulation.agent_count());
    for (size_t i = 0; i < before.size(); ++i) before[i] = simulation.agent_state(i);
    bool reacted = false;
    gp::HeroInput input;
    for (float t = 0; t < 10.0f && !reacted; t += 1.0f / 30.0f) {
        market.hero->update(market.scene.actors[market.hero_actor], input, *market.ground, 1.0f / 30.0f);
        simulation.update(1.0f / 30.0f, 14.4f);
        for (size_t i = 0; i < before.size() && !reacted; ++i) {
            if (i == matteo) continue;
            const std::string state = simulation.agent_state(i);
            reacted = state != before[i] && (state == "ZS_WATCHFIGHT" || state == "ZS_ATTACK");
        }
    }
    GP_CHECK(reacted);
}

GP_TEST(integration_gothic2_set_time_puts_npcs_on_their_routine) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::NpcSimulation& simulation = *market.simulation;
    walk(market, 0, {0, 0}, false, true, 1.0f);
    const int day = simulation.day();
    simulation.set_time(23, 30);
    GP_CHECK(static_cast<int>(simulation.minutes_of_day()) == 23 * 60 + 30);
    GP_CHECK(simulation.day() == day);
    size_t checked = 0;
    size_t placed = 0;
    for (size_t i = 0; i < simulation.agent_count() && checked < 40; ++i) {
        const std::string& name = simulation.agent_name(i);
        const gp::Npc* npc = nullptr;
        int same = 0;
        for (const gp::Npc& candidate : simulation.population().npcs) {
            if (candidate.name != name) continue;
            ++same;
            npc = &candidate;
        }
        if (!npc || same != 1 || npc->routine.empty()) continue;
        const gp::RoutineEntry* entry = gp::active_routine(*npc, 23 * 60 + 30);
        if (!entry) continue;
        const gp::Waypoint* waypoint = nullptr;
        for (const gp::Waypoint& w : market.world.waypoints) {
            if (w.name == entry->waypoint) waypoint = &w;
        }
        if (!waypoint) continue;
        ++checked;
        const gp::Vec3& p = market.scene.actors[simulation.agent_actor(i)].transform.position;
        if (std::hypot(p.x - waypoint->position.x, p.z - waypoint->position.z) < 50.0f) ++placed;
    }
    GP_CHECK(checked > 20);
    GP_CHECK(placed * 10 >= checked * 9);
    simulation.set_time(30, 0);
    GP_CHECK(static_cast<int>(simulation.minutes_of_day()) == 6 * 60);
    GP_CHECK(simulation.day() == day + 1);
}

GP_TEST(integration_gothic2_button_talk_starts_zs_talk) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::NpcSimulation& simulation = *market.simulation;
    gp::Vec3 post;
    for (const gp::Vob& vob : market.world.vobs) {
        if (gp::to_upper_ascii(vob.name) == "FP_STAND_GUARDING_MARKT_01") post = vob.transform.position;
    }
    walk(market, 0, {0, 0}, false, true, 4.0f);
    const size_t guard = simulation.nearest_agent(post);
    GP_REQUIRE(guard < simulation.agent_count());
    const gp::Transform& body = market.scene.actors[simulation.agent_actor(guard)].transform;
    const float yaw = std::atan2(body.rotation[2], body.rotation[8]);
    place_hero(market, gp::Vec3{body.position.x + std::sin(yaw) * 180.0f, body.position.y + 100.0f,
                                body.position.z + std::cos(yaw) * 180.0f},
               yaw + 3.14159265f);
    walk(market, guard, {0, 0}, false, false, 0.5f);
    GP_CHECK(simulation.hero_talks_to(guard));
    GP_CHECK(wait_for_state(market, guard, "ZS_TALK", 2.0f, {0, 0}));
    walk(market, guard, {0, 0}, false, false, 1.0f);
    GP_CHECK(simulation.agent_state(guard) == "ZS_TALK");
    GP_CHECK(simulation.agent_look_target(guard) == uint32_t(market.hero_actor));
    GP_CHECK(!simulation.hero_talks_to(simulation.agent_count()));
}

GP_TEST(integration_gothic2_hero_follows_script_commands) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::NpcSimulation& simulation = *market.simulation;
    gp::Vec3 post;
    for (const gp::Vob& vob : market.world.vobs) {
        if (gp::to_upper_ascii(vob.name) == "FP_STAND_GUARDING_MARKT_01") post = vob.transform.position;
    }
    walk(market, 0, {0, 0}, false, true, 4.0f);
    const size_t guard = simulation.nearest_agent(post);
    GP_REQUIRE(guard < simulation.agent_count());
    const gp::Transform& body = market.scene.actors[simulation.agent_actor(guard)].transform;
    const float yaw = std::atan2(body.rotation[2], body.rotation[8]);
    place_hero(market, gp::Vec3{body.position.x + std::sin(yaw) * 180.0f, body.position.y + 100.0f,
                                body.position.z + std::cos(yaw) * 180.0f},
               yaw);
    walk(market, guard, {0, 0}, false, false, 0.5f);
    GP_REQUIRE(simulation.hero_talks_to(guard));
    walk(market, guard, {0, 0}, false, false, 3.0f);
    gp::Actor& hero = market.scene.actors[market.hero_actor];
    const float facing = std::atan2(body.position.x - hero.transform.position.x, body.position.z - hero.transform.position.z);
    GP_CHECK(std::fabs(std::remainder(market.hero->yaw() - facing, 6.2831853f)) < 0.2f);
    GP_CHECK(simulation.hero_queue_size() == 0);

    GP_REQUIRE(market.hero->script_animation(hero, "T_DONTKNOW"));
    const int32_t shrug = market.scene.assets[hero.asset].find_animation("T_DONTKNOW");
    GP_CHECK(hero.overlay == shrug && market.hero->script_busy());
    walk(market, guard, {0, 0}, false, false, 4.0f);
    GP_CHECK(!market.hero->script_busy() && hero.overlay != shrug);

    const gp::Vec3 before = hero.transform.position;
    if (market.hero->script_animation(hero, "T_JUMPB", true)) {
        walk(market, guard, {0, 0}, false, false, 2.0f);
        GP_CHECK(std::hypot(hero.transform.position.x - before.x, hero.transform.position.z - before.z) > 20.0f);
    }

    market.hero->script_turn(market.hero->yaw() + 3.14159265f);
    gp::HeroInput input;
    input.move = gp::Vec2{0, 1};
    market.hero->update(hero, input, *market.ground, 1.0f / 30.0f);
    GP_CHECK(market.hero->take_script_interrupt());
    GP_CHECK(!market.hero->script_busy());
}

GP_TEST(integration_gothic2_hero_head_follows_look_at) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    place_hero(market, gp::Vec3{9977, 420, 3035}, 0);
    walk(market, 0, {0, 0}, false, false, 0.5f);
    gp::Actor& hero = market.scene.actors[market.hero_actor];
    const gp::Vec3 p = hero.transform.position;
    const float yaw = market.hero->yaw();
    const float side = yaw + 60.0f * 3.14159265f / 180.0f;
    market.hero->look_at(gp::Vec3{p.x + std::sin(side) * 300.0f, p.y + 90.0f, p.z + std::cos(side) * 300.0f});
    walk(market, 0, {0, 0}, false, false, 1.0f);
    GP_CHECK(hero.look.ready() && hero.look.weight > 0.99f);
    GP_CHECK(std::fabs(hero.look.x - (0.5f + 60.0f / 180.0f)) < 0.03f);
    const float behind = yaw + 3.14159265f;
    market.hero->look_at(gp::Vec3{p.x + std::sin(behind) * 300.0f, p.y + 90.0f, p.z + std::cos(behind) * 300.0f});
    walk(market, 0, {0, 0}, false, false, 1.0f);
    GP_CHECK(hero.look.x == 0.5f);
    market.hero->stop_look();
    walk(market, 0, {0, 0}, false, false, 1.5f);
    GP_CHECK(hero.look.weight == 0.0f);
}

GP_TEST(integration_gothic2_hero_takes_fall_damage) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::Actor& body = market.scene.actors[market.hero_actor];
    const float dt = 1.0f / 30.0f;
    auto drop = [&](float height) {
        place_hero(market, gp::Vec3{9977, 420, 3035}, 0);
        body.transform.position.y += height;
        for (float t = 0; t < 6.0f; t += dt) {
            market.hero->update(body, gp::HeroInput{}, *market.ground, dt);
            market.simulation->update(dt, 14.4f);
            if (market.hero->status().dead) break;
            if (market.hero->status().grounded && market.hero->status().state == gp::HeroState::Stand) break;
        }
    };
    market.simulation->update(dt, 14.4f);
    drop(300.0f);
    GP_CHECK(market.hero->status().falls == 0);
    drop(600.0f);
    GP_CHECK(market.hero->status().falls == 1);
    const int32_t full = market.simulation->hero_fighter().attribute[gp::AttrHitpointsMax];
    GP_CHECK(full > 30);
    GP_CHECK(market.simulation->hero_hitpoints() == full - 30);
    GP_CHECK(!market.hero->status().dead);
    drop(1000.0f);
    GP_CHECK(market.simulation->hero_hitpoints() == 0);
    GP_CHECK(market.hero->status().dead);
}

GP_TEST(integration_gothic2_hero_falls_through_tree_crowns) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Market market;
    GP_REQUIRE(open_market(dir, market));
    gp::Actor& body = market.scene.actors[market.hero_actor];
    const float dt = 1.0f / 30.0f;
    market.simulation->update(dt, 14.4f);
    place_hero(market, gp::Vec3{27800, 450, -15900}, 0);
    const float floor = body.transform.position.y;
    GP_REQUIRE(floor < 500.0f);
    body.transform.position.y = 2600.0f;
    float lowest_stop = 1e9f;
    for (float t = 0; t < 6.0f; t += dt) {
        market.hero->update(body, gp::HeroInput{}, *market.ground, dt);
        market.simulation->update(dt, 14.4f);
        if (market.hero->status().grounded) lowest_stop = std::min(lowest_stop, body.transform.position.y);
        if (market.hero->status().dead) break;
    }
    GP_CHECK(std::fabs(lowest_stop - floor) < 1.0f);
    GP_CHECK(std::fabs(body.transform.position.y - floor) < 1.0f);
    GP_CHECK(market.hero->status().dead);
}
