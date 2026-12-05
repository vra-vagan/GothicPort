#include "gp/wind.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;

}

GlobalWind::GlobalWind(const SkySettings& settings, uint32_t seed)
    : enabled_(settings.wind),
      cycle_time_(settings.wind_cycle_time),
      cycle_time_var_(settings.wind_cycle_time_var),
      strength_base_(settings.wind_strength),
      strength_var_(settings.wind_strength_var),
      angle_velo_(settings.wind_angle_velo),
      angle_velo_var_(settings.wind_angle_velo_var),
      seed_(seed) {}

float GlobalWind::random() {
    seed_ = seed_ * 214013u + 2531011u;
    return float((seed_ >> 16) & 0x7FFF) / 32767.0f;
}

void GlobalWind::new_cycle() {
    cycle_ = std::max(0.01f, cycle_time_ + random() * cycle_time_var_ - cycle_time_var_ * 0.5f);
    strength_ = strength_base_ + random() * strength_var_ - strength_var_ * 0.5f;
    angle_speed_ = angle_velo_ + random() * angle_velo_var_ - angle_velo_var_ * 0.5f;
    if (random() > 0.7f) {
        strength_ *= 0.35f;
        angle_speed_ *= 0.35f;
    }
    restart_ = false;
}

void GlobalWind::update(float seconds) {
    if (!enabled_) {
        vector_ = Vec3{};
        return;
    }
    if (restart_) new_cycle();
    time_ += seconds * direction_;
    if (time_ >= cycle_) {
        time_ = cycle_;
        direction_ = -direction_;
    } else if (time_ <= 0) {
        time_ = 0;
        restart_ = true;
        direction_ = -direction_;
    }
    const float gust = (std::sin(time_ / cycle_ * kPi - kPi * 0.5f) + 1.0f) * 0.5f;
    heading_ += gust * angle_speed_ * seconds * kFrameRate * kPi / 180.0f;
    heading_ = std::fmod(heading_, 2.0f * kPi);
    vector_ = Vec3{std::sin(heading_) * gust * strength_, 0, std::cos(heading_) * gust * strength_};
}

}
