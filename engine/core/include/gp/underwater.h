#pragma once

#include "gp/math.h"

#include <cstdint>
#include <vector>

namespace gp {

struct UnderwaterFog {
    Vec3 color;
    float end = 0;
    float sky_end = 0;
};

UnderwaterFog underwater_fog(bool gothic1);

Vec2 underwater_fov(const Vec2& fov_degrees, float ms_since_dive);

struct UnderwaterSpeck {
    Vec3 position;
    Vec2 size;
    float age = 0;
    float life = 0;
};

class UnderwaterSpecks {
public:
    explicit UnderwaterSpecks(uint32_t seed = 3) : seed_(seed) {}

    void update(float dt, const Vec3& camera, int count, const Vec3& box, const Vec2& size, float life);
    void clear() { specks_.clear(); }
    const std::vector<UnderwaterSpeck>& specks() const { return specks_; }

private:
    float random01();

    uint32_t seed_;
    std::vector<UnderwaterSpeck> specks_;
};

}
