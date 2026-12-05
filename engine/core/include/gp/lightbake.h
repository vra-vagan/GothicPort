#pragma once

#include "gp/scene.h"
#include "gp/texture.h"
#include "gp/vob.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace gp {

struct BakeLight {
    Vec3 position;
    Vec3 color;
    float range = 0;
    uint32_t room = 0;
    bool daylight = false;
};

struct BakeOptions {
    float ambient = 0.5f;
    float direct = 0.45f;
    float gutter = 2.0f;
    unsigned threads = 0;
    std::function<bool(const Vec3& from, const Vec3& to)> blocked;
};

struct BakedLightmaps {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t layers = 0;
    std::vector<uint32_t> day;
    std::vector<uint32_t> night;
    size_t covered_texels = 0;
    size_t light_samples = 0;
};

Vec3 mean_light_color(const LightInfo& light);
float mean_light_range(const LightInfo& light);
bool animated_light(const LightInfo& light);

std::vector<Image> uniform_lightmaps(const std::vector<Image>& images);
uint32_t pack_rg11b10(float r, float g, float b);
Vec3 unpack_rg11b10(uint32_t bits);

BakedLightmaps bake_lightmaps(const SceneGeometry& scene, const std::vector<Image>& lightmaps,
                              const std::vector<BakeLight>& lights, const BakeOptions& options = {});

}
