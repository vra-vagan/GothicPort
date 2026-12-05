#include "gp/hero.h"

#include <algorithm>
#include <cmath>

namespace gp {
namespace {

constexpr float kWaterSolid = 999999.0f;

}

float HeroController::collision_root() const {
    const float root = asset_.stand_root.y * scale_.y;
    if (root > 1.0f) return root;
    const Aabb& box = asset_.hierarchy.bbox;
    return box.max.y > box.min.y ? (box.max.y - box.min.y) * 0.5f * scale_.y : 90.0f;
}

Aabb HeroController::collision_box() const {
    Aabb box = asset_.hierarchy.bbox;
    if (box.max.x < box.min.x) {
        box.min = Vec3{-25, -90, -25};
        box.max = Vec3{25, 90, 25};
    }
    box.min = Vec3{box.min.x * scale_.x, box.min.y * scale_.y, box.min.z * scale_.z};
    box.max = Vec3{box.max.x * scale_.x, box.max.y * scale_.y, box.max.z * scale_.z};
    return box;
}

void HeroController::shape_motor(CharMotor& motor) const {
    motor.shape.box = collision_box();
    motor.shape.root = collision_root();
    motor.shape.feet = motor.shape.root;
    motor.shape.step = movement_.step_height * scale_.y;
    motor.shape.slide_angle = movement_.slide_angle;
    motor.shape.water_solid = movement_.water_knee >= kWaterSolid;
    motor.shape.smooth_steps = true;
    motor.yaw = yaw_;
    motor.dt = dt_;
    motor.stop_chasm = stop_chasm_;
}

CharSpace HeroController::find_space(const HeroWorld& world, const Vec3& vob) const {
    CharMotor motor = motor_;
    shape_motor(motor);
    return motor.find_space(world, vob);
}

bool HeroController::test_hard(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& out, CharSpace& temp,
                               Vec3& normal, uint32_t& flags) const {
    CharMotor motor = motor_;
    shape_motor(motor);
    return motor.test_hard(world, old_vob, new_vob, out, temp, normal, flags);
}

bool HeroController::ground_move(Actor& actor, const HeroWorld& world, const Vec3& delta, bool wall_slide) {
    Vec3& p = actor.transform.position;
    const float root = collision_root();
    const Vec3 old_vob{p.x, p.y + root, p.z};
    const bool wet = water_.present && water_.depth >= movement_.water_knee * scale_.y;
    stop_chasm_ = (mode_ == 1 || mode_ == 2) && !wet;
    shape_motor(motor_);
    motor_.wall_slide = wall_slide;
    if (motor_.latent_time > 0) {
        motor_.latent_turn(dt_ * 1000.0f);
        set_yaw(actor, motor_.yaw);
    }
    const Vec3 result = motor_.move(world, old_vob, delta, char_body(asset_, actor));
    if (motor_.yaw != yaw_) set_yaw(actor, motor_.yaw);
    halt_ = motor_.halted();
    const bool moved = std::fabs(result.x - old_vob.x) > 1e-4f || std::fabs(result.z - old_vob.z) > 1e-4f;
    p = Vec3{result.x, result.y - root, result.z};
    return moved;
}

}
