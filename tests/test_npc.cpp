#include "test.h"

#include "gp/animation.h"
#include "gp/daedalus.h"
#include "gp/model_script.h"
#include "gp/navigation.h"
#include "gp/npc_ai.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

GP_TEST(model_script_animations_and_aliases) {
    std::vector<std::byte> data;
    auto put16 = [&](uint16_t v) {
        for (int i = 0; i < 2; ++i) data.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
    };
    auto put32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) data.push_back(static_cast<std::byte>((v >> (8 * i)) & 0xFF));
    };
    auto chunk = [&](uint16_t id, const std::vector<std::byte>& body) {
        put16(id);
        put32(static_cast<uint32_t>(body.size()));
        data.insert(data.end(), body.begin(), body.end());
    };
    auto body = [](std::initializer_list<std::string> lines, uint32_t layer, std::vector<int32_t> tail = {}) {
        std::vector<std::byte> out;
        auto text = [&](const std::string& t) {
            for (char c : t) out.push_back(static_cast<std::byte>(c));
            out.push_back(static_cast<std::byte>('\n'));
        };
        auto it = lines.begin();
        text(*it++);
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>((layer >> (8 * i)) & 0xFF));
        text(*it++);
        for (int i = 0; i < 8; ++i) out.push_back(std::byte{0});
        for (; it != lines.end(); ++it) text(*it);
        for (int32_t value : tail) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>((uint32_t(value) >> (8 * i)) & 0xFF));
        }
        return out;
    };
    auto event = [](int32_t frame, std::initializer_list<std::string> lines) {
        std::vector<std::byte> out;
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>((uint32_t(frame) >> (8 * i)) & 0xFF));
        for (const std::string& t : lines) {
            for (char c : t) out.push_back(static_cast<std::byte>(c));
            out.push_back(static_cast<std::byte>('\n'));
        }
        return out;
    };
    chunk(0xF000, {});
    chunk(0xF520, body({"t_Bench_S0_2_S1", "s_Bench_S1", "M.", "HUM_SIT.ASC", "F"}, 1, {10, 30}));
    chunk(0xF5A0, {std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}});
    chunk(0xF5A3, event(25, {"DEF_CREATE_ITEM", "ZS_RIGHTHAND", "ItMw_Hammer", "", ""}));
    chunk(0xF5AF, {});
    chunk(0xF530, body({"t_Bench_S1_2_S0", "s_Bench_S0", "M.", "t_Bench_S0_2_S1", "R"}, 1));
    gp::ModelScript script;
    GP_REQUIRE(gp::parse_model_script(data, script));
    GP_REQUIRE(script.animations.size() == 2);
    const gp::ScriptAnimation* forward = script.find("T_BENCH_S0_2_S1");
    const gp::ScriptAnimation* back = script.find("T_BENCH_S1_2_S0");
    GP_REQUIRE(forward && back);
    GP_CHECK(forward->next == "S_BENCH_S1" && !forward->reverse && forward->source == "T_BENCH_S0_2_S1");
    GP_CHECK(back->alias && back->reverse && back->source == "T_BENCH_S0_2_S1" && back->next == "S_BENCH_S0");
    GP_CHECK(forward->first_frame == 10 && forward->last_frame == 30);
    GP_CHECK(back->first_frame == 10 && back->last_frame == 30);
    GP_REQUIRE(forward->events.size() == 1);
    GP_CHECK(forward->events[0].frame == 25 && forward->events[0].type == "DEF_CREATE_ITEM");
    GP_CHECK(forward->events[0].slot == "ZS_RIGHTHAND" && forward->events[0].item == "ITMW_HAMMER");
}

GP_TEST(npc_root_motion_speed) {
    gp::Animation animation;
    animation.frame_count = 3;
    animation.fps = 25;
    animation.node_indices = {0, 1};
    animation.samples.resize(6);
    for (uint32_t frame = 0; frame < 3; ++frame) {
        animation.samples[frame * 2].position = gp::Vec3{0, 90, 10.0f * float(frame)};
        animation.samples[frame * 2 + 1].position = gp::Vec3{0, 5.0f * float(frame), 0};
    }
    GP_CHECK(std::abs(gp::root_motion_speed(animation) - 250.0f) < 0.01f);
    animation.node_indices = {1, 2};
    GP_CHECK(gp::root_motion_speed(animation) == 0);
}

namespace {

struct Loaded {
    gp::Vfs vfs;
    gp::World world;
    gp::Population population;
    std::shared_ptr<gp::DaedalusScript> script = std::make_shared<gp::DaedalusScript>();
    std::unique_ptr<gp::DaedalusVm> vm;
};

bool load_game(const char* dir, const char* world_file, Loaded& loaded) {
    if (loaded.vfs.mount_game(dir) == 0) return false;
    if (!gp::load_world(loaded.vfs.read(world_file), loaded.world)) return false;
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    if (!file) return false;
    if (!loaded.script->load(file->bytes())) return false;
    loaded.vm = std::make_unique<gp::DaedalusVm>(*loaded.script);
    return gp::populate_world(*loaded.vm, world_file, loaded.population);
}

int32_t script_constant(const Loaded& loaded, const char* name, int32_t fallback) {
    const int32_t symbol = loaded.script->index_of(name);
    if (symbol < 0 || loaded.script->symbols[symbol].words.empty()) return fallback;
    return loaded.script->symbols[symbol].words[0];
}

void check_simulation(Loaded& loaded) {
    const int32_t guilds = script_constant(loaded, "GIL_MAX", 0);
    const int32_t none = script_constant(loaded, "GIL_NONE", 0);
    const int32_t human = script_constant(loaded, "GIL_HUMAN", 1);
    const int32_t wolf = script_constant(loaded, "GIL_WOLF", -1);
    const int32_t scavenger = script_constant(loaded, "GIL_SCAVENGER", -1);
    const int32_t meatbug = script_constant(loaded, "GIL_MEATBUG", -1);
    const int32_t sheep = script_constant(loaded, "GIL_SHEEP", -1);
    const int32_t master = script_constant(loaded, "FAI_HUMAN_MASTER", 0);
    const int32_t coward = script_constant(loaded, "FAI_HUMAN_COWARD", 0);
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(loaded.population, loaded.world, loaded.vfs, 7 * 60 + 50, scene, nullptr, &actor_npcs);
    gp::NpcSimulation simulation(loaded.script, std::move(loaded.vm), std::move(loaded.population),
                                 std::move(actor_npcs), loaded.world, loaded.vfs, scene, 7 * 60 + 50);
    GP_CHECK(simulation.stats().overlapping == 0);

    size_t tactics = 0;
    for (const gp::FightTactic& tactic : simulation.fight_table().tactics()) {
        if (tactic.id != 0) ++tactics;
    }
    GP_CHECK(tactics >= 20);
    for (const int32_t tactic : {master, coward}) {
        if (tactic <= 0) continue;
        GP_CHECK(simulation.fight_table().moves(tactic, gp::FightSituation::MeleeFocus) != nullptr);
        GP_CHECK(simulation.fight_table().moves(tactic, gp::FightSituation::EnemyPrehit) != nullptr);
    }

    GP_CHECK(guilds > 0);
    GP_CHECK(simulation.attitudes().guilds() == guilds);
    GP_CHECK(simulation.attitudes().get(human, human) == gp::kAttitudeFriendly);
    if (wolf >= 0) {
        GP_CHECK(simulation.attitudes().get(wolf, human) == gp::kAttitudeHostile);
        GP_CHECK(simulation.attitudes().get(wolf, none) == gp::kAttitudeHostile);
    }
    if (scavenger >= 0) GP_CHECK(simulation.attitudes().get(scavenger, human) == gp::kAttitudeHostile);
    if (meatbug >= 0) {
        GP_CHECK(simulation.attitudes().get(meatbug, human) == gp::kAttitudeNeutral);
        GP_CHECK(simulation.attitudes().get(human, meatbug) == gp::kAttitudeNeutral);
    }
    if (sheep >= 0) {
        GP_CHECK(simulation.attitudes().get(human, sheep) == gp::kAttitudeFriendly);
        GP_CHECK(simulation.attitudes().get(sheep, human) == gp::kAttitudeNeutral);
    }
    size_t max_walking = 0;
    size_t max_spot = 0;
    size_t max_mob = 0;
    size_t max_holding = 0;
    for (int i = 0; i < 30 * 60; ++i) {
        simulation.update(1.0f / 30.0f, 60.0f);
        if (i % 30 == 0) {
            const auto stats = simulation.stats();
            max_walking = std::max(max_walking, stats.walking);
            max_spot = std::max(max_spot, stats.on_spot);
            max_mob = std::max(max_mob, stats.on_mob);
            max_holding = std::max(max_holding, stats.holding);
        }
        if (i % 300 == 0) {
            for (const auto& actor : scene.actors) {
                GP_REQUIRE(std::isfinite(actor.transform.position.x) && std::isfinite(actor.transform.rotation[0]));
            }
        }
    }
    GP_CHECK(max_walking > 10);
    GP_CHECK(max_spot > 200);
    GP_CHECK(max_mob > 30);
    GP_CHECK(max_holding > 20);
    GP_CHECK(simulation.stats().in_state > 900);
    GP_CHECK(simulation.stats().body_overlapping <= 10);
}

}

GP_TEST(integration_gothic2_npc_simulation) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
    GP_CHECK(loaded.world.ways.size() > 3000);

    gp::Navigator navigator(loaded.world);
    const int32_t from = navigator.find("NW_CITY_HABOUR_02");
    const int32_t to = navigator.find("NW_CITY_MERCHANT_PATH_01");
    std::vector<gp::Vec3> path;
    if (from >= 0 && to >= 0) {
        GP_CHECK(navigator.path(from, to, path));
        GP_CHECK(path.size() > 2);
    }

    gp::Npc human;
    human.guild = loaded.population.guild_human;
    GP_CHECK(loaded.population.turn_speed_of(human) == 240.0f);
    gp::Npc sheep;
    sheep.guild = 18;
    GP_CHECK(loaded.population.turn_speed_of(sheep) == 120.0f);
    check_simulation(loaded);
}

GP_TEST(integration_gothic1_npc_simulation) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "WORLD.ZEN", loaded));
    gp::Npc human;
    human.guild = loaded.population.guild_human;
    GP_CHECK(loaded.population.turn_speed_of(human) == 270.0f);
    check_simulation(loaded);
}

GP_TEST(integration_gothic2_simulation_without_npcs) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
    GP_REQUIRE(loaded.population.hero != gp::kNoHero);
    loaded.population.npcs.clear();
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(loaded.population, loaded.world, loaded.vfs, 10 * 60, scene, nullptr, &actor_npcs);
    gp::NpcSimulation simulation(loaded.script, std::move(loaded.vm), std::move(loaded.population),
                                 std::move(actor_npcs), loaded.world, loaded.vfs, scene, 10 * 60);
    simulation.update(1.0f / 30.0f, 14.4f);
    GP_CHECK(simulation.agent_count() == 0);
}

GP_TEST(navigator_attaches_ladders_and_keeps_monsters_off_them) {
    gp::World world;
    auto waypoint = [&](const char* name, gp::Vec3 position) {
        gp::Waypoint w;
        w.name = name;
        w.position = position;
        world.waypoints.push_back(w);
    };
    waypoint("BOTTOM", gp::Vec3{0, 0, 0});
    waypoint("FOOT", gp::Vec3{50, 0, 0});
    waypoint("TOP", gp::Vec3{50, 500, 20});
    waypoint("END", gp::Vec3{300, 500, 20});
    waypoint("DETOUR", gp::Vec3{1500, 250, 0});
    world.ways = {{0, 1}, {1, 2}, {2, 3}, {0, 4}, {4, 3}};
    std::vector<gp::Mob> mobs(2);
    mobs[0].kind = gp::MobKind::Container;
    mobs[0].bbox.extend(gp::Vec3{-100, -100, -100});
    mobs[0].bbox.extend(gp::Vec3{400, 600, 100});
    mobs[1].kind = gp::MobKind::Ladder;
    mobs[1].bbox.extend(gp::Vec3{30, 0, 0});
    mobs[1].bbox.extend(gp::Vec3{70, 520, 40});
    gp::Navigator navigator(world);
    GP_CHECK(navigator.attach_ladders(mobs) == 1);
    GP_CHECK(navigator.ladder_of_way(1) == 1);
    GP_CHECK(navigator.ladder_of_way(0) < 0 && navigator.ladder_of_way(2) < 0);
    std::vector<gp::Vec3> points;
    std::vector<int32_t> legs;
    GP_REQUIRE(navigator.path(0, 3, points, true, true, false, &legs));
    GP_REQUIRE(points.size() == 4 && legs.size() == 4);
    GP_CHECK(legs[0] == -1 && legs[1] == -1 && legs[2] == 1 && legs[3] == -1);
    GP_REQUIRE(navigator.path(0, 3, points, true, true, true, &legs));
    GP_CHECK(points.size() == 3);
    GP_CHECK(std::none_of(legs.begin(), legs.end(), [](int32_t l) { return l >= 0; }));
    GP_CHECK(!navigator.path(1, 2, points, true, true, true) || points.size() > 2);
}

GP_TEST(integration_gothic2_ladders_are_off_the_waynet) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    for (const char* world_file : {"NEWWORLD.ZEN", "ADDONWORLD.ZEN"}) {
        gp::Vfs vfs;
        GP_REQUIRE(vfs.mount_game(dir) > 0);
        gp::World world;
        GP_REQUIRE(gp::load_world(vfs.read(world_file), world));
        gp::MobScene mobs;
        GP_REQUIRE(mobs.build(world, vfs));
        const auto ladders = std::count_if(mobs.mobs().begin(), mobs.mobs().end(),
                                           [](const gp::Mob& mob) { return mob.kind == gp::MobKind::Ladder; });
        GP_CHECK(ladders == (std::string(world_file) == "ADDONWORLD.ZEN" ? 2 : 0));
        gp::Navigator navigator(world);
        GP_CHECK(navigator.attach_ladders(mobs.mobs()) == 0);
    }
}

GP_TEST(integration_gothic1_npc_climbs_a_ladder_on_its_route) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "WORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    {
        gp::Navigator navigator(loaded.world);
        GP_CHECK(navigator.attach_ladders(mobs.mobs()) == 30);
        const int32_t bottom = navigator.find("OCC_LADDER_BOTTOM");
        const int32_t top = navigator.find("OCC_LADDER_TOP");
        GP_REQUIRE(bottom >= 0 && top >= 0);
        int32_t ladder = -1;
        for (size_t way = 0; way < loaded.world.ways.size(); ++way) {
            const auto [a, b] = loaded.world.ways[way];
            if ((int32_t(a) == bottom && int32_t(b) == top) || (int32_t(a) == top && int32_t(b) == bottom)) {
                ladder = navigator.ladder_of_way(way);
            }
        }
        GP_REQUIRE(ladder >= 0);
        GP_CHECK(mobs.mobs()[size_t(ladder)].name == "LADDER 4M");
        std::vector<gp::Vec3> points;
        std::vector<int32_t> legs;
        GP_REQUIRE(navigator.path(bottom, top, points, true, true, false, &legs));
        GP_CHECK(std::count(legs.begin(), legs.end(), ladder) == 1);
        if (navigator.path(bottom, top, points, true, true, true, &legs)) {
            GP_CHECK(std::count(legs.begin(), legs.end(), ladder) == 0);
            GP_CHECK(points.size() > 2);
        }
    }

    size_t climber = gp::kNoHero;
    for (size_t i = 0; i < loaded.population.npcs.size(); ++i) {
        const gp::Npc& npc = loaded.population.npcs[i];
        if (i == loaded.population.hero || !npc.script_instance || gp::to_upper_ascii(npc.visual.model) != "HUMANS") continue;
        if (npc.true_guild <= 0 || npc.true_guild >= 17) continue;
        climber = i;
        break;
    }
    GP_REQUIRE(climber != gp::kNoHero);
    loaded.population.npcs[climber].routine.clear();
    loaded.population.npcs[climber].start_state = 0;
    gp::DaedalusInstance* instance = loaded.population.npcs[climber].script_instance;
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(loaded.population, loaded.world, loaded.vfs, 12 * 60, scene, nullptr, &actor_npcs);
    gp::NpcSimulation simulation(loaded.script, std::move(loaded.vm), std::move(loaded.population),
                                 std::move(actor_npcs), loaded.world, loaded.vfs, scene, 12 * 60);
    const int32_t actor = simulation.actor_of_instance(instance);
    GP_REQUIRE(actor >= 0);
    size_t agent = simulation.agent_count();
    for (size_t k = 0; k < simulation.agent_count(); ++k) {
        if (simulation.agent_actor(k) == uint32_t(actor)) agent = k;
    }
    GP_REQUIRE(agent < simulation.agent_count());
    mobs.set_actors(scene, loaded.vfs);
    mobs.set_script(simulation.vm());
    mobs.set_ground(std::make_shared<const gp::StaticLight>(loaded.world.mesh));
    mobs.resolve_states(scene.assets[scene.actors[size_t(actor)].asset], loaded.vfs);
    simulation.set_mob_scene(&mobs);
    GP_CHECK(simulation.navigator().ladder_way_count() == 30);
    const gp::Navigator& navigator = simulation.navigator();
    const gp::Vec3 bottom = navigator.position(navigator.find("OCC_LADDER_BOTTOM"));
    const gp::Vec3 top = navigator.position(navigator.find("OCC_LADDER_TOP"));
    const int32_t ladder = mobs.find_by_name("LADDER 4M", bottom);
    GP_REQUIRE(ladder >= 0);
    const int top_state = mobs.mobs()[size_t(ladder)].states - 1;
    GP_CHECK(top_state >= 3);
    simulation.set_focus(bottom, 1500.0f, 2000.0f);
    scene.actors[size_t(actor)].transform.position = gp::Vec3{bottom.x + 150.0f, bottom.y, bottom.z};
    const float dt = 1.0f / 30.0f;
    simulation.update(dt, 1.0f);

    auto go = [&](const char* waypoint, const gp::Vec3& goal, bool up) {
        simulation.vm().push_instance(instance);
        simulation.vm().push_string(waypoint);
        simulation.vm().call("AI_GOTOWP");
        bool climbed = false;
        int lowest = 1000, highest = -1;
        for (float time = 0; time < 60.0f; time += dt) {
            mobs.update(dt);
            simulation.update(dt, 1.0f);
            if (simulation.climbing(agent)) {
                climbed = true;
                const int state = mobs.state_of(uint32_t(ladder));
                lowest = std::min(lowest, state);
                highest = std::max(highest, state);
            }
            const gp::Vec3& p = scene.actors[size_t(actor)].transform.position;
            if (climbed && !simulation.climbing(agent) && std::abs(p.y - goal.y) < 60.0f &&
                std::hypot(p.x - goal.x, p.z - goal.z) < 80.0f) {
                break;
            }
        }
        GP_CHECK(climbed);
        GP_CHECK(!simulation.climbing(agent));
        GP_CHECK(!mobs.busy(uint32_t(actor)));
        GP_CHECK(up ? highest == top_state : lowest == 0);
        const gp::Vec3& p = scene.actors[size_t(actor)].transform.position;
        GP_CHECK(std::abs(p.y - goal.y) < 60.0f);
        GP_CHECK(std::hypot(p.x - goal.x, p.z - goal.z) < 80.0f);
    };
    go("OCC_LADDER_TOP", top, true);
    go("OCC_LADDER_BOTTOM", bottom, false);

    gp::DaedalusInstance* leader_instance = nullptr;
    int32_t leader_actor = -1;
    for (const gp::Npc& npc : simulation.population().npcs) {
        const int32_t other = npc.script_instance ? simulation.actor_of_instance(npc.script_instance) : -1;
        if (other < 0 || other == actor) continue;
        leader_instance = npc.script_instance;
        leader_actor = other;
        break;
    }
    GP_REQUIRE(leader_instance != nullptr);
    simulation.vm().push_instance(instance);
    simulation.vm().push_instance(leader_instance);
    simulation.vm().call("AI_GOTONPC");
    bool followed_up = false;
    bool climbed = false;
    for (float time = 0; time < 90.0f && !followed_up; time += dt) {
        scene.actors[size_t(leader_actor)].transform.position = top;
        mobs.update(dt);
        simulation.update(dt, 1.0f);
        if (simulation.climbing(agent)) climbed = true;
        const gp::Vec3& p = scene.actors[size_t(actor)].transform.position;
        followed_up = climbed && !simulation.climbing(agent) && std::abs(p.y - top.y) < 60.0f;
    }
    GP_CHECK(climbed);
    GP_CHECK(followed_up);
}

namespace {

void add_face(gp::Mesh& mesh, std::initializer_list<gp::Vec3> corners) {
    const auto base = static_cast<uint32_t>(mesh.vertices.size());
    for (const gp::Vec3& c : corners) mesh.vertices.push_back(c);
    gp::MeshPolygon polygon;
    polygon.first_index = static_cast<uint32_t>(mesh.vertex_indices.size());
    polygon.index_count = static_cast<uint8_t>(corners.size());
    if (mesh.features.empty()) mesh.features.emplace_back();
    for (uint32_t i = 0; i < corners.size(); ++i) {
        mesh.vertex_indices.push_back(base + i);
        mesh.feature_indices.push_back(0);
    }
    mesh.polygons.push_back(polygon);
}

gp::Mesh pit_mesh(float height) {
    const float w = 45, f = 3000, h = height;
    gp::Mesh mesh;
    add_face(mesh, {{-w, 0, -w}, {-w, 0, w}, {w, 0, w}, {w, 0, -w}});
    add_face(mesh, {{-w, 0, w}, {-w, h, w}, {w, h, w}, {w, 0, w}});
    add_face(mesh, {{w, 0, -w}, {w, h, -w}, {-w, h, -w}, {-w, 0, -w}});
    add_face(mesh, {{w, 0, w}, {w, h, w}, {w, h, -w}, {w, 0, -w}});
    add_face(mesh, {{-w, 0, -w}, {-w, h, -w}, {-w, h, w}, {-w, 0, w}});
    add_face(mesh, {{-f, h, w}, {-f, h, f}, {f, h, f}, {f, h, w}});
    add_face(mesh, {{-f, h, -f}, {-f, h, -w}, {f, h, -w}, {f, h, -f}});
    add_face(mesh, {{w, h, -w}, {w, h, w}, {f, h, w}, {f, h, -w}});
    add_face(mesh, {{-f, h, -w}, {-f, h, w}, {-w, h, w}, {-w, h, -w}});
    mesh.bbox_min = {-f, 0, -f};
    mesh.bbox_max = {f, h, f};
    return mesh;
}

}

GP_TEST(integration_gothic2_npc_jumps_up_ledges) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    struct Case {
        float height;
        bool routine_climbs;
    };
    for (const Case c : {Case{90, true}, Case{180, true}, Case{320, false}}) {
        Loaded loaded;
        GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
        size_t climber = gp::kNoHero;
        for (size_t i = 0; i < loaded.population.npcs.size(); ++i) {
            const gp::Npc& npc = loaded.population.npcs[i];
            if (i == loaded.population.hero || !npc.script_instance || gp::to_upper_ascii(npc.visual.model) != "HUMANS") continue;
            climber = i;
            break;
        }
        GP_REQUIRE(climber != gp::kNoHero);
        loaded.population.npcs[climber].routine.clear();
        loaded.population.npcs[climber].start_state = 0;
        gp::DaedalusInstance* instance = loaded.population.npcs[climber].script_instance;
        gp::ActorScene scene;
        std::vector<size_t> actor_npcs;
        gp::place_npcs(loaded.population, loaded.world, loaded.vfs, 12 * 60, scene, nullptr, &actor_npcs);
        const gp::Mesh pit = pit_mesh(c.height);
        auto ground = std::make_shared<const gp::StaticLight>(pit);
        gp::NpcSimulation simulation(loaded.script, std::move(loaded.vm), std::move(loaded.population),
                                     std::move(actor_npcs), loaded.world, loaded.vfs, scene, 12 * 60, ground);
        const int32_t actor = simulation.actor_of_instance(instance);
        GP_REQUIRE(actor >= 0);
        size_t agent = simulation.agent_count();
        for (size_t k = 0; k < simulation.agent_count(); ++k) {
            if (simulation.agent_actor(k) == uint32_t(actor)) agent = k;
        }
        GP_REQUIRE(agent < simulation.agent_count());
        simulation.set_focus(gp::Vec3{0, 0, 0}, 500.0f, 600.0f);
        const float dt = 1.0f / 30.0f;
        auto reset = [&]() {
            scene.actors[size_t(actor)].transform.position = gp::Vec3{0, 0, 0};
            simulation.update(dt, 1.0f);
            scene.actors[size_t(actor)].transform.position = gp::Vec3{0, 0, 0};
        };
        reset();
        GP_CHECK(simulation.jump_ledge(agent) == c.routine_climbs);
        if (!c.routine_climbs) GP_REQUIRE(simulation.jump_forward(agent));
        GP_CHECK(simulation.jumping(agent));
        for (float time = 0; time < 10.0f && simulation.jumping(agent); time += dt) simulation.update(dt, 1.0f);
        GP_CHECK(!simulation.jumping(agent));
        const gp::Vec3& p = scene.actors[size_t(actor)].transform.position;
        GP_CHECK(std::abs(p.y - c.height) < 5.0f);
        GP_CHECK(std::max(std::abs(p.x), std::abs(p.z)) > 45.0f);
    }
}
