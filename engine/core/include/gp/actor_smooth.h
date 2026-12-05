#pragma once

#include "gp/actor.h"
#include "gp/model.h"

#include <cstddef>

namespace gp {

struct SkinSmoothOptions {
    int levels = 2;
    float min_edge = 8.0f;
    float min_offset = 0.5f;
    float max_offset = 3.0f;
    float max_relative_offset = 0.12f;
    float crease = 0.42f;
    float normal_match = 0.99f;
};

struct SkinSmoothStats {
    size_t triangles_before = 0;
    size_t triangles_after = 0;
    size_t split_edges = 0;
};

SkinSmoothStats smooth_skinned(SkinnedMesh& mesh, const ModelHierarchy* hierarchy, const SkinSmoothOptions& options = {});

}
