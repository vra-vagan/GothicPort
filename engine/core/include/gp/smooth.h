#pragma once

#include "gp/scene.h"

#include <cstddef>

namespace gp {

struct SmoothOptions {
    float min_edge = 220.0f;
    float min_offset = 2.0f;
    float max_offset = 100.0f;
    float crease = 0.17f;
    float soft_angle = 80.0f;
    float hard_angle = 100.0f;
    float fillet = 25.0f;
    float pin_offset = 20.0f;
    float pin_slope = 0.35f;
    float large_object = 0.0f;
    float long_edge_offset = 0.05f;
    bool lod = true;
    float skirt = 150.0f;
    int levels = 2;
    int long_levels = 2;
    float long_edge = 4000.0f;
    bool curve = true;
    bool objects = true;
    bool round = true;
    bool caves = true;
    bool loop = true;
    float pin_ramp = 300.0f;
    float boundary_edge = 0.0f;
    bool vertex_normals = false;
    float max_relative_offset = 1.0f;
};

struct SmoothStats {
    size_t triangles_before = 0;
    size_t triangles_after = 0;
    size_t candidate_triangles = 0;
    size_t split_edges = 0;
    size_t candidate_object_triangles = 0;
    size_t smoothed_objects = 0;
    size_t rounded_objects = 0;
    size_t object_triangles_before = 0;
    size_t object_triangles_after = 0;
    size_t capped_edges = 0;
    size_t hard_edges = 0;
    size_t covered_edges = 0;
    size_t creased_edges = 0;
    size_t fillet_vertices = 0;
    size_t fillet_splits = 0;
    size_t lod_triangles = 0;
    size_t lod_skirts = 0;
    size_t loop_vertices = 0;
    size_t loop_capped = 0;
    float loop_max = 0;
    bool out_of_memory = false;
};

bool smoothing_candidate(const Material& material);
bool rounding_candidate(const Material& material);
bool natural_ground(const Material& material);
bool lod_terrain(const Material& material);
Vec3 pn_edge_midpoint(const Vec3& p0, const Vec3& n0, const Vec3& p1, const Vec3& n1);
SmoothStats smooth_world(SceneGeometry& scene, const SmoothOptions& options = {});
size_t blend_ground(SceneGeometry& scene);

}
