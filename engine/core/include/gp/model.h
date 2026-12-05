#pragma once

#include "gp/geometry.h"
#include "gp/math.h"
#include "gp/proto_mesh.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace gp {

struct Matrix4 {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    Matrix4 operator*(const Matrix4& other) const;
    Vec3 transform_point(const Vec3& p) const;
    Vec3 translation() const { return Vec3{m[3], m[7], m[11]}; }
};

struct ModelNode {
    std::string name;
    int16_t parent = -1;
    Matrix4 transform;
};

struct ModelHierarchy {
    std::vector<ModelNode> nodes;
    Aabb bbox;
    Aabb collision_bbox;
    Vec3 root_translation;
    uint32_t checksum = 0;

    int find(const std::string& name) const;
};

struct SoftSkinWeight {
    float weight = 0;
    Vec3 position;
    uint8_t node = 0;
};

struct SoftSkinMesh {
    ProtoMesh mesh;
    std::vector<std::vector<SoftSkinWeight>> weights;
    std::vector<int32_t> nodes;
};

struct ModelMesh {
    std::vector<std::pair<std::string, ProtoMesh>> attachments;
    std::vector<SoftSkinMesh> softskins;
    uint32_t checksum = 0;
};

bool parse_model_chunks(std::span<const std::byte> data, ModelHierarchy* hierarchy, ModelMesh* mesh,
                        std::string* error = nullptr);

std::vector<Matrix4> rest_pose(const ModelHierarchy& hierarchy, bool root_translation = true);
ProtoMesh bake_model(const ModelHierarchy& hierarchy, const ModelMesh& mesh, const std::vector<Matrix4>& pose);

}
