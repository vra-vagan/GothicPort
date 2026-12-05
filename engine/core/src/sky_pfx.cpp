#include "gp/sky_pfx.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

Vec3 normalized(const Vec3& v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (length <= 0) return Vec3{0, 0, 1};
    return Vec3{v.x / length, v.y / length, v.z / length};
}

}

int ShootingStars::rand15() {
    seed_ = seed_ * 214013u + 2531011u;
    return int((seed_ >> 16) & 0x7FFF);
}

float ShootingStars::spread() { return float(rand15()) / 16383.5f - 1.0f; }

void ShootingStars::spawn(const Vec3& forward, const Vec3& right) {
    const Vec3 at = normalized(Vec3{forward.x, 0, forward.z});
    const Vec3 side = normalized(Vec3{right.x, 0, right.z});
    const float r = (float(rand15()) * 6.1037e-5f - 1.0f) * 0.5f;
    Vec3 d{at.x + (at.x + side.x) * r, 0, at.z + (at.z + side.z) * r};
    d.y = float(rand15()) * 3.05185e-5f + 0.1f;
    d = normalized(d);
    star_.position = Vec3{d.x * kShootingStarDistance, d.y * kShootingStarDistance, d.z * kShootingStarDistance};
    Vec3 direction{spread(), spread(), spread()};
    direction = normalized(direction);
    direction.y = -std::abs(direction.y);
    const float speed = std::max(0.0f, params_.speed + params_.speed_variance * spread());
    star_.velocity = Vec3{direction.x * speed, direction.y * speed, direction.z * speed};
    star_.life = std::max(0.05f, params_.life + params_.life_variance * spread());
    star_.age = 0;
    alive_ = true;
}

bool ShootingStars::update(float dt, float sky_time, float rain_weight, const Vec3& forward, const Vec3& right) {
    if (sky_time <= 0.3f || sky_time >= 0.65f || rain_weight > 0.4f) return false;
    if (!alive_) {
        if (timer_ms_ > 0) {
            timer_ms_ -= dt * 1000.0f;
            return false;
        }
        timer_ms_ = float(rand15()) * 0.061037f + 500.0f;
        spawn(forward, right);
        return true;
    }
    star_.age += dt;
    star_.position = Vec3{star_.position.x + star_.velocity.x * dt, star_.position.y + star_.velocity.y * dt,
                          star_.position.z + star_.velocity.z * dt};
    if (star_.age >= star_.life) {
        alive_ = false;
        return false;
    }
    return true;
}

float ShootingStars::alpha() const {
    if (!alive_ || star_.life <= 0) return 0;
    return std::clamp(1.0f - star_.age / star_.life, 0.0f, 1.0f);
}

Image shooting_star_trail_texture(uint32_t width, uint32_t length) {
    Image image;
    image.width = width;
    image.height = length;
    image.rgba.resize(size_t(width) * length * 4);
    for (uint32_t y = 0; y < length; ++y) {
        const float v = (float(y) + 0.5f) / float(length);
        const float front = std::clamp(v / 0.04f, 0.0f, 1.0f);
        const float fall = std::pow(1.0f - v, 1.6f);
        for (uint32_t x = 0; x < width; ++x) {
            const float u = ((float(x) + 0.5f) / float(width) - 0.5f) * 2.0f;
            const float core = std::exp(-(u * u) / 0.12f);
            const uint8_t value = static_cast<uint8_t>(std::lround(255.0f * core * fall * front * front * (3.0f - 2.0f * front)));
            uint8_t* px = &image.rgba[(size_t(y) * width + x) * 4];
            px[0] = value;
            px[1] = value;
            px[2] = value;
            px[3] = 255;
        }
    }
    return image;
}

float shooting_star_trail_length(const ShootingStar& star) {
    const float speed = std::sqrt(star.velocity.x * star.velocity.x + star.velocity.y * star.velocity.y +
                                  star.velocity.z * star.velocity.z);
    return speed * std::clamp(star.age, 0.0f, kShootingStarTrailSeconds);
}

Vec2 brightest_point(const Image& image) {
    if (image.width == 0 || image.height == 0) return Vec2{0.5f, 0.5f};
    auto value = [&](uint32_t x, uint32_t y) {
        const uint8_t* px = &image.rgba[(size_t(y) * image.width + x) * 4];
        return (uint32_t(px[0]) + px[1] + px[2]) * px[3];
    };
    uint64_t best = 0;
    uint32_t row = image.height / 2;
    for (uint32_t y = 0; y < image.height; ++y) {
        uint64_t sum = 0;
        for (uint32_t x = 0; x < image.width; ++x) sum += value(x, y);
        if (sum > best) {
            best = sum;
            row = y;
        }
    }
    if (best == 0) return Vec2{0.5f, 0.5f};
    double weighted = 0;
    for (uint32_t x = 0; x < image.width; ++x) weighted += (double(x) + 0.5) * value(x, row);
    return Vec2{float(weighted / double(best) / image.width), (float(row) + 0.5f) / float(image.height)};
}

}
