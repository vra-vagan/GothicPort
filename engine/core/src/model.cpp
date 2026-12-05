#include "gp/model.h"

#include "gp/binary_reader.h"

#include <cstdio>

namespace gp {

namespace {

enum ModelChunk : uint16_t {
    kHierarchy = 0xD100,
    kHierarchySource = 0xD110,
    kHierarchyEnd = 0xD120,
    kMeshHeader = 0xD000,
    kMeshSource = 0xD010,
    kMeshAttachments = 0xD020,
    kMeshSoftSkins = 0xD030,
    kMeshEnd = 0xD040,
    kProtoMesh = 0xB100,
    kProtoMeshEnd = 0xB1FF,
    kSoftSkinHeader = 0xE100,
    kSoftSkinEnd = 0xE110,
};

std::string read_line(BinaryReader& r) {
    std::string out;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n') {
            return out;
        }
        out.push_back(c);
    }
    r.skip(1);
    return out;
}

Vec3 read_vec3(BinaryReader& r) {
    Vec3 v;
    v.x = r.f32();
    v.y = r.f32();
    v.z = r.f32();
    return v;
}

Aabb read_aabb(BinaryReader& r) {
    Aabb box;
    box.min = read_vec3(r);
    box.max = read_vec3(r);
    return box;
}

bool parse_hierarchy(BinaryReader& r, ModelHierarchy& hierarchy, std::string& error) {
    r.u32();
    const uint16_t count = r.u16();
    hierarchy.nodes.resize(count);
    for (ModelNode& node : hierarchy.nodes) {
        node.name = read_line(r);
        node.parent = static_cast<int16_t>(r.u16());
        for (float& value : node.transform.m) {
            value = r.f32();
        }
    }
    hierarchy.bbox = read_aabb(r);
    hierarchy.collision_bbox = read_aabb(r);
    hierarchy.root_translation = read_vec3(r);
    hierarchy.checksum = r.u32();
    if (!r.ok()) {
        error = "model hierarchy is truncated";
        return false;
    }
    for (size_t i = 0; i < hierarchy.nodes.size(); ++i) {
        const int parent = hierarchy.nodes[i].parent;
        if (parent >= static_cast<int>(i)) {
            error = "model node " + std::to_string(i) + " has a bad parent";
            return false;
        }
    }
    return true;
}

bool parse_softskin_nodes(BinaryReader& r, SoftSkinMesh& skin, std::string& error) {
    const uint32_t weight_bytes = r.u32();
    const size_t weights_end = r.position() + weight_bytes;
    skin.weights.resize(skin.mesh.positions.size());
    for (auto& weights : skin.weights) {
        const uint32_t count = r.u32();
        if (count > 16) {
            error = "softskin vertex has too many weights";
            return false;
        }
        weights.resize(count);
        for (SoftSkinWeight& weight : weights) {
            weight.weight = r.f32();
            weight.position = read_vec3(r);
            weight.node = r.u8();
        }
    }
    if (!r.ok() || r.position() != weights_end) {
        error = "softskin weight block size mismatch";
        return false;
    }
    const uint32_t normal_count = r.u32();
    r.skip(size_t(normal_count) * 16);
    const uint16_t node_count = r.u16();
    skin.nodes.resize(node_count);
    for (int32_t& node : skin.nodes) {
        node = r.i32();
    }
    if (!r.ok()) {
        error = "softskin node list is truncated";
        return false;
    }
    return true;
}

}

Matrix4 Matrix4::operator*(const Matrix4& o) const {
    Matrix4 out;
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            out.m[r * 4 + c] = m[r * 4 + 0] * o.m[0 * 4 + c] + m[r * 4 + 1] * o.m[1 * 4 + c] +
                               m[r * 4 + 2] * o.m[2 * 4 + c] + m[r * 4 + 3] * o.m[3 * 4 + c];
        }
    }
    return out;
}

Vec3 Matrix4::transform_point(const Vec3& p) const {
    return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
                m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

int ModelHierarchy::find(const std::string& name) const {
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool parse_model_chunks(std::span<const std::byte> data, ModelHierarchy* hierarchy, ModelMesh* mesh,
                        std::string* error) {
    std::string message;
    auto fail = [&](const std::string& text) {
        if (error) *error = text;
        return false;
    };

    std::vector<std::string> attachment_names;
    size_t next_attachment = 0;
    bool in_softskin = false;
    SoftSkinMesh softskin;

    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) {
            return fail("model chunk extends past the data");
        }
        const auto chunk = r.bytes(length);
        BinaryReader c(chunk);
        switch (id) {
            case kHierarchy:
                if (hierarchy && !parse_hierarchy(c, *hierarchy, message)) return fail(message);
                break;
            case kMeshAttachments: {
                const uint16_t count = c.u16();
                attachment_names.resize(count);
                for (std::string& name : attachment_names) {
                    name = read_line(c);
                }
                next_attachment = 0;
                break;
            }
            case kMeshSoftSkins:
                if (mesh) mesh->checksum = c.u32();
                break;
            case kSoftSkinHeader:
                in_softskin = true;
                softskin = SoftSkinMesh{};
                break;
            case kProtoMesh: {
                if (!mesh) break;
                ProtoMesh proto;
                if (!parse_proto_mesh_chunk(chunk, proto, &message)) return fail(message);
                if (in_softskin) {
                    softskin.mesh = std::move(proto);
                } else {
                    if (next_attachment >= attachment_names.size()) return fail("model mesh has an unnamed attachment");
                    mesh->attachments.emplace_back(attachment_names[next_attachment++], std::move(proto));
                }
                break;
            }
            case kProtoMeshEnd:
                if (mesh && in_softskin && length > 0 && !parse_softskin_nodes(c, softskin, message)) {
                    return fail(message);
                }
                break;
            case kSoftSkinEnd:
                if (mesh && in_softskin) mesh->softskins.push_back(std::move(softskin));
                in_softskin = false;
                break;
            default:
                break;
        }
        if (!c.ok()) {
            char text[48];
            std::snprintf(text, sizeof(text), "model chunk 0x%04X is truncated", id);
            return fail(text);
        }
    }
    return true;
}

std::vector<Matrix4> rest_pose(const ModelHierarchy& hierarchy, bool root_translation) {
    Matrix4 root;
    if (root_translation) {
        root.m[3] = hierarchy.root_translation.x;
        root.m[7] = hierarchy.root_translation.y;
        root.m[11] = hierarchy.root_translation.z;
    }
    std::vector<Matrix4> pose(hierarchy.nodes.size());
    for (size_t i = 0; i < hierarchy.nodes.size(); ++i) {
        const ModelNode& node = hierarchy.nodes[i];
        pose[i] = node.parent < 0 ? root * node.transform : pose[node.parent] * node.transform;
    }
    return pose;
}

ProtoMesh bake_model(const ModelHierarchy& hierarchy, const ModelMesh& mesh, const std::vector<Matrix4>& pose) {
    ProtoMesh out;
    out.version = kProtoMeshVersionGothic2;
    auto append = [&](const ProtoMesh& source, const std::vector<Vec3>& positions) {
        const auto base = static_cast<uint16_t>(out.positions.size());
        out.positions.insert(out.positions.end(), positions.begin(), positions.end());
        for (ProtoSubmesh sub : source.submeshes) {
            for (ProtoWedge& wedge : sub.wedges) {
                wedge.vertex = static_cast<uint16_t>(wedge.vertex + base);
            }
            out.submeshes.push_back(std::move(sub));
        }
    };

    for (const auto& [name, proto] : mesh.attachments) {
        const int node = hierarchy.find(name);
        const Matrix4 transform = node >= 0 ? pose[node] : Matrix4{};
        std::vector<Vec3> positions;
        positions.reserve(proto.positions.size());
        for (const Vec3& p : proto.positions) {
            positions.push_back(transform.transform_point(p));
        }
        append(proto, positions);
    }

    for (const SoftSkinMesh& skin : mesh.softskins) {
        std::vector<Vec3> positions(skin.mesh.positions.size());
        for (size_t v = 0; v < positions.size(); ++v) {
            Vec3 sum;
            for (const SoftSkinWeight& weight : skin.weights[v]) {
                if (weight.node >= pose.size()) continue;
                const Vec3 p = pose[weight.node].transform_point(weight.position);
                sum.x += p.x * weight.weight;
                sum.y += p.y * weight.weight;
                sum.z += p.z * weight.weight;
            }
            positions[v] = sum;
        }
        append(skin.mesh, positions);
    }
    return out;
}

}
