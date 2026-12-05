#pragma once

#include "gp/math.h"
#include "gp/mesh.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

constexpr uint16_t kProtoMeshVersionGothic1 = 0x0305;
constexpr uint16_t kProtoMeshVersionGothic2 = 0x0905;

struct ProtoWedge {
    Vec3 normal;
    Vec2 uv;
    uint16_t vertex = 0;
};

struct ProtoVertexUpdate {
    uint16_t triangles = 0;
    uint16_t wedges = 0;
};

struct ProtoLodParams {
    float strength = 1;
    float z_displace2 = 0;
    float morph_percent = 0;
    int32_t min_vertices = 0;
};

struct ProtoSubmesh {
    Material material;
    std::vector<std::array<uint16_t, 3>> triangles;
    std::vector<ProtoWedge> wedges;
    std::vector<uint16_t> wedge_map;
    std::vector<ProtoVertexUpdate> vertex_updates;
};

struct ProtoMesh {
    uint16_t version = 0;
    std::vector<Vec3> positions;
    std::vector<ProtoSubmesh> submeshes;
    ProtoLodParams lod;
    bool progressive = false;
};

bool parse_proto_mesh(std::span<const std::byte> data, ProtoMesh& mesh, std::string* error = nullptr);
bool parse_proto_mesh_chunk(std::span<const std::byte> chunk, ProtoMesh& mesh, std::string* error = nullptr);

}
