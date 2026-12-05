#pragma once

#include "gp/char_collision.h"
#include "gp/geometry.h"

#include <cstdint>
#include <vector>

namespace gp {

struct HeroRay {
    Vec3 point;
    Vec3 normal{0, 1, 0};
    bool water = false;
    bool back = false;
    int64_t object = -1;
};

class HeroWorld;

struct CharSpace {
    bool valid = false;
    bool floor_hit = false;
    bool ceil_hit = false;
    float floor = 0;
    float water = 0;
    float ceil = 1e6f;
    float last_floor = 0;
    Vec3 floor_normal{0, 1, 0};
    Vec3 ceil_normal{0, -1, 0};
    int64_t floor_object = -1;
};

struct CharShape {
    Aabb box;
    float root = 0;
    float feet = 0;
    float step = 0;
    float slide_angle = 0;
    bool water_solid = false;
    bool smooth_steps = false;
};

constexpr uint32_t kRayFront = 1;
constexpr uint32_t kRayBack = 2;
constexpr uint32_t kRayLeft = 4;
constexpr uint32_t kRayRight = 8;
constexpr uint32_t kRayOneWall = 0x10;
constexpr uint32_t kHardCeiling = 1;
constexpr uint32_t kHardSlopeUp = 2;
constexpr uint32_t kHardSlopeDown = 4;
constexpr uint32_t kHardStep = 8;
constexpr uint32_t kHardChasm = 0x10;
constexpr uint32_t kHardCentre = 0x20;
constexpr uint32_t kHardSlide = 0x40;

class CharMotor {
public:
    CharShape shape;
    CharSpace space;
    uint32_t ray_flags = 0;
    uint32_t hard_flags = 0;
    Vec3 wall_normal;
    HeroRay front;
    float latent_time = 0;
    float latent_sign = 1;
    bool wall_slide = false;
    bool stop_chasm = false;
    bool flying = false;
    bool swimming = false;
    float yaw = 0;
    float dt = 0;
    float contact_turn = 0;

    CharSpace find_space(const HeroWorld& world, const Vec3& vob) const;
    bool test_hard(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& out, CharSpace& temp,
                   Vec3& normal, uint32_t& flags) const;
    Vec3 move(const HeroWorld& world, const Vec3& old_vob, const Vec3& delta, const CharBody& own);
    void latent_turn(float ms);
    bool halted() const;
    void reset();

private:
    bool soft_collisions(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& correction, Vec3& normal);
    bool slide_vector(const Vec3& move, const Vec3& normal, Vec3& slide, float& sin_angle) const;
    Vec3 detect_self(const HeroWorld& world, const Vec3& old_vob, Vec3 new_vob);
    void start_latent(const Vec3& slide, float sin_angle);

    std::vector<CharBody> bodies_;
};

}
