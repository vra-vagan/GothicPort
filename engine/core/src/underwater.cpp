#include "gp/underwater.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kHalfPi = 1.5707963f;
constexpr float kPi = 3.14159265f;

}

UnderwaterFog underwater_fog(bool gothic1) {
    if (gothic1) return UnderwaterFog{Vec3{0, 80, 120}, 2500.0f, 10000.0f};
    return UnderwaterFog{Vec3{0, 50, 50}, 3500.0f, 1000.0f};
}

Vec2 underwater_fov(const Vec2& fov_degrees, float ms_since_dive) {
    const float t = std::max(ms_since_dive, 0.0f);
    const float k = std::max(1.0f - t * 0.0005f, 0.0f);
    const float w = 1.0f - std::cos(k * kHalfPi);
    const float amplitude = 48.0f * w + 5.0f;
    const float rate = w + 1.05f;
    return Vec2{fov_degrees.x + std::sin((t * 0.001f + kPi) * rate) * amplitude,
                fov_degrees.y + std::sin((t * 0.0006f + 3.0f * kHalfPi) * rate) * amplitude * 0.75f};
}

float UnderwaterSpecks::random01() {
    seed_ = seed_ * 1664525u + 1013904223u;
    return float(seed_ >> 8) * (1.0f / 16777216.0f);
}

void UnderwaterSpecks::update(float dt, const Vec3& camera, int count, const Vec3& box, const Vec2& size, float life) {
    for (size_t i = 0; i < specks_.size();) {
        specks_[i].age += dt;
        if (specks_[i].age >= specks_[i].life) {
            specks_[i] = specks_.back();
            specks_.pop_back();
            continue;
        }
        ++i;
    }
    if (specks_.empty()) {
        for (int i = 0; i < count; ++i) {
            UnderwaterSpeck speck;
            speck.position = Vec3{camera.x + (random01() - 0.5f) * box.x, camera.y + (random01() - 0.5f) * box.y,
                                  camera.z + (random01() - 0.5f) * box.z};
            speck.size = size;
            speck.life = life;
            specks_.push_back(speck);
        }
    }
    for (UnderwaterSpeck& speck : specks_) {
        const float r = (random01() * 2.0f - 1.0f) * 0.5f;
        speck.size = Vec2{speck.size.x * (1.0f + r), speck.size.y * (1.0f + r)};
    }
}

}
