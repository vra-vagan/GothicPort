#include "gp/rain.h"

#include "gp/light.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

uint32_t next_seed(uint32_t seed) { return seed * 214013u + 2531011u; }

float unit(uint32_t seed) { return float((seed >> 16) & 0x7FFF) / 32767.0f; }

}

RainWindow roll_rain_window(uint32_t day, int rains) {
    uint32_t seed = day * 2654435761u + 0x9E3779B9u;
    auto next = [&] {
        seed = next_seed(seed);
        return unit(seed);
    };
    RainWindow window;
    window.start = std::min(next(), 0.958f);
    window.stop = std::min(window.start + 0.042f + next() * 0.06f, 1.0f);
    window.lightning = rains > 3 && next() > 0.6f;
    return window;
}

float rain_weight(const RainWindow& window, float sky_time) {
    if (window.stop <= window.start || sky_time < window.start || sky_time > window.stop) return 0;
    const float f = (sky_time - window.start) / (window.stop - window.start);
    if (f < 0.2f) return f * 5.0f;
    if (f > 0.8f) return (1.0f - f) * 5.0f;
    return 1.0f;
}

void Wetness::update(float minutes, float rain, float daylight) {
    if (minutes <= 0) return;
    rain = std::clamp(rain, 0.0f, 1.0f);
    const float drying = minutes * (0.7f + 0.7f * std::clamp(daylight, 0.0f, 1.0f));
    if (rain > 0.05f) {
        ground = std::min(1.0f, ground + minutes / kGroundRise);
    } else {
        ground = std::max(0.0f, ground - drying / kGroundDry);
    }
    if (puddles < rain) {
        puddles = std::min(rain, puddles + minutes / kPuddleRise);
    } else if (rain <= 0.05f) {
        puddles = std::max(0.0f, puddles - drying / kPuddleDry);
    }
}

float rain_cloud_alpha(float weight) {
    const float alpha = 2.0f * std::round(std::clamp(weight, 0.0f, 1.0f) * 255.0f);
    return std::min(alpha, 255.0f) / 255.0f;
}

float RainSchedule::update(float sky_time) {
    if (last_time_ >= 0 && last_time_ - sky_time > 0.5f) {
        ++day_;
        window_ = roll_rain_window(day_, rains_);
    }
    last_time_ = sky_time;
    const float weight = rain_weight(window_, sky_time);
    if (weight > 0 && !raining_) {
        ++rains_;
        raining_ = true;
    } else if (weight <= 0) {
        raining_ = false;
    }
    return weight;
}

RainParams rain_params(bool gothic1, bool wind, float wind_scale) {
    RainParams params;
    if (gothic1) {
        params.spawn_extent = 1500;
        params.spawn_ahead = 750;
        params.jump_distance = 2250;
    }
    params.speed = !gothic1 && wind ? 1.5f : 1.0f;
    params.wind_scale = !gothic1 && wind ? wind_scale : 0.0f;
    return params;
}

RainEffect::RainEffect(const StaticLight& collision, const RainParams& params, uint32_t seed)
    : collision_(collision), params_(params), seed_(seed), direction_{0, -params.speed, 0} {
    drops_.reserve(kMaxDrops);
    splashes_.reserve(kMaxSplashes);
}

float RainEffect::random() {
    seed_ = next_seed(seed_);
    return unit(seed_);
}

void RainSchedule::restore(uint32_t day, const RainWindow& window, int rains, bool raining, float last_time) {
    day_ = day;
    window_ = window;
    rains_ = rains;
    raining_ = raining;
    last_time_ = last_time;
}

void RainSchedule::force(float start, float stop, bool lightning) {
    window_.start = std::clamp(start, 0.0f, 1.0f);
    window_.stop = std::clamp(stop, 0.0f, 1.0f);
    window_.lightning = lightning;
}

void RainEffect::set_snow(bool snow) { snow_ = snow; }

Vec3 RainEffect::drop_position(const RainDrop& drop) const {
    const float d = kFallDistance * drop.time;
    return Vec3{drop.target.x - direction_.x * d, drop.target.y - direction_.y * d, drop.target.z - direction_.z * d};
}

Vec3 RainEffect::streak() const {
    const float length = snow_ ? kSnowStreakLength : kStreakLength;
    return Vec3{-direction_.x * length, -direction_.y * length, -direction_.z * length};
}

void RainEffect::spawn(const Vec3& center, bool scatter) {
    const float rx = random() * 2.0f - 1.0f;
    const float rz = random() * 2.0f - 1.0f;
    const Vec3 origin{center.x + rx * params_.spawn_extent, center.y + (0.5f + random() * 0.5f) * 1000.0f,
                      center.z + rz * params_.spawn_extent};
    const Vec3& d = direction_;
    const Vec3 from{origin.x - d.x * 10000.0f, origin.y - d.y * 10000.0f, origin.z - d.z * 10000.0f};
    const Vec3 to{from.x + d.x * 14000.0f, from.y + d.y * 14000.0f, from.z + d.z * 14000.0f};
    RainDrop drop;
    if (collision_.trace(from, to, drop.target, drop.normal)) {
        drop.splash = drop.normal.y >= 0;
    } else {
        drop.target = Vec3{origin.x, origin.y - 1000.0f, origin.z};
        drop.normal = Vec3{0, -1, 0};
    }
    drop.time = scatter ? random() : 1.0f;
    drops_.push_back(drop);
}

void RainEffect::update(float milliseconds, float weight, const Vec3& camera, const Vec3& forward, const Vec3& wind) {
    if (params_.wind_scale > 0) {
        const Vec3 tilt{wind.x * params_.wind_scale, -1.0f, wind.z * params_.wind_scale};
        const float length = std::sqrt(tilt.x * tilt.x + tilt.y * tilt.y + tilt.z * tilt.z);
        direction_ = Vec3{tilt.x / length * params_.speed, tilt.y / length * params_.speed, tilt.z / length * params_.speed};
    }
    const auto count = std::min(kMaxDrops, size_t(std::lround(std::clamp(weight, 0.0f, 1.0f) * float(kMaxDrops))));
    const float fall = milliseconds / (snow_ ? kSnowFallMilliseconds : kFallMilliseconds);
    for (size_t i = 0; i < drops_.size();) {
        RainDrop& drop = drops_[i];
        drop.time -= fall;
        if (drop.time >= 0) {
            ++i;
            continue;
        }
        if (drop.splash && splashes_.size() < kMaxSplashes) {
            const Vec3 position{drop.target.x + drop.normal.x, drop.target.y + drop.normal.y,
                                drop.target.z + drop.normal.z};
            splashes_.push_back(RainSplash{position, drop.normal, 1.0f});
        }
        drop = drops_.back();
        drops_.pop_back();
    }
    const float fade = milliseconds / (snow_ ? kSnowSplashMilliseconds : kSplashMilliseconds);
    for (size_t i = 0; i < splashes_.size();) {
        splashes_[i].time -= fade;
        if (splashes_[i].time > 0) {
            ++i;
            continue;
        }
        splashes_[i] = splashes_.back();
        splashes_.pop_back();
    }
    if (drops_.size() > count) drops_.resize(count);
    if (count == 0 || milliseconds <= 0) return;

    const Vec3 jump{camera.x - last_camera_.x, camera.y - last_camera_.y, camera.z - last_camera_.z};
    const float distance = std::sqrt(jump.x * jump.x + jump.y * jump.y + jump.z * jump.z);
    const bool scatter = !has_camera_ || distance > params_.jump_distance;
    last_camera_ = camera;
    has_camera_ = true;
    Vec3 center = camera;
    size_t budget = count;
    if (scatter) {
        drops_.clear();
    } else {
        center = Vec3{camera.x + jump.x * 2.0f + forward.x * params_.spawn_ahead,
                      camera.y + jump.y * 2.0f + forward.y * params_.spawn_ahead,
                      camera.z + jump.z * 2.0f + forward.z * params_.spawn_ahead};
        budget = std::min(count - drops_.size(), size_t(std::lround(float(count) * 0.0439453f)));
    }
    for (size_t i = 0; i < budget; ++i) spawn(center, scatter);
}

}
