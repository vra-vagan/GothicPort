#pragma once

#include "gp/math.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gp {

class StaticLight;

struct RainWindow {
    float start = 0;
    float stop = 0;
    bool lightning = false;
};

RainWindow roll_rain_window(uint32_t day, int rains);
float rain_weight(const RainWindow& window, float sky_time);
float rain_cloud_alpha(float weight);

struct Wetness {
    static constexpr float kGroundRise = 3.0f;
    static constexpr float kPuddleRise = 12.0f;
    static constexpr float kGroundDry = 40.0f;
    static constexpr float kPuddleDry = 90.0f;

    float ground = 0;
    float puddles = 0;

    void update(float minutes, float rain, float daylight);
};

class RainSchedule {
public:
    explicit RainSchedule(uint32_t day = 0) : day_(day) {}

    float update(float sky_time);
    void force(float start, float stop, bool lightning = false);
    const RainWindow& window() const { return window_; }
    uint32_t day() const { return day_; }
    int rains() const { return rains_; }
    bool raining() const { return raining_; }
    float last_time() const { return last_time_; }
    void restore(uint32_t day, const RainWindow& window, int rains, bool raining, float last_time);

private:
    uint32_t day_;
    RainWindow window_;
    float last_time_ = -1;
    int rains_ = 0;
    bool raining_ = false;
};

struct RainParams {
    float spawn_extent = 2500;
    float spawn_ahead = 1250;
    float jump_distance = 3750;
    float speed = 1.5f;
    float wind_scale = 0;
};

RainParams rain_params(bool gothic1, bool wind, float wind_scale = 0.003f);

struct RainDrop {
    Vec3 target;
    Vec3 normal;
    float time = 0;
    bool splash = false;
};

struct RainSplash {
    Vec3 position;
    Vec3 normal;
    float time = 0;
};

class RainEffect {
public:
    static constexpr size_t kMaxDrops = 1024;
    static constexpr size_t kMaxSplashes = 1024;
    static constexpr float kFallMilliseconds = 1000;
    static constexpr float kFallDistance = 2000;
    static constexpr float kStreakLength = 230;
    static constexpr float kStreakWidth = 8;
    static constexpr float kSplashMilliseconds = 300;
    static constexpr float kSplashSize = 25;
    static constexpr float kSnowFallMilliseconds = 8000;
    static constexpr float kSnowStreakLength = 60;
    static constexpr float kSnowStreakWidth = 100;
    static constexpr float kSnowSplashMilliseconds = 10000;

    RainEffect(const StaticLight& collision, const RainParams& params, uint32_t seed = 1);

    void set_snow(bool snow);
    bool snow() const { return snow_; }
    float streak_width() const { return snow_ ? kSnowStreakWidth : kStreakWidth; }

    void update(float milliseconds, float weight, const Vec3& camera, const Vec3& forward, const Vec3& wind = {});
    Vec3 drop_position(const RainDrop& drop) const;
    Vec3 streak() const;
    const Vec3& direction() const { return direction_; }
    const std::vector<RainDrop>& drops() const { return drops_; }
    const std::vector<RainSplash>& splashes() const { return splashes_; }

private:
    float random();
    void spawn(const Vec3& center, bool scatter);

    const StaticLight& collision_;
    RainParams params_;
    uint32_t seed_;
    std::vector<RainDrop> drops_;
    std::vector<RainSplash> splashes_;
    Vec3 last_camera_;
    bool has_camera_ = false;
    Vec3 direction_;
    bool snow_ = false;
};

}
