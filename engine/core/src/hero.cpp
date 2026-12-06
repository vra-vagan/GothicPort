#include "gp/hero.h"

#include "gp/collision.h"
#include "gp/light.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kGravity = 981.0f;
constexpr float kFallCheck = 200.0f;
constexpr float kFallDamageSlack = 50.0f;
constexpr float kFlyLift = 30.0f;
constexpr float kFallDamageShare = 0.01f;
constexpr float kLandTolerance = 10.0f;
constexpr float kDeadZone = 0.2f;
constexpr float kSidestepCone = 0.577f;
constexpr float kTurnTolerance = 2.0f * kDegrees;
constexpr float kTurnOverlayFinish = 0.85f;
constexpr float kChestProbe = 130.0f;
constexpr float kHeadroom = 170.0f;
constexpr float kMinRadius = 25.0f;
constexpr float kExactTurn = 1.0e-4f;
constexpr float kWalkRunTime = 0.01f;
constexpr float kWalkSlowTime = 0.02f;
constexpr float kWalkProbe = 100.0f;
constexpr float kWalkScan = 20.0f * kDegrees;
constexpr int kWalkScanSteps = 8;
constexpr float kWalkSight = 0.95f;
constexpr float kWaterFloor = 2000.0f;
constexpr float kFloatTolerance = 4.0f;
constexpr float kDiveClearance = 25.0f;
constexpr float kDiveHeadroom = 30.0f;
constexpr float kDiveBand = 40.0f;
constexpr float kSwimProbe = 90.0f;
constexpr float kSwimBand = 110.0f;
constexpr float kFloatRise = 100.0f;
constexpr float kWaterHysteresis = 15.0f;
constexpr int kPushRings = 4;
constexpr float kWaterRelease = 0.12f;
constexpr float kWaterMoveHold = 0.3f;
constexpr float kDivePitchLimit = 80.0f * kDegrees;
constexpr float kDiveSteerRate = 90.0f * kDegrees;
constexpr float kSurfacePitchRate = 100.0f * kDegrees;
constexpr float kBreathRefill = 2.0f;
constexpr float kDrownInterval = 100.0f;
constexpr int kParadeVariants = 3;
constexpr float kStumbleAngle = 90.0f * kDegrees;
constexpr float kLookCenter = 90.0f;
constexpr float kLookAzimuth = 90.0f;
constexpr float kLookAzimuthSpan = 180.0f;
constexpr float kLookElevationSpan = 120.0f;
constexpr float kSizeBase = 280.0f;
constexpr float kDiveTimeInfinite = -1000.0f;
constexpr float kSizeFootprint = 0.8f;
constexpr float kSizeRadius = 50.0f;
constexpr float kRunJumpClear = 400.0f;
constexpr float kStandJumpClear = 150.0f;
constexpr float kHangLetGo = 10.0f;
constexpr float kParadeAzimuth = 90.0f;
constexpr float kSpaceProbe = 1.3f;
constexpr float kSpaceFloorAhead = 0.5f;
constexpr float kSpaceRayFar = 100000.0f;
constexpr float kNoFloor = 1e8f;
constexpr float kBackFootEdge = 0.1f;
constexpr float kBackFootMiddle = 0.4f;
constexpr float kFallVelocity = 0.8f;
constexpr float kJumpFallDistance = 350.0f;
constexpr float kStandUpStep = 10.0f;
constexpr float kWoundedBackAngle = 91.0f * kDegrees;
constexpr float kPlayerTurnSpeed = 100.0f * kDegrees;
constexpr float kRollMax = 15.0f;
constexpr float kRollRate = 0.006f;
constexpr float kRollMaxG1 = 10.0f;
constexpr float kRollRateG1 = 0.003f;
constexpr float kRollLeanShare = 0.5f;
constexpr float kRollReset = 0.0001f;
constexpr float kTurnDoubleAngle = 31.0f * kDegrees;
constexpr float kEnemyTurnFactor = 4.0f;
constexpr float kEnemyTurnTolerance = 1.0f * kDegrees;
constexpr float kJumpTurnShare = 1.0f / 3.0f;
constexpr float kAttackTurnShare = 0.5f;
constexpr float kSlideAngleDefault = 50.0f;
constexpr float kBounceAngleDefault = 70.0f;
constexpr float kSlideLift = 5.0f;
constexpr float kSlideNormalTolerance = 0.001f;
constexpr float kRigidMass = 80.0f;
constexpr float kBounceImpulse = 30000.0f;
constexpr float kSwimClimbReach = 100.0f;
constexpr float kReflectChaos = 1.0e6f;
constexpr int kReflectSpread = 1000;
constexpr int kReflectOffset = 500;
constexpr float kReflectPush = 1.5f;
constexpr float kReflectBias = 100.0f;
constexpr float kReflectApproach = 5.0f;
constexpr float kReflectDamping = 0.01f;
constexpr float kWaterGravity = 0.7f;
constexpr float kWaterDrag = 0.8f;
constexpr float kEarlyLanding = 0.7f;
constexpr float kCeilingGap = 4.0f;
constexpr int kCarryFrames = 2;
constexpr float kJumpUpGravity = 2.0f * kGravity;
const char* const kModeNames[kHeroModeCount] = {"RUN", "WALK", "SNEAK", "WALKW"};

float wrap_angle(float angle) { return std::remainder(angle, 2.0f * kPi); }

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }

Vec3 up(const Vec3& p, float h) { return Vec3{p.x, p.y + h, p.z}; }

}

const char* hero_state_name(HeroState state) {
    switch (state) {
        case HeroState::Stand: return "stand";
        case HeroState::Turn: return "turn";
        case HeroState::Move: return "move";
        case HeroState::Backward: return "backward";
        case HeroState::Strafe: return "strafe";
        case HeroState::Jump: return "jump";
        case HeroState::Fall: return "fall";
        case HeroState::Land: return "land";
        case HeroState::Climb: return "climb";
        case HeroState::JumpUp: return "jumpup";
        case HeroState::Hang: return "hang";
        case HeroState::PullUp: return "pullup";
        case HeroState::Slide: return "slide";
        case HeroState::Swim: return "swim";
        case HeroState::Dive: return "dive";
        case HeroState::ChangeWeapon: return "weapon";
        case HeroState::Attack: return "attack";
        case HeroState::Parry: return "parry";
        case HeroState::Stumble: return "stumble";
        case HeroState::Aim: return "aim";
        case HeroState::Unconscious: return "down";
        case HeroState::Dead: return "dead";
    }
    return "?";
}

StaticHeroWorld::StaticHeroWorld(std::shared_ptr<const StaticLight> surface, std::shared_ptr<const StaticCollision> objects)
    : surface_(std::move(surface)), objects_(std::move(objects)) {}

bool StaticHeroWorld::ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const {
    bool found = false;
    if (surface_) {
        float h = 0;
        uint32_t light = 0;
        Vec3 n{0, 1, 0};
        if (surface_->floor(from, max_drop, h, light, nullptr, &n, true)) {
            height = h;
            normal = n.y < 0 ? Vec3{-n.x, -n.y, -n.z} : n;
            found = true;
        }
    }
    if (objects_) {
        float t = 0;
        Vec3 n{0, 1, 0};
        if (objects_->first_hit(up(from, 1.0f), up(from, -max_drop), t, &n)) {
            const float h = from.y + 1.0f - t * (max_drop + 1.0f);
            if (!found || h > height) {
                height = h;
                normal = n.y < 0 ? Vec3{-n.x, -n.y, -n.z} : n;
                found = true;
            }
        }
    }
    return found;
}

bool StaticHeroWorld::blocked(const Vec3& from, const Vec3& to) const {
    return (surface_ && surface_->segment_hits(from, to)) || (objects_ && objects_->segment_hits(from, to));
}

bool StaticHeroWorld::water(const Vec3& at, float& surface) const {
    return surface_ && surface_->water_surface(at, surface);
}

bool StaticHeroWorld::ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const {
    return ray_parts(from, to, water_hits, true, true, hit);
}

bool StaticHeroWorld::ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                                HeroRay& hit) const {
    const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (length < 1e-4f) return false;
    float best = 2.0f;
    if (surface_ && level) {
        Vec3 point;
        Vec3 normal;
        bool wet = false;
        bool back = false;
        if (surface_->trace(from, to, point, normal, !water_hits, &wet, nullptr, &back)) {
            const Vec3 o{point.x - from.x, point.y - from.y, point.z - from.z};
            best = std::sqrt(o.x * o.x + o.y * o.y + o.z * o.z) / length;
            hit.point = point;
            hit.normal = normal;
            hit.water = wet;
            hit.back = back;
        }
    }
    if (objects_ && objects) {
        float t = 0;
        Vec3 n{0, 1, 0};
        if (objects_->first_hit(from, to, t, &n) && t < best) {
            best = t;
            const float facing = n.x * d.x + n.y * d.y + n.z * d.z;
            hit.point = Vec3{from.x + d.x * t, from.y + d.y * t, from.z + d.z * t};
            hit.normal = facing > 0 ? Vec3{-n.x, -n.y, -n.z} : n;
            hit.water = false;
            hit.back = false;
        }
    }
    return best <= 1.0f;
}

HeroController::HeroController(ActorAsset& asset, const Vfs& vfs, const GuildMovement& movement, const Vec3& scale)
    : asset_(asset), vfs_(vfs), movement_(movement), scale_(scale) {
    const Aabb& box = asset.hierarchy.collision_bbox;
    if (box.max.x >= box.min.x) {
        radius_ = std::max(kMinRadius, std::max(box.max.x - box.min.x, box.max.z - box.min.z) * 0.5f * std::max(scale.x, scale.z));
    }
    half_width_ = radius_;
    const Aabb& body = asset.hierarchy.bbox;
    if (body.max.x >= body.min.x) {
        half_width_ = std::max(half_width_, (body.max.x - body.min.x) * 0.5f * scale.x);
        const float height = (body.max.y - body.min.y) * scale.y;
        const float footprint = (body.max.x - body.min.x) * scale.x + (body.max.z - body.min.z) * scale.z;
        size_ = (height + kSizeFootprint * footprint) / kSizeBase;
    }
    build_modes();
    stand_jump_ = find("T_STAND_2_JUMP");
    jump_ = find("S_JUMP");
    jump_land_ = find("T_JUMP_2_STAND");
    fall_short_ = find("S_FALLDN");
    fall_short_land_ = find("T_FALLDN_2_STAND");
    fall_long_ = find("S_FALL");
    fall_long_land_ = find("T_FALL_2_FALLEN");
    fallen_ = find("S_FALLEN");
    fallen_stand_ = find("T_FALLEN_2_STAND");
    fall_back_ = find("S_FALLB");
    fall_back_land_ = find("T_FALLB_2_FALLENB");
    fallen_back_ = find("S_FALLENB");
    fallen_back_stand_ = find("T_FALLENB_2_STAND");
    low_start_ = find("T_STAND_2_JUMPUPLOW");
    low_lift_ = find("S_JUMPUPLOW");
    low_end_ = find("T_JUMPUPLOW_2_STAND");
    mid_start_ = find("T_STAND_2_JUMPUPMID");
    mid_lift_ = find("S_JUMPUPMID");
    mid_end_ = find("T_JUMPUPMID_2_STAND");
    jump_up_start_ = find("T_STAND_2_JUMPUP");
    jump_up_ = find("S_JUMPUP");
    hang_ = find("S_HANG");
    hang_stand_ = find("T_HANG_2_STAND");
    slide_ = find("S_SLIDE");
    slide_back_ = find("S_SLIDEB");
    swim_ = find("S_SWIM");
    swim_forward_ = find("S_SWIMF");
    swim_back_ = find("S_SWIMB");
    swim_turn_left_ = find("T_SWIMTURNL");
    swim_turn_right_ = find("T_SWIMTURNR");
    dive_ = find("S_DIVE");
    dive_forward_ = find("S_DIVEF");
    dive_turn_left_ = find("T_DIVETURNL");
    dive_turn_right_ = find("T_DIVETURNR");
    for (const char* name : {"T_JUMP_2_RUNL", "T_JUMP_2_FALLDN", "T_FALLDN_2_FALL", "T_JUMPUP_2_HANG",
                             "T_HANG_2_FALLDN", "T_JUMPUP_2_FALLDN", "T_JUMPUPLOW_2_STAND", "T_JUMPUPMID_2_STAND",
                             "T_SWIM_2_SWIMF", "T_SWIMF_2_SWIM", "T_SWIM_2_SWIMB", "T_SWIMB_2_SWIM", "T_SWIM_2_DIVE",
                             "T_SWIMF_2_DIVE", "T_DIVE_2_DIVEF", "T_DIVEF_2_DIVE", "T_DIVE_2_SWIM", "T_DIVEF_2_SWIMF",
                             "T_WALKWL_2_SWIMF", "T_WALKWBL_2_SWIMB", "T_SWIMF_2_WALKWL", "T_SWIMB_2_WALKWBL",
                             "T_SWIM_2_HANG", "T_FALLDN_2_DIVE", "T_FALL_2_DIVE", "T_FALLB_2_DIVE"}) {
        cached(name);
    }
    auto cycle_speed = [&](int32_t index) {
        if (index < 0) return 0.0f;
        const Animation& anim = asset_.animations[index];
        if (!(anim.duration() > 0)) return 0.0f;
        const Vec3 cycle = root_travel(anim, 0, anim.duration());
        return std::hypot(cycle.x, cycle.z) / anim.duration() * scale_.z;
    };
    swim_forward_speed_ = cycle_speed(swim_forward_);
    dive_forward_speed_ = cycle_speed(dive_forward_);
    dive_root_ = swim_ >= 0 ? root_start(asset_.animations[swim_]).y * scale_.y : 0.0f;
    auto hands = [&](int32_t index, float& height, float& forward) {
        if (index < 0) return;
        const int left = asset_.hierarchy.find("BIP01 L HAND");
        const int right = asset_.hierarchy.find("BIP01 R HAND");
        if (left < 0 || right < 0) return;
        const auto pose = animation_pose(asset_.hierarchy, asset_.animations[index], 0);
        const Vec3 root = pose[0].translation();
        height = ((pose[left].translation().y + pose[right].translation().y) * 0.5f - root.y + asset_.stand_root.y) * scale_.y;
        forward = ((pose[left].translation().z + pose[right].translation().z) * 0.5f - root.z + asset_.stand_root.z) * scale_.z;
    };
    hands(hang_, hands_hang_, hands_reach_);
}

int32_t HeroController::find(const char* name) { return asset_.ensure_animation(vfs_, name); }

AnimationTransition HeroController::transition(const std::string& name) {
    AnimationTransition result = resolve_transition(asset_, vfs_, name, scale_.z);
    transitions_[name] = result;
    return result;
}

const AnimationTransition& HeroController::cached(const std::string& name) {
    const auto it = transitions_.find(name);
    if (it != transitions_.end()) return it->second;
    transition(name);
    return transitions_[name];
}

float HeroController::loop_speed(int mode) const {
    return mode >= 0 && mode < kHeroModeCount ? modes_[mode].speed : 0.0f;
}

void HeroController::build_modes() {
    const std::string prefix = weapon_mode_prefix(weapon_);
    jump_back_ = find(("T_" + prefix + "JUMPB").c_str());
    if (jump_back_ < 0) jump_back_ = find("T_JUMPB");
    for (int i = 0; i < kHeroModeCount; ++i) {
        Mode& m = modes_[i];
        const std::string n = i + 1 == kHeroModeCount ? kModeNames[i] : prefix + kModeNames[i];
        m.name = n;
        m.stand = find(("S_" + n).c_str());
        m.loop = find(("S_" + n + "L").c_str());
        m.back = find(("S_" + n + "BL").c_str());
        m.start = transition("T_" + n + "_2_" + n + "L");
        m.stop_left = transition("T_" + n + "L_2_" + n);
        m.stop_right = transition("T_" + n + "R_2_" + n);
        m.back_start = transition("T_" + n + "_2_" + n + "BL");
        m.back_stop = transition("T_" + n + "BL_2_" + n);
        m.back_stop_right = transition("T_" + n + "BR_2_" + n);
        m.strafe_left = find(("T_" + n + "STRAFEL").c_str());
        m.strafe_right = find(("T_" + n + "STRAFER").c_str());
        m.turn_left = find(("T_" + n + "TURNL").c_str());
        m.turn_right = find(("T_" + n + "TURNR").c_str());
        if (m.stand < 0) m.stand = modes_[1].stand;
    }
    for (int a = 0; a < kHeroModeCount; ++a) {
        for (int b = 0; b < kHeroModeCount; ++b) {
            if (a == b) continue;
            cached("T_" + modes_[a].name + "_2_" + modes_[b].name);
            cached("T_" + modes_[a].name + "L_2_" + modes_[b].name + "L");
        }
    }
    for (Mode& m : modes_) {
        m.speed = 0;
        if (m.loop < 0) continue;
        const Animation& loop = asset_.animations[m.loop];
        const Vec3 cycle = root_travel(loop, 0, loop.duration());
        if (loop.duration() > 0) m.speed = std::hypot(cycle.x, cycle.z) / loop.duration() * scale_.z;
    }
}

void HeroController::play(Actor& actor, int32_t index, float blend_in, float blend_out) {
    if (index < 0 || size_t(index) >= asset_.animations.size()) return;
    if (actor.animation == uint32_t(index) && asset_.animations[index].loops()) return;
    start_animation(actor, asset_, uint32_t(index), 0, true, blend_in, blend_out);
}

void HeroController::play(Actor& actor, const AnimationTransition& t) {
    if (t.animation >= 0) {
        play(actor, t.animation);
    } else if (t.target >= 0) {
        play(actor, t.target, t.blend_in, t.blend_out);
    }
}

void HeroController::play_next(Actor& actor) {
    const std::string next = asset_.animations[actor.animation].next;
    if (!next.empty()) {
        const AnimationTransition t = cached(next);
        if (t.valid()) {
            play(actor, t);
            return;
        }
    }
    play(actor, modes_[mode_].stand);
}

int HeroController::mode_of(const HeroInput& input) const {
    if (water_.present && water_.depth > movement_.water_knee * scale_.y) return 3;
    const bool sneak = input.sneak && !(monster_ && modes_[2].loop < 0);
    return sneak ? 2 : input.run ? 0 : 1;
}

int HeroController::mode_with(int32_t animation) const {
    for (int i = 0; i < kHeroModeCount; ++i) {
        const Mode& m = modes_[i];
        if (animation == m.stand || animation == m.loop || animation == m.back || animation == m.start.animation ||
            animation == m.stop_left.animation || animation == m.stop_right.animation ||
            animation == m.back_start.animation || animation == m.back_stop.animation ||
            animation == m.back_stop_right.animation || animation == m.strafe_left || animation == m.strafe_right) {
            return i;
        }
    }
    return -1;
}

float HeroController::target_yaw(const HeroInput& input) const {
    if (input.look) return input.look_yaw;
    if (std::hypot(input.move.x, input.move.y) < kDeadZone) return yaw_;
    return std::atan2(input.move.x, input.move.y);
}

HeroController::Intent HeroController::intent_of(const HeroInput& input) const {
    return intent_along(input, input.tank ? yaw_ : target_yaw(input));
}

HeroController::Intent HeroController::intent_along(const HeroInput& input, float yaw) const {
    const float length = std::hypot(input.move.x, input.move.y);
    if (length < kDeadZone) return Intent::None;
    const float s = std::sin(yaw);
    const float c = std::cos(yaw);
    const float forward = input.move.x * s + input.move.y * c;
    const float side = input.move.x * c - input.move.y * s;
    if (forward >= std::abs(side)) return Intent::Forward;
    if (-forward >= std::abs(side)) return Intent::Backward;
    return side > 0 ? Intent::Right : Intent::Left;
}

bool HeroController::is_turn_overlay(int32_t animation) const {
    if (animation < 0) return false;
    if (animation == swim_turn_left_ || animation == swim_turn_right_ || animation == dive_turn_left_ ||
        animation == dive_turn_right_) {
        return true;
    }
    for (const Mode& m : modes_) {
        if (animation == m.turn_left || animation == m.turn_right) return true;
    }
    return false;
}

bool HeroController::turn_overlay_done(const Actor& actor) const {
    if (actor.overlay < 0 || size_t(actor.overlay) >= asset_.animations.size()) return true;
    const Animation& animation = asset_.animations[actor.overlay];
    const float duration = animation.duration();
    if (duration <= 0) return true;
    const float time = animation.loops() ? std::fmod(actor.overlay_time, duration) : actor.overlay_time;
    return time / duration > kTurnOverlayFinish;
}

bool HeroController::is_stand(int32_t animation) const {
    for (const Mode& m : modes_) {
        if (animation == m.stand) return true;
    }
    return false;
}

bool HeroController::is_loop(int32_t animation) const {
    for (const Mode& m : modes_) {
        if (animation == m.loop || animation == m.start.animation) return true;
    }
    return false;
}

void HeroController::set_yaw(Actor& actor, float yaw) {
    yaw_ = wrap_angle(yaw);
    apply_rotation(actor);
}

void HeroController::apply_rotation(Actor& actor) {
    const float c = std::cos(yaw_);
    const float s = std::sin(yaw_);
    const float cp = std::cos(dive_pitch_);
    const float sp = std::sin(dive_pitch_);
    const float cr = std::cos(roll_angle_);
    const float sr = std::sin(roll_angle_);
    const Vec3 right{c, 0, -s};
    const Vec3 above{-s * sp, cp, -c * sp};
    const Vec3 r{cr * right.x + sr * above.x, cr * right.y + sr * above.y, cr * right.z + sr * above.z};
    const Vec3 u{cr * above.x - sr * right.x, cr * above.y - sr * right.y, cr * above.z - sr * right.z};
    actor.transform.rotation = {r.x, u.x, s * cp, r.y, u.y, sp, r.z, u.z, c * cp};
}

bool HeroController::roll_physics() const {
    return status_.state == HeroState::Fall || status_.state == HeroState::JumpUp || status_.state == HeroState::Slide;
}

void HeroController::roll_turn(float yaw_step, float dt) {
    if (!(dt > 0)) return;
    roll_turn_ = std::clamp(-yaw_step / (kPlayerTurnSpeed * dt), -1.0f, 1.0f);
}

void HeroController::reset_roll(Actor& actor) {
    roll_ = 0;
    roll_target_ = 0;
    if (roll_angle_ != 0) {
        roll_angle_ = 0;
        apply_rotation(actor);
    }
}

void HeroController::roll_begin(Actor& actor) {
    roll_turn_ = 0;
    if (movement_.disable_autoroll != 0 || roll_physics()) return;
    if (roll_ != roll_target_) {
        const float rate = movement_.gothic1 ? kRollRateG1 : kRollRate;
        const float step = rate * dt_ * 1000.0f * (roll_target_ == 0 ? 1.0f : kRollLeanShare);
        roll_ = roll_ < roll_target_ ? std::min(roll_ + step, roll_target_) : std::max(roll_ - step, roll_target_);
        roll_angle_ = (movement_.gothic1 ? kRollMaxG1 : kRollMax) * roll_ * kDegrees;
        apply_rotation(actor);
    }
    if (roll_ == 0 && status_.state != HeroState::Dive && std::fabs(std::sin(roll_angle_)) > kRollReset) {
        roll_angle_ = 0;
        apply_rotation(actor);
    }
}

void HeroController::roll_end(Actor& actor) {
    if (status_.state == HeroState::Swim) {
        if (roll_target_ != 0) reset_roll(actor);
        return;
    }
    if (status_.state == HeroState::Dive) {
        roll_target_ = roll_turn_;
        return;
    }
    const int32_t run = modes_[0].loop;
    roll_target_ = mode_ == 0 && run >= 0 && int32_t(actor.animation) == run ? roll_turn_ : 0;
}

Vec3 HeroController::feet(const Actor& actor) const {
    const Vec3& p = actor.transform.position;
    return status_.state == HeroState::Dive ? up(p, -dive_root_) : p;
}

float HeroController::rendered_root(const Actor& actor) const {
    if (actor.lock_root_height) {
        return (std::isfinite(actor.root_height) ? actor.root_height : asset_.stand_root.y) * scale_.y;
    }
    if (actor.animation >= asset_.animations.size()) return asset_.stand_root.y * scale_.y;
    return root_position(asset_.animations[actor.animation], actor.animation_time + actor.phase).y * scale_.y;
}

float HeroController::active_root(const Actor& actor, bool lowest) const {
    const auto has_root = [](const Animation& animation) {
        return std::find(animation.node_indices.begin(), animation.node_indices.end(), 0u) != animation.node_indices.end();
    };
    const auto& animations = asset_.animations;
    if (actor.animation >= animations.size()) return asset_.stand_root.y;
    float root = root_position(animations[actor.animation], actor.animation_time + actor.phase).y;
    if (!lowest) return root;
    for (const AnimationFade& fade : actor.fades) {
        if (size_t(fade.animation) >= animations.size() || !has_root(animations[fade.animation])) continue;
        root = std::min(root, root_position(animations[fade.animation], fade.time).y);
    }
    if (actor.overlay >= 0 && size_t(actor.overlay) < animations.size() && has_root(animations[actor.overlay])) {
        root = std::min(root, root_position(animations[actor.overlay], actor.overlay_time).y);
    }
    return root;
}

Vec3 HeroController::world_delta(const Actor& actor, const Vec3& local) const {
    const auto& r = actor.transform.rotation;
    const Vec3 v{local.x * scale_.x, local.y * scale_.y, local.z * scale_.z};
    return Vec3{r[0] * v.x + r[1] * v.y + r[2] * v.z, r[3] * v.x + r[4] * v.y + r[5] * v.z, r[6] * v.x + r[7] * v.y + r[8] * v.z};
}

Vec3 HeroController::origin(const Actor& actor) const {
    const float root = asset_.hierarchy.root_translation.y > 0 ? asset_.hierarchy.root_translation.y : asset_.stand_root.y;
    return up(actor.transform.position, root * scale_.y);
}

float HeroController::head_height() const {
    const Aabb& body = asset_.hierarchy.bbox;
    if (body.max.y < body.min.y) return kHeadroom * scale_.y;
    return (asset_.hierarchy.root_translation.y + body.max.y) * scale_.y;
}

float HeroController::body_height() const {
    const Aabb& body = asset_.hierarchy.bbox;
    if (body.max.y < body.min.y) return kHeadroom * scale_.y;
    return (body.max.y - body.min.y) * scale_.y;
}

void HeroController::place(Actor& actor, const HeroWorld& world, float yaw) {
    motor_.space.valid = false;
    halt_ = false;
    motor_.latent_time = 0;
    last_floor_known_ = false;
    if (dive_locked_) end_dive(actor, 0);
    roll_ = 0;
    roll_target_ = 0;
    roll_angle_ = 0;
    set_yaw(actor, yaw);
    actor.lock_root = true;
    actor.lock_root_height = false;
    float h = 0;
    Vec3 n;
    if (world.ground(up(actor.transform.position, 100.0f), 1000.0f, h, n)) {
        actor.transform.position.y = h;
        last_floor_ = h;
        last_floor_known_ = true;
    }
    play(actor, modes_[0].stand);
    status_ = HeroStatus{};
    mode_ = 0;
    water_ = sense_water(actor, world);
    status_.water_depth = water_.present ? water_.depth : 0;
    status_.water_surface = water_.present ? water_.surface : 0;
    if (water_.present && water_.depth > movement_.water_chest * scale_.y) {
        actor.transform.position.y = float_level(water_);
        start_swim(actor, water_);
    }
    status_.submerged = water_.present ? std::max(0.0f, water_.surface - feet(actor).y) : 0;
}

bool HeroController::clear(const HeroWorld& world, const Vec3& from, const Vec3& to, float lift, bool tall,
                           float band) const {
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float length = std::hypot(dx, dz);
    const Vec3 side = length > 1e-4f ? Vec3{-dz / length * half_width_, 0, dx / length * half_width_} : Vec3{};
    const float low = movement_.step_height * scale_.y + 10.0f;
    const float high = kHeadroom * scale_.y;
    const std::initializer_list<float> tall_probe{low, low + (high - low) / 3.0f, low + (high - low) * 2.0f / 3.0f,
                                                  high};
    const std::initializer_list<float> short_probe{low, kChestProbe * scale_.y};
    const std::initializer_list<float> band_probe{0.0f, band * 0.5f, band};
    for (const float h : band > 0 ? band_probe : tall ? tall_probe : short_probe) {
        for (const float offset : {0.0f, 1.0f, -1.0f}) {
            const Vec3 a{from.x + side.x * offset, from.y, from.z + side.z * offset};
            const Vec3 b{to.x + side.x * offset, to.y, to.z + side.z * offset};
            if (offset != 0.0f && world.blocked(up(from, h + lift), up(a, h + lift))) continue;
            if (world.blocked(up(a, h + lift), up(b, h + lift))) return false;
            if (offset == 0.0f && length <= 1e-4f) break;
        }
    }
    return true;
}

bool HeroController::enough_space(const Actor& actor, const HeroWorld& world, const Vec3& direction,
                                  bool swimming) const {
    const float r = kSizeRadius * size_;
    const Vec3 from = origin(actor);
    const Vec3& p = actor.transform.position;
    auto along = [&](float length) {
        return Vec3{from.x + direction.x * length, from.y, from.z + direction.z * length};
    };
    if (world.blocked(from, along(kSpaceProbe * r))) return false;
    if (swimming) return true;
    const Vec3 ahead = along(kSpaceFloorAhead * r);
    const bool knee = water_.present && water_.depth >= movement_.water_knee * scale_.y;
    float floor = -kNoFloor;
    HeroRay below;
    if (world.ray_parts(ahead, up(ahead, -kSpaceRayFar), false, true, false, below)) {
        floor = below.point.y;
        const float slope = std::acos(std::clamp(below.normal.y, -1.0f, 1.0f));
        if (!knee && slope < kPi && slope > movement_.slide_angle * kDegrees) {
            HeroRay cover;
            if (!world.ray_parts(ahead, below.point, false, false, true, cover)) return false;
        }
    }
    HeroRay above;
    if (world.ray(ahead, up(ahead, kSpaceRayFar), false, above)) {
        const float gap = above.point.y - floor;
        const CharSpace current = motor_.space.valid ? motor_.space : find_space(world, from);
        if (gap < body_height() && gap <= current.ceil - current.floor) return false;
    }
    if ((mode_ == 1 || mode_ == 2) && !(water_.present && water_.depth > movement_.water_knee * scale_.y)) {
        const Vec3 edge = along(r);
        if (!world.blocked(from, edge)) {
            const float drop = from.y - p.y + movement_.step_height * scale_.y;
            float height = 0;
            Vec3 n{0, 1, 0};
            if (!world.ground(edge, drop, height, n)) return false;
        }
    }
    return true;
}

bool HeroController::step_blocked(const HeroWorld& world, const Vec3& from, const Vec3& to) const {
    const float step = movement_.step_height * scale_.y;
    const float reach = kChestProbe * scale_.y;
    float height = 0;
    Vec3 normal{0, 1, 0};
    if (!world.ground(up(to, reach), reach + step, height, normal)) return false;
    return height > from.y + step;
}

bool HeroController::enclosed(const HeroWorld& world, const Vec3& at) const {
    const float step = movement_.step_height * scale_.y;
    const float reach = kHeadroom * scale_.y;
    float height = 0;
    Vec3 normal{0, 1, 0};
    if (!world.ground(up(at, reach), reach - step, height, normal)) return false;
    return height > at.y + step;
}

bool HeroController::push_out(Actor& actor, const HeroWorld& world) {
    Vec3& p = actor.transform.position;
    if (!enclosed(world, p)) return false;
    const float step = movement_.step_height * scale_.y;
    for (int ring = 1; ring <= kPushRings; ++ring) {
        const float reach = radius_ * 2.0f * float(ring);
        for (int turn = 0; turn < 8; ++turn) {
            const float angle = yaw_ + kPi + float(turn) * kPi * 0.25f;
            const Vec3 to{p.x + std::sin(angle) * reach, p.y, p.z + std::cos(angle) * reach};
            if (enclosed(world, to)) continue;
            float height = 0;
            Vec3 normal{0, 1, 0};
            if (!world.ground(up(to, step), step * 2.0f, height, normal)) continue;
            if (std::fabs(height - p.y) > step) continue;
            HeroRay wall;
            const Vec3 chest = origin(actor);
            if (world.ray_parts(chest, Vec3{to.x, chest.y, to.z}, false, true, false, wall)) continue;
            p.x = to.x;
            p.z = to.z;
            p.y = height;
            return true;
        }
    }
    return false;
}

bool HeroController::move_horizontal(Actor& actor, const HeroWorld& world, Vec3 delta, float lift, bool on_foot,
                                     float band) {
    motor_.space.valid = false;
    delta.y = 0;
    const float length = std::hypot(delta.x, delta.z);
    if (length < 1e-4f) return true;
    Vec3& p = actor.transform.position;
    auto attempt = [&](const Vec3& d) {
        const float l = std::hypot(d.x, d.z);
        if (l < 1e-4f) return false;
        const Vec3 probe{p.x + d.x + d.x / l * radius_, p.y, p.z + d.z + d.z / l * radius_};
        if (!clear(world, p, probe, lift, !on_foot, band)) return false;
        if (on_foot && step_blocked(world, p, probe)) return false;
        p.x += d.x;
        p.z += d.z;
        return true;
    };
    if (attempt(delta)) return true;
    const Vec3 direction{delta.x / length, 0, delta.z / length};
    for (const float angle : {0.6f, -0.6f, 1.1f, -1.1f}) {
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        const Vec3 d{(delta.x * c - delta.z * s) * c, 0, (delta.x * s + delta.z * c) * c};
        const Vec3 keep = p;
        if (!attempt(d)) continue;
        const Vec3 ahead{p.x + direction.x * radius_, p.y, p.z + direction.z * radius_};
        if (clear(world, p, ahead, lift, !on_foot, band)) return false;
        p = keep;
    }
    return false;
}

bool HeroController::follow_ground(Actor& actor, const HeroWorld& world, bool allow_fall) {
    Vec3& p = actor.transform.position;
    const float step = movement_.step_height * scale_.y;
    float h = 0;
    Vec3 n{0, 1, 0};
    if (world.ground(up(p, step), step * 2.0f, h, n)) {
        p.y = h;
        last_floor_ = h;
        last_floor_known_ = true;
        status_.grounded = true;
        return !floor_slides(actor, n, false);
    }
    if (void_below(actor, world, h) && std::fabs(h - p.y) <= step) {
        p.y = h;
        status_.grounded = true;
        return true;
    }
    if (allow_fall) start_fall(actor, carry_frames_ > 0 ? carried_ : status_.velocity);
    return false;
}

void HeroController::adopt_heading(const Actor& actor) {
    yaw_ = std::atan2(actor.transform.rotation[2], actor.transform.rotation[8]);
}

void HeroController::carry(const Vec3& velocity) {
    carried_ = velocity;
    carry_frames_ = kCarryFrames;
}

bool HeroController::void_below(const Actor& actor, const HeroWorld& world, float& floor) {
    const Vec3 vob = origin(actor);
    HeroRay hit;
    if (world.ray(vob, up(vob, -kSpaceRayFar), true, hit)) {
        last_floor_ = hit.point.y;
        last_floor_known_ = true;
        return false;
    }
    floor = last_floor_;
    return last_floor_known_;
}

float HeroController::slide_limit() const {
    return (movement_.slide_angle > 0 ? movement_.slide_angle : kSlideAngleDefault) * kDegrees;
}

float HeroController::bounce_limit() const {
    return (movement_.slide_angle2 > 0 ? movement_.slide_angle2 : kBounceAngleDefault) * kDegrees;
}

bool HeroController::floor_slides(Actor& actor, const Vec3& normal, bool sliding) {
    const bool wet = water_.present && water_.depth >= movement_.water_knee * scale_.y;
    if (wet) return false;
    const float angle = std::acos(std::clamp(normal.y, -1.0f, 1.0f));
    if (angle <= slide_limit() || angle >= kPi) return false;
    const Vec3& v = sliding ? slide_velocity_ : status_.velocity;
    if (!sliding && v.x * normal.x + v.y * normal.y + v.z * normal.z < 0) return false;
    if (angle >= bounce_limit()) {
        bounce(actor, normal);
        return true;
    }
    if (sliding && std::fabs(slide_normal_.x - normal.x) < kSlideNormalTolerance &&
        std::fabs(slide_normal_.y - normal.y) < kSlideNormalTolerance &&
        std::fabs(slide_normal_.z - normal.z) < kSlideNormalTolerance) {
        return true;
    }
    start_slide(actor, normal, v);
    return true;
}

void HeroController::start_slide(Actor& actor, const Vec3& normal, const Vec3& velocity) {
    const float along = velocity.x * normal.x + velocity.y * normal.y + velocity.z * normal.z;
    slide_velocity_ = Vec3{velocity.x - normal.x * along, velocity.y - normal.y * along + kSlideLift,
                           velocity.z - normal.z * along};
    slide_normal_ = normal;
    status_.state = HeroState::Slide;
    vertical_ = 0;
    stop_overlay(actor, asset_);
    const bool downhill = std::sin(yaw_) * normal.x + std::cos(yaw_) * normal.z > 0;
    play(actor, downhill ? slide_ : slide_back_);
}

void HeroController::bounce(Actor& actor, const Vec3& normal) {
    const float speed = kBounceImpulse / kRigidMass;
    start_fall(actor, Vec3{normal.x * speed, normal.y * speed, normal.z * speed}, true);
}

float HeroController::turn_step(float diff, float dt) const {
    const bool doubled = std::abs(diff) >= kTurnDoubleAngle || weapon_ != WeaponMode::None;
    return kPlayerTurnSpeed * (doubled ? 2.0f : 1.0f) * dt;
}

void HeroController::turn_to_enemy(Actor& actor, const HeroInput& input, float dt) {
    const Vec3& at = actor.transform.position;
    const float dx = input.target.x - at.x;
    const float dz = input.target.z - at.z;
    if (std::hypot(dx, dz) <= 1.0f) return;
    const float diff = wrap_angle(std::atan2(dx, dz) - yaw_);
    if (std::abs(diff) <= kEnemyTurnTolerance) return;
    const float step = std::min(std::abs(diff), kPlayerTurnSpeed * kEnemyTurnFactor * dt);
    set_yaw(actor, yaw_ + (diff > 0 ? step : -step));
}

float HeroController::tank_factor(const Actor& actor) const {
    const int32_t cur = int32_t(actor.animation);
    if (cur < 0 || size_t(cur) >= asset_.animations.size()) return 1.0f;
    const std::string& name = asset_.animations[size_t(cur)].name;
    const std::string prefix = weapon_mode_prefix(weapon_);
    if (cur == stand_jump_ || name == "T_" + prefix + "RUNL_2_JUMP" || name == "T_" + prefix + "RUNR_2_JUMP") {
        return kJumpTurnShare;
    }
    if (name == "T_" + prefix + "ATTACKL" || name == "T_" + prefix + "ATTACKR") return kAttackTurnShare;
    return 1.0f;
}

void HeroController::turn(Actor& actor, float target, float dt, bool overlay, int32_t left, int32_t right,
                          float factor) {
    const float diff = wrap_angle(target - yaw_);
    if (left < 0 && right < 0) {
        left = modes_[mode_].turn_left;
        right = modes_[mode_].turn_right;
    }
    const bool turning_overlay = actor.overlay >= 0 && is_turn_overlay(int32_t(actor.overlay));
    if (std::abs(diff) <= (exact_turn_ ? kExactTurn : kTurnTolerance)) {
        if (turning_overlay && (!overlay || turn_overlay_done(actor))) stop_overlay(actor, asset_);
        return;
    }
    const float rate = exact_turn_ ? kPlayerTurnSpeed * dt : turn_step(diff, dt);
    const float step = std::min(std::abs(diff), rate * factor);
    set_yaw(actor, yaw_ + (diff > 0 ? step : -step));
    roll_turn(diff > 0 ? step : -step, dt);
    if (overlay) {
        start_overlay(actor, asset_, diff > 0 ? right : left);
    } else if (turning_overlay) {
        stop_overlay(actor, asset_);
    }
}

void HeroController::tank_turn(Actor& actor, const HeroInput& input, bool overlay, int32_t left, int32_t right) {
    const bool turning_overlay = actor.overlay >= 0 && is_turn_overlay(int32_t(actor.overlay));
    if (overlay && input.turn_animated && input.turn != 0 && left >= 0 && right >= 0) {
        start_overlay(actor, asset_, input.turn > 0 ? right : left);
    } else if (turning_overlay && (!overlay || turn_overlay_done(actor))) {
        stop_overlay(actor, asset_);
    }
}

HeroController::Water HeroController::sense_water(const Actor& actor, const HeroWorld& world) const {
    Water water;
    const Vec3& p = actor.transform.position;
    float surface = 0;
    if (!world.water(p, surface)) return water;
    water.present = true;
    water.surface = surface;
    const float step = movement_.step_height * scale_.y;
    float floor = 0;
    Vec3 normal{0, 1, 0};
    if (world.ground(up(p, step), step + kWaterFloor, floor, normal)) {
        water.floor_known = true;
        water.floor = floor;
        water.depth = surface - floor;
    } else {
        water.depth = kWaterFloor;
    }
    return water;
}

HeroController::WaterMove HeroController::water_intent(const HeroInput& input, float dt) {
    const float length = std::hypot(input.move.x, input.move.y);
    const Intent intent = intent_of(input);
    const WaterMove now = intent == Intent::None ? WaterMove::None
                          : intent == Intent::Backward ? WaterMove::Back
                                                       : WaterMove::Ahead;
    const bool pushed = length >= kDeadZone && now != WaterMove::None;
    const bool changing = pushed && water_move_ != WaterMove::None && now != water_move_;
    if (pushed && !changing) {
        water_move_ = now;
        water_move_rest_ = kWaterMoveHold;
        return water_move_;
    }
    water_move_rest_ = std::max(0.0f, water_move_rest_ - dt);
    if (water_move_rest_ > 0) return water_move_;
    if (changing) {
        water_move_ = now;
        water_move_rest_ = kWaterMoveHold;
    } else if (length < kWaterRelease) {
        water_move_ = WaterMove::None;
    }
    return water_move_;
}

void HeroController::breathe(float dt) {
    status_.breath_max = std::max(movement_.dive_time, 0.0f);
    if (movement_.dive_time == kDiveTimeInfinite) {
        status_.breath = 0;
        return;
    }
    if (!breath_ready_) {
        breath_ = movement_.dive_time;
        breath_ready_ = true;
    }
    if (status_.state == HeroState::Dive && !status_.dead && !god_) {
        breath_ -= dt;
        const float interval = (movement_.dive_damage_interval > 0 ? movement_.dive_damage_interval : kDrownInterval) * 0.001f;
        if (breath_ < -interval) {
            breath_ = 0;
            ++status_.drown_hits;
        }
    } else if (breath_ < movement_.dive_time) {
        breath_ = std::min(movement_.dive_time, breath_ + kBreathRefill * dt);
    }
    status_.breath = std::max(breath_, 0.0f);
}

float HeroController::float_level(const Water& water) const {
    return water.surface;
}

bool HeroController::fall_animation_blocked(const Actor& actor) const {
    const bool knee = water_.present && water_.depth >= movement_.water_knee * scale_.y &&
                      water_.depth < movement_.water_chest * scale_.y && feet(actor).y < water_.surface;
    if (knee && (mode_ == 3 || status_.state == HeroState::Swim)) return true;
    const int32_t cur = int32_t(actor.animation);
    if (cur >= 0 && cur == fall_short_land_) return true;
    if (cur < 0 || size_t(cur) >= asset_.animations.size()) return false;
    const std::string& name = asset_.animations[size_t(cur)].name;
    return name == "T_DEAD" || name == "T_DEADB" || name == "S_DEAD" || name == "S_DEADB";
}

void HeroController::start_fall(Actor& actor, const Vec3& velocity, bool keep_speed) {
    const float share = keep_speed ? 1.0f : kFallVelocity;
    fall_animated_ = !fall_animation_blocked(actor);
    status_.state = HeroState::Fall;
    status_.grounded = false;
    status_.velocity = Vec3{velocity.x * share, velocity.y * share, velocity.z * share};
    status_.fall_height = 0;
    vertical_ = status_.velocity.y;
    fall_start_ = actor.transform.position.y;
    if (!fall_animated_) return;
    stop_overlay(actor, asset_);
    play(actor, fall_short_);
}

void HeroController::land(Actor& actor, const HeroInput& input, const HeroWorld& world) {
    if (enclosed(world, actor.transform.position) && push_out(actor, world)) {
        status_.fall_height = 0;
    }
    const int32_t cur = int32_t(actor.animation);
    const bool forward = intent_of(input) == Intent::Forward;
    const Vec3 impact{status_.velocity.x, vertical_, status_.velocity.z};
    status_.grounded = true;
    status_.last_landing = status_.fall_height;
    if (!fall_animated_) {
        fall_animated_ = true;
        status_.velocity = Vec3{};
        vertical_ = 0;
        status_.fall_height = 0;
        status_.hard_landing = false;
        status_.hurt = false;
        status_.state = cur == fall_short_land_ ? HeroState::Land : HeroState::Stand;
        return;
    }
    const bool backward = fall_back_ >= 0 && cur == fall_back_;
    status_.hard_landing = cur == fall_long_ || backward;
    const float damage = status_.hard_landing ? fall_damage(status_.fall_height) : 0.0f;
    flying_ = false;
    status_.hurt = damage > 0;
    if (damage > 0) {
        status_.fall_damage = damage;
        ++status_.falls;
    }
    status_.velocity = Vec3{};
    vertical_ = 0;
    if (status_.hard_landing) {
        play(actor, backward && fall_back_land_ >= 0 ? fall_back_land_ : fall_long_land_);
        status_.state = HeroState::Land;
        land_dust(actor);
    } else if (cur == fall_short_) {
        if (water_.present && water_.depth >= movement_.water_knee * scale_.y &&
            water_.depth < movement_.water_chest * scale_.y) {
            mode_ = 3;
        }
        const float step = movement_.step_height * scale_.y;
        float h = 0;
        Vec3 n{0, 1, 0};
        const Vec3& p = actor.transform.position;
        status_.velocity = impact;
        if (world.ground(up(p, step), step * 2.0f, h, n) && floor_slides(actor, n, false)) {
            status_.fall_height = 0;
            return;
        }
        status_.velocity = Vec3{};
        play(actor, fall_short_land_);
        status_.state = HeroState::Land;
        land_dust(actor);
    } else {
        const AnimationTransition& run = cached(std::string("T_JUMP_2_") + weapon_mode_prefix(weapon_) + "RUNL");
        if (forward && !input.jump_held && mode_ == 0 && run.valid()) {
            play(actor, run);
            status_.state = HeroState::Move;
        } else {
            play(actor, jump_land_);
            status_.state = HeroState::Land;
        }
        land_dust(actor);
    }
    status_.fall_height = 0;
}

void HeroController::land_dust(Actor& actor) {
    if (roll_angle_ != 0) {
        roll_angle_ = 0;
        apply_rotation(actor);
    }
    if (water_.present && water_.depth >= movement_.water_knee * scale_.y) return;
    status_.dust_at = actor.transform.position;
    ++status_.dust;
}

void HeroController::start_jump(Actor& actor, const HeroWorld& world) {
    const HeroLedge ledge = find_ledge(actor, world);
    stop_overlay(actor, asset_);
    if (ledge.kind != HeroLedgeKind::None) {
        start_climb(actor, ledge);
        return;
    }
    const Vec3 from = origin(actor);
    const float lift = std::sin(movement_.slide_angle * kDegrees) * kStandJumpClear;
    const Vec3 to{from.x + std::sin(yaw_) * kStandJumpClear, from.y + lift, from.z + std::cos(yaw_) * kStandJumpClear};
    const Vec3& p = actor.transform.position;
    const bool knee_water = water_.present && water_.depth > movement_.water_knee * scale_.y &&
                            water_.depth <= movement_.water_chest * scale_.y && water_.surface > p.y;
    if (stand_jump_ >= 0 && (ledge.found || (!world.blocked(from, to) && !knee_water))) {
        play(actor, stand_jump_);
        status_.state = HeroState::Jump;
        status_.grounded = false;
        fall_start_ = p.y;
        return;
    }
    const Vec3 head = up(p, head_height());
    if (jump_up_start_ < 0 || jump_up_ < 0 || world.blocked(head, up(head, kSizeRadius * size_))) return;
    climb_ = Climb{};
    climb_.top = p.y;
    fall_start_ = p.y;
    status_.grounded = false;
    vertical_ = 0;
    play(actor, jump_up_start_);
    status_.state = HeroState::JumpUp;
}

bool HeroController::jump_from_stand(Actor& actor, const HeroWorld& world) {
    start_jump(actor, world);
    return status_.state == HeroState::Jump || status_.state == HeroState::Climb || status_.state == HeroState::JumpUp;
}

void HeroController::jump_forward(Actor& actor, const HeroWorld& world) {
    const int32_t cur = int32_t(actor.animation);
    const Mode& m = modes_[mode_];
    if (mode_ != 0 || cur != m.loop) {
        if (cur != m.stand) return;
        jump_request_ = false;
        start_jump(actor, world);
        return;
    }
    const Vec3 from = origin(actor);
    const float lift = std::sin(movement_.slide_angle * kDegrees) * kRunJumpClear;
    const Vec3 to{from.x + std::sin(yaw_) * kRunJumpClear, from.y + lift, from.z + std::cos(yaw_) * kRunJumpClear};
    if (world.blocked(from, to)) {
        jump_request_ = false;
        return;
    }
    const Animation& loop = asset_.animations[cur];
    const float d = loop.duration();
    if (d <= 0) return;
    const int foot = weapon_ != WeaponMode::None ? 2 : foot_window(std::fmod(actor.animation_time + actor.phase, d) / d);
    if (foot == 0) return;
    const std::string prefix = weapon_mode_prefix(weapon_);
    const int32_t take_off = find(("T_" + prefix + (foot == 1 ? "RUNL_2_JUMP" : "RUNR_2_JUMP")).c_str());
    jump_request_ = false;
    if (take_off < 0) return;
    stop_overlay(actor, asset_);
    play(actor, take_off);
    status_.state = HeroState::Jump;
    status_.grounded = false;
    fall_start_ = actor.transform.position.y;
}

void HeroController::start_climb(Actor& actor, const HeroLedge& ledge) {
    climb_ = Climb{};
    climb_.kind = ledge.kind;
    climb_.top = ledge.point.y;
    climb_.ledge = ledge;
    fall_start_ = actor.transform.position.y;
    status_.grounded = false;
    if (ledge.kind == HeroLedgeKind::Low || ledge.kind == HeroLedgeKind::Mid) {
        play(actor, ledge.kind == HeroLedgeKind::Low ? low_start_ : mid_start_);
        status_.state = HeroState::Climb;
    } else {
        play(actor, jump_up_start_);
        vertical_ = 0;
        status_.state = HeroState::JumpUp;
    }
}

void HeroController::finish_climb(Actor& actor, const HeroWorld& world) {
    actor.lock_root_height = false;
    Vec3& p = actor.transform.position;
    const float step = movement_.step_height * scale_.y;
    float h = 0;
    Vec3 n;
    if (world.ground(up(p, step), step * 2.0f, h, n)) p.y = h;
    status_.climbed = climb_.top - fall_start_;
    status_.grounded = true;
    status_.velocity = Vec3{};
    climb_ = Climb{};
    motor_.space.valid = false;
    halt_ = false;
    play(actor, modes_[mode_].stand);
    status_.state = HeroState::Stand;
}

void HeroController::let_go(Actor& actor, const AnimationTransition& into) {
    climb_ = Climb{};
    play(actor, into);
    status_.state = HeroState::Fall;
    status_.fall_height = 0;
    fall_animated_ = true;
    fall_start_ = actor.transform.position.y;
}

void HeroController::start_swim(Actor& actor, const Water& water) {
    status_.state = HeroState::Swim;
    water_move_ = WaterMove::None;
    water_move_rest_ = 0;
    status_.grounded = false;
    status_.velocity = Vec3{};
    status_.fall_height = 0;
    status_.dived = 0;
    vertical_ = 0;
    stop_overlay(actor, asset_);
    actor.transform.position.y = float_level(water);
    const int32_t cur = int32_t(actor.animation);
    const AnimationTransition& from_walk = cached("T_WALKWL_2_SWIMF");
    const AnimationTransition& from_back = cached("T_WALKWBL_2_SWIMB");
    if (cur == modes_[3].loop && from_walk.valid()) {
        play(actor, from_walk);
    } else if (cur == modes_[3].back && from_back.valid()) {
        play(actor, from_back);
    } else {
        play(actor, swim_);
    }
}

void HeroController::start_dive(Actor& actor) {
    if (dive_ < 0) return;
    enter_dive(actor);
    const AnimationTransition& into = cached("T_SWIM_2_DIVE");
    if (into.valid()) {
        play(actor, into);
    } else {
        play(actor, dive_);
    }
}

void HeroController::enter_dive(Actor& actor) {
    actor.transform.position.y += rendered_root(actor);
    dive_locked_ = true;
    status_.state = HeroState::Dive;
    status_.grounded = false;
    status_.fall_height = 0;
    status_.dived = 0;
    status_.velocity = Vec3{};
    vertical_ = 0;
    dive_pitch_ = 0;
    status_.dive_pitch = 0;
    actor.lock_root_height = true;
    actor.root_height = 0;
    stop_overlay(actor, asset_);
    apply_rotation(actor);
}

void HeroController::end_dive(Actor& actor, float root) {
    actor.transform.position.y -= root;
    dive_locked_ = false;
    dive_pitch_ = 0;
    status_.dive_pitch = 0;
    actor.lock_root_height = false;
    actor.root_height = std::numeric_limits<float>::quiet_NaN();
    apply_rotation(actor);
}

void HeroController::surface_from_dive(Actor& actor) {
    end_dive(actor, dive_root_);
    status_.state = HeroState::Swim;
    status_.dived = 0;
    stop_overlay(actor, asset_);
    play(actor, swim_);
}

float HeroController::dive_pitch_target(const HeroInput& input) const {
    if (input.surface) return kDivePitchLimit;
    float pitch = std::clamp(input.look_pitch, -kDivePitchLimit, kDivePitchLimit);
    if (std::hypot(input.move.x, input.move.y) >= kDeadZone && intent_of(input) != Intent::Backward) {
        const float along = std::cos(target_yaw(input) - input.facing);
        pitch = std::atan2(std::sin(pitch) * std::max(along, 0.0f), std::cos(pitch));
    }
    return pitch;
}

bool HeroController::leave_water(Actor& actor, const HeroInput& input, const HeroWorld& world, const Water& water) {
    if (!water.present || water.depth > (movement_.water_chest - kWaterHysteresis) * scale_.y) return false;
    swim_exit_ = true;
    water_move_ = WaterMove::None;
    water_move_rest_ = 0;
    Vec3& p = actor.transform.position;
    if (water.floor_known) p.y = water.floor;
    status_.grounded = true;
    status_.velocity = Vec3{};
    status_.fall_height = 0;
    vertical_ = 0;
    stop_overlay(actor, asset_);
    mode_ = mode_of(input);
    const int32_t cur = int32_t(actor.animation);
    const AnimationTransition& to_walk = cached("T_SWIMF_2_WALKWL");
    const AnimationTransition& to_back = cached("T_SWIMB_2_WALKWBL");
    const AnimationTransition& into_back = cached("T_SWIM_2_SWIMB");
    const bool backing = cur == swim_back_ || (into_back.animation >= 0 && cur == into_back.animation);
    if (backing && to_back.valid()) {
        play(actor, to_back);
        status_.state = HeroState::Backward;
    } else if (cur == swim_forward_ && to_walk.valid() && modes_[3].loop >= 0) {
        play(actor, to_walk);
        status_.state = HeroState::Move;
    } else {
        play(actor, modes_[mode_].stand);
        status_.state = HeroState::Stand;
    }
    if (cur == swim_ || cur == swim_forward_ || backing) {
        move_horizontal(actor, world, Vec3{std::sin(yaw_) * kStandUpStep, 0, std::cos(yaw_) * kStandUpStep}, 0, true);
    }
    follow_ground(actor, world, false);
    return true;
}

bool HeroController::climb_out(Actor& actor, const HeroWorld& world) {
    const HeroLedge ledge = find_ledge(actor, world, yaw_, true);
    if (!ledge.found) return false;
    const AnimationTransition& grab = cached("T_SWIM_2_HANG");
    if (!grab.valid() || hang_ < 0 || hang_stand_ < 0) return false;
    Vec3& p = actor.transform.position;
    const Aabb& body = asset_.hierarchy.bbox;
    const float top = p.y + rendered_root(actor) + (body.max.y >= body.min.y ? body.max.y * scale_.y : 0.0f);
    if (std::fabs(ledge.point.y - top) >= kSwimClimbReach * size_) return false;
    climb_ = Climb{};
    climb_.kind = HeroLedgeKind::Hang;
    climb_.top = ledge.point.y;
    climb_.ledge = ledge;
    fall_start_ = p.y;
    if (std::hypot(ledge.facing.x, ledge.facing.z) > 1e-4f) set_yaw(actor, std::atan2(ledge.facing.x, ledge.facing.z));
    relax_hands(actor, dt_);
    status_.grounded = false;
    status_.velocity = Vec3{};
    vertical_ = 0;
    stop_overlay(actor, asset_);
    play(actor, grab);
    status_.state = HeroState::Hang;
    return true;
}

void HeroController::swim_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                               bool ended) {
    Vec3& p = actor.transform.position;
    if (!water_.present) {
        start_fall(actor, status_.velocity);
        return;
    }
    if (leave_water(actor, input, world, water_)) return;

    const Vec3 start = p;
    move_horizontal(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), -kSwimProbe * scale_.y, false,
                    kSwimBand * scale_.y);
    status_.velocity = Vec3{(p.x - start.x) / dt, 0, (p.z - start.z) / dt};

    const float rise = kFloatRise * scale_.y * dt;
    p.y = std::clamp(float_level(water_), p.y - rise, p.y + rise);

    WaterMove move = water_intent(input, dt);
    if (move == WaterMove::Back &&
        !enough_space(actor, world, Vec3{-std::sin(yaw_), 0, -std::cos(yaw_)}, true)) {
        move = WaterMove::None;
    }
    const bool ahead = move == WaterMove::Ahead;
    if (input.dive && !dive_held_) {
        if (movement_.gothic1 && climb_out(actor, world)) return;
        start_dive(actor);
        return;
    }

    if (input.tank) {
        tank_turn(actor, input, int32_t(actor.animation) == swim_ && !ahead, swim_turn_left_, swim_turn_right_);
    } else {
        turn(actor, target_yaw(input), dt, int32_t(actor.animation) == swim_ && !ahead, swim_turn_left_, swim_turn_right_);
    }
    if (ended) play_next(actor);
    const int32_t cur = int32_t(actor.animation);
    if (cur != swim_ && cur != swim_forward_ && cur != swim_back_) {
        status_.state = HeroState::Swim;
        return;
    }
    if (ahead) {
        if (cur == swim_) {
            play(actor, cached("T_SWIM_2_SWIMF"));
        } else if (cur != swim_forward_) {
            play(actor, swim_forward_);
        }
    } else if (move == WaterMove::Back) {
        if (cur == swim_) {
            play(actor, cached("T_SWIM_2_SWIMB"));
        } else if (cur != swim_back_) {
            play(actor, swim_back_);
        }
    } else if (cur == swim_forward_) {
        play(actor, cached("T_SWIMF_2_SWIM"));
    } else if (cur == swim_back_) {
        play(actor, cached("T_SWIMB_2_SWIM"));
    } else if (cur != swim_) {
        play(actor, swim_);
    }
    status_.state = HeroState::Swim;
}

void HeroController::dive_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                               bool ended) {
    Vec3& p = actor.transform.position;
    if (!water_.present) {
        end_dive(actor, dive_root_);
        start_fall(actor, status_.velocity);
        return;
    }
    status_.dived += dt;
    const WaterMove move = water_intent(input, dt);
    if (water_.depth <= movement_.water_knee * scale_.y) {
        end_dive(actor, dive_root_);
        leave_water(actor, input, world, water_);
        return;
    }

    const float rate = (input.surface ? kSurfacePitchRate : kDiveSteerRate) * dt;
    dive_pitch_ += std::clamp(dive_pitch_target(input) - dive_pitch_, -rate, rate);
    status_.dive_pitch = dive_pitch_;
    const bool ahead = move == WaterMove::Ahead || input.surface;
    if (input.tank) {
        tank_turn(actor, input, int32_t(actor.animation) == dive_ && !ahead, dive_turn_left_, dive_turn_right_);
    } else {
        turn(actor, target_yaw(input), dt, int32_t(actor.animation) == dive_ && !ahead, dive_turn_left_, dive_turn_right_);
    }
    apply_rotation(actor);

    const int32_t cur = int32_t(actor.animation);
    const bool entering = cur == cached("T_SWIM_2_DIVE").animation;
    const bool loop = cur == dive_ || cur == dive_forward_;
    const Aabb& body = asset_.hierarchy.bbox;
    const float reach = (body.max.y > body.min.y ? body.max.y : kHeadroom * 0.4f) * scale_.y;
    const float rising = std::max(std::sin(dive_pitch_), 0.0f);
    const float sinking = std::max(-std::sin(dive_pitch_), 0.0f);
    const Vec3 start = p;
    const Vec3 delta = world_delta(actor, loop ? Vec3{0, 0, local.z} : local);
    move_horizontal(actor, world, Vec3{delta.x, 0, delta.z}, 0, false, kDiveBand * scale_.y);
    float dy = delta.y;
    if (dy > 0 && world.blocked(p, up(p, dy + kDiveHeadroom * scale_.y + reach * rising))) dy = 0;
    p.y += dy;
    float floor = 0;
    Vec3 normal{0, 1, 0};
    if (world.ground(up(p, 1.0f), kWaterFloor, floor, normal)) {
        p.y = std::max(p.y, std::min(floor + kDiveClearance * scale_.y + reach * sinking, water_.surface));
    }
    const float top = water_.surface + dive_root_;
    p.y = std::min(p.y, std::max(top, start.y));
    status_.velocity = Vec3{(p.x - start.x) / dt, (p.y - start.y) / dt, (p.z - start.z) / dt};

    if (ahead && !entering && dive_pitch_ > 0 &&
        (p.y + reach * rising >= water_.surface || p.y >= top - kFloatTolerance)) {
        surface_from_dive(actor);
        return;
    }

    if (ended) play_next(actor);
    const int32_t now = int32_t(actor.animation);
    if (now != dive_ && now != dive_forward_) return;
    if (ahead && now == dive_) {
        play(actor, cached("T_DIVE_2_DIVEF"));
    } else if (!ahead && now == dive_forward_) {
        play(actor, cached("T_DIVEF_2_DIVE"));
    }
}

int32_t HeroController::weapon_animation(const char* suffix) {
    return find((std::string("S_") + weapon_mode_prefix(weapon_) + suffix).c_str());
}

bool HeroController::busy() const {
    return status_.state == HeroState::ChangeWeapon || status_.state == HeroState::Attack ||
           status_.state == HeroState::Parry || status_.state == HeroState::Stumble ||
           status_.state == HeroState::Unconscious || status_.state == HeroState::Dead;
}

void HeroController::set_weapon(Actor& actor, WeaponMode mode) {
    if (mode == weapon_) return;
    weapon_ = mode;
    wanted_weapon_ = mode;
    status_.weapon = mode;
    const int mode_before = mode_;
    build_modes();
    mode_ = mode_before;
    if (status_.state == HeroState::Stand || status_.state == HeroState::Turn) {
        play(actor, modes_[mode_].stand);
    }
}

void HeroController::set_weapons(WeaponMode melee, WeaponMode ranged) {
    if (monster_) return;
    melee_weapon_ = melee;
    ranged_weapon_ = ranged;
}

void HeroController::set_monster(Actor& actor) {
    monster_ = true;
    magic_available_ = false;
    melee_weapon_ = WeaponMode::Fist;
    ranged_weapon_ = WeaponMode::Fist;
    set_weapon(actor, WeaponMode::Fist);
    play(actor, modes_[mode_].stand);
}

bool HeroController::bow_step(Actor& actor, const HeroInput& input, bool ended) {
    const std::string p = weapon_ == WeaponMode::Crossbow ? "CBOW" : "BOW";
    const int32_t aim_in = find(("T_" + p + "RUN_2_" + p + "AIM").c_str());
    const int32_t aim_out = find(("T_" + p + "AIM_2_" + p + "RUN").c_str());
    const int32_t shoot = find(("S_" + p + "SHOOT").c_str());
    const int32_t reload = find(("T_" + p + "RELOAD").c_str());
    const int32_t stand = modes_[mode_].stand;
    const int32_t cur = int32_t(actor.animation);
    const bool shoot_pressed = input.attack && !shoot_held_;
    shoot_held_ = input.attack;
    auto leave = [&]() {
        stop_combine(actor.point);
        aim_stage_ = 5;
        if (aim_out >= 0) {
            play(actor, aim_out);
        } else {
            aim_stage_ = 0;
            play(actor, stand);
        }
    };
    auto aim_now = [&]() {
        if (!actor.point.ready()) return;
        float x = 0.5f;
        float y = 0.5f;
        if (input.has_target) {
            const Vec3 at = origin(actor);
            const float dx = input.target.x - at.x;
            const float dz = input.target.z - at.z;
            const float azimuth = std::remainder(std::atan2(dx, dz) - yaw_, 2.0f * kPi);
            const float elevation = std::atan2(input.target.y - at.y, std::hypot(dx, dz));
            x = std::clamp(azimuth / kDegrees / 90.0f + 0.5f, 0.0f, 1.0f);
            y = std::clamp(1.0f - (elevation / kDegrees / 90.0f + 0.5f), 0.0f, 1.0f);
        }
        aim_combine(actor.point, x, y);
    };
    switch (aim_stage_) {
        case 0:
            if (!input.munition) {
                begin_weapon_change(actor, WeaponMode::None);
                return true;
            }
            if (!input.aim || !is_stand(cur) || aim_in < 0) return false;
            stop_overlay(actor, asset_);
            play(actor, aim_in);
            aim_stage_ = 1;
            status_.state = HeroState::Aim;
            return true;
        case 1:
            status_.state = HeroState::Aim;
            if (cur == aim_in && !ended) return true;
            play(actor, stand);
            aim_stage_ = 2;
            prepare_combine(asset_, vfs_, "S_" + p + "AIM", actor.point);
            aim_now();
            return true;
        case 2:
            status_.state = HeroState::Aim;
            if (!input.munition || !input.aim) {
                leave();
                return true;
            }
            aim_now();
            if (shoot_pressed) {
                status_.shot = true;
                aim_stage_ = 3;
                stop_combine(actor.point);
                if (shoot >= 0) play(actor, shoot);
            }
            return true;
        case 3:
            status_.state = HeroState::Aim;
            aim_stage_ = 4;
            if (reload >= 0) {
                play(actor, reload);
                return true;
            }
            [[fallthrough]];
        case 4:
            status_.state = HeroState::Aim;
            if (reload >= 0 && cur == reload && !ended) return true;
            play(actor, stand);
            aim_stage_ = 2;
            prepare_combine(asset_, vfs_, "S_" + p + "AIM", actor.point);
            aim_now();
            return true;
        default:
            status_.state = HeroState::Aim;
            if (aim_out >= 0 && cur == aim_out && !ended) return true;
            aim_stage_ = 0;
            status_.state = HeroState::Stand;
            play(actor, stand);
            return true;
    }
}

bool HeroController::change_weapon(Actor& actor, const HeroInput& input) {
    const bool melee = input.draw_melee && !draw_held_;
    const bool ranged = input.draw_ranged && !ranged_held_;
    const bool magic = input.draw_magic && !magic_held_;
    if (monster_) {
        if (!melee && !ranged && !magic) return false;
        if (!is_stand(int32_t(actor.animation))) return false;
        return script_animation(actor, "T_WARN", false);
    }
    if (input.holster && weapon_ != WeaponMode::None) return begin_weapon_change(actor, WeaponMode::None);
    if (!melee && !ranged && !magic) return false;
    WeaponMode wanted = weapon_;
    if (magic) {
        wanted = weapon_ == WeaponMode::Magic || !magic_available_ ? WeaponMode::None : WeaponMode::Magic;
    } else if (melee) {
        wanted = melee_mode(weapon_) ? WeaponMode::None : melee_weapon_;
    } else {
        const bool armed = weapon_ == WeaponMode::Bow || weapon_ == WeaponMode::Crossbow;
        wanted = armed ? WeaponMode::None : ranged_weapon_;
    }
    return begin_weapon_change(actor, wanted);
}

bool HeroController::begin_weapon_change(Actor& actor, WeaponMode wanted) {
    if (wanted == weapon_) return false;
    aim_stage_ = 0;
    stop_combine(actor.point);
    const std::string away = weapon_mode_prefix(weapon_);
    const std::string draw = weapon_mode_prefix(wanted);
    weapon_from_ = weapon_;
    wanted_weapon_ = wanted;
    weapon_stage_ = 0;
    attack_time_ = 0;
    status_.state = HeroState::ChangeWeapon;
    stop_overlay(actor, asset_);
    if (weapon_ != WeaponMode::None) {
        play(actor, find(("T_" + away + "RUN_2_" + away).c_str()));
    } else {
        play(actor, find(("T_RUN_2_" + draw).c_str()));
        weapon_stage_ = 1;
    }
    return true;
}

void HeroController::weapon_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended) {
    if (!follow_ground(actor, world, true)) return;
    turn(actor, target_yaw(input), dt, false);
    const int32_t current = int32_t(actor.animation);
    if (current >= 0 && size_t(current) < asset_.animations.size()) {
        const Animation& animation = asset_.animations[current];
        const float before = attack_time_;
        attack_time_ += dt * speed_scale_;
        for (const AnimationEvent& event : animation.events) {
            if (event.type != "DEF_FIGHTMODE" || event.time < before || event.time > attack_time_) continue;
            const WeaponMode target = wanted_weapon_;
            set_weapon(actor, weapon_mode_of_tag(event.slot));
            wanted_weapon_ = target;
        }
    }
    if (!ended) return;
    const std::string away = weapon_mode_prefix(weapon_from_);
    const std::string draw = weapon_mode_prefix(wanted_weapon_);
    attack_time_ = 0;
    if (weapon_stage_ == 0) {
        weapon_stage_ = 1;
        if (wanted_weapon_ == WeaponMode::None) {
            play(actor, find(("T_" + away + "_2_RUN").c_str()));
        } else {
            play(actor, find(("T_" + away + "_2_" + draw).c_str()));
        }
        return;
    }
    if (weapon_stage_ == 1 && wanted_weapon_ != WeaponMode::None) {
        weapon_stage_ = 2;
        play(actor, find(("T_" + draw + "_2_" + draw + "RUN").c_str()));
        return;
    }
    set_weapon(actor, wanted_weapon_);
    status_.state = HeroState::Stand;
    play(actor, modes_[mode_].stand);
}

bool HeroController::start_attack(Actor& actor, const HeroInput& input) {
    if (!melee_mode(weapon_)) return false;
    if (input.has_target) {
        const Vec3& at = actor.transform.position;
        const float dx = input.target.x - at.x;
        const float dz = input.target.z - at.z;
        const float distance = std::hypot(dx, dz);
        if (distance > 1.0f && distance <= input.target_reach) set_yaw(actor, std::atan2(dx, dz));
    }
    const std::string prefix = weapon_mode_prefix(weapon_);
    int32_t animation = -1;
    if (input.attack_left) animation = find(("T_" + prefix + "ATTACKL").c_str());
    if (animation < 0 && input.attack_right) animation = find(("T_" + prefix + "ATTACKR").c_str());
    if (animation < 0) animation = find(("S_" + prefix + "ATTACK").c_str());
    if (animation < 0) return false;
    attack_timing_ = attack_timing(asset_, animation);
    if (!attack_timing_.valid()) return false;
    attack_time_ = 0;
    attack_swing_ = -1;
    combo_step_ = 0;
    combo_open_ = true;
    combo_continue_ = false;
    combo_hit_pending_ = true;
    status_.attack_swing = -1;
    status_.state = HeroState::Attack;
    stop_overlay(actor, asset_);
    start_animation(actor, asset_, uint32_t(animation), 0, true);
    return true;
}

void HeroController::end_combo(Actor& actor) {
    const int32_t current = int32_t(actor.animation);
    const bool moving = current >= 0 && asset_.animations[current].name.find("MOVE") != std::string::npos;
    attack_timing_ = AttackTiming{};
    attack_swing_ = -1;
    status_.attack_swing = -1;
    status_.attack_hit = false;
    if (moving && modes_[mode_].loop >= 0) {
        status_.state = HeroState::Move;
        play(actor, modes_[mode_].loop);
        return;
    }
    status_.state = HeroState::Stand;
    play(actor, modes_[mode_].stand);
}

void HeroController::attack_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt,
                                 const Vec3& local, bool ended) {
    attack_time_ += dt * speed_scale_;
    if (input.has_target && (input.lock_target || input.attack || input.attack_left || input.attack_right)) {
        turn_to_enemy(actor, input, dt);
    }
    ground_move(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), false);
    if (!follow_ground(actor, world, true)) return;
    status_.velocity = Vec3{};
    if (combo_step_ < 0 || size_t(combo_step_) >= attack_timing_.swings.size()) {
        end_combo(actor);
        return;
    }
    const AttackSwing& swing = attack_timing_.swings[size_t(combo_step_)];
    const float now = attack_time_;
    const bool request = (input.attack && !attack_held_) || (input.attack_left && !attack_left_held_) ||
                         (input.attack_right && !attack_right_held_);
    if (request && combo_open_) {
        combo_open_ = false;
        if (swing.window_end > swing.window_begin && now >= swing.window_begin && now <= swing.window_end) {
            combo_continue_ = true;
            const Animation& animation = asset_.animations[actor.animation];
            const float frame = animation.fps > 0 ? 1.0f / animation.fps : 0.0f;
            attack_time_ = std::max(0.0f, swing.window_end - frame);
            actor.animation_time = attack_time_ - actor.phase;
        }
    }
    if (combo_hit_pending_ && swing.hit >= 0 && now >= swing.hit) {
        combo_hit_pending_ = false;
        status_.attack_hit = true;
        status_.attack_swing = combo_step_;
        attack_swing_ = combo_step_;
    }
    if (now < swing.hit_end && !ended) return;
    if (combo_continue_) {
        ++combo_step_;
        combo_open_ = true;
        combo_continue_ = false;
        combo_hit_pending_ = true;
        status_.attack_swing = -1;
        if (size_t(combo_step_) < attack_timing_.swings.size()) return;
    }
    end_combo(actor);
}

char HeroController::hit_direction() const {
    if (status_.state != HeroState::Attack || combo_step_ < 0 || size_t(combo_step_) >= attack_timing_.directions.size()) return 'O';
    return attack_timing_.directions[size_t(combo_step_)];
}

bool HeroController::start_parry(Actor& actor, const HeroInput& input, bool jump) {
    if (!melee_mode(weapon_)) return false;
    const std::string prefix = weapon_mode_prefix(weapon_);
    const char* suffix[kParadeVariants] = {"PARADE_0", "PARADE_0_A2", "PARADE_0_A3"};
    int32_t animation = jump ? find(("T_" + prefix + "PARADEJUMPB").c_str()) : -1;
    if (jump && animation < 0) return false;
    if (!jump && movement_.gothic1) animation = find(("T_" + prefix + "PARADE_" + input.parade_direction).c_str());
    for (int i = 0; i < kParadeVariants && animation < 0 && !movement_.gothic1; ++i) {
        const int index = (parry_variant_ + i) % kParadeVariants;
        animation = find(("T_" + prefix + suffix[index]).c_str());
        if (animation >= 0) parry_variant_ = (index + 1) % kParadeVariants;
    }
    if (animation < 0) return false;
    attack_timing_ = attack_timing(asset_, animation);
    attack_time_ = 0;
    status_.parrying = false;
    status_.state = HeroState::Parry;
    stop_overlay(actor, asset_);
    start_animation(actor, asset_, uint32_t(animation), 0, true);
    return true;
}

bool HeroController::parries(const Actor& actor, const Vec3& attacker, bool attacker_human, bool attacker_fist,
                             bool attacker_fly) const {
    if (attacker_fly) return false;
    std::string parade;
    for (const int64_t index : {int64_t(actor.animation), int64_t(actor.overlay)}) {
        if (index < 0 || size_t(index) >= asset_.animations.size()) continue;
        const std::string& name = asset_.animations[size_t(index)].name;
        const size_t at = name.find("PARADE");
        if (at != std::string::npos && at > 0) {
            parade = name;
            break;
        }
    }
    if (parade.empty()) return false;
    const Vec3& p = actor.transform.position;
    const float azimuth = std::remainder(std::atan2(attacker.x - p.x, attacker.z - p.z) - yaw_, 2.0f * kPi) / kDegrees;
    if (std::fabs(std::trunc(azimuth)) > kParadeAzimuth) return false;
    const bool jump = parade.find("JUMP") != std::string::npos;
    if (!attacker_human && attacker_fist && !jump) return false;
    return !jump || weapon_ == WeaponMode::Melee1H || weapon_ == WeaponMode::Melee2H;
}

void HeroController::parry_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt,
                                const Vec3& local, bool ended) {
    attack_time_ += dt * speed_scale_;
    if (local.x != 0 || local.z != 0) ground_move(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), false);
    if (!follow_ground(actor, world, true)) return;
    if (!input.tank) turn(actor, target_yaw(input), dt, false);
    status_.velocity = Vec3{};
    status_.parrying = true;
    if (!ended) return;
    status_.parrying = false;
    if (input.back_jump && start_parry(actor, input, true)) return;
    if (input.parry && start_parry(actor, input)) return;
    attack_timing_ = AttackTiming{};
    status_.state = HeroState::Stand;
    play(actor, modes_[mode_].stand);
}

void HeroController::hurt_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended) {
    if (!follow_ground(actor, world, true)) return;
    status_.velocity = Vec3{};
    (void)input;
    (void)dt;
    if (!ended) return;
    status_.state = HeroState::Stand;
    play(actor, modes_[mode_].stand);
}

void HeroController::hurt(Actor& actor, float from_yaw, bool heavy) {
    if (status_.dead) return;
    status_.hurt = true;
    if (!heavy) {
        const int32_t overlay = find("T_GOTHIT");
        if (overlay >= 0) start_overlay(actor, asset_, overlay);
        return;
    }
    const float front = std::fabs(wrap_angle(from_yaw + kPi - yaw_));
    const int32_t animation = find(front < kStumbleAngle ? "T_STUMBLEB" : "T_STUMBLE");
    if (animation < 0) return;
    attack_timing_ = AttackTiming{};
    status_.attack_hit = false;
    status_.parrying = false;
    stop_overlay(actor, asset_);
    start_animation(actor, asset_, uint32_t(animation), 0, true);
    status_.state = HeroState::Stumble;
}

void HeroController::knock_out(Actor& actor, float from_yaw) {
    if (status_.dead || status_.down) return;
    status_.down = true;
    status_.parrying = false;
    status_.attack_hit = false;
    status_.velocity = Vec3{};
    standing_up_ = false;
    stop_overlay(actor, asset_);
    wounded_back_ = std::fabs(wrap_angle(from_yaw + kPi - yaw_)) < kWoundedBackAngle;
    const int32_t animation = find(wounded_back_ ? "T_STAND_2_WOUNDEDB" : "T_STAND_2_WOUNDED");
    if (animation >= 0) start_animation(actor, asset_, uint32_t(animation), 0, true);
    status_.state = HeroState::Unconscious;
}

void HeroController::finished(Actor& actor) {
    if (!status_.down || status_.dead) return;
    const int32_t animation = find(wounded_back_ ? "T_WOUNDEDB_2_DEADB" : "T_WOUNDED_2_DEAD");
    if (animation >= 0) start_animation(actor, asset_, uint32_t(animation), 0, true);
}

void HeroController::scale_fall_height(float factor) { movement_.fall_down_height *= factor; }

void HeroController::adopt(const HeroController& other, Actor& actor) {
    yaw_ = other.yaw_;
    movement_.fall_down_height = other.movement_.fall_down_height;
    melee_weapon_ = other.melee_weapon_;
    ranged_weapon_ = other.ranged_weapon_;
    speed_scale_ = other.speed_scale_;
    breath_ = other.breath_;
    breath_ready_ = other.breath_ready_;
    dive_pitch_ = other.dive_pitch_;
    magic_available_ = other.magic_available_;
    monster_ = other.monster_;
    wounded_back_ = other.wounded_back_;
    set_weapon(actor, other.weapon_);
    status_ = other.status_;
    status_.weapon = weapon_;
    const HeroState state = other.status_.state;
    if (state != HeroState::Dead && state != HeroState::Unconscious && state != HeroState::Swim && state != HeroState::Dive) {
        status_.state = HeroState::Stand;
        aim_stage_ = 0;
        play(actor, modes_[mode_].stand);
    }
    apply_rotation(actor);
}

bool HeroController::magic_play(Actor& actor, const std::string& name) {
    if (weapon_ != WeaponMode::Magic) return false;
    const int32_t animation = name.empty() ? modes_[mode_].stand : asset_.ensure_animation(vfs_, name);
    if (animation < 0) return false;
    stop_overlay(actor, asset_);
    play(actor, animation);
    return true;
}

bool HeroController::animation_is(const Actor& actor, const std::string& name) const {
    const size_t current = size_t(actor.animation);
    return current < asset_.animations.size() && asset_.animations[current].name == name;
}

bool HeroController::in_walk_cycle(const Actor& actor) const {
    const int32_t current = int32_t(actor.animation);
    for (const Mode& m : modes_) {
        if (current == m.loop || current == m.start.animation || current == m.stop_left.animation ||
            current == m.stop_right.animation) {
            return true;
        }
    }
    return false;
}

bool HeroController::stand_up(Actor& actor) {
    if (!status_.down || status_.dead) return false;
    if (standing_up_) return true;
    const int32_t animation = find(wounded_back_ ? "T_WOUNDEDB_2_STAND" : "T_WOUNDED_2_STAND");
    standing_up_ = true;
    if (animation >= 0) {
        start_animation(actor, asset_, uint32_t(animation), 0, true);
        return true;
    }
    standing_up_ = false;
    status_.down = false;
    status_.state = HeroState::Stand;
    play(actor, modes_[mode_].stand);
    return true;
}

void HeroController::kill(Actor& actor, float from_yaw) {
    if (status_.dead) return;
    if (status_.state == HeroState::Swim || status_.state == HeroState::Dive) {
        drown(actor);
        return;
    }
    if (status_.down) {
        status_.dead = true;
        status_.parrying = false;
        status_.attack_hit = false;
        standing_up_ = false;
        status_.state = HeroState::Dead;
        return;
    }
    status_.dead = true;
    status_.parrying = false;
    status_.attack_hit = false;
    const float front = std::fabs(wrap_angle(from_yaw + kPi - yaw_));
    const int32_t animation = find(front < kStumbleAngle ? "T_DEADB" : "T_DEAD");
    stop_overlay(actor, asset_);
    if (animation >= 0) start_animation(actor, asset_, uint32_t(animation), 0, true);
    status_.state = HeroState::Dead;
    status_.velocity = Vec3{};
}

void HeroController::drown(Actor& actor) {
    if (status_.dead) return;
    status_.dead = true;
    status_.parrying = false;
    status_.attack_hit = false;
    stop_overlay(actor, asset_);
    const int32_t animation = find("T_DIVE_2_DROWNED");
    const int32_t still = find("S_DROWNED");
    if (status_.state == HeroState::Dive) {
        const int32_t shown = animation >= 0 ? animation : still;
        end_dive(actor, shown >= 0 ? root_start(asset_.animations[size_t(shown)]).y * scale_.y : dive_root_);
    }
    if (animation >= 0) {
        start_animation(actor, asset_, uint32_t(animation), 0, true);
    } else if (still >= 0) {
        start_animation(actor, asset_, uint32_t(still), 0, true);
    }
    status_.state = HeroState::Dead;
    status_.velocity = Vec3{};
}

void HeroController::look_step(Actor& actor, float dt) {
    if (look_pending_ || look_stop_) prepare_combine(asset_, vfs_, "T_LOOK", actor.look);
    if (look_stop_) {
        aim_combine(actor.look, 0.5f, 0.5f);
        look_stop_ = false;
    }
    if (look_pending_ && look_direct_) {
        look_pending_ = false;
        aim_combine(actor.look, look_x_, look_y_);
    }
    if (look_pending_) {
        look_pending_ = false;
        const Vec3& p = actor.transform.position;
        const Aabb& box = asset_.hierarchy.collision_bbox;
        const float center = box.max.y < box.min.y
                                 ? kLookCenter
                                 : (asset_.hierarchy.root_translation.y + (box.min.y + box.max.y) * 0.5f) * scale_.y;
        const float dx = look_point_.x - p.x;
        const float dz = look_point_.z - p.z;
        const float azimuth = std::remainder(std::atan2(dx, dz) - yaw_, 2.0f * kPi) / kDegrees;
        const float elevation = std::atan2(look_point_.y - (p.y + center), std::hypot(dx, dz)) / kDegrees;
        if (std::fabs(azimuth) >= kLookAzimuth) {
            aim_combine(actor.look, 0.5f, 0.5f);
        } else {
            aim_combine(actor.look, 0.5f + azimuth / kLookAzimuthSpan, 0.5f - elevation / kLookElevationSpan);
        }
    }
    advance_combine(actor.look, dt);
}

bool HeroController::script_animation(Actor& actor, const std::string& name, bool move) {
    const int32_t animation = asset_.ensure_animation(vfs_, name);
    if (animation < 0 || busy() || !status_.grounded) return false;
    if (asset_.animations[size_t(animation)].layer > 1) {
        start_overlay(actor, asset_, animation);
        script_overlay_ = animation;
        return true;
    }
    if (status_.state != HeroState::Stand && status_.state != HeroState::Turn && status_.state != HeroState::Move &&
        status_.state != HeroState::Backward && status_.state != HeroState::Strafe) {
        return false;
    }
    stop_overlay(actor, asset_);
    play(actor, animation);
    script_animation_ = animation;
    script_move_ = move;
    return true;
}

void HeroController::script_turn(float yaw) {
    script_turning_ = true;
    script_yaw_ = yaw;
}

void HeroController::script_weapon(bool draw) {
    script_weapon_ = draw ? 1 : 0;
    script_weapon_started_ = false;
}

void HeroController::script_stop() {
    script_animation_ = -1;
    script_overlay_ = -1;
    script_turning_ = false;
    script_weapon_ = -1;
    script_weapon_started_ = false;
}

bool HeroController::script_busy() const {
    return script_animation_ >= 0 || script_overlay_ >= 0 || script_turning_ || script_weapon_ >= 0 ||
           (script_weapon_started_ && status_.state == HeroState::ChangeWeapon);
}

bool HeroController::take_script_interrupt() {
    const bool interrupted = script_interrupted_;
    script_interrupted_ = false;
    return interrupted;
}

void HeroController::teleport(Actor& actor, const Vec3& position, float yaw) {
    script_stop();
    stop_walk();
    if (dive_locked_) end_dive(actor, 0);
    actor.transform.position = position;
    motor_.space.valid = false;
    motor_.latent_time = 0;
    roll_ = 0;
    roll_target_ = 0;
    roll_angle_ = 0;
    set_yaw(actor, yaw);
    if (status_.state != HeroState::Dead && status_.state != HeroState::Unconscious) {
        status_.state = HeroState::Stand;
        play(actor, modes_[mode_].stand);
    }
}

void HeroController::look_at(const Vec3& point) {
    look_point_ = point;
    look_pending_ = true;
    look_direct_ = false;
    look_stop_ = false;
}

void HeroController::look_toward(float x, float y) {
    look_x_ = x;
    look_y_ = y;
    look_pending_ = true;
    look_direct_ = true;
    look_stop_ = false;
}

void HeroController::stop_look() {
    look_stop_ = true;
    look_pending_ = false;
}

bool HeroController::long_fall_below(const Actor& actor, const HeroWorld& world) const {
    const float reach = movement_.fall_down_height - kFallCheck;
    if (reach <= 0) return true;
    float height = 0;
    Vec3 normal{0, 1, 0};
    return !world.ground(feet(actor), reach, height, normal);
}

float HeroController::fall_damage(float height) const {
    const float safe = flying_ ? 0.0f : movement_.fall_down_height;
    const float damage = (height + kFallDamageSlack - safe) * kFallDamageShare * movement_.fall_down_damage;
    return std::max(0.0f, damage);
}

void HeroController::fly(Actor& actor, const Vec3& velocity, bool backward) {
    if (status_.dead) return;
    const int32_t animation = backward && fall_back_ >= 0 ? fall_back_ : fall_long_;
    if (animation < 0) return;
    actor.transform.position.y += kFlyLift;
    status_.state = HeroState::Fall;
    status_.grounded = false;
    status_.velocity = velocity;
    status_.fall_height = 0;
    vertical_ = velocity.y;
    fall_start_ = actor.transform.position.y;
    fall_animated_ = true;
    flying_ = true;
    stop_overlay(actor, asset_);
    play(actor, animation);
}

void HeroController::drop(Actor& actor, const HeroWorld& world, float yaw, const Vec3& velocity) {
    if (status_.dead) return;
    motor_.space.valid = false;
    set_yaw(actor, yaw);
    actor.lock_root = true;
    actor.lock_root_height = false;
    status_ = HeroStatus{};
    mode_ = 0;
    flying_ = false;
    water_ = sense_water(actor, world);
    start_fall(actor, velocity);
}

void HeroController::walk_to(const HeroWalk& walk) {
    walk_ = walk;
    walk_active_ = true;
    walk_stage_ = 0;
    walk_side_ = 0;
    walk_budget_ = -1;
    status_.walking = true;
}

void HeroController::stop_walk() {
    walk_active_ = false;
    walk_stage_ = 0;
    status_.walking = false;
}

bool HeroController::walk_sight(const Actor& actor, const HeroWorld& world) const {
    if (!walk_.sight_needed) return true;
    const Vec3 eye = up(actor.transform.position, asset_.stand_root.y * scale_.y);
    const Vec3 end{eye.x + (walk_.sight.x - eye.x) * kWalkSight, eye.y + (walk_.sight.y - eye.y) * kWalkSight,
                   eye.z + (walk_.sight.z - eye.z) * kWalkSight};
    return !world.blocked(eye, end);
}

float HeroController::walk_heading(const Actor& actor, const HeroWorld& world, float direct, float distance) {
    const Vec3& p = actor.transform.position;
    const float probe = std::min(distance, half_width_ + kWalkProbe);
    auto open = [&](float angle) {
        const Vec3 to{p.x + std::sin(angle) * probe, p.y, p.z + std::cos(angle) * probe};
        return clear(world, p, to, 0);
    };
    if (open(direct)) return direct;
    auto scan = [&](float side) {
        for (int k = 1; k <= kWalkScanSteps; ++k) {
            if (open(direct + side * float(k) * kWalkScan)) return k;
        }
        return 0;
    };
    if (walk_side_ == 0) {
        const int right = scan(1.0f);
        const int left = scan(-1.0f);
        if (right == 0 && left == 0) return direct;
        const bool go_right = left == 0 || (right != 0 && right <= left);
        walk_side_ = go_right ? 1.0f : -1.0f;
        return direct + walk_side_ * float(go_right ? right : left) * kWalkScan;
    }
    if (const int k = scan(walk_side_)) return direct + walk_side_ * float(k) * kWalkScan;
    if (const int k = scan(-walk_side_)) {
        walk_side_ = -walk_side_;
        return direct + walk_side_ * float(k) * kWalkScan;
    }
    return direct;
}

void HeroController::walk_input(const Actor& actor, const HeroWorld& world, const HeroInput& player,
                                HeroInput& driven, float dt) {
    const bool taken_over = std::hypot(player.move.x, player.move.y) >= kDeadZone || player.jump || player.attack ||
                            player.attack_left || player.attack_right || player.parry || player.draw_melee ||
                            player.draw_ranged || player.dive;
    if (taken_over || status_.dead || status_.down) {
        stop_walk();
        return;
    }
    const Vec3& p = actor.transform.position;
    const float dx = walk_.goal.x - p.x;
    const float dz = walk_.goal.z - p.z;
    const float distance = std::hypot(dx, dz);
    driven.sneak = false;
    driven.run = walk_.run;
    driven.move = Vec2{};
    driven.look = false;
    if (walk_stage_ == 0 && (distance > walk_.stop_distance || !walk_sight(actor, world))) {
        if (walk_budget_ < 0) {
            walk_budget_ = walk_.timeout > 0 ? walk_.timeout : distance * (walk_.run ? kWalkRunTime : kWalkSlowTime);
        }
        walk_budget_ -= dt;
        if (walk_budget_ <= 0) {
            stop_walk();
            status_.stuck = true;
            return;
        }
        const float heading = walk_heading(actor, world, std::atan2(dx, dz), distance);
        driven.move = Vec2{std::sin(heading), std::cos(heading)};
        driven.facing = heading;
        return;
    }
    if (walk_stage_ == 0) walk_stage_ = 1;
    const float wanted = walk_.face_goal && distance > 1.0f ? std::atan2(dx, dz) : walk_.face_yaw;
    if ((walk_.face || walk_.face_goal) && std::fabs(wrap_angle(wanted - yaw_)) > kExactTurn) {
        driven.look = true;
        driven.look_yaw = wanted;
        driven.facing = wanted;
        exact_turn_ = true;
        return;
    }
    stop_walk();
    status_.arrived = true;
}

void HeroController::update(Actor& actor, const HeroInput& player, const HeroWorld& world, float dt) {
    if (!(dt > 0) || asset_.animations.empty()) return;
    if (carry_frames_ > 0) --carry_frames_;
    status_.arrived = false;
    status_.stuck = false;
    HeroInput driven = player;
    exact_turn_ = false;
    if (walk_active_) walk_input(actor, world, player, driven, dt);
    const bool player_input = std::hypot(player.move.x, player.move.y) >= kDeadZone || player.jump || player.attack ||
                              player.attack_left || player.attack_right || player.parry || player.draw_melee ||
                              player.draw_ranged || player.dive;
    if (player_input && script_busy()) {
        script_stop();
        script_interrupted_ = true;
    }
    if (script_turning_) {
        if (std::fabs(std::remainder(script_yaw_ - yaw_, 2.0f * kPi)) <= kTurnTolerance) {
            script_turning_ = false;
        } else if (status_.state == HeroState::Stand || status_.state == HeroState::Turn) {
            driven.move = Vec2{};
            driven.look = true;
            driven.look_yaw = script_yaw_;
        }
    }
    if (monster_) script_weapon_ = -1;
    if (script_weapon_ >= 0 && !busy() &&
        (status_.state == HeroState::Stand || status_.state == HeroState::Turn || status_.state == HeroState::Move)) {
        const bool armed = weapon_ != WeaponMode::None;
        if ((script_weapon_ == 1) != armed) {
            driven.draw_melee = true;
            script_weapon_started_ = true;
        }
        script_weapon_ = -1;
    }
    const HeroInput& input = driven;
    dt_ = dt;
    roll_begin(actor);
    if (actor.animation >= asset_.animations.size()) play(actor, modes_[0].stand);
    const Animation& current = asset_.animations[actor.animation];
    const float before = actor.animation_time + actor.phase;
    const bool loops = current.loops();
    const float duration = current.duration();
    const float animation_dt = dt * speed_scale_;
    advance_blending(actor, asset_, animation_dt);
    actor.animation_time += animation_dt;
    if (actor.overlay >= 0) actor.overlay_time += animation_dt;
    const Vec3 local = root_travel(current, before, actor.animation_time + actor.phase);
    const bool ended = !loops && actor.animation_time >= duration;
    water_ = sense_water(actor, world);
    status_.attack_hit = false;
    status_.shot = false;
    status_.weapon = weapon_;
    look_step(actor, dt);
    if (status_.state == HeroState::Unconscious && !standing_up_ && !status_.dead && !events_pending_ &&
        intent_of(input) == Intent::Forward && (animation_is(actor, "S_WOUNDEDB") || animation_is(actor, "S_WOUNDED"))) {
        stand_up(actor);
    }
    if (status_.state == HeroState::Unconscious && standing_up_ && ended) {
        standing_up_ = false;
        status_.down = false;
        status_.state = HeroState::Stand;
        play(actor, modes_[mode_].stand);
        roll_end(actor);
        return;
    }
    if (status_.state == HeroState::Dead || status_.state == HeroState::Unconscious) {
        if (status_.state == HeroState::Dead && current.fly && water_.present) {
            Vec3& p = actor.transform.position;
            p.y += local.y * scale_.y;
            if (water_.floor_known) p.y = std::max(p.y, water_.floor);
        }
        if (ended) play_next(actor);
        roll_end(actor);
        return;
    }
    water_weapon_removed_ = false;
    if (!monster_ && water_.present && water_.depth > movement_.water_chest * scale_.y && weapon_ != WeaponMode::None) {
        set_weapon(actor, WeaponMode::None);
        water_weapon_removed_ = true;
    }
    if (script_overlay_ >= 0) {
        if (actor.overlay != script_overlay_) {
            script_overlay_ = -1;
        } else if (actor.overlay_time >= asset_.animations[size_t(script_overlay_)].duration()) {
            stop_overlay(actor, asset_);
            script_overlay_ = -1;
        }
    }
    bool scripted = false;
    if (script_animation_ >= 0) {
        if (static_cast<int32_t>(actor.animation) != script_animation_) {
            script_animation_ = -1;
        } else if (ended) {
            script_animation_ = -1;
            play_next(actor);
        } else {
            scripted = true;
            if (script_move_) {
                ground_move(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), false);
                if (!follow_ground(actor, world, true)) {
                    script_animation_ = -1;
                    scripted = false;
                }
            }
            if (scripted) status_.state = HeroState::Stand;
        }
    }
    if (!scripted && input.tank && input.turn != 0) {
        switch (status_.state) {
            case HeroState::Stand:
            case HeroState::Turn:
            case HeroState::Move:
            case HeroState::Backward:
            case HeroState::Strafe:
            case HeroState::Swim:
            case HeroState::Dive:
            case HeroState::Jump:
            case HeroState::Attack:
            case HeroState::Parry:
                set_yaw(actor, yaw_ + input.turn * tank_factor(actor));
                roll_turn(input.turn * tank_factor(actor), dt);
                break;
            default: break;
        }
    }
    if (!scripted) switch (status_.state) {
        case HeroState::Stand:
        case HeroState::Turn:
        case HeroState::Move:
        case HeroState::Backward:
        case HeroState::Strafe: ground_step(actor, input, world, dt, local, ended); break;
        case HeroState::Land: land_step(actor, input, world, dt, local, ended); break;
        case HeroState::Jump: jump_step(actor, input, world, dt, local, ended); break;
        case HeroState::Fall: air_step(actor, input, world, dt, ended); break;
        case HeroState::Climb:
        case HeroState::JumpUp:
        case HeroState::Hang:
        case HeroState::PullUp: climb_step(actor, input, world, dt, local, ended); break;
        case HeroState::Slide: slide_step(actor, input, world, dt, ended); break;
        case HeroState::Swim: swim_step(actor, input, world, dt, local, ended); break;
        case HeroState::Dive: dive_step(actor, input, world, dt, local, ended); break;
        case HeroState::ChangeWeapon: weapon_step(actor, input, world, dt, ended); break;
        case HeroState::Attack: attack_step(actor, input, world, dt, local, ended); break;
        case HeroState::Parry: parry_step(actor, input, world, dt, local, ended); break;
        case HeroState::Stumble: hurt_step(actor, input, world, dt, ended); break;
        case HeroState::Aim: ground_step(actor, input, world, dt, local, ended); break;
        case HeroState::Unconscious:
        case HeroState::Dead: break;
    }
    const bool climbing = status_.state == HeroState::Climb || status_.state == HeroState::JumpUp ||
                          status_.state == HeroState::Hang || status_.state == HeroState::PullUp;
    if (status_.state != HeroState::Dive && dive_locked_) end_dive(actor, dive_root_);
    const bool diving = status_.state == HeroState::Dive;
    float held = std::numeric_limits<float>::quiet_NaN();
    if (status_.state == HeroState::Swim) {
        swim_exit_ = false;
        held = active_root(actor, true);
    } else if (swim_exit_) {
        if (diving || climbing || actor.fades.empty()) {
            swim_exit_ = false;
        } else {
            held = active_root(actor, false);
        }
    }
    actor.lock_root_height = diving || (climbing && asset_.animations[actor.animation].fly) || std::isfinite(held);
    actor.root_height = diving ? 0.0f : held;
    status_.water_depth = water_.present ? water_.depth : 0;
    status_.water_surface = water_.present ? water_.surface : 0;
    status_.submerged = water_.present ? std::max(0.0f, water_.surface - feet(actor).y) : 0;
    if (status_.state != HeroState::Dive) status_.dived = 0;
    const int32_t shown = int32_t(actor.animation);
    status_.falling_flat = shown >= 0 && (shown == fall_long_ || (fall_back_ >= 0 && shown == fall_back_));
    status_.lying = shown >= 0 && (shown == fall_long_land_ || shown == fallen_ ||
                                   (fall_back_land_ >= 0 && shown == fall_back_land_) ||
                                   (fallen_back_ >= 0 && shown == fallen_back_));
    status_.gait = static_cast<HeroGait>(std::clamp(mode_, 0, kHeroModeCount - 1));
    if (status_.gait != HeroGait::Wade) status_.land_gait = status_.gait;
    breathe(dt);
    roll_end(actor);
    if (status_.state != HeroState::Fall) fall_animated_ = true;
    jump_held_ = input.jump;
    if (status_.state != HeroState::Stand && status_.state != HeroState::Turn && status_.state != HeroState::Move &&
        status_.state != HeroState::Backward && status_.state != HeroState::Strafe) {
        jump_request_ = false;
    }
    dive_held_ = input.dive;
    attack_held_ = input.attack;
    attack_left_held_ = input.attack_left;
    attack_right_held_ = input.attack_right;
    parry_held_ = input.parry;
    draw_held_ = input.draw_melee;
    ranged_held_ = input.draw_ranged;
    magic_held_ = input.draw_magic;
}

void HeroController::ground_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                                 bool ended) {
    const Vec3 start = actor.transform.position;
    const int32_t moving = int32_t(actor.animation);
    const int moving_mode = mode_with(moving);
    const bool sliding_walls =
        moving == jump_back_ ||
        (moving_mode >= 0 && (moving == modes_[moving_mode].loop || moving == modes_[moving_mode].start.animation ||
                              moving == modes_[moving_mode].back || moving == modes_[moving_mode].back_start.animation));
    const bool aiming = status_.state == HeroState::Aim && (weapon_ == WeaponMode::Bow || weapon_ == WeaponMode::Crossbow);
    const Vec3 step = aiming ? Vec3{0, 0, 0} : Vec3{local.x, 0, local.z};
    if (!ground_move(actor, world, world_delta(actor, step), sliding_walls)) {
        push_out(actor, world);
    }
    const Vec3 moved = actor.transform.position;
    status_.velocity = Vec3{(moved.x - start.x) / dt, 0, (moved.z - start.z) / dt};
    water_ = sense_water(actor, world);
    if (water_.present && water_.depth > movement_.water_chest * scale_.y && water_.surface > moved.y) {
        if (!water_weapon_removed_ && mode_ == 3) {
            start_swim(actor, water_);
            return;
        }
    }
    if (!follow_ground(actor, world, true)) return;
    if (change_weapon(actor, input)) return;
    if ((weapon_ == WeaponMode::Bow || weapon_ == WeaponMode::Crossbow) && bow_step(actor, input, ended)) return;
    if (weapon_ == WeaponMode::Magic && casting_) {
        status_.state = HeroState::Aim;
        if (ended) play_next(actor);
        return;
    }
    if (weapon_ == WeaponMode::Magic && status_.state == HeroState::Aim) status_.state = HeroState::Stand;
    if (input.parry && start_parry(actor, input)) return;
    if ((input.attack || input.attack_left || input.attack_right) && start_attack(actor, input)) return;

    if (input.tank && input.back_jump && start_parry(actor, input, true)) return;
    mode_ = mode_of(input);
    const Mode& m = modes_[mode_];
    const bool stance = input.lock_target && weapon_ != WeaponMode::None;
    const Vec3& at = actor.transform.position;
    const bool facing_enemy = stance && melee_mode(weapon_) && input.has_target &&
                              std::hypot(input.target.x - at.x, input.target.z - at.z) > 1.0f;
    const float stance_yaw = facing_enemy ? std::atan2(input.target.x - at.x, input.target.z - at.z) : input.facing;
    Intent intent = stance ? intent_along(input, stance_yaw) : intent_of(input);
    bool sidestep = false;
    if (stance && std::hypot(input.move.x, input.move.y) >= kDeadZone) {
        const float s = std::sin(stance_yaw);
        const float c = std::cos(stance_yaw);
        const float ahead = input.move.x * s + input.move.y * c;
        const float side = input.move.x * c - input.move.y * s;
        if (std::abs(ahead) < std::abs(side) * kSidestepCone) {
            sidestep = true;
            intent = side > 0 ? Intent::Right : Intent::Left;
        }
    }
    if (ended) play_next(actor);
    const int32_t cur = int32_t(actor.animation);
    const int owner = mode_with(cur);
    const bool standing = is_stand(cur);
    const bool loop_owner = owner >= 0 && cur == modes_[owner].loop;
    const bool back_owner = owner >= 0 && cur == modes_[owner].back;
    const bool strafing = owner >= 0 && (cur == modes_[owner].strafe_left || cur == modes_[owner].strafe_right);
    const float target = stance && (sidestep || facing_enemy || intent == Intent::Backward) ? stance_yaw : target_yaw(input);
    if (facing_enemy) {
        turn_to_enemy(actor, input, dt);
        if (actor.overlay >= 0 && is_turn_overlay(int32_t(actor.overlay))) stop_overlay(actor, asset_);
    } else if (input.tank && !stance) {
        tank_turn(actor, input, standing, m.turn_left, m.turn_right);
    } else {
        turn(actor, target, dt, standing);
    }
    if (!walk_active_) {
        const Vec3 facing{std::sin(yaw_), 0, std::cos(yaw_)};
        if (intent == Intent::Forward && standing && !enough_space(actor, world, facing)) intent = Intent::None;
        if (halt_ && !standing && (intent == Intent::Forward || intent == Intent::Backward)) intent = Intent::None;
        if (intent == Intent::Backward && !enough_space(actor, world, Vec3{-facing.x, 0, -facing.z})) intent = Intent::None;
    }

    auto stop_with_foot = [&](const AnimationTransition& left, const AnimationTransition& right, bool back) {
        if (!back && weapon_ != WeaponMode::None) {
            play(actor, m.stand);
            return;
        }
        const Animation& a = asset_.animations[cur];
        const float d = a.duration();
        if (d <= 0) return;
        const float progress = std::fmod(actor.animation_time + actor.phase, d) / d;
        int foot = foot_window(progress);
        if (back) {
            foot = progress < kBackFootEdge || progress > 1.0f - kBackFootEdge             ? 1
                   : progress > kBackFootMiddle && progress < 1.0f - kBackFootMiddle ? 2
                                                                                      : 0;
        }
        const AnimationTransition* stop = foot == 1 ? &left : foot == 2 ? &right : nullptr;
        if (stop && stop->valid()) {
            play(actor, *stop);
        } else if (stop && !left.valid() && !right.valid()) {
            play(actor, m.stand);
        }
    };

    switch (intent) {
        case Intent::Forward:
            if (cur == m.loop || cur == m.start.animation) break;
            if (loop_owner && owner != mode_) {
                const AnimationTransition& t = cached("T_" + modes_[owner].name + "L_2_" + m.name + "L");
                if (t.valid()) {
                    play(actor, t);
                } else {
                    play(actor, m.loop);
                }
            } else if (back_owner && modes_[owner].back_stop.valid()) {
                play(actor, modes_[owner].back_stop);
            } else if (standing || strafing || back_owner) {
                if (standing && m.start.valid()) {
                    play(actor, m.start);
                } else {
                    play(actor, m.loop);
                }
            }
            break;
        case Intent::None:
            if (loop_owner) {
                stop_with_foot(modes_[owner].stop_left, modes_[owner].stop_right, false);
            } else if (back_owner) {
                stop_with_foot(modes_[owner].back_stop, modes_[owner].back_stop_right, true);
            } else if (owner >= 0 && cur == modes_[owner].start.animation && weapon_ != WeaponMode::None) {
                play(actor, m.stand);
            } else if (strafing && asset_.animations[cur].loops()) {
                play(actor, m.stand);
            } else if (standing && cur != m.stand) {
                const AnimationTransition& t = cached("T_" + modes_[owner].name + "_2_" + m.name);
                if (t.valid()) {
                    play(actor, t);
                } else {
                    play(actor, m.stand);
                }
            }
            break;
        case Intent::Backward:
            if (loop_owner) {
                stop_with_foot(modes_[owner].stop_left, modes_[owner].stop_right, false);
            } else if (mode_ == 0 || m.back < 0) {
                if (standing && jump_back_ >= 0) play(actor, jump_back_);
            } else if (cur != m.back && cur != m.back_start.animation && (standing || strafing)) {
                if (standing && m.back_start.valid()) {
                    play(actor, m.back_start);
                } else {
                    play(actor, m.back);
                }
            }
            break;
        case Intent::Left:
        case Intent::Right: {
            const int32_t strafe = intent == Intent::Right ? m.strafe_right : m.strafe_left;
            if (strafe >= 0 && cur != strafe && (standing || strafing || loop_owner || back_owner)) play(actor, strafe);
            break;
        }
    }

    const int32_t now = int32_t(actor.animation);
    const int now_owner = mode_with(now);
    if (now == jump_back_ || (now_owner >= 0 && (now == modes_[now_owner].back || now == modes_[now_owner].back_start.animation ||
                                                  now == modes_[now_owner].back_stop.animation ||
                                                  now == modes_[now_owner].back_stop_right.animation))) {
        status_.state = HeroState::Backward;
    } else if (now_owner >= 0 && (now == modes_[now_owner].strafe_left || now == modes_[now_owner].strafe_right)) {
        status_.state = HeroState::Strafe;
    } else if (is_stand(now)) {
        status_.state = actor.overlay >= 0 ? HeroState::Turn : HeroState::Stand;
    } else {
        status_.state = HeroState::Move;
    }
    if (input.jump && !jump_held_) jump_request_ = now == modes_[mode_].loop || now == modes_[mode_].stand;
    if (jump_request_) jump_forward(actor, world);
}

void HeroController::land_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                               bool ended) {
    const Vec3 start = actor.transform.position;
    ground_move(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), false);
    status_.velocity = Vec3{(actor.transform.position.x - start.x) / dt, 0, (actor.transform.position.z - start.z) / dt};
    if (!follow_ground(actor, world, true)) return;
    const int32_t cur = int32_t(actor.animation);
    if (cur == fallen_ || (fallen_back_ >= 0 && cur == fallen_back_)) {
        if (intent_of(input) == Intent::Forward) {
            play(actor, cur == fallen_back_ && fallen_back_stand_ >= 0 ? fallen_back_stand_ : fallen_stand_);
        }
        return;
    }
    if (ended) {
        play_next(actor);
        const int32_t now = int32_t(actor.animation);
        if (is_stand(now) || is_loop(now)) status_.state = is_stand(now) ? HeroState::Stand : HeroState::Move;
    }
}

void HeroController::jump_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                               bool ended) {
    if (!input.tank) turn(actor, target_yaw(input), dt, false, -1, -1, kJumpTurnShare);
    const int32_t cur = int32_t(actor.animation);
    const Animation& a = asset_.animations[cur];
    const float base = root_position(a, 0).y;
    const float lift = std::max(0.0f, root_position(a, actor.animation_time).y - base) * scale_.y;
    const float earlier = std::max(0.0f, actor.animation_time - dt * speed_scale_);
    const float lift_before = std::max(0.0f, root_position(a, earlier).y - base) * scale_.y;
    const float rising = (lift - lift_before) / dt;
    Vec3& p = actor.transform.position;
    const Vec3 start = p;
    move_horizontal(actor, world, world_delta(actor, Vec3{local.x, 0, local.z}), lift, false);
    status_.velocity = Vec3{(p.x - start.x) / dt, rising, (p.z - start.z) / dt};
    const float step = movement_.step_height * scale_.y;
    float h = 0;
    Vec3 n;
    if (water_.present && water_.depth > movement_.water_chest * scale_.y && p.y + lift < water_.surface) {
        p.y += lift;
        start_fall(actor, status_.velocity, true);
        play(actor, cached("T_JUMP_2_FALLDN"));
        return;
    }
    if (world.ground(up(p, lift + step), lift + step * 2.0f, h, n) && p.y + lift < h) {
        const float d = a.duration();
        const float progress = d > 0 ? actor.animation_time / d : 1.0f;
        if (cur == stand_jump_ && rising < 0 && progress > kEarlyLanding) {
            p.y = h;
            status_.fall_height = std::max(0.0f, fall_start_ - h);
            land(actor, input, world);
            return;
        }
        p.y = h - lift;
    } else if (world.ground(up(p, step), step, h, n) && h > p.y) {
        p.y = h;
    }
    if (!ended) return;
    if (world.ground(up(p, kLandTolerance), step + kLandTolerance, h, n)) {
        p.y = h;
        status_.fall_height = std::max(0.0f, fall_start_ - h);
        land(actor, input, world);
        return;
    }
    status_.state = HeroState::Fall;
    status_.grounded = false;
    status_.fall_height = 0;
    vertical_ = 0;
    fall_start_ = p.y;
    play(actor, jump_);
}

void HeroController::air_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended) {
    Vec3& p = actor.transform.position;
    const bool head_under = water_.present && water_.depth > movement_.water_chest * scale_.y &&
                            water_.surface > p.y + head_height();
    if (head_under) {
        status_.velocity.x *= kWaterDrag;
        status_.velocity.z *= kWaterDrag;
        vertical_ *= kWaterDrag;
    }
    vertical_ -= kGravity * (head_under ? kWaterGravity : 1.0f) * dt;
    const Vec3 horizontal{status_.velocity.x * dt, 0, status_.velocity.z * dt};
    const float step = movement_.step_height * scale_.y;
    const float root = origin(actor).y - p.y;
    float h = 0;
    Vec3 n;
    const Vec3 before = p;
    bool free = move_horizontal(actor, world, horizontal, 0, true);
    if (world.ground(up(p, root), root - step, h, n) && h > p.y + step &&
        !(world.ground(up(before, root), root - step, h, n) && h > before.y + step)) {
        p = before;
        free = false;
    }
    if (!free) reflect_off_wall(actor, world, horizontal);
    const float dy = vertical_ * dt;
    bool floor = vertical_ <= 0 && world.ground(up(p, root), root + std::max(-dy, 0.0f), h, n) && h >= p.y + dy;
    if (!floor && vertical_ <= 0) floor = void_below(actor, world, h) && h >= p.y + dy;
    if (floor) {
        p.y = h;
        last_floor_ = h;
        last_floor_known_ = true;
        status_.fall_height = std::max(status_.fall_height, fall_start_ - h);
        status_.velocity.y = 0;
        land(actor, input, world);
        return;
    }
    p.y += dy;
    if (water_.present && water_.depth > movement_.water_chest * scale_.y && p.y + head_height() <= water_.surface) {
        const int32_t falling = int32_t(actor.animation);
        const AnimationTransition& splash = falling == fall_long_                     ? cached("T_FALL_2_DIVE")
                                            : fall_back_ >= 0 && falling == fall_back_ ? cached("T_FALLB_2_DIVE")
                                                                                       : cached("T_FALLDN_2_DIVE");
        flying_ = false;
        enter_dive(actor);
        if (splash.valid()) {
            play(actor, splash);
        } else {
            play(actor, dive_);
        }
        return;
    }
    status_.velocity.y = vertical_;
    status_.fall_height = std::max(status_.fall_height, fall_start_ - p.y);
    const int32_t cur = int32_t(actor.animation);
    if (cur == jump_ && status_.fall_height >= kJumpFallDistance * scale_.y) {
        play(actor, cached("T_JUMP_2_FALLDN"));
    } else if (cur == fall_short_ && status_.fall_height >= kFallCheck && long_fall_below(actor, world)) {
        const float ahead = status_.velocity.x * std::sin(yaw_) + status_.velocity.z * std::cos(yaw_);
        const AnimationTransition& back = cached("T_FALLDN_2_FALLB");
        play(actor, ahead < 0 && back.valid() ? back : cached("T_FALLDN_2_FALL"));
    } else if (ended) {
        play_next(actor);
    }
}

void HeroController::reflect_off_wall(const Actor& actor, const HeroWorld& world, const Vec3& move) {
    Vec3 v{status_.velocity.x, vertical_, status_.velocity.z};
    if (v.x * v.x + v.y * v.y + v.z * v.z > kReflectChaos) {
        auto spread = [&]() {
            random_ = random_ * 214013u + 2531011u;
            return float(int((random_ >> 16) & 0x7fffu) % kReflectSpread - kReflectOffset);
        };
        v.x = spread();
        v.y = spread();
        v.z = spread();
    }
    const float length = std::hypot(move.x, move.z);
    Vec3 n{0, 0, 0};
    if (length > 1e-4f) {
        const Vec3 from = origin(actor);
        const float reach = length + radius_;
        const Vec3 to{from.x + move.x / length * reach, from.y, from.z + move.z / length * reach};
        HeroRay hit;
        if (world.ray(from, to, false, hit)) {
            n = hit.normal;
        } else {
            n = Vec3{-move.x / length, 0, -move.z / length};
        }
    }
    const float n2 = n.x * n.x + n.y * n.y + n.z * n.z;
    if (n2 > 1.0f) {
        const float k = 1.0f / std::sqrt(n2);
        n = Vec3{n.x * k, n.y * k, n.z * k};
    }
    const float along = v.x * n.x + v.y * n.y + v.z * n.z;
    if (along < kReflectApproach) {
        const float push = (along - kReflectBias) * kReflectPush;
        const float damping = 1.0f / (dt_ * 1000.0f * kReflectDamping + 1.0f);
        v = Vec3{(v.x - n.x * push) * damping, (v.y - n.y * push) * damping, (v.z - n.z * push) * damping};
    }
    status_.velocity.x = v.x;
    status_.velocity.z = v.z;
    vertical_ = v.y;
}

void HeroController::climb_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local,
                                bool ended) {
    Vec3& p = actor.transform.position;
    const int32_t cur = int32_t(actor.animation);
    const Animation& a = asset_.animations[cur];
    const Vec3 delta = world_delta(actor, Vec3{local.x, a.fly ? local.y : 0, local.z});
    const Vec3 forward{std::sin(yaw_), 0, std::cos(yaw_)};
    const Vec3 edge = climb_.ledge.point;
    const Vec3 inside = add(edge, Vec3{climb_.ledge.onward.x * climb_.ledge.space, climb_.ledge.onward.y * climb_.ledge.space,
                                       climb_.ledge.onward.z * climb_.ledge.space});
    switch (status_.state) {
        case HeroState::Climb:
            p = add(p, delta);
            if (cur == low_lift_) lerp_feet(actor, low_end_, edge, dt);
            if (cur == mid_lift_) lerp_feet(actor, mid_end_, edge, dt);
            if ((low_end_ >= 0 && cur == low_end_) || (mid_end_ >= 0 && cur == mid_end_)) lerp_feet(actor, cur, inside, dt);
            if (ended) {
                if (a.next.empty()) {
                    finish_climb(actor, world);
                } else {
                    play_next(actor);
                }
            }
            break;
        case HeroState::JumpUp:
            if (cur == jump_up_start_) {
                ground_move(actor, world, Vec3{delta.x, 0, delta.z}, false);
                halt_ = false;
                if (ended) {
                    play(actor, jump_up_);
                    const float force = std::sqrt(kJumpUpGravity * movement_.jump_up * scale_.y);
                    vertical_ = force;
                    status_.velocity = Vec3{};
                    if (climb_.kind != HeroLedgeKind::None) {
                        const Vec3 root = origin(actor);
                        vertical_ = std::min(force, std::sqrt(kJumpUpGravity * std::fabs(climb_.top - root.y)));
                        const Vec3 to{edge.x - root.x, edge.y - root.y, edge.z - root.z};
                        const float l = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
                        if (l > 1e-3f) {
                            const float along = force * to.y / l;
                            status_.velocity = Vec3{to.x / l * along, 0, to.z / l * along};
                        }
                        if (std::hypot(climb_.ledge.facing.x, climb_.ledge.facing.z) > 1e-4f) {
                            set_yaw(actor, std::atan2(climb_.ledge.facing.x, climb_.ledge.facing.z));
                        }
                    }
                    fall_start_ = p.y;
                }
                break;
            }
            vertical_ -= kGravity * dt;
            {
                const Vec3 move{status_.velocity.x * dt, 0, status_.velocity.z * dt};
                if (!move_horizontal(actor, world, move, 0, false)) status_.velocity = Vec3{};
            }
            p.y += vertical_ * dt;
            if (vertical_ > 0) {
                const Vec3 root = origin(actor);
                const float head = p.y + head_height();
                HeroRay ceiling;
                if (head > root.y && world.ray(root, up(root, head - root.y + 1.0f), false, ceiling) && head > ceiling.point.y) {
                    status_.velocity = Vec3{};
                    vertical_ = 0;
                    p.y -= head - ceiling.point.y + kCeilingGap;
                }
            }
            if (climb_.kind != HeroLedgeKind::None && p.y + head_height() > climb_.top) {
                vertical_ = 0;
                status_.velocity = Vec3{};
                play(actor, cached("T_JUMPUP_2_HANG"));
                status_.state = HeroState::Hang;
                relax_hands(actor, dt);
            } else if (vertical_ < 0 || (climb_.kind != HeroLedgeKind::None && ledge_too_far(actor))) {
                let_go(actor, cached("T_JUMPUP_2_FALLDN"));
            }
            break;
        case HeroState::Hang: {
            if (ended) play_next(actor);
            relax_hands(actor, dt);
            if (int32_t(actor.animation) != hang_) break;
            if (intent_along(input, yaw_) != Intent::Backward) {
                play(actor, hang_stand_);
                status_.state = HeroState::PullUp;
            } else if (!input.jump_held) {
                p.x -= forward.x * kHangLetGo;
                p.z -= forward.z * kHangLetGo;
                status_.velocity = Vec3{};
                vertical_ = 0;
                let_go(actor, cached("T_HANG_2_FALLDN"));
            }
            break;
        }
        case HeroState::PullUp:
            p = add(p, delta);
            lerp_feet(actor, cur, inside, dt);
            if (ended) finish_climb(actor, world);
            break;
        default: break;
    }
}

void HeroController::slide_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended) {
    (void)input;
    Vec3& p = actor.transform.position;
    const float step = movement_.step_height * scale_.y;
    float h = 0;
    Vec3 n{0, 1, 0};
    if (!world.ground(up(p, step), step * 2.0f, h, n)) {
        start_fall(actor, slide_velocity_);
        return;
    }
    const bool wet = water_.present && water_.depth >= movement_.water_knee * scale_.y;
    if (wet || !floor_slides(actor, n, true)) {
        status_.velocity = Vec3{};
        slide_velocity_ = Vec3{};
        mode_ = wet ? 3 : mode_;
        status_.state = HeroState::Stand;
        play(actor, modes_[mode_].stand);
        return;
    }
    if (status_.state != HeroState::Slide) return;
    const Vec3& m = slide_normal_;
    const Vec3 down{m.x * m.y, -(m.x * m.x + m.z * m.z), m.z * m.y};
    const float pull = -kGravity * down.y;
    Vec3& v = slide_velocity_;
    v = Vec3{v.x + (pull * down.x - v.x) * dt, v.y + (pull * down.y - v.y) * dt, v.z + (pull * down.z - v.z) * dt};
    const Vec3 start = p;
    if (!move_horizontal(actor, world, Vec3{v.x * dt, 0, v.z * dt}, 0, true)) {
        v.x = 0;
        v.z = 0;
    }
    if (world.ground(up(p, step), step * 2.0f, h, n)) {
        p.y = h;
    } else {
        start_fall(actor, v);
        return;
    }
    status_.velocity = Vec3{(p.x - start.x) / dt, (p.y - start.y) / dt, (p.z - start.z) / dt};
    if (ended) play_next(actor);
}

}
