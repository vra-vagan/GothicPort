#pragma once

#include "gp/math.h"

#include <cstdint>
#include <vector>

namespace gp {

struct FlashStrip {
    std::vector<Vec3> points;
    float width = 0;
    uint8_t alpha = 255;
};

constexpr float kFlashRegenerateMs = 70.0f;
constexpr float kFlashLifeSeconds = 1.0f;
constexpr float kFlashPerturbation = 0.65f;
constexpr float kFlashTextureFps = 10.0f;

class LightningFlash {
public:
    explicit LightningFlash(uint32_t seed = 1);

    void create(const Vec3& start, const Vec3& end, float perturbation = kFlashPerturbation);
    void update(float frame_ms, float now_ms);
    bool died() const { return age_ > kFlashLifeSeconds; }
    float age() const { return age_; }
    const std::vector<FlashStrip>& strips() const { return strips_; }

private:
    float uniform();
    int rand_below(int n);
    float spread();
    void generate();
    void bolt(const Vec3& from, const Vec3& to, float generation, bool root, int depth);
    void lightning(FlashStrip& strip, const Vec3& from, const Vec3& to, float perturbation, size_t points);
    void subdivide(std::vector<Vec3>& out, const Vec3& from, const Vec3& to, float displacement, int depth);

    uint32_t seed_;
    Vec3 start_;
    Vec3 end_;
    float perturbation_ = kFlashPerturbation;
    float age_ = 0;
    float last_ms_ = 0;
    std::vector<FlashStrip> strips_;
};

}
