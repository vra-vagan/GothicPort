#pragma once

#include "gp/math.h"
#include "gp/proto_mesh.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace gp {

constexpr float kLodDefaultModelDetail = 0.5f;
constexpr float kLodVertexScale = 0.001306f;
constexpr float kLodProjectionScale = 0.25f;
constexpr float kLodCloseFraction = 4.0f;
constexpr float kLodMinVertices = 3.0f;
constexpr float kLodLevelRatio = 0.7f;
constexpr float kLodLevelGain = 0.85f;
constexpr uint32_t kLodMaxLevels = 8;
constexpr uint32_t kLodHidden = UINT32_MAX;

struct LodShape {
    uint32_t vertices = 0;
    float radius = 0;
    ProtoLodParams params;
};

struct LodView {
    Vec3 eye;
    float viewport_height = 0;
    float fov_y_degrees = 0;
    float strength_modifier = 1;
};

struct MeshLod {
    uint32_t vertices = 0;
    uint32_t triangles = 0;
    uint32_t first_range = 0;
};

float lod_strength_modifier(float model_detail);
LodShape lod_shape(const ProtoMesh& mesh);
float lod_vertex_fraction(const LodShape& shape, const Vec3& position, const LodView& view);
uint32_t lod_vertex_count(const LodShape& shape, float fraction);
std::vector<std::array<uint16_t, 3>> lod_triangles(const ProtoSubmesh& sub, uint32_t vertex_count);
std::vector<uint32_t> lod_level_vertices(uint32_t vertices);
uint32_t select_lod(std::span<const MeshLod> levels, uint32_t full_vertices, uint32_t vertex_count);

}
