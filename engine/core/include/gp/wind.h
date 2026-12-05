#pragma once

#include "gp/math.h"
#include "gp/sky.h"

#include <cstdint>

namespace gp {

class GlobalWind {
public:
    static constexpr float kFrameRate = 30.0f;

    explicit GlobalWind(const SkySettings& settings, uint32_t seed = 1);

    void update(float seconds);
    bool enabled() const { return enabled_; }
    const Vec3& vector() const { return vector_; }
    float strength() const { return strength_; }
    float cycle_time() const { return cycle_; }
    float heading() const { return heading_; }

private:
    float random();
    void new_cycle();

    bool enabled_;
    float cycle_time_;
    float cycle_time_var_;
    float strength_base_;
    float strength_var_;
    float angle_velo_;
    float angle_velo_var_;
    uint32_t seed_;
    float cycle_ = 1;
    float strength_ = 0;
    float angle_speed_ = 0;
    float time_ = 0;
    float direction_ = 1;
    bool restart_ = true;
    float heading_ = 0;
    Vec3 vector_;
};

}
