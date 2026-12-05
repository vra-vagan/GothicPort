#include "gp/actor_smooth.h"

#include "gp/smooth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace gp {

namespace {

struct Frame {
    std::array<float, 9> r{1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::array<float, 3> t{0, 0, 0};
    std::array<float, 9> inverse{1, 0, 0, 0, 1, 0, 0, 0, 1};
};

Frame frame_of(const Matrix4& matrix) {
    const auto& m = matrix.m;
    Frame f;
    f.r = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
    f.t = {m[3], m[7], m[11]};
    const auto& a = f.r;
    const float c0 = a[4] * a[8] - a[5] * a[7];
    const float c1 = a[5] * a[6] - a[3] * a[8];
    const float c2 = a[3] * a[7] - a[4] * a[6];
    const float det = a[0] * c0 + a[1] * c1 + a[2] * c2;
    if (std::fabs(det) < 1e-12f) return f;
    const float s = 1.0f / det;
    f.inverse = {c0 * s,
                 (a[2] * a[7] - a[1] * a[8]) * s,
                 (a[1] * a[5] - a[2] * a[4]) * s,
                 c1 * s,
                 (a[0] * a[8] - a[2] * a[6]) * s,
                 (a[2] * a[3] - a[0] * a[5]) * s,
                 c2 * s,
                 (a[1] * a[6] - a[0] * a[7]) * s,
                 (a[0] * a[4] - a[1] * a[3]) * s};
    return f;
}

Vec3 rotate(const std::array<float, 9>& m, const Vec3& v) {
    return Vec3{m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z, m[6] * v.x + m[7] * v.y + m[8] * v.z};
}

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }
Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3 normalized(const Vec3& v) {
    const float l = length(v);
    return l > 1e-8f ? mul(v, 1.0f / l) : Vec3{0, 0, 0};
}

struct Skin {
    std::vector<Frame> frames;

    const Frame& frame(uint8_t node) const {
        static const Frame identity;
        return node < frames.size() ? frames[node] : identity;
    }

    Vec3 position(const SkinnedVertex& v) const {
        Vec3 sum{0, 0, 0};
        float total = 0;
        for (int i = 0; i < kMaxSkinWeights; ++i) {
            const float w = v.weighted_positions[i][3];
            if (w <= 0) continue;
            const Frame& f = frame(v.nodes[i]);
            const Vec3 local{v.weighted_positions[i][0], v.weighted_positions[i][1], v.weighted_positions[i][2]};
            sum = add(sum, mul(add(rotate(f.r, local), Vec3{f.t[0], f.t[1], f.t[2]}), w));
            total += w;
        }
        return total > 0 ? mul(sum, 1.0f / total) : sum;
    }

    SkinnedVertex place(const SkinnedVertex& a, const SkinnedVertex& b, const Vec3& p) const {
        std::array<std::pair<uint8_t, float>, kMaxSkinWeights * 2> merged{};
        size_t count = 0;
        for (const SkinnedVertex* v : {&a, &b}) {
            for (int i = 0; i < kMaxSkinWeights; ++i) {
                const float w = v->weighted_positions[i][3] * 0.5f;
                if (w <= 0) continue;
                size_t k = 0;
                while (k < count && merged[k].first != v->nodes[i]) ++k;
                if (k == count) merged[count++] = {v->nodes[i], 0.0f};
                merged[k].second += w;
            }
        }
        std::sort(merged.begin(), merged.begin() + long(count), [](const auto& x, const auto& y) { return x.second > y.second; });
        count = std::min<size_t>(count, kMaxSkinWeights);
        float total = 0;
        for (size_t k = 0; k < count; ++k) total += merged[k].second;
        SkinnedVertex out{};
        for (size_t k = 0; k < count; ++k) {
            const Frame& f = frame(merged[k].first);
            const Vec3 local = rotate(f.inverse, sub(p, Vec3{f.t[0], f.t[1], f.t[2]}));
            out.weighted_positions[k][0] = local.x;
            out.weighted_positions[k][1] = local.y;
            out.weighted_positions[k][2] = local.z;
            out.weighted_positions[k][3] = total > 0 ? merged[k].second / total : 0.0f;
            out.nodes[k] = merged[k].first;
        }
        return out;
    }

    void orient(SkinnedVertex& v, const Vec3& n) const {
        for (int k = 0; k < kMaxSkinWeights; ++k) {
            v.normals[k] = v.weighted_positions[k][3] > 0 ? pack_normal(normalized(rotate(frame(v.nodes[k]).inverse, n))) : 0u;
        }
    }
};

uint64_t point_key(const Vec3& p) {
    auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 100.0f)) & 0x1FFFFF); };
    return q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
}

struct Edge {
    uint32_t count = 0;
    Vec3 na;
    Vec3 nb;
    Vec3 face;
    bool hard = false;
    bool split = false;
    Vec3 mid;
    Vec3 normal;
    SkinnedVertex skin{};
};

size_t refine(SkinnedMesh& mesh, const Skin& skin, const SkinSmoothOptions& options) {
    const size_t count = mesh.vertices.size();
    if (mesh.normals.size() != count) mesh.normals.assign(count, Vec3{0, 0, 0});
    std::vector<Vec3> position(count);
    std::vector<Vec3> normal(count);
    std::unordered_map<uint64_t, uint32_t> ids;
    std::vector<uint32_t> id(count);
    for (size_t v = 0; v < count; ++v) {
        position[v] = skin.position(mesh.vertices[v]);
        normal[v] = normalized(rotate(skin.frame(mesh.vertices[v].nodes[0]).r, mesh.normals[v]));
        id[v] = ids.try_emplace(point_key(position[v]), uint32_t(ids.size())).first->second;
    }
    auto edge_key = [&](uint32_t a, uint32_t b) {
        const uint32_t ia = id[a];
        const uint32_t ib = id[b];
        return ia < ib ? (uint64_t(ia) << 32) | ib : (uint64_t(ib) << 32) | ia;
    };
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(mesh.indices.size());
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const uint32_t* v = &mesh.indices[t];
        Vec3 face = normalized(cross(sub(position[v[1]], position[v[0]]), sub(position[v[2]], position[v[0]])));
        if (dot(face, add(add(normal[v[0]], normal[v[1]]), normal[v[2]])) < 0) face = mul(face, -1.0f);
        for (int k = 0; k < 3; ++k) {
            uint32_t a = v[k];
            uint32_t b = v[(k + 1) % 3];
            if (id[a] > id[b]) std::swap(a, b);
            Edge& edge = edges[edge_key(a, b)];
            if (edge.count == 0) {
                edge.na = normal[a];
                edge.nb = normal[b];
                edge.face = face;
            } else if (dot(edge.na, normal[a]) < options.normal_match || dot(edge.nb, normal[b]) < options.normal_match ||
                       dot(edge.face, face) < options.crease) {
                edge.hard = true;
            }
            ++edge.count;
        }
    }
    size_t splits = 0;
    for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const uint32_t* v = &mesh.indices[t];
        for (int k = 0; k < 3; ++k) {
            uint32_t a = v[k];
            uint32_t b = v[(k + 1) % 3];
            if (id[a] > id[b]) std::swap(a, b);
            Edge& edge = edges[edge_key(a, b)];
            if (edge.split || edge.hard || edge.count != 2) continue;
            const Vec3 pa = position[a];
            const Vec3 pb = position[b];
            const float span = length(sub(pb, pa));
            if (span < options.min_edge) continue;
            const Vec3 linear = mul(add(pa, pb), 0.5f);
            Vec3 offset = sub(pn_edge_midpoint(pa, edge.na, pb, edge.nb), linear);
            const float size = length(offset);
            if (size < options.min_offset) continue;
            const float cap = std::min(options.max_offset, options.max_relative_offset * span);
            if (size > cap) offset = mul(offset, cap / size);
            edge.split = true;
            edge.mid = add(linear, offset);
            edge.normal = normalized(add(edge.na, edge.nb));
            edge.skin = skin.place(mesh.vertices[a], mesh.vertices[b], edge.mid);
            skin.orient(edge.skin, edge.normal);
            ++splits;
        }
    }
    if (splits == 0) return 0;
    GeometryIndices indices;
    indices.reserve(mesh.indices.size() * 2);
    std::vector<DrawRange> ranges = mesh.ranges;
    for (DrawRange& range : ranges) {
        const uint32_t first = uint32_t(indices.size());
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t v[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
            uint32_t m[3] = {UINT32_MAX, UINT32_MAX, UINT32_MAX};
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = v[k];
                const uint32_t b = v[(k + 1) % 3];
                const auto it = edges.find(edge_key(a, b));
                if (it == edges.end() || !it->second.split) continue;
                SkinnedVertex created = it->second.skin;
                created.uv[0] = 0.5f * (mesh.vertices[a].uv[0] + mesh.vertices[b].uv[0]);
                created.uv[1] = 0.5f * (mesh.vertices[a].uv[1] + mesh.vertices[b].uv[1]);
                m[k] = uint32_t(mesh.vertices.size());
                mesh.vertices.push_back(created);
                mesh.normals.push_back(rotate(skin.frame(created.nodes[0]).inverse, it->second.normal));
            }
            auto emit = [&](uint32_t a, uint32_t b, uint32_t c) {
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(c);
            };
            const int split = (m[0] != UINT32_MAX) + (m[1] != UINT32_MAX) + (m[2] != UINT32_MAX);
            if (split == 0) {
                emit(v[0], v[1], v[2]);
            } else if (split == 3) {
                emit(v[0], m[0], m[2]);
                emit(m[0], v[1], m[1]);
                emit(m[2], m[1], v[2]);
                emit(m[0], m[1], m[2]);
            } else if (split == 1) {
                const int k = m[0] != UINT32_MAX ? 0 : (m[1] != UINT32_MAX ? 1 : 2);
                emit(v[k], m[k], v[(k + 2) % 3]);
                emit(m[k], v[(k + 1) % 3], v[(k + 2) % 3]);
            } else {
                const int k = m[0] == UINT32_MAX ? 0 : (m[1] == UINT32_MAX ? 1 : 2);
                const uint32_t a = v[k];
                const uint32_t b = v[(k + 1) % 3];
                const uint32_t c = v[(k + 2) % 3];
                const uint32_t mbc = m[(k + 1) % 3];
                const uint32_t mca = m[(k + 2) % 3];
                emit(a, b, mbc);
                emit(a, mbc, mca);
                emit(mca, mbc, c);
            }
        }
        range.first_index = first;
        range.index_count = uint32_t(indices.size()) - first;
    }
    mesh.indices = std::move(indices);
    mesh.ranges = std::move(ranges);
    return splits;
}

}

SkinSmoothStats smooth_skinned(SkinnedMesh& mesh, const ModelHierarchy* hierarchy, const SkinSmoothOptions& options) {
    SkinSmoothStats stats;
    stats.triangles_before = mesh.indices.size() / 3;
    Skin skin;
    if (hierarchy) {
        for (const Matrix4& m : rest_pose(*hierarchy, true)) skin.frames.push_back(frame_of(m));
    }
    for (int level = 0; level < options.levels; ++level) {
        const size_t split = refine(mesh, skin, options);
        stats.split_edges += split;
        if (split == 0) break;
    }
    stats.triangles_after = mesh.indices.size() / 3;
    return stats;
}

}
