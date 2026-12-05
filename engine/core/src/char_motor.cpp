#include "gp/char_motor.h"

#include "gp/hero.h"

#include <algorithm>
#include <cmath>

namespace gp {
namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kRayFar = 100000.0f;
constexpr float kFloorLift = 0.5f;
constexpr float kSlideMin = 25.0f;
constexpr float kSlideMax = 140.0f;
constexpr float kLatentRate = 0.14f * kDegrees;
constexpr float kRayCone = -0.85f;
constexpr float kBackRay = 0.9f;
constexpr float kSideRay = 0.4f;
constexpr float kOneWall = 0.8f;
constexpr float kCentreCut = 0.95f;
constexpr float kBodyReach = 400.0f;
constexpr float kTwistMin = 0.5f;
constexpr float kTwistSlack = 0.01f;
constexpr int kSelfPasses = 2;
constexpr int kResolvePasses = 3;
constexpr float kSmoothMinSpeed2 = 1000.0f;
constexpr float kSmoothAhead = 0.1f;
constexpr float kSmoothLift = 0.5f;
constexpr float kSmoothDrop = 1.5f;
constexpr float kSmoothRate = 10.0f;

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(const Vec3& a, float k) { return Vec3{a.x * k, a.y * k, a.z * k}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length2(const Vec3& a) { return dot(a, a); }

Vec3 flat_unit(const Vec3& v) {
    const float l = std::sqrt(v.x * v.x + v.z * v.z);
    return l > 1e-6f ? Vec3{v.x / l, 0, v.z / l} : Vec3{0, 0, 0};
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

}

CharSpace CharMotor::find_space(const HeroWorld& world, const Vec3& vob) const {
    CharSpace found = space;
    found.valid = true;
    HeroRay hit;
    if (world.ray(vob, Vec3{vob.x, vob.y - kRayFar, vob.z}, true, hit)) {
        found.last_floor = found.floor;
        found.floor = hit.point.y + kFloorLift;
        found.water = found.floor;
        found.floor_hit = true;
        found.floor_normal = hit.normal;
        found.floor_object = hit.object;
        if (hit.water && !shape.water_solid) {
            found.water = hit.point.y;
            HeroRay below;
            if (world.ray(vob, Vec3{vob.x, vob.y - kRayFar, vob.z}, false, below)) {
                found.floor = below.point.y;
                found.floor_normal = below.normal;
                found.floor_object = below.object;
            }
        }
    } else {
        found.floor = found.last_floor;
        found.water = found.floor;
        found.floor_hit = false;
    }
    if (world.ray(vob, Vec3{vob.x, vob.y + kRayFar, vob.z}, true, hit)) {
        found.ceil = hit.point.y - kFloorLift;
        found.ceil_hit = true;
        found.ceil_normal = hit.normal;
        if (hit.water && !shape.water_solid) {
            found.water = found.ceil;
            HeroRay above;
            if (world.ray(vob, Vec3{vob.x, vob.y + kRayFar, vob.z}, false, above)) {
                found.ceil = above.point.y;
                found.ceil_normal = above.normal;
            } else {
                found.ceil = 1e30f;
                found.ceil_hit = false;
            }
        }
    } else {
        found.ceil = 1e6f;
        found.ceil_hit = false;
    }
    return found;
}

bool CharMotor::soft_collisions(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& correction,
                                     Vec3& normal) {
    ray_flags &= ~(kRayFront | kRayBack | kRayLeft | kRayRight);
    const Aabb& box = shape.box;
    float lengths[4] = {box.max.z, -kBackRay * box.min.z, kSideRay * (box.max.x - box.min.x),
                        kSideRay * (box.max.x - box.min.x)};
    const float max_slope = shape.slide_angle * kDegrees;
    if (!flying && max_slope > 0.001f) {
        float limit = ((new_vob.y - space.floor) + 1.0f) / std::tan(max_slope);
        if (limit < 0) limit = 1e7f;
        for (float& l : lengths) l = std::min(l, limit);
    }
    const Vec3 move = sub(new_vob, old_vob);
    const float move_length = std::sqrt(length2(move));
    const Vec3 m = move_length > 1e-6f ? mul(move, 1.0f / move_length) : Vec3{0, 0, 0};
    const Vec3 at{std::sin(yaw), 0, std::cos(yaw)};
    const Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    const Vec3 dirs[4] = {at, mul(at, -1.0f), mul(right, -1.0f), right};
    const uint32_t flags[4] = {kRayFront, kRayBack, kRayLeft, kRayRight};
    Vec3 c[4];
    Vec3 w[4];
    Vec3 n[4];
    bool hits[4] = {false, false, false, false};
    int count = 0;
    for (int i = 0; i < 4; ++i) {
        if (lengths[i] <= 0 || dot(dirs[i], m) <= kRayCone) continue;
        HeroRay hit;
        if (!world.ray(new_vob, add(new_vob, mul(dirs[i], lengths[i])), false, hit)) continue;
        const float d = approx_length(sub(hit.point, new_vob));
        c[i] = mul(dirs[i], d - lengths[i]);
        w[i] = mul(hit.normal, 2.0f * lengths[i] - d);
        n[i] = hit.normal;
        hits[i] = true;
        ray_flags |= flags[i];
        if (i == 0) front = hit;
        ++count;
    }
    if (count == 0) return false;
    correction = Vec3{0, 0, 0};
    const bool front = hits[0];
    const bool back = hits[1];
    const bool left = hits[2];
    const bool right_hit = hits[3];
    if ((front || back) && !(left && right_hit && front != back)) {
        correction = front && back ? mul(add(c[0], c[1]), 0.5f) : front ? c[0] : c[1];
    }
    if ((left || right_hit) && !(front && back && left != right_hit)) {
        correction = add(correction, left && right_hit ? mul(add(c[2], c[3]), 0.5f) : left ? c[2] : c[3]);
    }
    if (wall_slide) {
        Vec3 average{0, 0, 0};
        for (int i = 0; i < 4; ++i) {
            if (hits[i]) average = add(average, n[i]);
        }
        float min_dot = 1.0f;
        if (count > 1) {
            const float l = approx_length(average);
            if (l > 1e-6f) average = mul(average, 1.0f / l);
            for (int i = 0; i < 4; ++i) {
                if (hits[i]) min_dot = std::min(min_dot, dot(n[i], average));
            }
        }
        if (min_dot >= kOneWall) ray_flags |= kRayOneWall;
    }
    Vec3 sum{0, 0, 0};
    for (int i = 0; i < 4; ++i) {
        if (hits[i]) sum = add(sum, w[i]);
    }
    normal = flat_unit(sum);
    return true;
}

bool CharMotor::slide_vector(const Vec3& move, const Vec3& normal, Vec3& slide, float& sin_angle) const {
    const Vec3 nh = flat_unit(normal);
    const Vec3 t{-move.x, 0, -move.z};
    const Vec3 u = flat_unit(t);
    if (length2(nh) < 0.5f || length2(u) < 0.5f) return false;
    const float angle = std::acos(std::clamp(dot(u, nh), -1.0f, 1.0f)) / kDegrees;
    if (angle <= kSlideMin || angle >= kSlideMax) return false;
    slide = add(cross(cross(t, nh), nh), nh);
    sin_angle = u.z * nh.x - u.x * nh.z;
    return true;
}

bool CharMotor::test_hard(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& out, CharSpace& temp,
                               Vec3& normal, uint32_t& flags) const {
    out = new_vob;
    const Vec3 move = sub(new_vob, old_vob);
    const float move2 = length2(move);
    HeroRay hit;
    if (move2 > 1e-8f && world.ray(old_vob, new_vob, false, hit)) {
        const float f = kCentreCut * length2(sub(hit.point, old_vob)) / move2;
        out = add(old_vob, mul(move, f));
        flags |= kHardCentre;
        normal = hit.normal;
    }
    temp = find_space(world, out);
    const Aabb& box = shape.box;
    if (temp.ceil - temp.floor <= box.max.y - box.min.y) {
        Vec3 n = add(temp.ceil_hit ? temp.ceil_normal : Vec3{0, 0, 0}, temp.floor_hit ? temp.floor_normal : Vec3{0, 0, 0});
        if (length2(n) < 0.01f) n = sub(out, old_vob);
        out = old_vob;
        normal = flat_unit(n);
        flags |= kHardCeiling;
        return true;
    }
    if (swimming) {
        const float saved = out.y;
        out.y = temp.water + shape.root;
        if (!(temp.floor < out.y && out.y < temp.ceil)) out.y = saved;
        return false;
    }
    const float max_slope = shape.slide_angle * kDegrees;
    if (temp.floor_hit && temp.floor_object < 0) {
        const float a = std::acos(std::clamp(temp.floor_normal.y, -1.0f, 1.0f));
        if (max_slope > 0 && a > max_slope) {
            if (dot(sub(out, old_vob), temp.floor_normal) < 0) {
                out = old_vob;
                normal = flat_unit(temp.floor_normal);
                flags |= kHardSlopeUp;
                return true;
            }
            if (stop_chasm) {
                out = old_vob;
                normal = mul(flat_unit(temp.floor_normal), -1.0f);
                flags |= kHardSlopeDown;
                return true;
            }
        }
    }
    const float root = shape.root;
    const float step = shape.step;
    const float feet = out.y - shape.feet;
    const float h = feet - temp.floor;
    if (h < -step && (old_vob.y - shape.feet) - space.floor >= -step) {
        out = old_vob;
        flags |= kHardStep;
        return true;
    }
    const float low = std::min(space.floor, feet);
    if (stop_chasm && low - temp.floor > step) {
        out = old_vob;
        flags |= kHardChasm;
        return true;
    }
    if (flying) return false;
    const float saved = out.y;
    if (h <= step) {
        const Vec3 velocity = dt > 0 ? mul(sub(new_vob, old_vob), 1.0f / dt) : Vec3{0, 0, 0};
        const float speed2 = length2(velocity);
        bool smoothed = false;
        if (shape.smooth_steps && speed2 >= kSmoothMinSpeed2) {
            const float t = std::fabs(dot(sub(old_vob, new_vob), velocity)) / speed2;
            const Vec3 from{new_vob.x + velocity.x * kSmoothAhead, new_vob.y + velocity.y * kSmoothAhead + step * kSmoothLift,
                            new_vob.z + velocity.z * kSmoothAhead};
            const Vec3 to = add(from, Vec3{0, (temp.floor - new_vob.y) - step * kSmoothDrop, 0});
            HeroRay hit;
            if (world.ray(from, to, false, hit) && hit.normal.y >= std::sin(max_slope) &&
                std::fabs(hit.point.y - space.floor) <= step) {
                const float fy = out.y - root;
                out.y += (hit.point.y - fy) * kSmoothRate * t / (kSmoothRate * t + 1.0f);
                smoothed = true;
            }
        }
        if (!smoothed) out.y = temp.floor + root;
    }
    if (!(temp.floor < out.y && out.y < temp.ceil)) out.y = saved;
    return false;
}

void CharMotor::start_latent(const Vec3& slide, float sin_angle) {
    latent_time = (2.0f - std::fabs(sin_angle)) * 100.0f;
    const float target = std::atan2(slide.x, slide.z);
    latent_sign = std::remainder(target - yaw, 2.0f * kPi) >= 0 ? 1.0f : -1.0f;
}

void CharMotor::latent_turn(float ms) {
    if (latent_time <= 0) return;
    yaw = std::remainder(yaw + latent_sign * kLatentRate * ms, 2.0f * kPi);
    latent_time -= ms;
}

Vec3 CharMotor::detect_self(const HeroWorld& world, const Vec3& old_vob, Vec3 new_vob) {
    const float ms = dt * 1000.0f;
    ray_flags = 0;
    hard_flags = 0;
    front = HeroRay{};
    if (!space.valid) space = find_space(world, old_vob);
    for (int pass = 0; pass < kSelfPasses; ++pass) {
        bool slid = false;
        Vec3 correction;
        Vec3 wall;
        if (soft_collisions(world, old_vob, new_vob, correction, wall)) {
            if (ray_flags & kRayOneWall) {
                Vec3 slide;
                float sin_angle = 0;
                if (slide_vector(sub(new_vob, old_vob), wall, slide, sin_angle)) {
                    new_vob = add(new_vob, slide);
                    start_latent(slide, sin_angle);
                    slid = true;
                } else {
                    ray_flags &= ~kRayOneWall;
                }
            }
            new_vob = add(new_vob, correction);
        }
        Vec3 out;
        CharSpace temp;
        Vec3 hard_normal;
        if (!test_hard(world, old_vob, new_vob, out, temp, hard_normal, hard_flags)) {
            space = temp;
            if (slid) latent_turn(ms);
            return out;
        }
        wall_normal = hard_normal;
        if (wall_slide && (hard_flags & (kHardCeiling | kHardSlopeUp | kHardSlopeDown))) {
            Vec3 slide;
            float sin_angle = 0;
            if (slide_vector(sub(new_vob, old_vob), hard_normal, slide, sin_angle)) {
                new_vob = add(old_vob, slide);
                hard_flags |= kHardSlide;
                start_latent(slide, sin_angle);
                continue;
            }
        }
        if (slid) latent_turn(ms);
        return old_vob;
    }
    latent_time = 0;
    space = find_space(world, old_vob);
    return old_vob;
}


Vec3 CharMotor::move(const HeroWorld& world, const Vec3& old_vob, const Vec3& delta, const CharBody& own) {
    Vec3 result{old_vob.x + delta.x, old_vob.y, old_vob.z + delta.z};
    world.bodies(Vec3{old_vob.x, old_vob.y - shape.root, old_vob.z}, kBodyReach, bodies_);
    bool resolved = false;
    const Vec3 at{std::sin(yaw), 0, std::cos(yaw)};
    float twist = 0;
    for (int pass = 0; pass < kResolvePasses && !resolved; ++pass) {
        result = detect_self(world, old_vob, result);
        const Vec3 moved = sub(result, old_vob);
        if (length2(moved) < 1e-8f) {
            resolved = true;
            break;
        }
        const CharBody body = char_body_moved(own, old_vob, result);
        bool contact = false;
        for (const CharBody& other : bodies_) {
            Vec3 n;
            float gap = 0;
            if (!char_contact(body, other, n, gap) || dot(moved, n) < 0) continue;
            Vec3 n_old;
            float gap_old = 0;
            char_contact(own, other, n_old, gap_old);
            result = add(old_vob, char_slide(n, gap_old, moved));
            float side = at.z * n.x - at.x * n.z;
            if (contact_turn > 0 && side * twist > -dt * kTwistSlack) {
                if (side != 0) side = std::copysign(std::max(std::fabs(side), kTwistMin), side);
                twist += side * dt * contact_turn;
            }
            contact = true;
            break;
        }
        if (!contact) resolved = true;
    }
    if (twist != 0) yaw = std::remainder(yaw - 2.0f * std::atan(twist), 2.0f * kPi);
    return resolved ? result : old_vob;
}

bool CharMotor::halted() const {
    return !(hard_flags & kHardSlide) && !(ray_flags & kRayOneWall) &&
           ((ray_flags & (kRayFront | kRayBack | kRayLeft | kRayRight)) ||
            (hard_flags & (kHardCeiling | kHardSlopeUp | kHardSlopeDown | kHardStep | kHardChasm)));
}

void CharMotor::reset() {
    space.valid = false;
    latent_time = 0;
    ray_flags = 0;
    hard_flags = 0;
    front = HeroRay{};
}

}
