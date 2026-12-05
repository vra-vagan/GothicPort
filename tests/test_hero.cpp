#include "test.h"

#include "gp/actor.h"
#include "gp/hero.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace {

struct Box {
    gp::Vec3 min;
    gp::Vec3 max;
};

class BoxWorld final : public gp::HeroWorld {
public:
    std::vector<Box> boxes;
    std::vector<Box> pools;

    float floor_at(float x, float z, float below) const {
        float best = 0;
        for (const Box& b : boxes) {
            if (x >= b.min.x && x <= b.max.x && z >= b.min.z && z <= b.max.z && b.max.y <= below + 1.0f) {
                best = std::max(best, b.max.y);
            }
        }
        return best;
    }

    bool ground(const gp::Vec3& from, float max_drop, float& height, gp::Vec3& normal) const override {
        const float h = floor_at(from.x, from.z, from.y);
        if (h > from.y + 1.0f || h < from.y - max_drop) return false;
        height = h;
        normal = gp::Vec3{0, 1, 0};
        return true;
    }

    bool water(const gp::Vec3& at, float& surface) const override {
        bool found = false;
        float best = 0;
        for (const Box& b : pools) {
            if (at.x < b.min.x || at.x > b.max.x || at.z < b.min.z || at.z > b.max.z) continue;
            if (b.max.y < at.y - 1.0f || (found && b.max.y >= best)) continue;
            found = true;
            best = b.max.y;
        }
        if (found) surface = best;
        return found;
    }

    bool ray(const gp::Vec3& from, const gp::Vec3& to, bool water_hits, gp::HeroRay& out) const override {
        float best = 2.0f;
        const float o[3] = {from.x, from.y, from.z};
        const float d[3] = {to.x - from.x, to.y - from.y, to.z - from.z};
        auto test = [&](const Box& b, bool water) {
            float t0 = 0, t1 = 1;
            int axis = -1;
            float sign = 1;
            const float lo[3] = {b.min.x, b.min.y, b.min.z};
            const float hi[3] = {b.max.x, b.max.y, b.max.z};
            for (int k = 0; k < 3; ++k) {
                if (std::fabs(d[k]) < 1e-6f) {
                    if (o[k] < lo[k] || o[k] > hi[k]) return;
                    continue;
                }
                float a = (lo[k] - o[k]) / d[k];
                float c = (hi[k] - o[k]) / d[k];
                float s = -1;
                if (a > c) {
                    std::swap(a, c);
                    s = 1;
                }
                if (a > t0) {
                    t0 = a;
                    axis = k;
                    sign = s;
                }
                t1 = std::min(t1, c);
                if (t0 > t1) return;
            }
            if (t0 >= best) return;
            best = t0;
            out.point = gp::Vec3{o[0] + d[0] * t0, o[1] + d[1] * t0, o[2] + d[2] * t0};
            out.normal = gp::Vec3{axis == 0 ? sign : 0.0f, axis == 1 || axis < 0 ? (axis < 0 ? 1.0f : sign) : 0.0f,
                                  axis == 2 ? sign : 0.0f};
            out.water = water;
        };
        for (const Box& b : boxes) test(b, false);
        if (water_hits) {
            for (const Box& b : pools) test(Box{gp::Vec3{b.min.x, b.max.y, b.min.z}, b.max}, true);
        }
        const float dx = d[0], dz = d[2];
        if (std::fabs(dx) < 1e-6f && std::fabs(dz) < 1e-6f && d[1] < 0 && from.y >= 0 && to.y <= 0) {
            const float t = from.y / (from.y - to.y);
            if (t < best) {
                best = t;
                out.point = gp::Vec3{from.x, 0, from.z};
                out.normal = gp::Vec3{0, 1, 0};
                out.water = false;
            }
        }
        return best <= 1.0f;
    }

    bool blocked(const gp::Vec3& from, const gp::Vec3& to) const override {
        for (const Box& b : boxes) {
            float t0 = 0, t1 = 1;
            bool hit = true;
            const float o[3] = {from.x, from.y, from.z};
            const float d[3] = {to.x - from.x, to.y - from.y, to.z - from.z};
            const float lo[3] = {b.min.x, b.min.y, b.min.z};
            const float hi[3] = {b.max.x, b.max.y, b.max.z};
            for (int k = 0; k < 3 && hit; ++k) {
                if (std::fabs(d[k]) < 1e-6f) {
                    if (o[k] < lo[k] || o[k] > hi[k]) hit = false;
                    continue;
                }
                float a = (lo[k] - o[k]) / d[k];
                float c = (hi[k] - o[k]) / d[k];
                if (a > c) std::swap(a, c);
                t0 = std::max(t0, a);
                t1 = std::min(t1, c);
                if (t0 > t1) hit = false;
            }
            if (hit) return true;
        }
        return false;
    }
};

gp::GuildMovement human_movement() {
    gp::GuildMovement m;
    m.step_height = 60;
    m.jump_low = 105;
    m.jump_mid = 205;
    m.jump_up = 200;
    m.slide_angle = 50;
    m.fall_down_height = 500;
    m.fall_down_damage = 20;
    m.water_knee = 65;
    m.water_chest = 140;
    m.swim_time = -1000;
    m.dive_time = 30;
    m.turn_speed = 240;
    return m;
}

struct Rig {
    gp::Vfs vfs;
    gp::ActorAsset asset;
    gp::Actor actor;
    BoxWorld world;
    std::vector<std::string> names;

    bool load() {
        const char* dir = std::getenv("GP_GAME_DIR_G2");
        if (!dir || vfs.mount_game(dir) == 0) return false;
        return gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "", "S_RUN", asset);
    }

    void run(gp::HeroController& hero, const gp::HeroInput& input, float seconds, float dt,
             const std::function<void()>& each = {}) {
        const int steps = int(std::lround(seconds / dt));
        for (int i = 0; i < steps; ++i) {
            hero.update(actor, input, world, dt);
            const std::string& name = asset.animations[actor.animation].name;
            if (names.empty() || names.back() != name) names.push_back(name);
            if (each) each();
        }
    }

    bool saw(const std::string& name) const { return std::find(names.begin(), names.end(), name) != names.end(); }

    size_t first(const std::string& name) const {
        return size_t(std::find(names.begin(), names.end(), name) - names.begin());
    }
};

gp::HeroInput forward(bool run = true) {
    gp::HeroInput input;
    input.move = gp::Vec2{0, 1};
    input.facing = 0;
    input.run = run;
    return input;
}

gp::HeroInput idle(bool run = true) {
    gp::HeroInput input;
    input.run = run;
    return input;
}

}

GP_TEST(integration_hero_run_speed_matches_root_motion) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const int32_t loop = rig.asset.find_animation("S_RUNL");
    GP_REQUIRE(loop >= 0);
    const float dt = 0.02f;
    rig.run(hero, forward(), 1.0f, dt);
    GP_REQUIRE(int32_t(rig.actor.animation) == loop);
    const gp::Vec3 start = rig.actor.transform.position;
    rig.run(hero, forward(), 1.6f, dt);
    const float speed = (rig.actor.transform.position.z - start.z) / 1.6f;
    GP_CHECK(std::fabs(speed - hero.loop_speed(0)) < hero.loop_speed(0) * 0.01f);
    GP_CHECK(std::fabs(hero.loop_speed(0) - 345.0f) < 5.0f);
    GP_CHECK(std::fabs(hero.loop_speed(1) - 143.0f) < 3.0f);
}

GP_TEST(integration_hero_starts_and_stops_through_transitions) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    rig.run(hero, forward(), 1.5f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("T_RUN_2_RUNL") && rig.saw("S_RUNL"));
    GP_CHECK(rig.first("T_RUN_2_RUNL") < rig.first("S_RUNL"));
    bool blended_stop = false;
    rig.run(hero, idle(), 1.5f, 1.0f / 60.0f, [&] {
        if (rig.asset.animations[rig.actor.animation].name == "S_RUN" && !rig.actor.fades.empty()) blended_stop = true;
    });
    GP_CHECK(rig.names.back() == "S_RUN");
    GP_CHECK(rig.saw("T_RUNL_2_RUN") || blended_stop);
    GP_CHECK(hero.status().state == gp::HeroState::Stand);

    rig.names.clear();
    rig.run(hero, forward(false), 1.5f, 1.0f / 60.0f);
    rig.run(hero, idle(false), 1.5f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("T_WALK_2_WALKL") && rig.saw("S_WALKL"));
    GP_CHECK(rig.saw("T_WALKL_2_WALK") || rig.saw("T_WALKR_2_WALK"));
    GP_CHECK(rig.names.back() == "S_WALK");
}

GP_TEST(integration_hero_running_jump_keeps_speed) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;
    rig.run(hero, forward(), 1.5f, dt);
    gp::HeroInput jump = forward();
    jump.jump = true;
    const gp::Vec3 start = rig.actor.transform.position;
    rig.run(hero, jump, dt, dt);
    for (int i = 0; i < 60 && hero.status().state != gp::HeroState::Jump; ++i) rig.run(hero, forward(), dt, dt);
    GP_REQUIRE(hero.status().state == gp::HeroState::Jump);
    const std::string& take_off = rig.asset.animations[rig.actor.animation].name;
    GP_REQUIRE(take_off == "T_RUNL_2_JUMP" || take_off == "T_RUNR_2_JUMP");
    const int32_t arc = int32_t(rig.actor.animation);
    float travelled = 0;
    gp::Vec3 last = rig.actor.transform.position;
    rig.run(hero, forward(), 1.5f, dt, [&] {
        if (int32_t(rig.actor.animation) == arc) travelled += rig.actor.transform.position.z - last.z;
        last = rig.actor.transform.position;
    });
    const gp::Animation& a = rig.asset.animations[arc];
    const float root = gp::root_travel(a, 0, a.duration()).z;
    GP_CHECK(travelled > root * 0.95f);
    GP_CHECK(travelled / a.duration() >= hero.loop_speed(0) * 0.99f);
    GP_CHECK(rig.saw("S_RUNL") && rig.names.back() == "S_RUNL");
    GP_CHECK(hero.status().state == gp::HeroState::Move);
    GP_CHECK(rig.actor.transform.position.z - start.z > root);
}

GP_TEST(integration_hero_falls_like_the_original) {
    for (const float height : {100.0f, 300.0f, 400.0f, 600.0f, 1000.0f}) {
        Rig rig;
        if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
        rig.world.boxes.push_back(Box{{-300, 0, -300}, {300, height, 100}});
        gp::HeroController hero(rig.asset, rig.vfs, human_movement());
        rig.actor.transform.position = gp::Vec3{0, height + 50.0f, 0};
        hero.place(rig.actor, rig.world, 0);
        GP_REQUIRE(std::fabs(rig.actor.transform.position.y - height) < 0.5f);
        const float dt = 1.0f / 60.0f;
        for (int i = 0; i < 300 && hero.status().state != gp::HeroState::Fall; ++i) rig.run(hero, forward(), dt, dt);
        rig.run(hero, idle(), 4.0f, dt);
        if (height > 450.0f) {
            GP_CHECK(rig.names.back() == "S_FALLEN");
            rig.run(hero, forward(false), dt, dt);
            rig.run(hero, idle(), 3.0f, dt);
        }
        GP_CHECK(rig.saw("S_FALLDN"));
        GP_CHECK(std::fabs(rig.actor.transform.position.y) < 0.5f);
        GP_CHECK(std::fabs(hero.status().last_landing - height) < 1.0f);
        if (height > 450.0f) {
            GP_CHECK(hero.status().hard_landing);
            GP_CHECK(rig.saw("S_FALL") && rig.saw("T_FALL_2_FALLEN") && rig.saw("T_FALLEN_2_STAND"));
            GP_CHECK(hero.status().falls == 1);
            GP_CHECK(std::fabs(hero.status().fall_damage - (height + 50.0f - 500.0f) * 0.01f * 20.0f) < 0.5f);
        } else {
            GP_CHECK(!hero.status().hard_landing);
            GP_CHECK(!rig.saw("S_FALL") && !rig.saw("T_FALL_2_FALLEN"));
            GP_CHECK(hero.status().falls == 0);
            GP_CHECK(hero.status().fall_damage == 0.0f);
            GP_CHECK(rig.saw("T_FALLDN_2_STAND") && !rig.saw("T_FALLDN_2_RUNL"));
        }
        GP_CHECK(rig.names.back() == "S_WALK" || rig.names.back() == "S_RUN");
    }
}

GP_TEST(integration_hero_climbs_stairs_without_sinking) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    for (int i = 0; i < 8; ++i) {
        const float z = 150.0f + 40.0f * float(i);
        rig.world.boxes.push_back(Box{{-200, 0, z}, {200, 30.0f * float(i + 1), 2000}});
    }
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    bool sank = false;
    bool fell = false;
    rig.run(hero, forward(false), 6.0f, 1.0f / 60.0f, [&] {
        const gp::Vec3& p = rig.actor.transform.position;
        if (p.y < rig.world.floor_at(p.x, p.z, p.y + 60.0f) - 1.0f) sank = true;
        if (hero.status().state == gp::HeroState::Fall) fell = true;
    });
    GP_CHECK(!sank);
    GP_CHECK(!fell);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - 240.0f) < 0.5f);
    GP_CHECK(rig.actor.transform.position.z > 470.0f);
}

GP_TEST(integration_hero_stops_at_walls) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-500, 0, 300}, {500, 600, 340}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    rig.run(hero, forward(), 3.0f, 1.0f / 60.0f);
    GP_CHECK(rig.actor.transform.position.z < 300.0f - rig.asset.hierarchy.bbox.max.z + 1.0f);
    GP_CHECK(rig.actor.transform.position.z > 200.0f);
}

GP_TEST(integration_hero_climbs_ledges_by_height) {
    struct Case {
        float height;
        gp::HeroLedgeKind kind;
        const char* animation;
    };
    for (const Case& c : {Case{90, gp::HeroLedgeKind::Low, "S_JUMPUPLOW"}, Case{180, gp::HeroLedgeKind::Mid, "S_JUMPUPMID"},
                          Case{320, gp::HeroLedgeKind::Hang, "S_HANG"}}) {
        Rig rig;
        if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
        rig.world.boxes.push_back(Box{{-300, 0, 60}, {300, c.height, 600}});
        gp::HeroController hero(rig.asset, rig.vfs, human_movement());
        hero.place(rig.actor, rig.world, 0);
        const gp::HeroLedge ledge = hero.find_ledge(rig.actor, rig.world);
        GP_CHECK(ledge.kind == c.kind);
        GP_CHECK(std::fabs(ledge.height - c.height) < 0.5f);
        gp::HeroInput jump = idle();
        jump.jump = true;
        rig.run(hero, jump, 1.0f / 60.0f, 1.0f / 60.0f);
        rig.run(hero, idle(), 2.0f, 1.0f / 60.0f);
        GP_CHECK(rig.saw(c.animation));
        if (c.kind == gp::HeroLedgeKind::Hang) GP_CHECK(rig.saw("T_HANG_2_STAND"));
        rig.run(hero, idle(), 0.5f, 1.0f / 60.0f);
        GP_CHECK(std::fabs(rig.actor.transform.position.y - c.height) < 0.5f);
        GP_CHECK(rig.actor.transform.position.z > 60.0f);
        GP_CHECK(hero.status().grounded);
    }
}

GP_TEST(integration_hero_turns_toward_move) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const int32_t turn_right = rig.asset.find_animation("T_RUNTURNR");
    GP_REQUIRE(turn_right >= 0);
    gp::HeroInput input = idle();
    input.move = gp::Vec2{1, 0};
    bool leaned = false;
    rig.run(hero, input, 0.4f, 1.0f / 60.0f, [&] {
        if (rig.actor.overlay == turn_right) leaned = true;
    });
    GP_CHECK(leaned);
    GP_CHECK(std::fabs(hero.yaw() - 1.5707963f) < 0.1f);
    rig.run(hero, input, 2.0f, 1.0f / 60.0f);
    GP_CHECK(std::fabs(hero.yaw() - 1.5707963f) < 0.05f);
    GP_CHECK(rig.saw("S_RUNL"));
    GP_CHECK(rig.actor.transform.position.x > 300.0f);
    GP_CHECK(std::fabs(rig.actor.transform.position.z) < 120.0f);
    GP_CHECK(rig.actor.overlay != turn_right);
}

GP_TEST(integration_hero_strafes_and_backs_with_look) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    gp::HeroInput input = idle();
    input.look = true;
    input.look_yaw = 0;
    input.move = gp::Vec2{1, 0};
    rig.run(hero, input, 1.0f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("T_RUNSTRAFER"));
    GP_CHECK(std::fabs(hero.yaw()) < 0.01f);
    GP_CHECK(rig.actor.transform.position.x > 200.0f);
    GP_CHECK(std::fabs(rig.actor.transform.position.z) < 20.0f);
    const gp::Vec3 start = rig.actor.transform.position;
    input.move = gp::Vec2{0, -1};
    input.run = false;
    rig.run(hero, input, 1.5f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("S_WALKBL"));
    GP_CHECK(std::fabs(hero.yaw()) < 0.01f);
    GP_CHECK(rig.actor.transform.position.z < start.z - 100.0f);
    input.move = gp::Vec2{0, 0};
    input.look_yaw = 1.0f;
    rig.run(hero, input, 1.0f, 1.0f / 60.0f);
    GP_CHECK(std::fabs(hero.yaw() - 1.0f) < 0.05f);
}


GP_TEST(integration_hero_wades_then_swims_by_depth) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 300.0f;
    rig.world.boxes.push_back(Box{{-600, 0, -600}, {600, surface, 200}});
    rig.world.boxes.push_back(Box{{-600, 0, 200}, {600, surface - 90.0f, 500}});
    rig.world.boxes.push_back(Box{{-600, 0, 500}, {600, 20, 2000}});
    rig.world.pools.push_back(Box{{-600, 0, 150}, {600, surface, 2000}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    rig.actor.transform.position = gp::Vec3{0, surface + 50.0f, 0};
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Stand);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - surface) < 1.0f);
    GP_CHECK(hero.loop_speed(3) > 140.0f);

    bool waded = false;
    bool swam = false;
    rig.run(hero, forward(), 5.0f, 1.0f / 60.0f, [&] {
        if (rig.asset.animations[rig.actor.animation].name == "S_WALKWL") waded = true;
        if (hero.status().state == gp::HeroState::Swim) swam = true;
    });
    GP_CHECK(waded);
    GP_CHECK(swam);
    GP_CHECK(rig.saw("S_WALKWL"));
    GP_CHECK(rig.saw("S_SWIMF"));
    GP_CHECK(rig.first("S_WALKWL") < rig.first("S_SWIMF"));
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
    GP_CHECK(!hero.status().grounded);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - surface) < 1.0f);
}

GP_TEST(integration_hero_swims_at_root_motion_speed) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 400.0f;
    rig.world.pools.push_back(Box{{-900, 0, -900}, {900, surface, 3000}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Swim);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - surface) < 1.0f);
    GP_CHECK(std::fabs(hero.swim_speed() - 233.0f) < 5.0f);
    GP_CHECK(std::fabs(hero.dive_speed() - 214.0f) < 5.0f);
    GP_CHECK(hero.status().water_depth > 140.0f);
    GP_CHECK(std::fabs(hero.status().water_surface - surface) < 1.0f);

    const float dt = 1.0f / 60.0f;
    rig.run(hero, forward(), 1.0f, dt);
    GP_REQUIRE(rig.asset.animations[rig.actor.animation].name == "S_SWIMF");
    const gp::Vec3 start = rig.actor.transform.position;
    rig.run(hero, forward(), 1.2f, dt);
    const float speed = (rig.actor.transform.position.z - start.z) / 1.2f;
    GP_CHECK(std::fabs(speed - hero.swim_speed()) < hero.swim_speed() * 0.02f);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - surface) < 1.0f);

    rig.run(hero, idle(), 1.5f, dt);
    GP_CHECK(rig.names.back() == "S_SWIM");
    gp::HeroInput back = idle();
    back.move = gp::Vec2{0, -1};
    back.look = true;
    const float before = rig.actor.transform.position.z;
    rig.run(hero, back, 2.0f, dt);
    GP_CHECK(rig.saw("S_SWIMB"));
    GP_CHECK(rig.actor.transform.position.z < before - 100.0f);
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
}

GP_TEST(integration_hero_dives_like_gothic_classic) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 3000.0f;
    const float level = surface;
    rig.world.pools.push_back(Box{{-2000, 0, -2000}, {2000, surface, 4000}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Swim);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - level) < 1.0f);
    const float dt = 1.0f / 60.0f;

    gp::HeroInput look_down = forward();
    look_down.look = true;
    look_down.look_pitch = -0.6f;
    rig.run(hero, look_down, 1.5f, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Swim);

    gp::HeroInput press = idle();
    press.dive = true;
    rig.run(hero, press, dt, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Dive);
    GP_CHECK(rig.saw("T_SWIM_2_DIVE") || rig.saw("T_SWIMF_2_DIVE"));
    rig.run(hero, press, 1.0f, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Dive);
    const float entered = rig.actor.transform.position.y;

    gp::HeroInput steer = idle();
    const float pitch = 0.5f;
    steer.look_pitch = -pitch;
    rig.run(hero, steer, 1.0f, dt);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - entered) < 5.0f);
    GP_CHECK(std::fabs(hero.status().dive_pitch + pitch) < 0.01f);
    gp::HeroInput fast = idle();
    fast.look_pitch = pitch;
    rig.run(hero, fast, dt, dt);
    GP_CHECK(std::fabs(hero.status().dive_pitch - (-pitch + 1.5708f * dt)) < 0.01f);
    rig.run(hero, steer, 0.5f, dt);
    GP_CHECK(std::fabs(hero.status().dive_pitch + pitch) < 0.01f);
    gp::HeroInput ahead = forward();
    ahead.look_pitch = -pitch;
    rig.run(hero, ahead, 1.5f, dt);
    GP_CHECK(rig.saw("S_DIVEF"));
    const gp::Vec3 before = rig.actor.transform.position;
    rig.run(hero, ahead, 1.0f, dt);
    const gp::Vec3 after = rig.actor.transform.position;
    const float travelled = std::sqrt((after.x - before.x) * (after.x - before.x) +
                                      (after.y - before.y) * (after.y - before.y) +
                                      (after.z - before.z) * (after.z - before.z));
    GP_CHECK(std::fabs(travelled - hero.dive_speed()) < hero.dive_speed() * 0.05f);
    GP_CHECK(std::fabs((before.y - after.y) - hero.dive_speed() * std::sin(pitch)) < 15.0f);
    GP_CHECK(after.y < entered - 200.0f);

    gp::HeroInput limit = idle();
    limit.look_pitch = -1.5f;
    rig.run(hero, limit, 2.0f, dt);
    GP_CHECK(std::fabs(hero.status().dive_pitch + 80.0f * 3.14159265f / 180.0f) < 0.01f);
    limit.look_pitch = 0.05f;
    rig.run(hero, limit, 1.5f, dt);
    GP_CHECK(hero.status().dive_pitch > 0.0f);

    gp::HeroInput rest = idle();
    rest.look_pitch = -pitch;
    rig.run(hero, rest, 3.0f, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Dive);
    GP_CHECK(rig.names.back() == "S_DIVE");
    const float hovering = rig.actor.transform.position.y;
    rig.run(hero, rest, 2.0f, dt);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - hovering) < 5.0f);

    gp::HeroInput up = idle();
    up.look_pitch = -pitch;
    up.surface = true;
    for (int i = 0; i < 60 * 10 && hero.status().state == gp::HeroState::Dive; ++i) rig.run(hero, up, dt, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
    rig.run(hero, idle(), 1.0f, dt);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - level) < 1.0f);
    GP_CHECK(hero.status().dived == 0);
}

GP_TEST(integration_hero_breath_runs_out_under_water) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.pools.push_back(Box{{-2000, 0, -2000}, {2000, 3000, 4000}});
    gp::GuildMovement movement = human_movement();
    movement.dive_damage_interval = 100;
    gp::HeroController hero(rig.asset, rig.vfs, movement);
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;
    rig.run(hero, idle(), 0.5f, dt);
    GP_CHECK(std::fabs(hero.status().breath - 30.0f) < 0.01f);
    GP_CHECK(hero.status().breath_max == 30.0f);
    gp::HeroInput press = idle();
    press.dive = true;
    rig.run(hero, press, dt, dt);
    GP_REQUIRE(hero.status().state == gp::HeroState::Dive);
    rig.run(hero, idle(), 20.0f, dt);
    GP_CHECK(std::fabs(hero.status().breath - 10.0f) < 0.1f);
    GP_CHECK(hero.status().drown_hits == 0);
    rig.run(hero, idle(), 10.5f, dt);
    GP_CHECK(hero.status().breath == 0.0f);
    rig.run(hero, idle(), 2.0f, dt);
    GP_CHECK(hero.status().drown_hits >= 18 && hero.status().drown_hits <= 22);
    const uint32_t hits = hero.status().drown_hits;
    hero.drown(rig.actor);
    GP_CHECK(hero.status().dead);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "T_DIVE_2_DROWNED");
    const float died_at = rig.actor.transform.position.y;
    rig.run(hero, idle(), 1.0f, dt);
    GP_CHECK(hero.status().drown_hits == hits);
    rig.run(hero, idle(), 3.0f, dt);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_DROWNED");
    GP_CHECK(std::fabs(rig.actor.transform.position.y - (died_at - 32.0f)) < 3.0f);

    Rig refill;
    refill.vfs.mount_game(std::getenv("GP_GAME_DIR_G2"));
    refill.asset = rig.asset;
    refill.world.pools.push_back(Box{{-2000, 0, -2000}, {2000, 3000, 4000}});
    gp::HeroController swimmer(refill.asset, refill.vfs, movement);
    swimmer.place(refill.actor, refill.world, 0);
    refill.run(swimmer, press, dt, dt);
    refill.run(swimmer, idle(), 10.0f, dt);
    GP_CHECK(std::fabs(swimmer.status().breath - 20.0f) < 0.1f);
    gp::HeroInput up = idle();
    up.surface = true;
    for (int i = 0; i < 60 * 10 && swimmer.status().state == gp::HeroState::Dive; ++i) refill.run(swimmer, up, dt, dt);
    GP_REQUIRE(swimmer.status().state == gp::HeroState::Swim);
    const float back = swimmer.status().breath;
    refill.run(swimmer, idle(), 2.0f, dt);
    GP_CHECK(std::fabs(swimmer.status().breath - std::min(30.0f, back + 4.0f)) < 0.1f);
    swimmer.kill(refill.actor, 0);
    GP_CHECK(swimmer.status().dead);
    GP_CHECK(refill.asset.animations[refill.actor.animation].name == "T_DIVE_2_DROWNED");
}

GP_TEST(integration_hero_leaves_the_water_on_a_rising_bottom) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 300.0f;
    rig.world.boxes.push_back(Box{{-600, 0, -900}, {600, 20, 300}});
    for (int i = 0; i < 10; ++i) {
        const float z = 300.0f + 60.0f * float(i);
        rig.world.boxes.push_back(Box{{-600, 0, z}, {600, 20.0f + 35.0f * float(i + 1), z + 60.0f}});
    }
    rig.world.boxes.push_back(Box{{-600, 0, 900}, {600, 370, 3000}});
    rig.world.pools.push_back(Box{{-600, 0, -900}, {600, surface, 880}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Swim);
    rig.run(hero, forward(), 6.0f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("S_SWIMF"));
    GP_CHECK(rig.saw("S_WALKWL"));
    GP_CHECK(rig.first("S_SWIMF") < rig.first("S_WALKWL"));
    GP_CHECK(hero.status().grounded);
    GP_CHECK(hero.status().state != gp::HeroState::Swim && hero.status().state != gp::HeroState::Dive);
    GP_CHECK(rig.actor.transform.position.z > 600.0f);
    GP_CHECK(rig.actor.transform.position.y > surface - 155.0f);
}

GP_TEST(integration_hero_climbs_out_of_the_water_onto_a_high_bank) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 400.0f;
    const float level = surface;
    const float bank = level + 280.0f;
    rig.world.boxes.push_back(Box{{-600, 0, -900}, {600, 20, 60}});
    rig.world.boxes.push_back(Box{{-600, 0, 60}, {600, bank, 3000}});
    rig.world.pools.push_back(Box{{-600, 0, -900}, {600, surface, 60}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Swim);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - level) < 1.0f);
    const gp::HeroLedge ledge = hero.find_ledge(rig.actor, rig.world);
    GP_REQUIRE(ledge.kind == gp::HeroLedgeKind::Hang);
    const float dt = 1.0f / 60.0f;
    gp::HeroInput press = idle();
    press.dive = true;
    rig.run(hero, press, dt, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Hang);
    GP_CHECK(rig.saw("T_SWIM_2_HANG"));
    GP_REQUIRE(hero.status().state == gp::HeroState::Hang);
    rig.run(hero, idle(), 3.0f, dt);
    GP_CHECK(rig.saw("T_HANG_2_STAND"));
    GP_CHECK(rig.first("T_HANG_2_STAND") == rig.first("T_SWIM_2_HANG") + 1);
    GP_CHECK(hero.status().grounded);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - bank) < 1.0f);
    GP_CHECK(rig.actor.transform.position.z > 60.0f);
    GP_CHECK(hero.status().water_depth == 0);
}

GP_TEST(integration_hero_falling_into_deep_water_dives) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 400.0f;
    const float level = surface;
    rig.world.boxes.push_back(Box{{-600, 0, -900}, {600, 900, 100}});
    rig.world.boxes.push_back(Box{{-600, 0, 100}, {600, 20, 3000}});
    rig.world.pools.push_back(Box{{-600, 0, 100}, {600, surface, 3000}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    rig.actor.transform.position = gp::Vec3{0, 950, 0};
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Stand);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - 900.0f) < 1.0f);
    rig.run(hero, forward(), 2.5f, 1.0f / 60.0f);
    GP_CHECK(rig.saw("S_FALLDN"));
    GP_CHECK(rig.saw("S_DIVE"));
    GP_CHECK(rig.first("S_FALLDN") < rig.first("S_DIVE"));
    GP_CHECK(rig.actor.transform.position.y <= level + 1.0f);
    rig.run(hero, idle(), 4.0f, 1.0f / 60.0f);
    GP_CHECK(hero.status().state == gp::HeroState::Dive);
    GP_CHECK(!hero.status().hurt);
    gp::HeroInput up = idle();
    up.surface = true;
    for (int i = 0; i < 600 && hero.status().state == gp::HeroState::Dive; ++i) rig.run(hero, up, 1.0f / 60.0f, 1.0f / 60.0f);
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
    rig.run(hero, idle(), 1.5f, 1.0f / 60.0f);
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
    GP_CHECK(std::fabs(rig.actor.transform.position.y - level) < 1.0f);
}

GP_TEST(integration_hero_steps_onto_low_obstacles_and_stops_at_high_ones) {
    struct Case {
        float height;
        bool climbable;
    };
    for (const Case& c : {Case{40, true}, Case{59, true}, Case{65, false}, Case{100, false}, Case{200, false}}) {
        Rig rig;
        if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
        rig.world.boxes.push_back(Box{{-300, 0, 200}, {300, c.height, 400}});
        gp::HeroController hero(rig.asset, rig.vfs, human_movement());
        hero.place(rig.actor, rig.world, 0);
        GP_REQUIRE(std::fabs(rig.actor.transform.position.y) < 0.5f);
        rig.run(hero, forward(false), 3.0f, 1.0f / 60.0f);
        const gp::Vec3& p = rig.actor.transform.position;
        if (c.climbable) {
            GP_CHECK(std::fabs(p.y - c.height) < 0.5f);
            GP_CHECK(p.z > 300.0f);
        } else {
            GP_CHECK(std::fabs(p.y) < 0.5f);
            GP_CHECK(p.z < 200.0f);
            GP_CHECK(p.z > 100.0f);
        }
        GP_CHECK(hero.status().grounded);
        GP_CHECK(hero.status().state != gp::HeroState::Fall);
    }
}

GP_TEST(integration_hero_pushed_out_of_an_obstacle_he_starts_inside) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-60, 0, -60}, {60, 90, 60}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    rig.actor.transform.position = gp::Vec3{0, 0, 0};
    rig.run(hero, forward(false), 2.0f, 1.0f / 60.0f);
    const gp::Vec3& p = rig.actor.transform.position;
    const bool inside_footprint = p.x > -60.0f && p.x < 60.0f && p.z > -60.0f && p.z < 60.0f;
    GP_CHECK(!inside_footprint || p.y >= 90.0f);
    GP_CHECK(hero.status().grounded);
    GP_CHECK(hero.status().state != gp::HeroState::Fall);
}

GP_TEST(integration_hero_keeps_swimming_while_the_stick_jitters) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    const float surface = 3000.0f;
    rig.world.pools.push_back(Box{{-4000, 0, -4000}, {4000, surface, 4000}});
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(hero.status().state == gp::HeroState::Swim);
    const float dt = 1.0f / 60.0f;
    rig.run(hero, forward(), 1.0f, dt);
    GP_REQUIRE(rig.asset.animations[rig.actor.animation].name == "S_SWIMF");

    const size_t before = rig.names.size();
    gp::HeroInput input = forward();
    for (int i = 0; i < 180; ++i) {
        const float wobble = (i % 2) ? 0.08f : 0.32f;
        input.move = gp::Vec2{0, wobble};
        rig.run(hero, input, dt, dt);
    }
    GP_CHECK(hero.status().state == gp::HeroState::Swim);
    GP_CHECK(rig.names.size() - before <= 2);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_SWIMF");
}

GP_TEST(integration_hero_fits_through_a_door_but_not_a_narrow_gap) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    const float half = hero.half_width();
    GP_CHECK(half > 30.0f);
    const float dt = 1.0f / 60.0f;

    auto walk_through = [&](float gap, bool& halted) {
        Rig run;
        run.vfs.mount_game(std::getenv("GP_GAME_DIR_G2"));
        run.asset = rig.asset;
        run.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
        run.world.boxes.push_back(Box{{-1000, 100, 200}, {-gap * 0.5f, 400, 260}});
        run.world.boxes.push_back(Box{{gap * 0.5f, 100, 200}, {1000, 400, 260}});
        run.actor.transform.position = gp::Vec3{0, 120, 0};
        gp::HeroController walker(run.asset, run.vfs, human_movement());
        walker.place(run.actor, run.world, 0);
        halted = false;
        run.run(walker, forward(), 2.0f, dt, [&] {
            const float z = run.actor.transform.position.z;
            if (z > 100.0f && z < 260.0f && walker.status().state == gp::HeroState::Stand) halted = true;
        });
        return run.actor.transform.position.z;
    };

    bool halted = false;
    GP_CHECK(walk_through(140.0f, halted) > 300.0f);
    GP_CHECK(!halted);
    const float side_ray = 0.4f * (rig.asset.hierarchy.bbox.max.x - rig.asset.hierarchy.bbox.min.x);
    const float narrow = 2.0f * half - 20.0f;
    GP_REQUIRE(narrow < 2.0f * side_ray);
    walk_through(narrow, halted);
    GP_CHECK(halted);
}

GP_TEST(integration_hero_jumping_does_not_pass_through_a_thin_floor) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.world.boxes.push_back(Box{{-4000, 0, 300}, {4000, 300, 4000}});
    rig.world.boxes.push_back(Box{{-4000, 360, 150}, {4000, 390, 4000}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_REQUIRE(std::fabs(rig.actor.transform.position.y - 100.0f) < 1.0f);
    const float dt = 1.0f / 60.0f;
    gp::HeroInput input = forward();
    rig.run(hero, input, 0.3f, dt);
    input.jump = true;
    rig.run(hero, input, dt, dt);
    input.jump = false;
    rig.run(hero, input, 1.5f, dt);
    const gp::Vec3 p = rig.actor.transform.position;
    GP_CHECK(p.y >= 99.0f);
    GP_CHECK(p.z < 300.0f || p.y >= 299.0f);
    GP_CHECK(hero.status().state != gp::HeroState::Fall);
}

GP_TEST(integration_hero_keeps_running_while_the_camera_spins) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;
    rig.run(hero, forward(), 1.0f, dt);
    GP_REQUIRE(rig.asset.animations[rig.actor.animation].name == "S_RUNL");
    float facing = 0;
    float advanced = 0;
    float travelled = 0;
    for (int i = 0; i < 180; ++i) {
        facing += 9.0f * 3.14159265f / 180.0f;
        gp::HeroInput input;
        input.run = true;
        input.facing = facing;
        input.look_yaw = facing;
        input.move = gp::Vec2{std::sin(facing), std::cos(facing)};
        const float before = rig.actor.animation_time;
        const gp::Vec3 was = rig.actor.transform.position;
        rig.run(hero, input, dt, dt);
        advanced += std::max(0.0f, rig.actor.animation_time - before);
        travelled += std::hypot(rig.actor.transform.position.x - was.x, rig.actor.transform.position.z - was.z);
    }
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_RUNL");
    GP_CHECK(advanced > 2.5f);
    GP_CHECK(travelled > 800.0f);
    GP_CHECK(rig.actor.overlay < 0);
}

GP_TEST(integration_hero_does_not_grab_a_shallow_ledge) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-2000, 0, -2000}, {2000, 100, 2000}});
    rig.world.boxes.push_back(Box{{-2000, 100, 70}, {2000, 800, 2000}});
    rig.world.boxes.push_back(Box{{-2000, 400, 70}, {2000, 410, 95}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    GP_CHECK(hero.find_ledge(rig.actor, rig.world).kind == gp::HeroLedgeKind::None);
    rig.world.boxes[1] = Box{{-2000, 100, 70}, {2000, 400, 2000}};
    rig.world.boxes.pop_back();
    GP_CHECK(hero.find_ledge(rig.actor, rig.world).kind == gp::HeroLedgeKind::Hang);
}

GP_TEST(integration_hero_draws_and_sheathes_a_sword) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    hero.set_weapons(gp::WeaponMode::Melee1H, gp::WeaponMode::Bow);
    const float dt = 1.0f / 60.0f;
    gp::HeroInput draw = idle();
    draw.draw_melee = true;
    rig.run(hero, draw, dt, dt);
    GP_CHECK(hero.status().state == gp::HeroState::ChangeWeapon);
    rig.run(hero, idle(), 1.5f, dt);
    GP_CHECK(hero.weapon() == gp::WeaponMode::Melee1H);
    GP_CHECK(rig.saw("T_RUN_2_1H") && rig.saw("T_1H_2_1HRUN"));
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_1HRUN");
    GP_CHECK(hero.status().state == gp::HeroState::Stand);

    rig.run(hero, forward(), 1.0f, dt);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_1HRUNL");
    GP_CHECK(hero.loop_speed(0) > 300.0f);
    rig.run(hero, idle(), 0.6f, dt);

    rig.run(hero, draw, dt, dt);
    rig.run(hero, idle(), 1.5f, dt);
    GP_CHECK(hero.weapon() == gp::WeaponMode::None);
    GP_CHECK(rig.saw("T_1HRUN_2_1H") && rig.saw("T_1H_2_RUN"));
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_RUN");
}

GP_TEST(integration_hero_sidesteps_only_in_the_fight_stance) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    hero.set_weapons(gp::WeaponMode::Melee1H, gp::WeaponMode::Bow);
    const float dt = 1.0f / 60.0f;
    bool strafed = false;
    auto watch = [&] { strafed = strafed || hero.status().state == gp::HeroState::Strafe; };
    auto sideways = [&](bool stance) {
        gp::HeroInput side = idle();
        side.facing = hero.yaw();
        side.move = gp::Vec2{std::cos(side.facing), -std::sin(side.facing)};
        side.lock_target = stance;
        return side;
    };
    rig.run(hero, sideways(true), 1.0f, dt, watch);
    GP_CHECK(!strafed);
    rig.run(hero, idle(), 0.8f, dt);

    gp::HeroInput draw = idle();
    draw.draw_melee = true;
    rig.run(hero, draw, dt, dt);
    rig.run(hero, idle(), 1.5f, dt);
    GP_REQUIRE(hero.weapon() == gp::WeaponMode::Melee1H);
    rig.run(hero, sideways(false), 1.0f, dt, watch);
    GP_CHECK(!strafed);
    GP_CHECK(hero.status().state == gp::HeroState::Move);
    rig.run(hero, idle(), 0.8f, dt);
    rig.run(hero, sideways(true), 0.6f, dt, watch);
    GP_CHECK(strafed);
    rig.run(hero, idle(), 0.8f, dt);

    auto angle = [](float a, float b) { return std::fabs(std::remainder(a - b, 6.2831853f)); };
    const gp::Vec3 at = rig.actor.transform.position;
    const float start = hero.yaw();
    const float aside = start + 1.4f;
    gp::HeroInput stance = idle();
    stance.lock_target = true;
    stance.has_target = true;
    stance.target = gp::Vec3{at.x + 300 * std::sin(aside), at.y, at.z + 300 * std::cos(aside)};
    stance.target_reach = 110;
    rig.run(hero, stance, 2.0f, dt);
    GP_CHECK(angle(hero.yaw(), aside) < 0.15f);

    const gp::Vec3 here = rig.actor.transform.position;
    const float behind = hero.yaw() + 2.0f;
    gp::HeroInput attack = idle();
    attack.attack = true;
    attack.has_target = true;
    attack.target = gp::Vec3{here.x + 150 * std::sin(behind), here.y, here.z + 150 * std::cos(behind)};
    attack.target_reach = 110;
    rig.run(hero, attack, dt, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Attack);
    GP_CHECK(angle(hero.yaw(), behind) < 0.05f);
    rig.run(hero, idle(), 1.5f, dt);

    const float before = hero.yaw();
    const float far = before + 2.0f;
    attack.target = gp::Vec3{here.x + 600 * std::sin(far), here.y, here.z + 600 * std::cos(far)};
    rig.run(hero, attack, dt, dt);
    GP_CHECK(angle(hero.yaw(), before) < 0.05f);
}

GP_TEST(integration_hero_attacks_with_the_combo_window) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    hero.set_weapons(gp::WeaponMode::Melee1H, gp::WeaponMode::Bow);
    hero.set_weapon(rig.actor, gp::WeaponMode::Melee1H);
    const float dt = 1.0f / 60.0f;

    gp::HeroInput attack = idle();
    attack.attack = true;
    std::vector<float> hits;
    float time = 0;
    auto record = [&] {
        time += dt;
        if (hero.status().attack_hit) hits.push_back(time);
    };
    rig.run(hero, attack, dt, dt, record);
    GP_CHECK(hero.status().state == gp::HeroState::Attack);
    GP_CHECK(rig.saw("S_1HATTACK"));
    GP_CHECK(hero.attack().swings.size() == 2);
    GP_CHECK(hero.attack().limb == "ZS_RIGHTHAND");
    rig.run(hero, idle(), 0.6f, dt, record);
    rig.run(hero, attack, dt, dt, record);
    rig.run(hero, idle(), 1.4f, dt, record);
    GP_REQUIRE(hits.size() == 2);
    GP_CHECK(std::fabs(hits[0] - 0.205f) < 0.05f);
    GP_CHECK(std::fabs(hits[1] - 0.83f) < 0.08f);
    GP_CHECK(hero.status().state == gp::HeroState::Stand);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "S_1HRUN");

    hits.clear();
    time = 0;
    rig.run(hero, attack, dt, dt, record);
    rig.run(hero, idle(), 0.2f, dt, record);
    rig.run(hero, attack, dt, dt, record);
    rig.run(hero, idle(), 0.4f, dt, record);
    rig.run(hero, attack, dt, dt, record);
    rig.run(hero, idle(), 1.2f, dt, record);
    GP_CHECK(hits.size() == 1);
    GP_CHECK(hero.status().state == gp::HeroState::Stand);

    gp::HeroInput left = idle();
    left.attack_left = true;
    rig.run(hero, left, 0.2f, dt);
    GP_CHECK(rig.saw("T_1HATTACKL"));
    GP_CHECK(hero.status().state == gp::HeroState::Attack);
}

GP_TEST(integration_hero_parries_inside_the_window) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    hero.set_weapons(gp::WeaponMode::Melee1H, gp::WeaponMode::Bow);
    hero.set_weapon(rig.actor, gp::WeaponMode::Melee1H);
    const float dt = 1.0f / 60.0f;
    gp::HeroInput parry = idle();
    parry.parry = true;
    bool blocked = false;
    rig.run(hero, parry, 0.3f, dt, [&] {
        if (hero.parrying()) blocked = true;
    });
    GP_CHECK(rig.saw("T_1HPARADE_0"));
    GP_CHECK(blocked);
    GP_CHECK(hero.status().state == gp::HeroState::Parry);
    rig.run(hero, parry, 1.0f, dt);
    GP_CHECK(rig.saw("T_1HPARADE_0_A2"));
    rig.run(hero, idle(), 1.0f, dt);
    GP_CHECK(!hero.parrying());
    GP_CHECK(hero.status().state == gp::HeroState::Stand);
}

GP_TEST(integration_hero_reacts_to_hits_and_dies) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;
    rig.run(hero, forward(), 0.5f, dt);

    hero.hurt(rig.actor, 3.14159265f, false);
    GP_CHECK(rig.actor.overlay >= 0);
    GP_CHECK(rig.asset.animations[rig.actor.overlay].name == "T_GOTHIT");
    GP_CHECK(hero.status().state == gp::HeroState::Move);

    hero.hurt(rig.actor, 3.14159265f, true);
    GP_CHECK(hero.status().state == gp::HeroState::Stumble);
    GP_CHECK(rig.asset.animations[rig.actor.animation].name == "T_STUMBLEB");
    GP_CHECK(hero.busy());
    rig.run(hero, idle(), 1.0f, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Stand);

    hero.knock_out(rig.actor, 0.0f);
    GP_CHECK(hero.status().state == gp::HeroState::Unconscious);
    GP_CHECK(hero.status().down);
    rig.run(hero, forward(), 1.0f, dt);
    GP_CHECK(hero.status().state == gp::HeroState::Unconscious);

    Rig dying;
    dying.vfs.mount_game(std::getenv("GP_GAME_DIR_G2"));
    dying.asset = rig.asset;
    gp::HeroController other(dying.asset, dying.vfs, human_movement());
    other.place(dying.actor, dying.world, 0);
    other.kill(dying.actor, 3.14159265f);
    GP_CHECK(other.status().state == gp::HeroState::Dead);
    GP_CHECK(other.status().dead);
    GP_CHECK(dying.asset.animations[dying.actor.animation].name == "T_DEADB");
    dying.run(other, forward(), 4.0f, dt);
    GP_CHECK(dying.asset.animations[dying.actor.animation].name == "S_DEADB");
    GP_CHECK(std::fabs(dying.actor.transform.position.z) < 50.0f);
}

GP_TEST(integration_hero_walks_to_a_goal_and_turns_to_face_it) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;

    gp::HeroWalk walk;
    walk.goal = gp::Vec3{0, 100, 600};
    walk.stop_distance = 60.0f;
    walk.face = true;
    walk.face_yaw = -1.5707963f;
    hero.walk_to(walk);
    GP_CHECK(hero.walking());
    GP_CHECK(hero.status().walking);

    int arrived = 0;
    int stuck = 0;
    float time = 0;
    bool walked = false;
    for (int i = 0; i < 60 * 12 && hero.walking(); ++i) {
        hero.update(rig.actor, idle(), rig.world, dt);
        time += dt;
        if (hero.status().arrived) ++arrived;
        if (hero.status().stuck) ++stuck;
        if (rig.asset.animations[rig.actor.animation].name == "S_WALKL") walked = true;
    }
    GP_CHECK(arrived == 1);
    GP_CHECK(stuck == 0);
    GP_CHECK(walked);
    GP_CHECK(!hero.walking() && !hero.status().walking);
    const gp::Vec3 p = rig.actor.transform.position;
    GP_CHECK(std::hypot(p.x - walk.goal.x, p.z - walk.goal.z) <= walk.stop_distance);
    GP_CHECK(std::fabs(std::remainder(walk.face_yaw - hero.yaw(), 2.0f * 3.14159265f)) < 0.12f);
    GP_CHECK(time > 3.0f && time < 8.0f);

    hero.update(rig.actor, idle(), rig.world, dt);
    GP_CHECK(!hero.status().arrived);
}

GP_TEST(integration_hero_walks_around_an_obstacle_and_gives_up_behind_a_wall) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.world.boxes.push_back(Box{{-120, 100, 280}, {120, 400, 420}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;

    gp::HeroWalk walk;
    walk.goal = gp::Vec3{0, 100, 700};
    walk.run = true;
    hero.walk_to(walk);
    bool arrived = false;
    for (int i = 0; i < 60 * 15 && hero.walking(); ++i) {
        hero.update(rig.actor, idle(), rig.world, dt);
        if (hero.status().arrived) arrived = true;
    }
    GP_CHECK(arrived);
    GP_CHECK(rig.actor.transform.position.z > 600.0f);

    Rig walled;
    walled.vfs.mount_game(std::getenv("GP_GAME_DIR_G2"));
    walled.asset = rig.asset;
    walled.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    walled.world.boxes.push_back(Box{{-4000, 100, 280}, {4000, 600, 420}});
    walled.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController blocked(walled.asset, walled.vfs, human_movement());
    blocked.place(walled.actor, walled.world, 0);
    blocked.walk_to(walk);
    int stuck = 0;
    float time = 0;
    for (int i = 0; i < 60 * 15 && blocked.walking(); ++i) {
        blocked.update(walled.actor, idle(), walled.world, dt);
        time += dt;
        if (blocked.status().stuck) ++stuck;
    }
    GP_CHECK(stuck == 1);
    GP_CHECK(!blocked.walking());
    GP_CHECK(time < 12.0f);
    GP_CHECK(walled.actor.transform.position.z < 280.0f);
}

GP_TEST(integration_hero_walks_on_until_he_sees_the_goal) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.world.boxes.push_back(Box{{-60, 100, 150}, {60, 260, 170}});
    rig.actor.transform.position = gp::Vec3{0, 120, 100};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;

    gp::HeroWalk walk;
    walk.goal = gp::Vec3{0, 100, 190};
    walk.sight = gp::Vec3{0, 195, 190};
    walk.sight_needed = true;
    walk.stop_distance = 100.0f;
    hero.walk_to(walk);
    bool arrived = false;
    bool stuck = false;
    for (int i = 0; i < 60 * 8 && hero.walking(); ++i) {
        hero.update(rig.actor, idle(), rig.world, dt);
        arrived = arrived || hero.status().arrived;
        stuck = stuck || hero.status().stuck;
    }
    GP_CHECK(arrived);
    GP_CHECK(!stuck);
    const gp::Vec3 p = rig.actor.transform.position;
    GP_CHECK(std::hypot(p.x - walk.goal.x, p.z - walk.goal.z) <= walk.stop_distance);
    GP_CHECK(std::fabs(p.x) > 60.0f || p.z > 170.0f);
}

GP_TEST(integration_hero_walks_up_to_an_item_and_faces_it) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 1.5707963f);
    const float dt = 1.0f / 60.0f;

    gp::HeroWalk walk;
    walk.goal = gp::Vec3{-300, 100, 500};
    walk.stop_distance = 80.0f;
    walk.face_goal = true;
    hero.walk_to(walk);
    bool arrived = false;
    for (int i = 0; i < 60 * 12 && hero.walking(); ++i) {
        hero.update(rig.actor, idle(), rig.world, dt);
        if (hero.status().arrived) arrived = true;
    }
    GP_CHECK(arrived);
    const gp::Vec3 p = rig.actor.transform.position;
    const float left = std::hypot(walk.goal.x - p.x, walk.goal.z - p.z);
    GP_CHECK(left <= walk.stop_distance);
    const float towards = std::atan2(walk.goal.x - p.x, walk.goal.z - p.z);
    GP_CHECK(std::fabs(std::remainder(towards - hero.yaw(), 2.0f * 3.14159265f)) < 0.12f);
}

GP_TEST(integration_hero_walk_yields_to_the_player) {
    Rig rig;
    if (!rig.load()) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    rig.world.boxes.push_back(Box{{-4000, 0, -4000}, {4000, 100, 4000}});
    rig.actor.transform.position = gp::Vec3{0, 120, 0};
    gp::HeroController hero(rig.asset, rig.vfs, human_movement());
    hero.place(rig.actor, rig.world, 0);
    const float dt = 1.0f / 60.0f;
    gp::HeroWalk walk;
    walk.goal = gp::Vec3{0, 100, 900};
    hero.walk_to(walk);
    rig.run(hero, idle(), 0.5f, dt);
    GP_CHECK(hero.walking());
    const float reached = rig.actor.transform.position.z;
    GP_CHECK(reached > 10.0f);

    gp::HeroInput aside = idle();
    aside.move = gp::Vec2{1, 0};
    hero.update(rig.actor, aside, rig.world, dt);
    GP_CHECK(!hero.walking());
    GP_CHECK(!hero.status().arrived && !hero.status().stuck);
    rig.run(hero, aside, 1.0f, dt);
    GP_CHECK(rig.actor.transform.position.x > 50.0f);

    hero.walk_to(walk);
    gp::HeroInput attacking = idle();
    attacking.attack = true;
    hero.update(rig.actor, attacking, rig.world, dt);
    GP_CHECK(!hero.walking());
}
