#pragma once

#include "gp/math.h"
#include "gp/mesh.h"

#include <cstddef>
#include <cstdint>

namespace gp {

struct SceneGeometry;

struct BakedSun {
    bool valid = false;
    Vec3 direction{0, 1, 0};
    Vec3 ambient{0, 0, 0};
    Vec3 sun{0, 0, 0};
    size_t samples = 0;
};

BakedSun fit_baked_sun(const Mesh& mesh);
uint32_t restore_sunlight(uint32_t color, const Vec3& normal, const BakedSun& sun);
size_t restore_scene_sunlight(SceneGeometry& scene, const BakedSun& sun);

}
