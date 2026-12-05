#include "gp/hero.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gp {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kRayFar = 100000.0f;
constexpr float kJumpShare = 0.95f;
constexpr float kLowGap = 0.1f;
constexpr float kLedgeReach = 170.0f;
constexpr float kLedgeBack = 20.0f;
constexpr float kLedgeNear2 = 400.0f;
constexpr float kLedgeSplit2 = 100.0f;
constexpr float kLedgeEmptySplit2 = 1600.0f;
constexpr float kLedgeFlat = 0.99f;
constexpr float kLedgeFacing = -0.01f;
constexpr float kLedgeInside = 23.0f;
constexpr float kLedgeTopRise = 0.01f;
constexpr float kLedgeSight = 0.7f;
constexpr float kLedgeHidden = 0.001f;
constexpr float kLedgeSpace = 40.0f;
constexpr float kLedgeSpaceFree = 30.0f;
constexpr float kLedgeSpaceMargin = 10.0f;
constexpr float kLedgeLift = 1.0f;
constexpr float kLedgeRange = 1.5f;
constexpr float kClimbAngleDefault = 45.0f;
constexpr float kFeetLift = 20.0f;
constexpr float kHandGap = 5.0f;
constexpr float kRelaxRate = 4.0f;
constexpr float kRelaxLimit = 0.2f;
constexpr float kRelaxShare = 0.1f;

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(const Vec3& a, float k) { return Vec3{a.x * k, a.y * k, a.z * k}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length2(const Vec3& a) { return dot(a, a); }

float climb_angle(float degrees) { return (degrees > 0 ? degrees : kClimbAngleDefault) * kDegrees; }

}

struct HeroController::LedgeReport {
    Vec3 at;
    bool found = false;
    Vec3 hit;
    Vec3 normal;
};

struct HeroController::LedgeSearch {
    const HeroWorld& world;
    Vec3 vob;
    Vec3 forward;
    float feet = 0;
    float heading_limit = 0;
    float tilt_limit = 0;
    float ground_limit = 0;
    float range = 0;
    float score = -1.0f;
    HeroLedge ledge;
};

HeroController::LedgeReport HeroController::ledge_report(const LedgeSearch& search, const Vec3& at) const {
    LedgeReport report;
    report.at = at;
    HeroRay hit;
    if (!search.world.ray(at, add(at, mul(search.forward, kLedgeReach)), false, hit)) return report;
    report.hit = hit.point;
    report.normal = hit.normal;
    report.found = !hit.back && length2(sub(hit.point, at)) >= kLedgeNear2;
    return report;
}

void HeroController::ledge_split(LedgeSearch& search, const LedgeReport& high, const LedgeReport& low) const {
    const float gap = length2(sub(high.at, low.at));
    if (!high.found && !low.found && gap < kLedgeEmptySplit2) return;
    if (gap > kLedgeSplit2) {
        const LedgeReport middle = ledge_report(search, add(low.at, mul(sub(high.at, low.at), 0.5f)));
        ledge_split(search, high, middle);
        ledge_split(search, middle, low);
        return;
    }
    if (low.found) ledge_test(search, high, low);
}

void HeroController::ledge_test(LedgeSearch& search, const LedgeReport& high, const LedgeReport& low) const {
    const Vec3& n = low.normal;
    const Vec3& at = search.forward;
    if (high.found && dot(sub(high.hit, low.hit), n) > 0) return;
    if (std::fabs(n.y) > kLedgeFlat) return;
    if (std::acos(std::clamp(n.y, -1.0f, 1.0f)) < search.ground_limit) return;
    const float flat = std::sqrt(n.x * n.x + n.z * n.z);
    const Vec3 inward{-n.x / flat, 0, -n.z / flat};
    const float heading = std::clamp(dot(inward, at), -1.0f, 1.0f);
    if (std::acos(heading) >= search.heading_limit) return;
    if (std::fabs(std::asin(std::clamp(n.y, -1.0f, 1.0f))) >= search.tilt_limit) return;
    const float facing = dot(at, n);
    if (facing > kLedgeFacing) return;
    const Vec3 rise = sub(high.at, low.at);
    const Vec3 along_face = sub(rise, mul(at, dot(rise, n) / facing));
    Vec3 probe = sub(low.hit, mul(at, kLedgeBack));
    HeroRay hit;
    if (search.world.ray(probe, add(probe, along_face), false, hit)) return;
    probe = add(add(probe, along_face), mul(at, kLedgeInside));
    Vec3 top_point;
    Vec3 top_normal;
    if (high.found && dot(sub(probe, high.hit), high.normal) <= 0) {
        top_point = high.hit;
        top_normal = high.normal;
    } else {
        if (!search.world.ray(probe, sub(probe, along_face), false, hit) || hit.back) return;
        top_point = hit.point;
        top_normal = hit.normal;
    }
    if (top_normal.y < std::cos(search.ground_limit)) return;
    const float climb = dot(top_normal, along_face);
    if (climb < kLedgeTopRise) return;
    const Vec3 ledge = add(low.hit, mul(along_face, dot(top_normal, sub(top_point, low.hit)) / climb));
    float weight = 1.0f;
    if (search.world.ray(search.vob, add(search.vob, mul(sub(ledge, search.vob), kLedgeSight)), false, hit)) weight = kLedgeHidden;
    const Vec3 reach = mul(at, kLedgeReach);
    Vec3 onward = sub(reach, mul(top_normal, dot(reach, top_normal)));
    onward = mul(onward, 1.0f / std::max(std::sqrt(length2(onward)), 1e-6f));
    const Vec3 lifted{ledge.x, ledge.y + kLedgeLift, ledge.z};
    float space = kLedgeSpaceFree;
    if (search.world.ray(lifted, add(lifted, mul(onward, kLedgeSpace)), false, hit)) {
        space = std::sqrt(length2(sub(hit.point, lifted)));
    }
    space -= kLedgeSpaceMargin;
    if (space < kLedgeSpaceMargin) weight *= kLedgeHidden;
    const Vec3 stand = add(lifted, mul(onward, space * 0.5f));
    Vec3 out;
    CharSpace temp;
    Vec3 blocked_by;
    uint32_t flags = 0;
    if (test_hard(search.world, stand, Vec3{stand.x, stand.y + search.vob.y - search.feet, stand.z}, out, temp, blocked_by,
                  flags)) {
        return;
    }
    const float near = std::max(0.0f, 1.0f - length2(sub(search.vob, ledge)) / (search.range * search.range));
    const float score = weight * (space / kLedgeSpaceFree) * heading * near * (1.0f - dot(top_normal, n)) * 0.5f;
    if (score <= search.score) return;
    search.score = score;
    search.ledge.found = true;
    search.ledge.point = ledge;
    search.ledge.facing = mul(n, -1.0f);
    search.ledge.onward = onward;
    search.ledge.space = space;
}

HeroLedge HeroController::find_ledge(const Actor& actor, const HeroWorld& world) const {
    return find_ledge(actor, world, yaw_);
}

HeroLedge HeroController::find_ledge(const Actor& actor, const HeroWorld& world, float yaw) const {
    return find_ledge(actor, world, yaw, false);
}

HeroLedge HeroController::find_ledge(const Actor& actor, const HeroWorld& world, float yaw, bool swimming) const {
    const Vec3& p = actor.transform.position;
    const float root = swimming ? rendered_root(actor) : origin(actor).y - p.y;
    const Vec3 vob{p.x, p.y + root, p.z};
    const Aabb& body = asset_.hierarchy.bbox;
    const float head = swimming ? vob.y + (body.max.y >= body.min.y ? body.max.y * scale_.y : 0.0f) : p.y + head_height();
    const float base = swimming ? head : p.y;
    LedgeSearch search{world, vob, Vec3{std::sin(yaw), 0, std::cos(yaw)}, 0, 0, 0, 0, 0, -1.0f, {}};
    search.feet = p.y;
    search.heading_limit = climb_angle(movement_.climb_heading);
    search.tilt_limit = climb_angle(movement_.climb_horizontal);
    search.ground_limit = climb_angle(movement_.climb_ground);
    search.range = movement_.jump_up * kLedgeRange;
    float ceiling = std::numeric_limits<float>::max();
    HeroRay hit;
    if (world.ray(vob, Vec3{vob.x, vob.y + kRayFar, vob.z}, false, hit)) ceiling = hit.point.y;
    const float reach = (swimming ? 0.0f : head - p.y) + movement_.jump_up * kJumpShare;
    const float top = base + std::min(reach, ceiling - base);
    float bottom = base;
    if (world.ray(vob, Vec3{vob.x, base, vob.z}, false, hit)) bottom = hit.point.y + kLowGap;
    if (top <= bottom) return HeroLedge{};
    const Vec3 start = sub(vob, mul(search.forward, kLedgeBack));
    const LedgeReport high = ledge_report(search, Vec3{start.x, top, start.z});
    const LedgeReport low = ledge_report(search, Vec3{start.x, bottom, start.z});
    ledge_split(search, high, low);
    HeroLedge ledge = search.ledge;
    if (!ledge.found || search.score < 0) return HeroLedge{};
    ledge.height = ledge.point.y - p.y;
    ledge.distance = std::hypot(ledge.point.x - p.x, ledge.point.z - p.z);
    if (ledge.height > movement_.jump_mid) {
        ledge.kind = HeroLedgeKind::Hang;
        if (jump_up_start_ < 0 || jump_up_ < 0 || hang_ < 0) return HeroLedge{};
    } else if (ledge.height > movement_.jump_low) {
        ledge.kind = HeroLedgeKind::Mid;
        if (mid_start_ < 0 || mid_lift_ < 0) return HeroLedge{};
    } else if (ledge.height > movement_.step_height) {
        ledge.kind = HeroLedgeKind::Low;
        if (low_start_ < 0 || low_lift_ < 0) return HeroLedge{};
    }
    return ledge;
}

void HeroController::lerp_feet(Actor& actor, int32_t last, const Vec3& target, float dt) {
    const Animation& now = asset_.animations[actor.animation];
    const float time = std::min(actor.animation_time, now.duration());
    Vec3 left = root_travel(now, time, now.duration());
    float rest = now.duration() - time;
    if (last >= 0 && last != int32_t(actor.animation)) {
        const Animation& end = asset_.animations[size_t(last)];
        left = add(left, sub(add(root_start(end), root_travel(end, 0, end.duration())),
                             add(root_start(now), root_travel(now, 0, now.duration()))));
        rest += end.duration();
    }
    const Vec3 travel = world_delta(actor, left);
    Vec3& p = actor.transform.position;
    const Aabb& box = asset_.hierarchy.collision_bbox;
    const float low = box.max.y >= box.min.y ? origin(actor).y - p.y + box.min.y * scale_.y : 0.0f;
    const Vec3 need{target.x - p.x - travel.x, target.y - (p.y + low - kFeetLift) - travel.y, target.z - p.z - travel.z};
    const float frame = dt * speed_scale_;
    p = add(p, mul(need, rest <= frame ? 1.0f : frame / rest));
    const float flat = std::hypot(climb_.ledge.facing.x, climb_.ledge.facing.z);
    if (flat > 1e-4f) set_yaw(actor, std::atan2(climb_.ledge.facing.x, climb_.ledge.facing.z));
}

void HeroController::relax_hands(Actor& actor, float dt) {
    Vec3& p = actor.transform.position;
    const Vec3 forward{std::sin(yaw_), 0, std::cos(yaw_)};
    const Vec3 target = sub(climb_.ledge.point, mul(forward, kHandGap));
    const Vec3 vob = origin(actor);
    const Vec3 hand{p.x + forward.x * hands_reach_, p.y + hands_hang_, p.z + forward.z * hands_reach_};
    const Vec3 to = sub(target, vob);
    const float distance = std::sqrt(length2(to));
    if (distance < 1e-3f) return;
    const Vec3 u = mul(to, 1.0f / distance);
    const Vec3 gap = sub(target, hand);
    const Vec3 along = mul(u, dot(gap, u));
    const Vec3 across = sub(gap, along);
    const float t = std::min(dt * kRelaxRate, kRelaxLimit);
    p = add(p, add(along, mul(across, 1.0f - 1.0f / (t * length2(across) * kRelaxShare + 1.0f))));
}

bool HeroController::ledge_too_far(const Actor& actor) const {
    const Vec3 forward{std::sin(yaw_), 0, std::cos(yaw_)};
    const Vec3 target = sub(climb_.ledge.point, mul(forward, kHandGap));
    const float limit = movement_.jump_up * kLedgeRange;
    return length2(sub(target, origin(actor))) > limit * limit;
}

}
