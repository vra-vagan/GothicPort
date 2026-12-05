#include "gp/npc_ai.h"

#include "gp/animation.h"
#include "gp/light.h"
#include "gp/model.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kReachPosition2 = 10000.0f;
constexpr float kReachSpot2 = 2500.0f;
constexpr float kReachVob2 = 40000.0f;
constexpr float kReachTrail2 = 6400.0f;
constexpr float kRunTimePerCm = 10.0f;
constexpr float kWalkTimePerCm = 20.0f;
constexpr float kFollowTimer = 500.0f;
constexpr float kSightTimer = 500.0f;
constexpr float kTrailTimer = 500.0f;
constexpr float kTrailStep2 = 22500.0f;
constexpr int kTrailLast = 4;
constexpr float kFailurePerMs = 1.0f / 30.0f;
constexpr float kFailureLimit = 100.0f;
constexpr float kOctagonLong = 1.0f - 0.0625f;
constexpr float kOctagonShort = 0.375f;
constexpr float kObstacleAhead = 100.0f;
constexpr float kFootLift = 10.0f;
constexpr float kChasmReach = 100.0f;
constexpr float kChasmDepth = 50.0f;
constexpr float kSideTarget2 = 360000.0f;
constexpr float kSideSelf2 = 160000.0f;
constexpr float kSideSightLift = 100.0f;
constexpr int kSideCone = 90;
constexpr float kSightShare = 0.95f;
constexpr float kSameDirection = 0.05235988f;
constexpr int kTurnFast = 30;
constexpr float kGothic1TurnEase = 10.0f;
constexpr float kWaterSolid = 999999.0f;
constexpr float kMovedByOthers = 0.05f;
constexpr float kLightProbe = 100.0f;
constexpr float kLightReach = 200.0f;
constexpr float kLightStep2 = 225.0f;
constexpr float kBodyHeightRange = 150.0f;
constexpr float kDefaultHeight = 180.0f;
constexpr int kOpenDoorLimit = 4;
constexpr float kMinRoot = 1.0f;

constexpr int kGoFree = 0;
constexpr int kGoDown = 1;
constexpr int kGoBlocked = 2;
constexpr int kGoLedge = 3;
constexpr int kGoChasm = 4;
constexpr int kGoJump = 9;

float wrap(float angle) { return std::remainder(angle, 2.0f * kPi); }

std::array<float, 9> yaw_rotation(float yaw) {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {c, 0, s, 0, 1, 0, -s, 0, c};
}

float flat_distance2(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return dx * dx + dz * dz;
}

float distance2(const Vec3& a, const Vec3& b) {
    const float dy = a.y - b.y;
    return flat_distance2(a, b) + dy * dy;
}

float octagon(float dx, float dz) {
    dx = std::fabs(dx);
    dz = std::fabs(dz);
    return std::max(dx, dz) * kOctagonLong + std::min(dx, dz) * kOctagonShort;
}

float dot_flat(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

}

class NpcSimulation::BodyWorld final : public HeroWorld {
public:
    BodyWorld(const NpcSimulation& simulation, const Agent& agent) : simulation_(simulation), agent_(agent) {}

    bool ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const override {
        HeroRay hit;
        if (!ray(from, Vec3{from.x, from.y - max_drop, from.z}, false, hit)) return false;
        height = hit.point.y;
        normal = hit.normal;
        return true;
    }
    bool blocked(const Vec3& from, const Vec3& to) const override {
        HeroRay hit;
        return ray(from, to, false, hit);
    }
    bool water(const Vec3& at, float& surface) const override { return simulation_.light_->water_surface(at, surface); }
    bool ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const override {
        return ray_parts(from, to, water_hits, true, true, hit);
    }
    bool ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                   HeroRay& hit) const override {
        return simulation_.walk_ray(from, to, water_hits, level, objects, hit);
    }
    void bodies(const Vec3& near, float, std::vector<CharBody>& out) const override {
        simulation_.walk_bodies(agent_, near, out);
    }

private:
    const NpcSimulation& simulation_;
    const Agent& agent_;
};

class NpcSimulation::SolidWaterWorld final : public HeroWorld {
public:
    explicit SolidWaterWorld(const HeroWorld& inner) : inner_(inner) {}

    bool ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const override {
        bool found = inner_.ground(from, max_drop, height, normal);
        float surface = 0;
        const float bottom = found ? height : from.y - max_drop;
        if (inner_.water(Vec3{from.x, bottom + 1.0f, from.z}, surface) && surface > bottom && surface <= from.y) {
            height = surface;
            normal = Vec3{0, 1, 0};
            found = true;
        }
        return found;
    }
    bool blocked(const Vec3& from, const Vec3& to) const override { return inner_.blocked(from, to); }
    bool water(const Vec3&, float&) const override { return false; }
    bool ray(const Vec3& from, const Vec3& to, bool, HeroRay& hit) const override {
        const bool found = inner_.ray(from, to, true, hit);
        hit.water = false;
        return found;
    }
    bool ray_parts(const Vec3& from, const Vec3& to, bool, bool level, bool objects, HeroRay& hit) const override {
        const bool found = inner_.ray_parts(from, to, true, level, objects, hit);
        hit.water = false;
        return found;
    }

private:
    const HeroWorld& inner_;
};

const HeroWorld& NpcSimulation::drop_world(Agent& agent) {
    if (!drop_world_) drop_world_ = std::make_unique<StaticHeroWorld>(light_, collision_);
    water_depths(agent);
    if (agent.water_knee < kWaterSolid) return *drop_world_;
    if (!solid_water_world_) solid_water_world_ = std::make_unique<SolidWaterWorld>(*drop_world_);
    return *solid_water_world_;
}

bool NpcSimulation::walk_ray(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                             HeroRay& hit) const {
    const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const float length2 = dot_flat(d, d);
    if (length2 < 1e-8f) return false;
    const float length = std::sqrt(length2);
    float best = 2.0f;
    if (level) {
        Vec3 point;
        Vec3 normal;
        bool wet = false;
        bool back = false;
        if (light_->trace(from, to, point, normal, !water_hits, &wet, nullptr, &back)) {
            best = std::sqrt(distance2(point, from)) / length;
            hit.point = point;
            hit.normal = normal;
            hit.water = wet;
            hit.back = back;
            hit.object = -1;
        }
    }
    if (objects && collision_) {
        float t = 0;
        Vec3 n{0, 1, 0};
        uint32_t instance = 0;
        std::array<uint32_t, kOpenDoorLimit> opened{};
        int doors = 0;
        bool found = collision_->first_hit(from, to, t, &n, &instance);
        while (found && doors < kOpenDoorLimit && open_door_mob(instance) >= 0) {
            const uint32_t vob = collision_->scene()->instance_vob[instance];
            collision_->ignore_vob(vob, true);
            opened[size_t(doors++)] = vob;
            found = collision_->first_hit(from, to, t, &n, &instance);
        }
        for (int i = 0; i < doors; ++i) collision_->ignore_vob(opened[size_t(i)], false);
        if (found && t < best) {
            best = t;
            const float facing = dot_flat(n, d);
            hit.point = Vec3{from.x + d.x * t, from.y + d.y * t, from.z + d.z * t};
            hit.normal = facing > 0 ? Vec3{-n.x, -n.y, -n.z} : n;
            hit.water = false;
            hit.back = false;
            hit.object = int64_t(instance);
        }
    }
    return best <= 1.0f;
}

void NpcSimulation::walk_bodies(const Agent& agent, const Vec3& near, std::vector<CharBody>& out) const {
    out.clear();
    auto collect = [&](uint32_t index) {
        if (index == agent.actor || index >= scene_.actors.size()) return;
        const Actor& other = scene_.actors[index];
        if (other.hidden || other.dead || other.asset >= scene_.assets.size()) return;
        if (std::fabs(other.transform.position.y - near.y) > kBodyHeightRange) return;
        out.push_back(char_body(scene_.assets[other.asset], other));
    };
    std::vector<uint32_t> nearby;
    near_agents(near, nearby);
    for (const uint32_t index : nearby) {
        const Agent& other = agents_[index];
        if (other.slot < 0) collect(other.actor);
    }
    if (hero_ && hero_actor_ != kNoHero && hero_actor_ < scene_.actors.size() && !hero_->status().dead) {
        collect(static_cast<uint32_t>(hero_actor_));
    }
}

float NpcSimulation::vob_height(uint32_t actor) const {
    const Actor& body = scene_.actors[actor];
    const ActorAsset& asset = scene_.assets[body.asset];
    if (asset.stand_root.y * body.scale.y > kMinRoot) return asset.stand_root.y * body.scale.y;
    if (asset.hierarchy.root_translation.y * body.scale.y > kMinRoot) return asset.hierarchy.root_translation.y * body.scale.y;
    const Aabb& box = asset.hierarchy.bbox;
    return box.max.y > box.min.y ? -box.min.y * body.scale.y : kDefaultHeight * 0.5f;
}

Vec3 NpcSimulation::vob_position(uint32_t actor) const {
    const Vec3& p = scene_.actors[actor].transform.position;
    return Vec3{p.x, p.y + vob_height(actor), p.z};
}

void NpcSimulation::shape_body(Agent& agent) {
    const Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    CharShape& shape = agent.motor.shape;
    Aabb box = asset.hierarchy.bbox;
    if (box.max.x < box.min.x) {
        box.min = Vec3{-25, -90, -25};
        box.max = Vec3{25, 90, 25};
    }
    const Vec3& s = actor.scale;
    shape.box.min = Vec3{box.min.x * s.x, box.min.y * s.y, box.min.z * s.z};
    shape.box.max = Vec3{box.max.x * s.x, box.max.y * s.y, box.max.z * s.z};
    shape.root = vob_height(agent.actor);
    shape.feet = -shape.box.min.y;
    const GuildMovement movement = movement_of(agent);
    shape.step = movement.step_height;
    shape.slide_angle = movement.slide_angle;
    water_depths(agent);
    shape.water_solid = agent.water_knee >= kWaterSolid;
    shape.smooth_steps = false;
    const bool animated = size_t(actor.animation) < asset.animations.size();
    agent.motor.flying = animated && asset.animations[size_t(actor.animation)].fly;
}

void NpcSimulation::body_reset_moved(Agent& agent) {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    if (std::fabs(p.x - agent.motor_at.x) <= kMovedByOthers && std::fabs(p.y - agent.motor_at.y) <= kMovedByOthers &&
        std::fabs(p.z - agent.motor_at.z) <= kMovedByOthers) {
        return;
    }
    agent.motor.reset();
    agent.motor_at = p;
}

void NpcSimulation::body_move(Agent& agent, const Vec3& delta, float dt, bool stop_chasm) {
    if (delta.x * delta.x + delta.z * delta.z < 1e-8f) return;
    Actor& actor = scene_.actors[agent.actor];
    Vec3& p = actor.transform.position;
    CharMotor& motor = agent.motor;
    shape_body(agent);
    body_reset_moved(agent);
    motor.yaw = agent.yaw;
    motor.dt = dt;
    motor.contact_turn = agent.turn_speed;
    motor.wall_slide = false;
    motor.swimming = agent.water_level >= 2;
    motor.stop_chasm = stop_chasm && agent.water_level == 0;
    const BodyWorld world(*this, agent);
    const Vec3 before = p;
    const Vec3 old_vob{p.x, p.y + motor.shape.root, p.z};
    const Vec3 moved = motor.move(world, old_vob, delta, char_body(scene_.assets[actor.asset], actor));
    p = Vec3{moved.x, moved.y - motor.shape.root, moved.z};
    if (motor.yaw != agent.yaw) rbt_rotate(agent, motor.yaw - agent.yaw);
    agent.motor_at = p;
    body_floor(agent, before, dt);
    agent.motor_at = p;
}

void NpcSimulation::body_floor(Agent& agent, const Vec3& before, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    Vec3& p = actor.transform.position;
    const CharMotor& motor = agent.motor;
    const CharSpace& space = motor.space;
    if (!space.valid) return;
    float height = 0;
    uint32_t color = 0;
    if (distance2(p, agent.light_at) > kLightStep2) {
        agent.light_at = p;
        if (light_->floor(Vec3{p.x, p.y + kLightProbe, p.z}, kLightProbe + kLightReach, height, color) && color != 0) {
            actor.light = color;
        }
    }
    int level = 0;
    if (!motor.shape.water_solid && space.water > space.floor) {
        const float depth = space.water - space.floor;
        level = depth < agent.water_knee ? 0 : depth < agent.water_chest ? 1 : 2;
    }
    const bool under = space.water > p.y - motor.shape.step;
    const bool floating = level >= 2 && under;
    if (agent.water_level >= 2 && !floating && p.y - space.floor <= agent.water_chest + motor.shape.step) p.y = space.floor;
    if (!motor.flying && agent.climb.stage != 4 && p.y - space.floor > motor.shape.step && !floating && dt > 0) {
        const Vec3 velocity{(p.x - before.x) / dt, 0, (p.z - before.z) / dt};
        start_drop(agent, velocity);
        return;
    }
    const int old_level = agent.water_level;
    agent.water_level = level;
    if (level >= 2) {
        p.y = space.water;
        agent.body_state = bs_swim_;
    }
    if (level != old_level) water_change(agent, old_level);
}

float NpcSimulation::body_step(const Agent& agent, float dt) const {
    const Actor& actor = scene_.actors[agent.actor];
    const auto current = static_cast<int32_t>(actor.animation);
    if (current < 0 || size_t(current) >= scene_.assets[actor.asset].animations.size()) return 0;
    if (current == agent.swim && agent.water_level >= 2) return agent.swim_speed * dt;
    if (current == agent.run) return agent.run_speed * dt;
    if (current == agent.walk) return agent.walk_speed * dt;
    if (current == agent.wade) return agent.wade_speed * dt;
    for (const Gait* gait : {&agent.walk_gait, &agent.run_gait, &agent.wade_gait}) {
        if (current == gait->start.animation || current == gait->stop_left.animation ||
            current == gait->stop_right.animation) {
            return root_step(agent, current, dt);
        }
    }
    return 0;
}

void NpcSimulation::advance_body(Agent& agent, float dt, bool stop_chasm) {
    const float step = body_step(agent, dt);
    if (step <= 0) return;
    body_move(agent, Vec3{std::sin(agent.yaw) * step, 0, std::cos(agent.yaw) * step}, dt, stop_chasm);
}

const NpcSimulation::Gait& NpcSimulation::walking_gait(const Agent& agent) const {
    if (agent.water_level == 1 && agent.wade >= 0 && agent.wade_speed > 0) return agent.wade_gait;
    return agent.walk_mode == 0 ? agent.run_gait : agent.walk_gait;
}

NpcSimulation::WalkState NpcSimulation::walk_state(const Agent& agent) const {
    const auto current = static_cast<int32_t>(scene_.actors[agent.actor].animation);
    if (agent.water_level >= 2) {
        if (agent.swim >= 0 && current == agent.swim) return WalkState::Walking;
        return WalkState::Standing;
    }
    if (current < 0) return WalkState::Standing;
    if (current == agent.walk || current == agent.run || (current == agent.wade && agent.wade >= 0)) return WalkState::Walking;
    for (const Gait* gait : {&agent.walk_gait, &agent.run_gait, &agent.wade_gait}) {
        if (gait->start.animation >= 0 && current == gait->start.animation) return WalkState::Walking;
    }
    if (current == agent.stand_run || current == agent.stand_walk || current == agent.wade_gait.stand) {
        return WalkState::Standing;
    }
    if (agent.swim >= 0 && current == agent.swim) return WalkState::Walking;
    if (agent.swim_idle >= 0 && current == agent.swim_idle) return WalkState::Standing;
    return WalkState::Other;
}

void NpcSimulation::walk_forward(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    const auto current = static_cast<int32_t>(actor.animation);
    if (agent.water_level >= 2) {
        swim_animation(agent);
        stop_turn(agent);
        if (agent.swim >= 0 && current != agent.swim) play(agent, agent.swim);
        agent.body_state = bs_swim_;
        return;
    }
    const Gait& gait = walking_gait(agent);
    const WalkState state = walk_state(agent);
    stop_turn(agent);
    if (state == WalkState::Standing) {
        if (current == gait.stand && gait.start.animation >= 0) {
            stop_overlay(actor, scene_.assets[actor.asset]);
            play(agent, gait.start.animation);
        } else if (current == gait.stand && gait.start.target >= 0) {
            play(agent, gait.start.target, gait.start.blend_in, gait.start.blend_out);
        } else {
            play(agent, gait.loop);
        }
    } else if (state == WalkState::Walking && current != gait.loop && current != gait.start.animation) {
        play(agent, gait.loop);
    }
    agent.body_state = &gait == &agent.run_gait ? bs_run_ : bs_walk_;
}

bool NpcSimulation::walk_stand(Agent& agent) {
    const Actor& actor = scene_.actors[agent.actor];
    stop_turn(agent);
    const WalkState state = walk_state(agent);
    if (state == WalkState::Standing) {
        agent.body_state = bs_stand_;
        return true;
    }
    if (state == WalkState::Other) return false;
    if (agent.water_level >= 2 || agent.weapon != WeaponMode::None) {
        play_stand(agent);
        agent.body_state = bs_stand_;
        return false;
    }
    const auto current = static_cast<int32_t>(actor.animation);
    const Gait* gait = nullptr;
    for (const Gait* candidate : {&agent.walk_gait, &agent.run_gait, &agent.wade_gait}) {
        if (candidate->loop >= 0 && current == candidate->loop) gait = candidate;
        if (candidate->start.animation >= 0 && current == candidate->start.animation) return false;
    }
    if (!gait || (!gait->stop_left.valid() && !gait->stop_right.valid())) {
        play_stand(agent);
        agent.body_state = bs_stand_;
        return false;
    }
    const Transition* stop = stop_transition(agent, *gait);
    if (!stop) return false;
    agent.body_state = bs_stand_;
    if (stop->animation >= 0) {
        play(agent, stop->animation);
        agent.stopping = stop->animation;
        return false;
    }
    play(agent, stop->target, stop->blend_in, stop->blend_out);
    return false;
}

void NpcSimulation::walk_stand_up(Agent& agent, bool keep_walking) {
    const WalkState state = walk_state(agent);
    if (state == WalkState::Standing || (state == WalkState::Walking && keep_walking) || agent.stopping >= 0) return;
    if (!agent.interaction.empty()) {
        interrupt(agent, false);
        play_stand(agent);
        rbt_reset(agent);
        return;
    }
    const Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    const auto current = static_cast<int32_t>(actor.animation);
    agent.body_state = bs_stand_;
    stop_turn(agent);
    int32_t next = -1;
    if (current >= 0 && size_t(current) < asset.animations.size()) {
        const std::string name = asset.animations[size_t(current)].name;
        if (name.starts_with("T_") && name.ends_with("_2_STAND") && actor.animation_time < asset.animations[size_t(current)].duration()) {
            return;
        }
        if (name.starts_with("S_")) next = animation(agent, "T_" + name.substr(2) + "_2_STAND");
    }
    agent.base_loop = -1;
    if (next >= 0) {
        play(agent, next);
    } else {
        play_stand(agent);
    }
    rbt_reset(agent);
}

void NpcSimulation::rbt_reset(Agent& agent) {
    const bool small = agent.rbt.small;
    agent.rbt = Agent::Robust{};
    agent.rbt.small = small;
    agent.stopping = -1;
}

float NpcSimulation::rbt_distance2(const Agent& agent, const Vec3& target) const {
    const Vec3 p = vob_position(agent.actor);
    const Actor& actor = scene_.actors[agent.actor];
    const Aabb& box = scene_.assets[actor.asset].hierarchy.bbox;
    const float low = p.y + (box.max.y > box.min.y ? box.min.y * actor.scale.y : -kDefaultHeight * 0.5f);
    const float high = p.y + (box.max.y > box.min.y ? box.max.y * actor.scale.y : kDefaultHeight * 0.5f);
    const bool level = target.y >= low && target.y <= high;
    const float dy = level ? 0.0f : p.y - target.y;
    return flat_distance2(p, target) + dy * dy;
}

void NpcSimulation::rbt_update(Agent& agent, const Vec3& target, uint32_t vob) {
    Agent::Robust& r = agent.rbt;
    r.target = target;
    r.vob = vob;
    r.trail[0] = target;
    const Vec3 p = vob_position(agent.actor);
    r.timer = octagon(p.x - target.x, p.z - target.z) *
              (agent.walk_mode == 0 && agent.water_level == 0 ? kRunTimePerCm : kWalkTimePerCm);
    r.last_distance2 = rbt_distance2(agent, target);
    r.reached = r.last_distance2 < r.reach2;
    if (!r.reached && r.stand_at) r.stand = false;
}

Vec3 NpcSimulation::rbt_vob_position(const Agent& agent) const {
    const Agent::Robust& r = agent.rbt;
    return r.vob != kNone && r.vob < scene_.actors.size() ? vob_position(r.vob) : r.item;
}

bool NpcSimulation::rbt_has_vob(const Agent& agent) const {
    return agent.rbt.item_vob || (agent.rbt.vob != kNone && agent.rbt.vob < scene_.actors.size());
}

bool NpcSimulation::robust_trace(Agent& agent, float dt) {
    agent.rbt.stop_chasm = agent.rbt.use_chasm;
    const bool done = rbt_step(agent, dt);
    if (!agent.jumping && !agent.queue_cut) advance_body(agent, dt, agent.rbt.stop_chasm);
    return done;
}

bool NpcSimulation::rbt_step(Agent& agent, float dt) {
    Agent::Robust& r = agent.rbt;
    const float ms = dt * 1000.0f;
    if (agent.stopping >= 0) {
        if (static_cast<int32_t>(scene_.actors[agent.actor].animation) == agent.stopping) return false;
        agent.stopping = -1;
        const bool stood = r.stand;
        r.stand = false;
        r.dir_chosen = false;
        r.reached = stood;
        r.failure = 0;
        r.directions.clear();
        return true;
    }
    const Vec3 p = vob_position(agent.actor);
    r.distance2 = rbt_distance2(agent, r.target);
    {
        const float flat = octagon(p.x - r.target.x, p.z - r.target.z);
        const Actor& actor = scene_.actors[agent.actor];
        const Aabb& box = scene_.assets[actor.asset].hierarchy.bbox;
        const bool tall = box.max.y > box.min.y;
        const float low = p.y + (tall ? box.min.y * actor.scale.y : -kDefaultHeight * 0.5f);
        const float high = p.y + (tall ? box.max.y * actor.scale.y : kDefaultHeight * 0.5f);
        if (flat * flat <= r.reach2 && (r.target.y < low || r.target.y > high)) r.failure += ms * kFailurePerMs;
    }
    if (!r.stand) r.stand = r.distance2 <= r.reach2;
    if (!r.stand_at) {
        if (r.stand) {
            r.reached = true;
            r.dir_chosen = false;
            r.failure = 0;
            r.directions.clear();
            return true;
        }
    } else if (r.stand) {
        if (!walk_stand(agent)) return false;
        r.stand = false;
        r.dir_chosen = false;
        r.reached = true;
        r.failure = 0;
        r.directions.clear();
        return true;
    }
    r.timer -= ms;
    if (r.timer <= 0) {
        if (!r.stand_at) {
            r.stand = false;
            r.dir_chosen = false;
            r.reached = false;
            r.directions.clear();
            return true;
        }
        if (!walk_stand(agent)) return false;
        r.stand = false;
        r.dir_chosen = false;
        r.reached = false;
        r.failure = 0;
        r.directions.clear();
        return true;
    }
    if (walk_state(agent) == WalkState::Other) {
        if (agent.fight_ani >= 0) check_running_fight_anis(agent, dt);
        return false;
    }
    rbt_sight(agent, ms);
    rbt_avoid(agent, dt);
    return false;
}

void NpcSimulation::rbt_sight(Agent& agent, float ms) {
    Agent::Robust& r = agent.rbt;
    r.sight_timer += ms;
    const bool look = r.sight_timer >= kSightTimer;
    if (look) r.sight_timer -= kSightTimer;
    if (!rbt_has_vob(agent)) {
        if (look) r.visible = walk_sight(agent, r.target, 0);
        return;
    }
    if (look) {
        Vec3 middle = rbt_vob_position(agent);
        if (r.vob != kNone && r.vob < scene_.actors.size()) middle = actor_center(r.vob);
        r.visible = walk_sight(agent, middle, 0);
        if (r.visible) {
            r.target = rbt_vob_position(agent);
            r.trail[0] = r.target;
            r.trail_count = 0;
            r.trail_index = 0;
            r.trail_timer = kTrailTimer;
        }
    }
    if (r.visible) return;
    r.trail_timer += ms;
    if (r.trail_timer < kTrailTimer) return;
    r.trail_timer -= kTrailTimer;
    const Vec3 at = rbt_vob_position(agent);
    if (distance2(at, r.trail[size_t(r.trail_count)]) <= kTrailStep2) return;
    if (r.trail_count < kTrailLast) ++r.trail_count;
    r.trail[size_t(r.trail_count)] = at;
}

bool NpcSimulation::walk_sight(const Agent& agent, const Vec3& point, float lift) const {
    Vec3 from = vob_position(agent.actor);
    from.y += lift;
    const Vec3 to{from.x + (point.x - from.x) * kSightShare, from.y + (point.y - from.y) * kSightShare,
                  from.z + (point.z - from.z) * kSightShare};
    if (light_->segment_hits(from, to)) return false;
    return !(collision_ && collision_->segment_hits(from, to));
}

float NpcSimulation::rbt_probe(const Agent& agent) const {
    const Actor& actor = scene_.actors[agent.actor];
    const Aabb& box = scene_.assets[actor.asset].hierarchy.bbox;
    const float depth = box.max.z > box.min.z ? (box.max.z - box.min.z) * actor.scale.z : 0.0f;
    return depth * 0.5f + kObstacleAhead;
}

GuildMovement NpcSimulation::movement_of(const Agent& agent) const {
    return agent.npc < population_.npcs.size() ? population_.movement_of(population_.npcs[agent.npc]) : GuildMovement{};
}

float NpcSimulation::fall_height(const Agent& agent) const { return movement_of(agent).fall_down_height; }

bool NpcSimulation::walkable(const Agent& agent, const Vec3& normal) const {
    const float slide = movement_of(agent).slide_angle * kDegrees;
    const float angle = std::acos(std::clamp(normal.y, -1.0f, 1.0f));
    return !(angle < kPi && angle > slide);
}

bool NpcSimulation::stair_instance(int64_t instance) const {
    if (instance < 0 || stairs_.empty() || !collision_ || !collision_->scene()) return false;
    const SceneGeometry* scene = collision_->scene();
    return size_t(instance) < scene->instance_vob.size() && stairs_.count(size_t(scene->instance_vob[size_t(instance)])) > 0;
}

int32_t NpcSimulation::mob_instance(int64_t instance) const {
    if (instance < 0 || !collision_ || !collision_->scene()) return kNoMob;
    const SceneGeometry* scene = collision_->scene();
    if (size_t(instance) >= scene->instance_vob.size()) return kNoMob;
    const auto found = mob_by_vob_.find(scene->instance_vob[size_t(instance)]);
    if (found == mob_by_vob_.end()) return kNoMob;
    return found->second == -1 ? kPlainMob : found->second;
}

bool NpcSimulation::small_obstacle(const Agent& agent, const Vec3& ray, int32_t& mob, bool& stair, Vec3& normal) const {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const Vec3 from{p.x, p.y + kFootLift, p.z};
    const Vec3 to{from.x + ray.x, from.y + ray.y, from.z + ray.z};
    mob = kNoMob;
    stair = false;
    HeroRay hit;
    if (!walk_ray(from, to, false, true, true, hit) || hit.object < 0) return false;
    if (stair_instance(hit.object)) {
        stair = true;
        return false;
    }
    normal = Vec3{-std::sin(agent.yaw), 0, -std::cos(agent.yaw)};
    mob = mob_instance(hit.object);
    return mob != kNoMob;
}

bool NpcSimulation::character_hit(const Agent& agent, const Vec3& from, const Vec3& ray, float limit, uint32_t& actor) const {
    float best = limit;
    bool found = false;
    auto test = [&](uint32_t index) {
        if (index == agent.actor || index >= scene_.actors.size()) return;
        const Actor& body = scene_.actors[index];
        if (body.hidden || body.dead || body.asset >= scene_.assets.size()) return;
        const Aabb& box = scene_.assets[body.asset].hierarchy.bbox;
        if (box.max.x < box.min.x) return;
        const Vec3 vob = vob_position(index);
        if (from.y < vob.y + box.min.y * body.scale.y || from.y > vob.y + box.max.y * body.scale.y) return;
        const auto& r = body.transform.rotation;
        const float mx = (box.min.x + box.max.x) * 0.5f * body.scale.x;
        const float mz = (box.min.z + box.max.z) * 0.5f * body.scale.z;
        const float ex = (box.max.x - box.min.x) * 0.5f * body.scale.x;
        const float ez = (box.max.z - box.min.z) * 0.5f * body.scale.z;
        const float middle[2] = {vob.x + r[0] * mx + r[2] * mz, vob.z + r[6] * mx + r[8] * mz};
        const float extent[2] = {std::fabs(r[0]) * ex + std::fabs(r[2]) * ez, std::fabs(r[6]) * ex + std::fabs(r[8]) * ez};
        const float origin[2] = {from.x, from.z};
        const float way[2] = {ray.x, ray.z};
        float enter = 0;
        float leave = best;
        for (int axis = 0; axis < 2; ++axis) {
            const float low = middle[axis] - extent[axis];
            const float high = middle[axis] + extent[axis];
            if (std::fabs(way[axis]) < 1e-6f) {
                if (origin[axis] < low || origin[axis] > high) return;
                continue;
            }
            float t0 = (low - origin[axis]) / way[axis];
            float t1 = (high - origin[axis]) / way[axis];
            if (t0 > t1) std::swap(t0, t1);
            enter = std::max(enter, t0);
            leave = std::min(leave, t1);
        }
        if (enter > leave || enter >= best) return;
        best = enter;
        actor = index;
        found = true;
    };
    std::vector<uint32_t> nearby;
    near_agents(from, nearby);
    for (const uint32_t index : nearby) test(agents_[index].actor);
    if (hero_ && hero_actor_ != kNoHero) test(uint32_t(hero_actor_));
    return found;
}

bool NpcSimulation::body_obstacle(const Agent& agent, const Vec3& ray, int32_t& mob, uint32_t& actor, bool& object,
                                  Vec3& normal) const {
    const Vec3 from = vob_position(agent.actor);
    const Vec3 to{from.x + ray.x, from.y + ray.y, from.z + ray.z};
    mob = kNoMob;
    actor = kNone;
    object = false;
    HeroRay hit;
    bool blocked = walk_ray(from, to, false, true, true, hit);
    if (blocked && stair_instance(hit.object)) blocked = walk_ray(from, to, false, true, false, hit);
    const float length2 = dot_flat(ray, ray);
    const float fraction = blocked && length2 > 0 ? std::sqrt(distance2(hit.point, from) / length2) : 1.0f;
    if (character_hit(agent, from, ray, fraction, actor)) return false;
    if (!blocked) return false;
    normal = hit.normal;
    if (hit.object < 0) return true;
    object = true;
    mob = mob_instance(hit.object);
    return true;
}

bool NpcSimulation::chasm_at(const Agent& agent, const Vec3& start, const Vec3& ray, float& depth, Vec3& normal) const {
    const Vec3 end{start.x + ray.x, start.y, start.z + ray.z};
    HeroRay hit;
    if (walk_ray(start, end, false, true, true, hit)) return false;
    const float feet = scene_.actors[agent.actor].transform.position.y;
    const Vec3 down{end.x, end.y - ((start.y - feet) + depth), end.z};
    if (walk_ray(end, down, false, true, true, hit)) {
        depth = feet - hit.point.y;
        normal = hit.normal;
        if (!walkable(agent, hit.normal)) return true;
    }
    return depth > kChasmDepth;
}

bool NpcSimulation::can_jump(Agent& agent) {
    if (agent.jump_ani == -2) agent.jump_ani = animation(agent, "T_STAND_2_JUMP");
    return agent.jump_ani >= 0;
}

int NpcSimulation::chasm_action(Agent& agent, const Vec3& start, const Vec3& ray) {
    const float fall = fall_height(agent);
    float depth = fall + kChasmReach;
    Vec3 normal;
    if (!chasm_at(agent, start, ray, depth, normal)) return kGoFree;
    if (depth < fall * 0.5f) return kGoDown;
    const Vec3 end{start.x + ray.x, start.y + ray.y, start.z + ray.z};
    HeroRay hit;
    if (can_jump(agent) && !walk_ray(start, end, false, true, true, hit) &&
        walk_ray(end, Vec3{end.x, end.y - fall * 0.5f, end.z}, false, true, true, hit)) {
        return kGoJump;
    }
    return depth > fall ? kGoChasm : kGoDown;
}

int NpcSimulation::ledge_code(Agent& agent) {
    if (agent.jumping || agent.climb.stage == 4 || agent.water_level >= 2) return 0;
    HeroController* jumper = jumper_of(agent);
    if (!jumper) return 0;
    switch (jumper->find_ledge(scene_.actors[agent.actor], jump_world(), agent.yaw).kind) {
        case HeroLedgeKind::Low: return 1;
        case HeroLedgeKind::Mid: return 2;
        case HeroLedgeKind::Hang: return 3;
        default: return 0;
    }
}

bool NpcSimulation::ledge_ahead(Agent& agent) {
    const int code = ledge_code(agent);
    return code == 1 || code == 2 || (code == 3 && !in_routine(agent));
}

int NpcSimulation::can_go(Agent& agent, float length, Vec3& normal) {
    Agent::Robust& r = agent.rbt;
    const CharMotor& motor = agent.motor;
    const Vec3 at{std::sin(agent.yaw), 0, std::cos(agent.yaw)};
    const Vec3 vob = vob_position(agent.actor);
    r.obstacle_actor = kNone;
    r.obstacle_mob = kNoMob;
    r.small = false;
    normal = Vec3{0, 0, 0};
    body_reset_moved(agent);
    const bool contact = (motor.ray_flags & kRayFront) != 0;
    const bool wall = contact && motor.front.object < 0;
    if (contact && stair_instance(motor.front.object)) return kGoFree;
    if (motor.hard_flags & (kHardStep | kHardSlopeUp | kHardSlopeDown)) {
        if (ledge_ahead(agent)) return kGoLedge;
        if (motor.hard_flags & kHardSlopeDown) {
            const int code = chasm_action(agent, vob, Vec3{at.x * length, 0, at.z * length});
            if (code != kGoFree) return code;
        }
        if (wall) {
            normal = motor.front.normal;
        } else if (motor.space.valid && motor.space.floor_hit && motor.space.floor_object < 0) {
            normal = motor.space.floor_normal;
        } else {
            normal = at;
        }
        return kGoBlocked;
    }
    if (motor.hard_flags & kHardCeiling) return kGoBlocked;
    if (wall) {
        normal = motor.front.normal;
        return walkable(agent, normal) ? kGoFree : kGoBlocked;
    }
    const float reach = agent.water_level >= 2 ? length * 0.5f : length;
    const Vec3 ray{at.x * reach, 0, at.z * reach};
    int32_t mob = kNoMob;
    bool stair = false;
    r.small = small_obstacle(agent, ray, mob, stair, normal);
    r.obstacle_mob = mob;
    if (stair) return kGoFree;
    bool object = r.small;
    if (!r.small) {
        uint32_t actor = kNone;
        const bool blocked = body_obstacle(agent, ray, mob, actor, object, normal);
        r.obstacle_actor = actor;
        r.obstacle_mob = mob;
        if (!blocked) {
            if (contact) {
                normal = Vec3{-at.x, 0, -at.z};
                r.obstacle_actor = kNone;
                r.obstacle_mob = mob_instance(motor.front.object);
                return kGoBlocked;
            }
            if (!(motor.hard_flags & kHardChasm) || agent.water_level != 0 || motor.flying || !can_jump(agent)) return kGoFree;
            normal = Vec3{-at.x, 0, -at.z};
            if (!rbt_direction_valid(agent, normal)) return kGoChasm;
            const int code = chasm_action(agent, vob, ray);
            return code == kGoFree ? kGoChasm : code;
        }
    }
    if (object) return kGoBlocked;
    if ((r.frame & 1) && can_jump(agent) && ledge_ahead(agent)) return kGoLedge;
    return walkable(agent, normal) ? kGoFree : kGoBlocked;
}

bool NpcSimulation::rbt_direction_valid(const Agent& agent, const Vec3& normal) const {
    if (!agent.rbt.directions.empty()) return true;
    const Vec3 p = vob_position(agent.actor);
    const Vec3& t = agent.rbt.target;
    return (t.x - p.x) * normal.x + (t.y - p.y) * normal.y + (t.z - p.z) * normal.z <= 0;
}

float NpcSimulation::turn_side(Agent& agent, const Vec3& normal, float length) {
    const Vec3 p = vob_position(agent.actor);
    const Agent::Robust& r = agent.rbt;
    auto toward = [&](const Vec3& q, float lift) -> float {
        if (!walk_sight(agent, q, lift)) return 0;
        const float azimuth = wrap(std::atan2(q.x - p.x, q.z - p.z) - agent.yaw) / kDegrees;
        if (std::abs(int(azimuth)) > kSideCone) return 0;
        return azimuth >= 0 ? -1.0f : 1.0f;
    };
    if (!gothic1_) {
        const int32_t near_target = navigator_.nearest_waynet(r.target);
        if (near_target >= 0 && distance2(navigator_.position(near_target), r.target) < kSideTarget2) {
            const float side = toward(navigator_.position(near_target), kSideSightLift);
            if (side != 0) return side;
        }
    }
    const int32_t near_self = navigator_.nearest_waynet(p);
    if (near_self >= 0 && distance2(navigator_.position(near_self), p) < kSideSelf2) {
        const float side = toward(navigator_.position(near_self), gothic1_ ? 0.0f : kSideSightLift);
        if (side != 0) return side;
    }
    float side = (r.target.x - p.x) * normal.z - (r.target.z - p.z) * normal.x;
    const float sign = side > 0 ? -1.0f : 1.0f;
    const Vec3 right{std::cos(agent.yaw) * sign * length, 0, -std::sin(agent.yaw) * sign * length};
    float depth = fall_height(agent) + kChasmReach;
    Vec3 ground;
    if (chasm_at(agent, p, right, depth, ground)) side = -side;
    return side;
}

void NpcSimulation::rbt_remember(Agent& agent, const Vec3& direction, bool chasm, bool small) {
    if (direction.x == 0 && direction.z == 0) return;
    auto& list = agent.rbt.directions;
    if (!list.empty()) {
        const Vec3& last = list.back().way;
        const float la = std::sqrt(direction.x * direction.x + direction.z * direction.z);
        const float lb = std::sqrt(last.x * last.x + last.z * last.z);
        const float cosine = (direction.x * last.x + direction.z * last.z) / (la * lb);
        if (std::fabs(std::acos(std::clamp(cosine, -1.0f, 1.0f))) <= kSameDirection) return;
    }
    list.push_back({Vec3{direction.x, 0, direction.z}, chasm, small});
}

float NpcSimulation::rbt_turn(Agent& agent, const Vec3& point, float dt) {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const float azimuth = wrap(std::atan2(point.x - p.x, point.z - p.z) - agent.yaw);
    float amount = agent.turn_speed * std::floor(dt * 1000.0f) * 0.001f;
    if (std::abs(int(azimuth / kDegrees)) > kTurnFast) amount *= 2.0f;
    const float wanted = gothic1_ ? azimuth * std::min(1.0f, kGothic1TurnEase * dt) : azimuth;
    const float turn = std::clamp(wanted, -amount, amount);
    rbt_rotate(agent, turn);
    return std::fabs(azimuth);
}

void NpcSimulation::rbt_rotate(Agent& agent, float turn) {
    Actor& actor = scene_.actors[agent.actor];
    agent.yaw = wrap(agent.yaw + turn);
    actor.transform.rotation = yaw_rotation(agent.yaw);
}

void NpcSimulation::rbt_last_direction(Agent& agent, float length, float dt) {
    Agent::Robust& r = agent.rbt;
    if (r.directions.empty()) return;
    const Agent::Robust::Direction last = r.directions.back();
    if (r.visible && !last.chasm) {
        r.dir_chosen = false;
        r.directions.clear();
        return;
    }
    const Vec3 ray{last.way.x * length, 0, last.way.z * length};
    const Vec3 vob = vob_position(agent.actor);
    int32_t mob = kNoMob;
    uint32_t actor = kNone;
    bool stair = false;
    bool object = false;
    Vec3 normal;
    if (last.small && small_obstacle(agent, ray, mob, stair, normal)) return;
    if (last.chasm) {
        const int code = chasm_action(agent, vob, ray);
        if (code != kGoFree && code != kGoDown && code != kGoJump) return;
    }
    if (body_obstacle(agent, ray, mob, actor, object, normal)) return;
    const float rest = rbt_turn(agent, Vec3{vob.x + ray.x, vob.y, vob.z + ray.z}, dt);
    if (int(rest / kDegrees) == 0) r.directions.pop_back();
}

void NpcSimulation::rbt_avoid(Agent& agent, float dt) {
    Agent::Robust& r = agent.rbt;
    const float length = rbt_probe(agent);
    Vec3 normal;
    int code = can_go(agent, length, normal);
    ++r.frame;
    r.code = code;
    const Vec3 at{std::sin(agent.yaw), 0, std::cos(agent.yaw)};
    auto dodge = [&](const Vec3& wall) {
        if (!r.dir_chosen) {
            r.dir_turn = turn_side(agent, wall, length);
            r.dir_chosen = true;
        }
        const float amount = agent.turn_speed * dt;
        rbt_rotate(agent, r.dir_turn >= 0 ? -amount : amount);
    };
    bool steer = code == kGoFree || code == kGoDown;
    if (code == kGoDown) r.stop_chasm = false;
    if (code == kGoLedge) {
        if (!rbt_direction_valid(agent, normal)) {
            code = kGoBlocked;
        } else {
            if (start_npc_jump(agent)) return;
            steer = true;
        }
    }
    if (code == kGoBlocked) {
        dodge(normal);
        if (rbt_direction_valid(agent, normal)) rbt_remember(agent, Vec3{-normal.x, -normal.y, -normal.z}, false, r.small);
    } else if (code == kGoChasm) {
        const Vec3 back{-at.x, 0, -at.z};
        dodge(back);
        if (rbt_direction_valid(agent, back)) rbt_remember(agent, at, true, false);
    } else if (code == kGoJump) {
        if (rbt_direction_valid(agent, normal) && start_npc_jump(agent)) return;
    }
    if (steer) {
        if (r.directions.empty()) {
            r.dir_chosen = false;
            rbt_turn(agent, r.target, dt);
        } else {
            rbt_last_direction(agent, length, dt);
        }
    }
    walk_forward(agent);
    rbt_perceptions(agent);
}

void NpcSimulation::rbt_perceptions(Agent& agent) {
    const Agent::Robust& r = agent.rbt;
    if (!agent.self || agent.dead) return;
    if (perc_move_mob_ == -2) {
        perc_move_mob_ = constant("PERC_MOVEMOB", 22);
        perc_move_npc_ = constant("PERC_MOVENPC", 23);
    }
    if (r.obstacle_actor != kNone) {
        send_perception(agent, perc_move_npc_, r.obstacle_actor, kNone);
        return;
    }
    if (r.obstacle_mob < 0 || size_t(r.obstacle_mob) >= mobs_.size()) return;
    const Mob& mob = mobs_[size_t(r.obstacle_mob)];
    if (!mob.door || mob.scheme.find("DOOR") == std::string::npos) return;
    if (mob_scene_ && mob.shared >= 0) mob_scene_->set_detected(agent.actor, mob.shared);
    send_perception(agent, perc_move_mob_, kNone, kNone);
}

bool NpcSimulation::rbt_follow(Agent& agent, float dt) {
    Agent::Robust& r = agent.rbt;
    if (!rbt_has_vob(agent)) return true;
    r.target = r.trail_index >= 0 && r.trail_index <= kTrailLast ? r.trail[size_t(r.trail_index)] : rbt_vob_position(agent);
    r.reached = false;
    r.stand_at = r.trail_index < 0 || r.trail_index == r.trail_count;
    if (r.trail_index > 0) r.reach2 = kReachTrail2;
    if (!robust_trace(agent, dt)) {
        if (r.failure >= kFailureLimit) {
            Message route;
            route.kind = Ai::GoRoute;
            route.at = r.target;
            rbt_reset(agent);
            agent.queue.push_front(std::move(route));
        }
        return false;
    }
    if (r.trail_index >= 0) {
        ++r.trail_index;
        r.dir_chosen = false;
        r.directions.clear();
        if (r.trail_index > r.trail_count) {
            r.trail_index = 0;
            r.trail_count = 0;
            r.trail[0] = rbt_vob_position(agent);
        }
    }
    return true;
}

bool NpcSimulation::goto_vob(Agent& agent, uint32_t vob, const Vec3* item, float dt) {
    Agent::Robust& r = agent.rbt;
    r.timer = kFollowTimer;
    r.vob = item ? kNone : vob;
    r.item_vob = item != nullptr;
    if (item) r.item = *item;
    r.target = rbt_vob_position(agent);
    r.stand_at = true;
    r.reach2 = kReachVob2;
    return rbt_follow(agent, dt);
}

bool NpcSimulation::goto_fight_position(Agent& agent, uint32_t enemy, float stop, bool ranged, float dt) {
    Agent::Robust& r = agent.rbt;
    r.timer = kFollowTimer;
    r.vob = enemy;
    r.item_vob = false;
    r.target = vob_position(enemy);
    r.reach2 = stop * stop;
    if (ranged) {
        r.stand_at = true;
        return robust_trace(agent, dt);
    }
    return rbt_follow(agent, dt);
}

void NpcSimulation::goto_swimming(Agent& agent, uint32_t enemy, float dt) {
    Agent::Robust& r = agent.rbt;
    r.stand = false;
    r.reached = false;
    r.stand_at = true;
    r.reach2 = kReachVob2;
    rbt_update(agent, vob_position(enemy), enemy);
    robust_trace(agent, dt);
}

bool NpcSimulation::goto_position(Agent& agent, const Vec3& position, int& stage, float dt) {
    walk_stand_up(agent, true);
    if (stage == 0) {
        rbt_reset(agent);
        rbt_update(agent, position, kNone);
        agent.rbt.reach2 = kReachPosition2;
        stage = 1;
    }
    return robust_trace(agent, dt);
}

bool NpcSimulation::goto_spot(Agent& agent, const Vec3& position, int& stage, float dt) {
    walk_stand_up(agent, true);
    if (stage == 0) {
        rbt_reset(agent);
        rbt_update(agent, position, kNone);
        agent.rbt.reach2 = kReachSpot2;
        stage = 1;
    }
    return robust_trace(agent, dt);
}

bool NpcSimulation::plan_route(Agent& agent, int32_t to) {
    agent.path.clear();
    agent.path_ladders.clear();
    agent.next = 0;
    if (agent.climb.stage != 4) agent.climb = Agent::Climb{};
    const int32_t from = navigator_.nearest_waynet(vob_position(agent.actor));
    if (from < 0 || to < 0) return false;
    const GuildMovement movement = movement_of(agent);
    return navigator_.path(from, to, agent.path, guild_can_swim(movement), guild_can_dive(movement), is_monster(agent),
                           &agent.path_ladders);
}

bool NpcSimulation::go_route(Agent& agent, int32_t to, int& stage, float dt) {
    if (agent.climb.stage >= 4) {
        climb_leg(agent, dt);
        if (agent.climb.stage >= 4) return false;
        agent.rbt.reached = true;
        return false;
    }
    if (stage == 0) {
        if (walk_state(agent) == WalkState::Other) walk_stand_up(agent, false);
        rbt_reset(agent);
        agent.leg = false;
        if (!plan_route(agent, to)) {
            agent.path.clear();
            agent.next = 0;
            return true;
        }
        agent.rbt.reached = true;
        stage = 1;
    }
    Agent::Robust& r = agent.rbt;
    if (agent.leg) {
        if (robust_trace(agent, dt)) agent.leg = false;
        return false;
    }
    if (agent.climb.stage != 0) {
        const int climbed = climb_leg(agent, dt);
        if (climbed < 0) {
            r.refused = true;
            r.reached = false;
        }
        return false;
    }
    if (!r.reached) {
        if (!r.refused) {
            stage = 0;
            advance_body(agent, dt, true);
            return false;
        }
    } else if (agent.next < agent.path.size()) {
        r.reached = false;
        if (agent.next > 0 && path_ladder(agent, agent.next) >= 0) {
            if (climb_leg(agent, dt) < 0) {
                r.refused = true;
                r.reached = false;
            }
            return false;
        }
        const Vec3 target = agent.path[agent.next++];
        rbt_reset(agent);
        rbt_update(agent, target, kNone);
        agent.rbt.stand_at = false;
        agent.leg = true;
        if (robust_trace(agent, dt)) agent.leg = false;
        return false;
    }
    if (agent.stopping >= 0) {
        if (static_cast<int32_t>(scene_.actors[agent.actor].animation) == agent.stopping) {
            advance_body(agent, dt, true);
            return false;
        }
        agent.stopping = -1;
    }
    if (!walk_stand(agent)) {
        advance_body(agent, dt, true);
        return false;
    }
    agent.path.clear();
    agent.path_ladders.clear();
    agent.next = 0;
    return true;
}

bool NpcSimulation::way_blocked(Agent& agent) {
    const float length = rbt_probe(agent);
    const Vec3 ray{std::sin(agent.yaw) * length, 0, std::cos(agent.yaw) * length};
    int32_t mob = kNoMob;
    uint32_t actor = kNone;
    bool object = false;
    Vec3 normal;
    return body_obstacle(agent, ray, mob, actor, object, normal) || actor != kNone;
}

}
