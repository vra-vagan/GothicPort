#pragma once

#include "gp/math.h"
#include "gp/texture.h"

#include <cstdint>

namespace gp {

struct ShootingStar {
    Vec3 position;
    Vec3 velocity;
    float age = 0;
    float life = 0;
};

struct ShootingStarParams {
    float speed = 250.0f;
    float speed_variance = 50.0f;
    float life = 2.0f;
    float life_variance = 0.35f;
};

constexpr float kShootingStarDistance = 800.0f;
constexpr const char* kShootingStarTrailTexture = "*STARTRAIL";
constexpr uint32_t kShootingStarTrailWidth = 32;
constexpr uint32_t kShootingStarTrailLength = 128;
constexpr float kShootingStarTrailSeconds = 0.5f;
constexpr float kShootingStarTrailHeadWidth = 3.0f;
constexpr float kShootingStarTrailTailWidth = 1.0f;

Image shooting_star_trail_texture(uint32_t width, uint32_t length);
Vec2 brightest_point(const Image& image);
float shooting_star_trail_length(const ShootingStar& star);

class ShootingStars {
public:
    explicit ShootingStars(const ShootingStarParams& params = {}, uint32_t seed = 1) : params_(params), seed_(seed) {}

    bool update(float dt, float sky_time, float rain_weight, const Vec3& forward, const Vec3& right);
    const ShootingStar& star() const { return star_; }
    bool alive() const { return alive_; }
    float alpha() const;

private:
    int rand15();
    float spread();
    void spawn(const Vec3& forward, const Vec3& right);

    ShootingStarParams params_;
    uint32_t seed_;
    float timer_ms_ = 0;
    bool alive_ = false;
    ShootingStar star_;
};

}
