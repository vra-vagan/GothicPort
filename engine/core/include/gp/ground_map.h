#pragma once

#include "gp/scene.h"

#include <cstdint>
#include <vector>

namespace gp {

constexpr float kNoGround = 1.0e6f;

struct GroundMap {
    float origin_x = 0;
    float origin_z = 0;
    float cell = 400;
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<float> heights;

    float at(float x, float z) const;
};

GroundMap build_ground_map(const SceneGeometry& scene, float cell = 400.0f);
GroundMap build_roof_map(const SceneGeometry& scene, float cell = 100.0f);

}
