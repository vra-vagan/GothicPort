#include "gp/smooth.h"

#include <new>

#include "gp/terrain.h"
#include "gp/vfs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace gp {

namespace {

Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 mul(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }

Vec3 position(const GeometryVertex& v) { return Vec3{v.position[0], v.position[1], v.position[2]}; }

Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3 normalized(const Vec3& v) {
    const float l = length(v);
    return l > 1e-6f ? mul(v, 1.0f / l) : Vec3{0, 0, 0};
}

uint64_t position_key(const Vec3& p) {
    auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 2.0f)) & 0x1FFFFF); };
    return q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
}

constexpr float kDegrees = 57.2957795f;

float smooth_step(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

struct Edge {
    Vec3 n0;
    Vec3 n1;
    Vec3 v0;
    Vec3 v1;
    Vec3 face;
    uint32_t count = 0;
    bool hard = false;
    bool candidate = true;
    bool split = false;
    bool natural = false;
    bool keep_normal = true;
    float bend = 0;
    float chain = 0;
    Vec3 mid;
    Aabb box;
    uint32_t first = 0;
    uint32_t second = 0;
};

uint32_t key_low(uint64_t key) { return uint32_t(key & 0xFFFFFFFFu); }
uint32_t key_high(uint64_t key) { return uint32_t(key >> 32); }

std::vector<bool> candidate_materials(const SceneGeometry& scene) {
    std::vector<bool> out(scene.materials.size());
    for (size_t i = 0; i < scene.materials.size(); ++i) out[i] = smoothing_candidate(scene.materials[i]);
    return out;
}

uint32_t mix_color(uint32_t a, uint32_t b, float t) {
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        const float x = float((a >> shift) & 0xFFu);
        const float y = float((b >> shift) & 0xFFu);
        out |= uint32_t(std::clamp(std::lround(x + (y - x) * t), 0L, 255L)) << shift;
    }
    return out;
}

GeometryVertex split_vertex(const GeometryVertex& a, const GeometryVertex& b, const Vec3& p) {
    const Vec3 pa = position(a);
    const Vec3 d = sub(position(b), pa);
    const float d2 = dot(d, d);
    const float t = d2 > 0 ? std::clamp(dot(sub(p, pa), d) / d2, 0.0f, 1.0f) : 0.5f;
    GeometryVertex v = a;
    v.position[0] = p.x;
    v.position[1] = p.y;
    v.position[2] = p.z;
    v.uv[0] = a.uv[0] + (b.uv[0] - a.uv[0]) * t;
    v.uv[1] = a.uv[1] + (b.uv[1] - a.uv[1]) * t;
    v.uv2[0] = a.uv2[0] + (b.uv2[0] - a.uv2[0]) * t;
    v.uv2[1] = a.uv2[1] + (b.uv2[1] - a.uv2[1]) * t;
    v.color = mix_color(a.color, b.color, t);
    v.sunlit = mix_color(a.sunlit, b.sunlit, t);
    v.lightmap_uv[0] = static_cast<uint16_t>(std::lround(float(a.lightmap_uv[0]) + (float(b.lightmap_uv[0]) - float(a.lightmap_uv[0])) * t));
    v.lightmap_uv[1] = static_cast<uint16_t>(std::lround(float(a.lightmap_uv[1]) + (float(b.lightmap_uv[1]) - float(a.lightmap_uv[1])) * t));
    const Vec3 n = add(mul(unpack_normal(a.normal), 1.0f - t), mul(unpack_normal(b.normal), t));
    const float l = length(n);
    v.normal = l > 1e-4f ? pack_normal(mul(n, 1.0f / l)) : a.normal;
    return v;
}

struct Footprints {
    static constexpr float kCell = 400.0f;
    static constexpr float kMargin = 25.0f;
    std::unordered_map<uint64_t, std::vector<Aabb>> cells;
    static uint64_t key(int x, int z) { return (uint64_t(uint32_t(x)) << 32) | uint32_t(z); }
    void add(const Aabb& box) {
        for (int x = int(std::floor((box.min.x - kMargin) / kCell)); x <= int(std::floor((box.max.x + kMargin) / kCell)); ++x) {
            for (int z = int(std::floor((box.min.z - kMargin) / kCell)); z <= int(std::floor((box.max.z + kMargin) / kCell)); ++z) {
                cells[key(x, z)].push_back(box);
            }
        }
    }
    bool overlaps(const Aabb& area, float y) const {
        if (area.empty()) return false;
        for (int x = int(std::floor(area.min.x / kCell)); x <= int(std::floor(area.max.x / kCell)); ++x) {
            for (int z = int(std::floor(area.min.z / kCell)); z <= int(std::floor(area.max.z / kCell)); ++z) {
                const auto found = cells.find(key(x, z));
                if (found == cells.end()) continue;
                for (const Aabb& box : found->second) {
                    if (area.max.x < box.min.x - kMargin || area.min.x > box.max.x + kMargin) continue;
                    if (area.max.z < box.min.z - kMargin || area.min.z > box.max.z + kMargin) continue;
                    if (y > box.min.y - 150.0f && y < box.max.y) return true;
                }
            }
        }
        return false;
    }
};

struct PinGrid {
    static constexpr float kCell = 300.0f;
    std::unordered_map<uint64_t, std::vector<Vec3>> cells;
    static uint64_t key(int x, int z) { return (uint64_t(uint32_t(x)) << 32) | uint32_t(z); }
    void add(const Vec3& p) { cells[key(int(std::floor(p.x / kCell)), int(std::floor(p.z / kCell)))].push_back(p); }
    float distance(const Vec3& p, float limit) const {
        float best = limit * limit;
        const int cx = int(std::floor(p.x / kCell));
        const int cz = int(std::floor(p.z / kCell));
        for (int x = cx - 1; x <= cx + 1; ++x) {
            for (int z = cz - 1; z <= cz + 1; ++z) {
                const auto found = cells.find(key(x, z));
                if (found == cells.end()) continue;
                for (const Vec3& q : found->second) best = std::min(best, dot(sub(p, q), sub(p, q)));
            }
        }
        return std::sqrt(best);
    }
};

struct Geometry {
    GeometryVertices& vertices;
    GeometryIndices& world_indices;
    std::vector<DrawRange>& world_ranges;
    bool require_outdoor;
    const std::vector<bool>* natural = nullptr;
    const Footprints* footprints = nullptr;
    SmoothStats* stats = nullptr;
};

struct Topology {
    std::vector<uint32_t> vertex_id;
    std::vector<Vec3> id_position;
    std::vector<Vec3> faces;
    std::vector<uint8_t> candidates;
    std::vector<uint8_t> natural;
    std::vector<uint8_t> pinned;
    std::vector<Vec3> unit;
    std::vector<uint32_t> corner_start;
    std::vector<uint32_t> corner_list;

    bool has_corners(uint32_t id) const { return corner_start[id + 1] > corner_start[id]; }

    uint64_t key(uint32_t a, uint32_t b) const {
        const uint32_t ia = vertex_id[a];
        const uint32_t ib = vertex_id[b];
        return ia < ib ? (uint64_t(ia) << 32) | ib : (uint64_t(ib) << 32) | ia;
    }
};

Topology build_topology(const Geometry& scene, const std::vector<bool>& candidate_material, const SmoothOptions& options) {
    const GeometryVertices& vertices = scene.vertices;
    Topology top;
    std::unordered_map<uint64_t, uint32_t> ids;
    top.vertex_id.resize(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto [it, inserted] = ids.try_emplace(position_key(position(vertices[i])), uint32_t(ids.size()));
        top.vertex_id[i] = it->second;
    }
    top.id_position.resize(ids.size());
    for (size_t i = 0; i < vertices.size(); ++i) top.id_position[top.vertex_id[i]] = position(vertices[i]);
    auto candidate_triangle = [&](const DrawRange& range, uint32_t first) {
        if (!candidate_material[range.material]) return false;
        const bool cave = options.caves && scene.natural && range.material < scene.natural->size() && (*scene.natural)[range.material];
        if (scene.natural && (range.material >= scene.natural->size() || !(*scene.natural)[range.material])) return false;
        for (int k = 0; k < 3; ++k) {
            const GeometryVertex& v = vertices[scene.world_indices[first + k]];
            if (v.normal == 0) return false;
            if (v.lightmap_layer != kNoLightmap) {
                if (!cave) return false;
                continue;
            }
            if (scene.require_outdoor && (v.reserved & kOutdoorVertex) == 0) return false;
        }
        return true;
    };
    const size_t triangle_count = scene.world_indices.size() / 3;
    top.faces.resize(triangle_count);
    top.candidates.assign(triangle_count, 0);
    top.natural.assign(triangle_count, 0);
    top.unit.resize(triangle_count);
    top.corner_start.assign(ids.size() + 1, 0);
    std::vector<uint8_t> has_candidate(ids.size(), 0);
    std::vector<uint8_t> has_other(ids.size(), 0);
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t tri = t / 3;
            const Vec3 p0 = position(vertices[scene.world_indices[t]]);
            const Vec3 p1 = position(vertices[scene.world_indices[t + 1]]);
            const Vec3 p2 = position(vertices[scene.world_indices[t + 2]]);
            Vec3 face = cross(sub(p1, p0), sub(p2, p0));
            if (dot(face, unpack_normal(vertices[scene.world_indices[t]].normal)) < 0) face = mul(face, -1.0f);
            top.faces[tri] = face;
            top.unit[tri] = normalized(face);
            top.candidates[tri] = candidate_triangle(range, t) ? 1 : 0;
            for (int k = 0; k < 3; ++k) (top.candidates[tri] ? has_candidate : has_other)[top.vertex_id[scene.world_indices[t + k]]] = 1;
            if (!top.candidates[tri]) continue;
            top.natural[tri] = scene.natural && range.material < scene.natural->size() && (*scene.natural)[range.material] ? 1 : 0;
            for (int k = 0; k < 3; ++k) ++top.corner_start[top.vertex_id[scene.world_indices[t + k]] + 1];
        }
    }
    for (size_t i = 0; i < ids.size(); ++i) top.corner_start[i + 1] += top.corner_start[i];
    top.corner_list.resize(top.corner_start[ids.size()]);
    std::vector<uint32_t> fill(top.corner_start.begin(), top.corner_start.end() - 1);
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            if (!top.candidates[t / 3]) continue;
            for (int k = 0; k < 3; ++k) top.corner_list[fill[top.vertex_id[scene.world_indices[t + k]]]++] = t / 3;
        }
    }
    top.pinned.assign(ids.size(), 0);
    for (size_t id = 0; id < ids.size(); ++id) top.pinned[id] = has_candidate[id] && has_other[id];
    return top;
}

std::unordered_map<uint64_t, Edge> build_edges(const Geometry& scene, const Topology& top, const SmoothOptions& options,
                                               bool terrain) {
    const GeometryVertices& vertices = scene.vertices;
    const float natural_crease = std::cos((0.5f * (options.soft_angle + options.hard_angle) - 0.01f) / kDegrees) + 1e-4f;
    auto crease = [&](uint32_t a, uint32_t b) { return top.natural[a] && top.natural[b] ? natural_crease : options.crease; };
    auto smooth_normal = [&](uint32_t tri, uint32_t index) {
        const Vec3& own = top.unit[tri];
        if (options.vertex_normals) {
            const Vec3 n = normalized(unpack_normal(vertices[index].normal));
            return dot(n, own) < 0.0f ? mul(n, -1.0f) : n;
        }
        Vec3 sum{0, 0, 0};
        const uint32_t id = top.vertex_id[index];
        for (uint32_t c = top.corner_start[id]; c < top.corner_start[id + 1]; ++c) {
            const uint32_t other = top.corner_list[c];
            if (dot(top.unit[other], own) >= crease(tri, other)) sum = add(sum, top.faces[other]);
        }
        const Vec3 n = normalized(sum);
        return length(n) > 0 ? n : own;
    };
    std::vector<Vec3> corner_normal(scene.world_indices.size());
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            if (!top.candidates[t / 3]) continue;
            for (int k = 0; k < 3; ++k) corner_normal[t + k] = smooth_normal(t / 3, scene.world_indices[t + k]);
        }
    }
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(scene.world_indices.size());
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t tri = t / 3;
            const bool candidate = top.candidates[tri] != 0;
            for (int k = 0; k < 3; ++k) {
                uint32_t a = scene.world_indices[t + k];
                uint32_t b = scene.world_indices[t + (k + 1) % 3];
                const Vec3* na = &corner_normal[t + k];
                const Vec3* nb = &corner_normal[t + (k + 1) % 3];
                if (top.vertex_id[a] > top.vertex_id[b]) {
                    std::swap(a, b);
                    std::swap(na, nb);
                }
                Edge& edge = edges[top.key(a, b)];
                if (candidate) {
                    edge.n0 = add(edge.n0, *na);
                    edge.n1 = add(edge.n1, *nb);
                    for (int c = 0; c < 3; ++c) edge.box.extend(position(vertices[scene.world_indices[t + c]]));
                }
                const Vec3& face = top.unit[tri];
                if (edge.count == 0) edge.first = tri;
                if (edge.count > 0) {
                    const float c = std::clamp(dot(normalized(edge.face), face), -1.0f, 1.0f);
                    edge.bend = std::max(edge.bend, std::acos(c) * kDegrees);
                    if (edge.count == 1) edge.second = tri;
                    if (terrain && top.natural[edge.first] && top.natural[tri]) {
                        edge.natural = true;
                    } else if (c < crease(edge.first, tri)) {
                        edge.hard = true;
                    }
                }
                if (options.vertex_normals) {
                    const Vec3 na = normalized(unpack_normal(vertices[a].normal));
                    const Vec3 nb = normalized(unpack_normal(vertices[b].normal));
                    if (edge.count == 0) {
                        edge.v0 = na;
                        edge.v1 = nb;
                    } else if (dot(na, edge.v0) < 0.99f || dot(nb, edge.v1) < 0.99f) {
                        edge.hard = true;
                    }
                }
                edge.face = add(edge.face, face);
                edge.candidate = edge.candidate && candidate;
                ++edge.count;
            }
        }
    }
    if (!terrain) return edges;
    const float low = options.soft_angle - 10.0f;
    const float high = options.hard_angle + 10.0f;
    std::unordered_map<uint32_t, std::vector<uint64_t>> band;
    for (const auto& [key, edge] : edges) {
        if (edge.natural && edge.count == 2 && edge.bend >= low && edge.bend <= high) {
            band[key_high(key)].push_back(key);
            band[key_low(key)].push_back(key);
        }
    }
    const float middle = 0.5f * (options.soft_angle + options.hard_angle) - 0.01f;
    for (auto& [key, edge] : edges) {
        if (!edge.natural) continue;
        float sum = edge.bend;
        float n = 1.0f;
        if (edge.count == 2 && edge.bend >= low && edge.bend <= high) {
            const Vec3 dir = normalized(sub(top.id_position[key_low(key)], top.id_position[key_high(key)]));
            for (uint32_t end : {key_high(key), key_low(key)}) {
                const auto found = band.find(end);
                if (found == band.end()) continue;
                for (uint64_t other : found->second) {
                    if (other == key) continue;
                    const Vec3 od = normalized(sub(top.id_position[key_low(other)], top.id_position[key_high(other)]));
                    if (std::fabs(dot(dir, od)) < 0.7f) continue;
                    sum += edges.find(other)->second.bend;
                    n += 1.0f;
                }
            }
        }
        edge.chain = sum / n;
        if (edge.count != 2 || edge.chain >= middle) edge.hard = true;
    }
    return edges;
}

void apply_splits(Geometry& scene, const Topology& top, const std::unordered_map<uint64_t, Edge>& edges) {
    GeometryVertices& vertices = scene.vertices;
    GeometryIndices indices;
    indices.reserve(scene.world_indices.size() * 2);
    std::vector<DrawRange> ranges = scene.world_ranges;
    for (DrawRange& range : ranges) {
        const uint32_t first = static_cast<uint32_t>(indices.size());
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t v[3] = {scene.world_indices[t], scene.world_indices[t + 1], scene.world_indices[t + 2]};
            uint32_t m[3] = {UINT32_MAX, UINT32_MAX, UINT32_MAX};
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = v[k];
                const uint32_t b = v[(k + 1) % 3];
                const auto it = edges.find(top.key(a, b));
                if (it == edges.end() || !it->second.split) continue;
                m[k] = static_cast<uint32_t>(vertices.size());
                GeometryVertex mid = split_vertex(vertices[a], vertices[b], it->second.mid);
                if (!it->second.keep_normal) mid.normal = pack_normal(it->second.n0);
                vertices.push_back(mid);
            }
            auto emit = [&](uint32_t a, uint32_t b, uint32_t c) {
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(c);
            };
            const int count = (m[0] != UINT32_MAX) + (m[1] != UINT32_MAX) + (m[2] != UINT32_MAX);
            if (count == 0) {
                emit(v[0], v[1], v[2]);
            } else if (count == 3) {
                emit(v[0], m[0], m[2]);
                emit(m[0], v[1], m[1]);
                emit(m[2], m[1], v[2]);
                emit(m[0], m[1], m[2]);
            } else if (count == 1) {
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
        range.index_count = static_cast<uint32_t>(indices.size()) - first;
    }
    scene.world_indices = std::move(indices);
    scene.world_ranges = std::move(ranges);
}

PinGrid pin_grid(const Topology& top, const std::unordered_map<uint64_t, Edge>& edges) {
    std::vector<uint8_t> pinned = top.pinned;
    for (const auto& [key, edge] : edges) {
        if (edge.candidate && edge.count == 1) {
            pinned[key_high(key)] = 1;
            pinned[key_low(key)] = 1;
        }
    }
    PinGrid grid;
    for (size_t id = 0; id < pinned.size(); ++id) {
        if (pinned[id]) grid.add(top.id_position[id]);
    }
    return grid;
}

size_t refine(Geometry scene, const std::vector<bool>& candidate_material, const SmoothOptions& options) {
    const GeometryVertices& vertices = scene.vertices;
    const bool terrain = scene.natural != nullptr && !options.vertex_normals;
    const Topology top = build_topology(scene, candidate_material, options);
    std::unordered_map<uint64_t, Edge> edges = build_edges(scene, top, options, terrain);

    std::vector<uint8_t> boundary;
    if (options.boundary_edge > 0.0f) {
        std::vector<uint32_t> first(top.id_position.size(), UINT32_MAX);
        boundary.assign(top.id_position.size(), 0);
        for (const DrawRange& range : scene.world_ranges) {
            for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
                if (!top.candidates[t / 3] || !top.natural[t / 3]) continue;
                for (int k = 0; k < 3; ++k) {
                    const uint32_t id = top.vertex_id[scene.world_indices[t + k]];
                    if (first[id] == UINT32_MAX) first[id] = range.material;
                    else if (first[id] != range.material) boundary[id] = 1;
                }
            }
        }
    }
    const PinGrid pins = terrain ? pin_grid(top, edges) : PinGrid{};

    size_t split_edges = 0;
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            for (int k = 0; k < 3; ++k) {
                uint32_t a = scene.world_indices[t + k];
                uint32_t b = scene.world_indices[t + (k + 1) % 3];
                if (top.vertex_id[a] > top.vertex_id[b]) std::swap(a, b);
                Edge& edge = edges[top.key(a, b)];
                if (edge.split || !edge.candidate || edge.count > 2) continue;
                const bool near = !boundary.empty() && (boundary[top.vertex_id[a]] || boundary[top.vertex_id[b]]);
                const Vec3 p0 = position(vertices[a]);
                const Vec3 p1 = position(vertices[b]);
                const float edge_length = length(sub(p1, p0));
                if (edge.hard && !near) {
                    if (scene.stats && edge_length >= options.min_edge) ++scene.stats->hard_edges;
                    continue;
                }
                const bool boundary_split = near && edge_length >= options.boundary_edge;
                if (edge_length < options.min_edge && !boundary_split) continue;
                const Vec3 linear = mul(add(p0, p1), 0.5f);
                Vec3 offset{0, 0, 0};
                const bool covered = scene.footprints && scene.footprints->overlaps(edge.box, linear.y);
                if (options.curve && !edge.hard && !covered && edge.count == 2) {
                    offset = sub(pn_edge_midpoint(p0, normalized(edge.n0), p1, normalized(edge.n1)), linear);
                    if (terrain && edge.natural) offset = mul(offset, 1.0f - smooth_step(options.soft_angle, options.hard_angle, edge.chain));
                } else if (covered && scene.stats && edge_length >= options.min_edge) {
                    ++scene.stats->covered_edges;
                }
                const float size = length(offset);
                if (size < options.min_offset) {
                    if (!boundary_split) continue;
                    offset = Vec3{0, 0, 0};
                }
                float cap = std::min(options.max_offset, options.max_relative_offset * edge_length);
                if (terrain) {
                    const float limit = std::max(options.max_offset, options.long_edge_offset * edge_length);
                    cap = std::min(limit, options.pin_offset + options.pin_slope * pins.distance(linear, (limit - options.pin_offset) / options.pin_slope));
                    if (size > cap && scene.stats) ++scene.stats->capped_edges;
                    if (size > 0 && cap > 0) offset = mul(offset, cap * std::tanh(size / cap) / size);
                } else if (size > cap) {
                    offset = mul(offset, cap / size);
                    if (scene.stats) ++scene.stats->capped_edges;
                }
                edge.split = true;
                edge.mid = add(linear, offset);
                edge.keep_normal = edge.hard;
                edge.n0 = normalized(add(normalized(edge.n0), normalized(edge.n1)));
                ++split_edges;
            }
        }
    }
    if (split_edges == 0) return 0;
    apply_splits(scene, top, edges);
    return split_edges;
}

size_t fillet(Geometry scene, const std::vector<bool>& candidate_material, const SmoothOptions& options, SmoothStats& stats) {
    GeometryVertices& vertices = scene.vertices;
    const Topology top = build_topology(scene, candidate_material, options);
    std::unordered_map<uint64_t, Edge> edges = build_edges(scene, top, options, true);
    const size_t ids = top.id_position.size();
    std::vector<float> amount(ids, 0.0f);
    std::vector<uint8_t> crease(ids, 0);
    std::vector<Vec3> bisector(ids, Vec3{0, 0, 0});
    std::vector<Vec3> along(ids, Vec3{0, 0, 0});
    const float middle = 0.5f * (options.soft_angle + options.hard_angle) - 0.01f;
    for (const auto& [key, edge] : edges) {
        if (!edge.natural || !edge.candidate || edge.count != 2 || edge.chain < middle) continue;
        const float strength = smooth_step(options.soft_angle, options.hard_angle, edge.chain);
        const float half = 0.5f * (180.0f - std::min(edge.bend, 179.0f)) / kDegrees;
        const float depth = strength * options.fillet * (1.0f - std::sin(half)) / std::cos(half);
        const Vec3 n1 = normalized(top.faces[edge.first]);
        Vec3 other{0, 0, 0};
        for (int k = 0; k < 3; ++k) {
            const uint32_t id = top.vertex_id[scene.world_indices[edge.second * 3 + k]];
            if (id != key_high(key) && id != key_low(key)) other = top.id_position[id];
        }
        const bool convex = dot(n1, sub(other, top.id_position[key_high(key)])) < 0.0f;
        const float signed_depth = convex ? -depth : depth;
        const Vec3 middle_normal = normalized(add(n1, normalized(top.faces[edge.second])));
        const Vec3 direction = normalized(sub(top.id_position[key_low(key)], top.id_position[key_high(key)]));
        ++stats.creased_edges;
        for (uint32_t id : {key_high(key), key_low(key)}) {
            crease[id] = 1;
            bisector[id] = add(bisector[id], middle_normal);
            along[id] = direction;
            if (std::fabs(signed_depth) > std::fabs(amount[id])) amount[id] = signed_depth;
        }
    }
    size_t splits = 0;
    for (auto& [key, edge] : edges) {
        if (!edge.candidate || edge.count > 2 || (edge.natural && edge.count == 2 && edge.chain >= middle)) continue;
        const uint32_t ia = key_high(key);
        const uint32_t ib = key_low(key);
        const bool ca = crease[ia] && !top.pinned[ia];
        const bool cb = crease[ib] && !top.pinned[ib];
        if (!ca && !cb) continue;
        const Vec3 pa = top.id_position[ia];
        const Vec3 pb = top.id_position[ib];
        const float span = length(sub(pb, pa));
        float t = 0.5f;
        if (ca && cb) {
            if (span < 3.0f * options.fillet) continue;
        } else {
            const Vec3 dir = mul(sub(pb, pa), 1.0f / std::max(span, 1.0f));
            const float across = std::max(length(cross(dir, along[ca ? ia : ib])), 0.3f);
            const float near = std::clamp(options.fillet / (across * std::max(span, 1.0f)), 0.01f, 0.4f);
            t = ca ? near : 1.0f - near;
        }
        edge.split = true;
        edge.keep_normal = true;
        edge.mid = add(pa, mul(sub(pb, pa), t));
        ++splits;
    }
    const size_t old_size = vertices.size();
    if (splits > 0) apply_splits(scene, top, edges);
    size_t moved = 0;
    std::vector<Vec3> outward(ids, Vec3{0, 0, 0});
    for (size_t id = 0; id < ids; ++id) {
        if (!crease[id] || top.pinned[id]) continue;
        outward[id] = normalized(bisector[id]);
        ++moved;
    }
    for (size_t i = 0; i < old_size; ++i) {
        const uint32_t id = top.vertex_id[i];
        if (!crease[id] || top.pinned[id] || length(outward[id]) == 0.0f) continue;
        vertices[i].position[0] += outward[id].x * amount[id];
        vertices[i].position[1] += outward[id].y * amount[id];
        vertices[i].position[2] += outward[id].z * amount[id];
        vertices[i].normal = pack_normal(outward[id]);
    }
    stats.fillet_vertices += moved;
    stats.fillet_splits += splits;
    return splits;
}

void recompute_normals(Geometry scene, const std::vector<bool>& candidate_material, const SmoothOptions& options) {
    const Topology top = build_topology(scene, candidate_material, options);
    const float natural_crease = std::cos((0.5f * (options.soft_angle + options.hard_angle) - 0.01f) / kDegrees) + 1e-4f;
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t tri = t / 3;
            if (!top.candidates[tri]) continue;
            const Vec3 own = normalized(top.faces[tri]);
            for (int k = 0; k < 3; ++k) {
                const uint32_t index = scene.world_indices[t + k];
                Vec3 sum{0, 0, 0};
                const uint32_t id = top.vertex_id[index];
                for (uint32_t c = top.corner_start[id]; c < top.corner_start[id + 1]; ++c) {
                    const uint32_t other = top.corner_list[c];
                    const float limit = top.natural[tri] && top.natural[other] ? natural_crease : options.crease;
                    if (dot(top.unit[other], own) >= limit) sum = add(sum, top.faces[other]);
                }
                const Vec3 n = normalized(sum);
                scene.vertices[index].normal = pack_normal(length(n) > 0 ? n : own);
            }
        }
    }
}

void loop_limit(Geometry scene, const std::vector<bool>& candidate_material, const SmoothOptions& options, SmoothStats& stats) {
    GeometryVertices& vertices = scene.vertices;
    const Topology top = build_topology(scene, candidate_material, options);
    const std::unordered_map<uint64_t, Edge> edges = build_edges(scene, top, options, true);
    const size_t ids = top.id_position.size();
    const float middle = 0.5f * (options.soft_angle + options.hard_angle) - 0.01f;
    std::vector<uint32_t> start(ids + 1, 0);
    std::vector<uint8_t> fixed = top.pinned;
    std::vector<uint8_t> creases(ids, 0);
    std::vector<float> strength(ids, 0.0f);
    std::vector<uint32_t> crease_neighbor(ids * 2, UINT32_MAX);
    for (const auto& [key, edge] : edges) {
        if (!edge.candidate) continue;
        const uint32_t a = key_high(key);
        const uint32_t b = key_low(key);
        if (edge.count != 2) {
            fixed[a] = fixed[b] = 1;
            continue;
        }
        ++start[a + 1];
        ++start[b + 1];
        if (edge.natural && edge.chain >= middle) {
            const float s = smooth_step(options.soft_angle, options.hard_angle, edge.chain);
            for (const auto [v, other] : {std::pair{a, b}, std::pair{b, a}}) {
                if (creases[v] < 2) crease_neighbor[v * 2 + creases[v]] = other;
                creases[v] = uint8_t(std::min(creases[v] + 1, 3));
                strength[v] = std::max(strength[v], s);
            }
        }
    }
    for (size_t i = 0; i < ids; ++i) start[i + 1] += start[i];
    std::vector<uint32_t> ring(start[ids]);
    std::vector<uint32_t> fill(start.begin(), start.end() - 1);
    for (const auto& [key, edge] : edges) {
        if (!edge.candidate || edge.count != 2) continue;
        ring[fill[key_high(key)]++] = key_low(key);
        ring[fill[key_low(key)]++] = key_high(key);
    }
    if (scene.footprints) {
        for (const DrawRange& range : scene.world_ranges) {
            for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
                if (!top.candidates[t / 3]) continue;
                Aabb area;
                uint32_t corner[3];
                for (int k = 0; k < 3; ++k) {
                    corner[k] = top.vertex_id[scene.world_indices[t + k]];
                    area.extend(top.id_position[corner[k]]);
                }
                if (!scene.footprints->overlaps(area, area.center().y)) continue;
                for (uint32_t id : corner) fixed[id] = 1;
            }
        }
    }
    PinGrid pins;
    for (size_t id = 0; id < ids; ++id) {
        if (fixed[id] && top.has_corners(uint32_t(id))) pins.add(top.id_position[id]);
    }
    std::vector<Vec3> target(top.id_position);
    std::vector<uint8_t> moved(ids, 0);
    for (size_t id = 0; id < ids; ++id) {
        const uint32_t n = start[id + 1] - start[id];
        if (fixed[id] || n < 3 || creases[id] >= 3) continue;
        const Vec3 v = top.id_position[id];
        Vec3 sum{0, 0, 0};
        float reach = 0;
        for (uint32_t k = start[id]; k < start[id + 1]; ++k) {
            sum = add(sum, top.id_position[ring[k]]);
            reach += length(sub(top.id_position[ring[k]], v));
        }
        reach /= float(n);
        const float c = 3.0f / 8.0f + 0.25f * std::cos(2.0f * 3.14159265f / float(n));
        const float beta = (5.0f / 8.0f - c * c) / float(n);
        const float chi = 1.0f / (float(n) + 3.0f / (8.0f * beta));
        Vec3 smooth = add(mul(v, 1.0f - float(n) * chi), mul(sum, chi));
        if (creases[id] == 2) {
            const Vec3 along = add(mul(v, 2.0f / 3.0f), mul(add(top.id_position[crease_neighbor[id * 2]], top.id_position[crease_neighbor[id * 2 + 1]]),
                                                            1.0f / 6.0f));
            smooth = add(mul(smooth, 1.0f - strength[id]), mul(along, strength[id]));
        }
        Vec3 delta = sub(smooth, v);
        const float weight = smooth_step(0.0f, options.pin_ramp, pins.distance(v, options.pin_ramp));
        delta = mul(delta, weight);
        const float size = length(delta);
        const float cap = std::max(options.max_offset, options.long_edge_offset * reach);
        if (size > 0) {
            if (size > cap) ++stats.loop_capped;
            delta = mul(delta, cap * std::tanh(size / cap) / size);
        }
        stats.loop_max = std::max(stats.loop_max, length(delta));
        target[id] = add(v, delta);
        moved[id] = length(delta) > 0.01f;
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        const uint32_t id = top.vertex_id[i];
        if (!moved[id]) continue;
        vertices[i].position[0] = target[id].x;
        vertices[i].position[1] = target[id].y;
        vertices[i].position[2] = target[id].z;
    }
    for (size_t id = 0; id < ids; ++id) stats.loop_vertices += moved[id];
    recompute_normals(scene, candidate_material, options);
}


std::vector<uint32_t> range_cells(const SceneGeometry& scene) {
    std::vector<uint32_t> cell_of(scene.world_ranges.size(), UINT32_MAX);
    for (uint32_t c = 0; c < scene.cells.size(); ++c) {
        for (uint32_t r = scene.cells[c].first_range; r < scene.cells[c].first_range + scene.cells[c].range_count; ++r) {
            if (r < cell_of.size()) cell_of[r] = c;
        }
    }
    return cell_of;
}

void add_skirts(const SceneGeometry& scene, const std::vector<uint8_t>& terrain, const SmoothOptions& options, TerrainLod& lod,
                std::vector<uint32_t>& first, std::vector<uint32_t>& count, size_t& skirts) {
    const std::vector<uint32_t> cell_of = range_cells(scene);
    struct Side {
        uint32_t cell;
        uint32_t corner;
        uint32_t material;
    };
    struct Record {
        Side sides[2];
        uint32_t used = 0;
    };
    std::unordered_map<uint64_t, Record> edges;
    edges.reserve(scene.world_indices.size());
    auto key_of = [&](uint32_t a, uint32_t b) {
        const uint64_t ka = position_key(position(scene.world_vertices[a]));
        const uint64_t kb = position_key(position(scene.world_vertices[b]));
        return ka < kb ? ka * 0x9E3779B97F4A7C15ull + kb : kb * 0x9E3779B97F4A7C15ull + ka;
    };
    for (uint32_t r = 0; r < scene.world_ranges.size(); ++r) {
        const DrawRange& range = scene.world_ranges[r];
        if (!terrain[range.material] || cell_of[r] == UINT32_MAX) continue;
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            for (uint32_t k = 0; k < 3; ++k) {
                Record& record = edges[key_of(scene.world_indices[t + k], scene.world_indices[t + (k + 1) % 3])];
                if (record.used < 2) record.sides[record.used] = Side{cell_of[r], t + k, range.material};
                ++record.used;
            }
        }
    }
    const size_t cells = scene.cells.size();
    std::vector<std::unordered_map<uint32_t, std::vector<uint32_t>>> groups(cells);
    for (const auto& [key, record] : edges) {
        if (record.used != 2 || record.sides[0].cell == record.sides[1].cell) continue;
        for (const Side& side : record.sides) {
            const uint32_t t = side.corner - side.corner % 3;
            const uint32_t a = scene.world_indices[side.corner];
            const uint32_t b = scene.world_indices[t + (side.corner - t + 1) % 3];
            const GeometryVertex& va = scene.world_vertices[a];
            const GeometryVertex& vb = scene.world_vertices[b];
            const float span = length(sub(position(vb), position(va)));
            const float depth = std::max(options.skirt, options.long_edge_offset * span + 50.0f);
            const uint32_t base = static_cast<uint32_t>(lod.vertices.size());
            GeometryVertex quad[4] = {va, vb, vb, va};
            quad[2].position[1] -= depth;
            quad[3].position[1] -= depth;
            for (GeometryVertex& v : quad) {
                v.uv2[0] = v.uv2[1] = 0.0f;
                if (v.lightmap_layer == kNoLightmap) v.lightmap_uv[0] = v.lightmap_uv[1] = 0;
                lod.vertices.push_back(v);
            }
            std::vector<uint32_t>& out = groups[side.cell][side.material];
            for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u, 0u, 2u, 1u, 0u, 3u, 2u}) out.push_back(base + i);
            ++skirts;
        }
    }
    first.assign(cells, 0);
    count.assign(cells, 0);
    for (size_t c = 0; c < cells; ++c) {
        first[c] = static_cast<uint32_t>(lod.ranges.size());
        for (const auto& [material, indices] : groups[c]) {
            lod.ranges.push_back(DrawRange{material, static_cast<uint32_t>(lod.indices.size()), static_cast<uint32_t>(indices.size())});
            lod.indices.insert(lod.indices.end(), indices.begin(), indices.end());
        }
        count[c] = static_cast<uint32_t>(lod.ranges.size()) - first[c];
    }
}

void snapshot_lod(SceneGeometry& scene, const SmoothOptions& options, SmoothStats& stats) {
    TerrainLod& lod = scene.lod;
    lod = TerrainLod{};
    std::vector<uint8_t> terrain(scene.materials.size(), 0);
    for (size_t m = 0; m < scene.materials.size(); ++m) terrain[m] = lod_terrain(scene.materials[m]) ? 1 : 0;
    const size_t cells = scene.cells.size();
    lod.coarse_first.assign(cells, 0);
    lod.coarse_count.assign(cells, 0);
    for (size_t c = 0; c < cells; ++c) {
        const WorldCell& cell = scene.cells[c];
        lod.coarse_first[c] = static_cast<uint32_t>(lod.ranges.size());
        for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count; ++r) {
            const DrawRange& range = scene.world_ranges[r];
            if (!terrain[range.material] || range.index_count == 0) continue;
            const uint32_t first = static_cast<uint32_t>(lod.indices.size());
            for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
                lod.indices.push_back(static_cast<uint32_t>(lod.vertices.size()));
                lod.vertices.push_back(scene.world_vertices[scene.world_indices[i]]);
            }
            lod.ranges.push_back(DrawRange{range.material, first, range.index_count});
            stats.lod_triangles += range.index_count / 3;
        }
        lod.coarse_count[c] = static_cast<uint32_t>(lod.ranges.size()) - lod.coarse_first[c];
    }
    lod.skirt_vertices = static_cast<uint32_t>(lod.vertices.size());
    add_skirts(scene, terrain, options, lod, lod.coarse_skirt_first, lod.coarse_skirt_count, stats.lod_skirts);
}

void fine_skirts(SceneGeometry& scene, const SmoothOptions& options, SmoothStats& stats) {
    std::vector<uint8_t> terrain(scene.materials.size(), 0);
    for (size_t m = 0; m < scene.materials.size(); ++m) terrain[m] = lod_terrain(scene.materials[m]) ? 1 : 0;
    add_skirts(scene, terrain, options, scene.lod, scene.lod.fine_skirt_first, scene.lod.fine_skirt_count, stats.lod_skirts);
}

void average_light(SceneGeometry& scene, const std::vector<bool>& candidate_material) {
    GeometryVertices& vertices = scene.world_vertices;
    std::unordered_map<uint64_t, uint32_t> ids;
    std::vector<uint32_t> vertex_id(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto [it, inserted] = ids.try_emplace(position_key(position(vertices[i])), uint32_t(ids.size()));
        vertex_id[i] = it->second;
    }
    std::vector<float> sums(ids.size() * 4, 0.0f);
    std::vector<float> weights(ids.size(), 0.0f);
    std::vector<uint8_t> touched(vertices.size(), 0);
    for (const DrawRange& range : scene.world_ranges) {
        if (range.material >= candidate_material.size() || !candidate_material[range.material]) continue;
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            const uint32_t* index = &scene.world_indices[t];
            bool ok = true;
            for (int k = 0; k < 3; ++k) {
                const GeometryVertex& v = vertices[index[k]];
                ok = ok && v.lightmap_layer == kNoLightmap && (v.reserved & kOutdoorVertex) != 0;
            }
            if (!ok) continue;
            const Vec3 p0 = position(vertices[index[0]]);
            const float area = 0.5f * length(cross(sub(position(vertices[index[1]]), p0), sub(position(vertices[index[2]]), p0))) + 1.0f;
            for (int k = 0; k < 3; ++k) {
                const uint32_t id = vertex_id[index[k]];
                const uint32_t color = vertices[index[k]].color;
                for (int c = 0; c < 4; ++c) sums[id * 4 + c] += float((color >> (8 * c)) & 0xFFu) * area;
                weights[id] += area;
                touched[index[k]] = 1;
            }
        }
    }
    for (size_t i = 0; i < vertices.size(); ++i) {
        if (!touched[i]) continue;
        const uint32_t id = vertex_id[i];
        uint32_t color = 0;
        for (int c = 0; c < 4; ++c) {
            const float value = std::clamp(sums[id * 4 + c] / weights[id], 0.0f, 255.0f);
            color |= uint32_t(std::lround(value)) << (8 * c);
        }
        vertices[i].color = color;
    }
}

}

bool natural_ground(const Material& material) {
    const std::string name = to_upper_ascii(material.texture);
    for (const char* word : {"WATERFALL_SURROUNDING", "WATERFALL_MOSS", "CAVEWALL", "INSIDECAVE_WALL", "VOLCANO_GROUND",
                             "GRASS_SPITZEN"}) {
        if (name.find(word) != std::string::npos) return true;
    }
    for (const char* word : {"CITY", "MONASTERY", "KLOSTER", "CASTLE", "WALL", "MAUER", "STAIR", "TREPPE", "BRIDGE", "HOUSE",
                             "DIELE", "FLOOR", "DUNGEON", "MISC"}) {
        if (name.find(word) != std::string::npos) return false;
    }
    for (const char* word : {"NATURE", "SURFACE", "FELS", "ROCK", "MOUNTAIN", "CLIFF", "GRASS", "EARTH"}) {
        if (name.find(word) != std::string::npos) return true;
    }
    return false;
}

bool lod_terrain(const Material& material) { return smoothing_candidate(material) && natural_ground(material); }

bool rounding_candidate(const Material& material) {
    const bool opaque = material.alpha_function == AlphaFunction::Default || material.alpha_function == AlphaFunction::None;
    return opaque && material.group != MaterialGroup::Water;
}

bool smoothing_candidate(const Material& material) {
    const bool ground = material.group == MaterialGroup::Earth || material.group == MaterialGroup::Stone;
    const bool opaque = material.alpha_function == AlphaFunction::Default || material.alpha_function == AlphaFunction::None;
    return ground && opaque;
}

Vec3 pn_edge_midpoint(const Vec3& p0, const Vec3& n0, const Vec3& p1, const Vec3& n1) {
    const float w01 = dot(sub(p1, p0), n0);
    const float w10 = dot(sub(p0, p1), n1);
    const Vec3 b1 = mul(sub(add(mul(p0, 2.0f), p1), mul(n0, w01)), 1.0f / 3.0f);
    const Vec3 b2 = mul(sub(add(mul(p1, 2.0f), p0), mul(n1, w10)), 1.0f / 3.0f);
    return mul(add(add(p0, p1), mul(add(b1, b2), 3.0f)), 1.0f / 8.0f);
}

SmoothStats smooth_world(SceneGeometry& scene, const SmoothOptions& options) {
    SmoothStats stats;
    stats.triangles_before = scene.world_indices.size() / 3;
    const std::vector<bool> candidate_material = candidate_materials(scene);
    std::vector<bool> natural_material(scene.materials.size());
    for (size_t i = 0; i < scene.materials.size(); ++i) natural_material[i] = natural_ground(scene.materials[i]);
    std::vector<uint8_t> rigid(scene.assets.size(), 0);
    for (size_t a = 0; a < scene.assets.size(); ++a) {
        size_t opaque = 0;
        size_t total = 0;
        for (uint32_t r = scene.assets[a].first_range; r < scene.assets[a].first_range + scene.assets[a].range_count; ++r) {
            const DrawRange& range = scene.asset_ranges[r];
            const Material& material = scene.materials[range.material];
            total += range.index_count;
            if (material.alpha_function == AlphaFunction::Default || material.alpha_function == AlphaFunction::None) {
                opaque += range.index_count;
            }
        }
        rigid[a] = total > 0 && opaque * 2 >= total && !flexible_object(scene.assets[a].name);
    }
    Footprints footprints;
    for (const MeshInstance& instance : scene.instances) {
        const Aabb& b = instance.bounds;
        if (b.empty() || instance.wind_mode != 0 || instance.asset >= rigid.size() || !rigid[instance.asset]) continue;
        if (std::max(b.max.x - b.min.x, b.max.z - b.min.z) < options.large_object) continue;
        footprints.add(b);
    }
    for (const DrawRange& range : scene.world_ranges) {
        if (candidate_material[range.material]) stats.candidate_triangles += range.index_count / 3;
    }
    if (options.curve && options.loop) {
        try {
            loop_limit(Geometry{scene.world_vertices, scene.world_indices, scene.world_ranges, true, &natural_material, &footprints,
                                &stats},
                       candidate_material, options, stats);
        } catch (const std::bad_alloc&) {
            stats.out_of_memory = true;
        }
    }
    for (int level = 0; level < options.levels + options.long_levels; ++level) {
        if (level == options.long_levels && options.lod && options.curve) snapshot_lod(scene, options, stats);
        SmoothOptions pass = options;
        const bool long_pass = level < options.long_levels;
        if (long_pass) {
            pass.min_edge = std::max(options.min_edge, options.long_edge);
            pass.boundary_edge = 0.0f;
        }
        size_t split = 0;
        try {
            split = refine(Geometry{scene.world_vertices, scene.world_indices, scene.world_ranges, true, &natural_material,
                                    &footprints, &stats},
                           candidate_material, pass);
        } catch (const std::bad_alloc&) {
            stats.out_of_memory = true;
            break;
        }
        stats.split_edges += split;
        if (split == 0 && !long_pass) break;
    }
    if (options.curve && options.fillet > 0.0f && !stats.out_of_memory) {
        try {
            fillet(Geometry{scene.world_vertices, scene.world_indices, scene.world_ranges, true, &natural_material, &footprints,
                            &stats},
                   candidate_material, options, stats);
        } catch (const std::bad_alloc&) {
            stats.out_of_memory = true;
        }
    }
    if (options.curve) {
        std::vector<bool> natural_candidates(candidate_material.size());
        for (size_t i = 0; i < natural_candidates.size(); ++i) natural_candidates[i] = candidate_material[i] && natural_material[i];
        average_light(scene, natural_candidates);
        if (options.lod && !scene.lod.coarse_first.empty()) fine_skirts(scene, options, stats);
        for (WorldCell& cell : scene.cells) {
            cell.bounds.extend(Vec3{cell.bounds.min.x - options.max_offset, cell.bounds.min.y - options.max_offset,
                                    cell.bounds.min.z - options.max_offset});
            cell.bounds.extend(Vec3{cell.bounds.max.x + options.max_offset, cell.bounds.max.y + options.max_offset,
                                    cell.bounds.max.z + options.max_offset});
        }
    }
    stats.triangles_after = scene.world_indices.size() / 3;
    if (!options.objects || !options.curve) return stats;
    std::vector<bool> morph(scene.assets.size(), false);
    for (const MorphAsset& m : scene.morph_assets) {
        if (m.asset < morph.size()) morph[m.asset] = true;
    }
    std::vector<bool> round_material(scene.materials.size());
    for (size_t i = 0; i < scene.materials.size(); ++i) round_material[i] = rounding_candidate(scene.materials[i]);
    SmoothOptions round = options;
    round.levels = 2;
    round.long_levels = 0;
    round.vertex_normals = true;
    round.min_edge = 25.0f;
    round.min_offset = 0.5f;
    round.max_offset = 15.0f;
    round.max_relative_offset = 0.12f;
    round.crease = 0.42f;
    round.boundary_edge = 0.0f;
    GeometryVertices asset_vertices;
    GeometryIndices asset_indices;
    std::vector<DrawRange> asset_ranges;
    asset_vertices.reserve(scene.asset_vertices.size());
    asset_indices.reserve(scene.asset_indices.size());
    for (size_t a = 0; a < scene.assets.size(); ++a) {
        MeshAsset& asset = scene.assets[a];
        const uint32_t end = a + 1 < scene.assets.size() ? scene.assets[a + 1].base_vertex
                                                         : static_cast<uint32_t>(scene.asset_vertices.size());
        GeometryVertices vertices(scene.asset_vertices.begin() + asset.base_vertex,
                                             scene.asset_vertices.begin() + std::max(end, asset.base_vertex));
        GeometryIndices indices;
        std::vector<DrawRange> ranges;
        bool candidate = false;
        for (uint32_t r = asset.first_range; r < asset.first_range + asset.range_count; ++r) {
            DrawRange range = scene.asset_ranges[r];
            candidate = candidate || candidate_material[range.material];
            const uint32_t first = static_cast<uint32_t>(indices.size());
            indices.insert(indices.end(), scene.asset_indices.begin() + range.first_index,
                           scene.asset_indices.begin() + range.first_index + range.index_count);
            range.first_index = first;
            ranges.push_back(range);
        }
        stats.object_triangles_before += indices.size() / 3;
        if (!morph[a] && (candidate || options.round)) {
            if (candidate) stats.candidate_object_triangles += indices.size() / 3;
            const size_t before = indices.size();
            const SmoothOptions& used = candidate ? options : round;
            for (int level = 0; level < used.levels && !stats.out_of_memory; ++level) {
                size_t split = 0;
                try {
                    split = refine(Geometry{vertices, indices, ranges, false}, candidate ? candidate_material : round_material, used);
                } catch (const std::bad_alloc&) {
                    stats.out_of_memory = true;
                    break;
                }
                stats.split_edges += split;
                if (split == 0) break;
            }
            if (indices.size() != before) {
                ++(candidate ? stats.smoothed_objects : stats.rounded_objects);
                asset.bounds.extend(Vec3{asset.bounds.min.x - options.max_offset, asset.bounds.min.y - options.max_offset,
                                         asset.bounds.min.z - options.max_offset});
                asset.bounds.extend(Vec3{asset.bounds.max.x + options.max_offset, asset.bounds.max.y + options.max_offset,
                                         asset.bounds.max.z + options.max_offset});
            }
        }
        asset.base_vertex = static_cast<uint32_t>(asset_vertices.size());
        asset_vertices.insert(asset_vertices.end(), vertices.begin(), vertices.end());
        asset.first_range = static_cast<uint32_t>(asset_ranges.size());
        for (DrawRange range : ranges) {
            range.first_index += static_cast<uint32_t>(asset_indices.size());
            asset_ranges.push_back(range);
        }
        asset_indices.insert(asset_indices.end(), indices.begin(), indices.end());
        stats.object_triangles_after += indices.size() / 3;
    }
    scene.asset_vertices = std::move(asset_vertices);
    scene.asset_indices = std::move(asset_indices);
    scene.asset_ranges = std::move(asset_ranges);
    return stats;
}

namespace {

struct BorderCorner {
    uint32_t material;
    uint32_t triangle;
    float u;
    float v;
};

bool same_mapping(const BorderCorner& a, const BorderCorner& b) {
    if (a.material != b.material) return false;
    const float du = a.u - b.u;
    const float dv = a.v - b.v;
    return std::fabs(du - std::round(du)) < 0.01f && std::fabs(dv - std::round(dv)) < 0.01f;
}

bool mapping_less(const BorderCorner& a, const BorderCorner& b) {
    if (a.material != b.material) return a.material < b.material;
    const float fa = a.u - std::floor(a.u);
    const float fb = b.u - std::floor(b.u);
    if (std::fabs(fa - fb) > 0.005f) return fa < fb;
    return a.v - std::floor(a.v) < b.v - std::floor(b.v);
}

}

size_t blend_ground(SceneGeometry& scene) {
    std::vector<bool> candidate_material = candidate_materials(scene);
    for (size_t i = 0; i < scene.materials.size(); ++i) {
        candidate_material[i] = candidate_material[i] && natural_ground(scene.materials[i]);
    }
    GeometryVertices& vertices = scene.world_vertices;
    const GeometryIndices& source = scene.world_indices;
    std::unordered_map<uint64_t, uint32_t> ids;
    std::vector<uint32_t> vertex_id(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
        const auto [it, inserted] = ids.try_emplace(position_key(position(vertices[i])), uint32_t(ids.size()));
        vertex_id[i] = it->second;
    }
    auto candidate = [&](const DrawRange& range, uint32_t t) {
        if (range.material >= candidate_material.size() || !candidate_material[range.material]) return false;
        for (int k = 0; k < 3; ++k) {
            const GeometryVertex& v = vertices[source[t + k]];
            if (v.lightmap_layer != kNoLightmap || (v.reserved & kOutdoorVertex) == 0) return false;
        }
        return true;
    };
    auto corner = [&](uint32_t material, uint32_t t, int k) {
        const GeometryVertex& v = vertices[source[t + k]];
        return BorderCorner{material, t, v.uv[0], v.uv[1]};
    };
    std::vector<BorderCorner> first(ids.size(), BorderCorner{UINT32_MAX, 0, 0, 0});
    std::vector<uint8_t> border(ids.size(), 0);
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            if (!candidate(range, t)) continue;
            for (int k = 0; k < 3; ++k) {
                const uint32_t id = vertex_id[source[t + k]];
                const BorderCorner c = corner(range.material, t, k);
                if (first[id].material == UINT32_MAX) first[id] = c;
                else if (!same_mapping(first[id], c)) border[id] = 1;
            }
        }
    }
    std::unordered_map<uint32_t, std::vector<BorderCorner>> corners;
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
            if (!candidate(range, t)) continue;
            for (int k = 0; k < 3; ++k) {
                const uint32_t id = vertex_id[source[t + k]];
                if (border[id]) corners[id].push_back(corner(range.material, t, k));
            }
        }
    }
    auto extrapolate = [&](uint32_t n, const Vec3& p) {
        const Vec3 q0 = position(vertices[source[n]]);
        const Vec3 e1 = sub(position(vertices[source[n + 1]]), q0);
        const Vec3 e2 = sub(position(vertices[source[n + 2]]), q0);
        const Vec3 d = sub(p, q0);
        const float d11 = dot(e1, e1);
        const float d12 = dot(e1, e2);
        const float d22 = dot(e2, e2);
        const float denom = d11 * d22 - d12 * d12;
        const GeometryVertex& w0 = vertices[source[n]];
        const GeometryVertex& w1 = vertices[source[n + 1]];
        const GeometryVertex& w2 = vertices[source[n + 2]];
        if (std::fabs(denom) < 1e-6f) return std::array<float, 2>{w0.uv[0], w0.uv[1]};
        const float b1 = (d22 * dot(d, e1) - d12 * dot(d, e2)) / denom;
        const float b2 = (d11 * dot(d, e2) - d12 * dot(d, e1)) / denom;
        return std::array<float, 2>{w0.uv[0] + b1 * (w1.uv[0] - w0.uv[0]) + b2 * (w2.uv[0] - w0.uv[0]),
                                    w0.uv[1] + b1 * (w1.uv[1] - w0.uv[1]) + b2 * (w2.uv[1] - w0.uv[1])};
    };

    auto face_normal = [&](uint32_t t) {
        const Vec3 p0 = position(vertices[source[t]]);
        return normalized(cross(sub(position(vertices[source[t + 1]]), p0), sub(position(vertices[source[t + 2]]), p0)));
    };
    constexpr float kBlendCrease = 0.7f;
    struct Blend {
        uint32_t other;
        uint32_t triangle;
        GeometryVertex corner[3];
    };
    GeometryIndices indices;
    indices.reserve(source.size());
    std::vector<DrawRange> ranges;
    std::vector<int32_t> sectors;
    std::vector<Blend> blends;
    std::unordered_map<uint64_t, std::vector<uint32_t>> shared;
    size_t blended = 0;
    for (WorldCell& cell : scene.cells) {
        const uint32_t cell_first = static_cast<uint32_t>(ranges.size());
        for (uint32_t r = cell.first_range; r < cell.first_range + cell.range_count; ++r) {
            const DrawRange range = scene.world_ranges[r];
            const int32_t sector = r < scene.world_range_sectors.size() ? scene.world_range_sectors[r] : -1;
            blends.clear();
            std::vector<uint32_t> plain;
            for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) {
                const BorderCorner* chosen[3] = {nullptr, nullptr, nullptr};
                uint32_t other = UINT32_MAX;
                const Vec3 own_face = face_normal(t);
                auto flat_neighbour = [&](const BorderCorner& c) { return std::fabs(dot(own_face, face_normal(c.triangle))) >= kBlendCrease; };
                if (candidate(range, t)) {
                    std::vector<std::pair<uint32_t, int>> tally;
                    for (int k = 0; k < 3; ++k) {
                        const auto found = corners.find(vertex_id[source[t + k]]);
                        if (found == corners.end()) continue;
                        const BorderCorner own = corner(range.material, t, k);
                        std::vector<uint32_t> seen;
                        for (const BorderCorner& c : found->second) {
                            if (same_mapping(c, own) || !flat_neighbour(c) ||
                                std::find(seen.begin(), seen.end(), c.material) != seen.end()) {
                                continue;
                            }
                            seen.push_back(c.material);
                            auto it = std::find_if(tally.begin(), tally.end(), [&](const auto& e) { return e.first == c.material; });
                            if (it == tally.end()) tally.push_back({c.material, 1});
                            else ++it->second;
                        }
                    }
                    int best = 0;
                    for (const auto& e : tally) {
                        if (e.second > best || (e.second == best && e.first < other)) {
                            best = e.second;
                            other = e.first;
                        }
                    }
                    if (other != UINT32_MAX) {
                        for (int k = 0; k < 3; ++k) {
                            const auto found = corners.find(vertex_id[source[t + k]]);
                            if (found == corners.end()) continue;
                            const BorderCorner own = corner(range.material, t, k);
                            for (const BorderCorner& c : found->second) {
                                if (c.material != other || same_mapping(c, own) || !flat_neighbour(c)) continue;
                                if (!chosen[k] || mapping_less(c, *chosen[k]) ||
                                    (same_mapping(c, *chosen[k]) && c.triangle < chosen[k]->triangle)) {
                                    chosen[k] = &c;
                                }
                            }
                        }
                    }
                }
                if (other == UINT32_MAX) {
                    plain.insert(plain.end(), source.begin() + t, source.begin() + t + 3);
                    continue;
                }
                Blend blend{other, t, {}};
                int seam = 0;
                while (!chosen[seam]) ++seam;
                const uint32_t neighbour = chosen[seam]->triangle;
                const uint16_t side = other == range.material ? 32768 : (range.material < other ? 65535 : 0);
                for (int k = 0; k < 3; ++k) {
                    GeometryVertex v = vertices[source[t + k]];
                    const std::array<float, 2> guess = extrapolate(neighbour, position(v));
                    if (chosen[k]) {
                        v.uv2[0] = chosen[k]->u + std::round(guess[0] - chosen[k]->u);
                        v.uv2[1] = chosen[k]->v + std::round(guess[1] - chosen[k]->v);
                    } else {
                        v.uv2[0] = guess[0];
                        v.uv2[1] = guess[1];
                    }
                    v.lightmap_uv[0] = chosen[k] ? 32768 : 0;
                    v.lightmap_uv[1] = side;
                    blend.corner[k] = v;
                }
                blends.push_back(blend);
            }
            if (!plain.empty() || blends.empty()) {
                DrawRange out = range;
                out.first_index = static_cast<uint32_t>(indices.size());
                indices.insert(indices.end(), plain.begin(), plain.end());
                out.index_count = static_cast<uint32_t>(plain.size());
                out.blend_material = UINT32_MAX;
                if (out.index_count > 0 || blends.empty()) {
                    ranges.push_back(out);
                    sectors.push_back(sector);
                }
            }
            std::stable_sort(blends.begin(), blends.end(), [](const Blend& x, const Blend& y) { return x.other < y.other; });
            for (size_t i = 0; i < blends.size();) {
                DrawRange out = range;
                out.blend_material = blends[i].other;
                out.first_index = static_cast<uint32_t>(indices.size());
                size_t j = i;
                for (; j < blends.size() && blends[j].other == blends[i].other; ++j) {
                    for (int k = 0; k < 3; ++k) {
                        const GeometryVertex& v = blends[j].corner[k];
                        uint64_t hash = 1469598103934665603ull;
                        const auto* bytes = reinterpret_cast<const unsigned char*>(&v);
                        for (size_t b = 0; b < sizeof(GeometryVertex); ++b) hash = (hash ^ bytes[b]) * 1099511628211ull;
                        std::vector<uint32_t>& bucket = shared[hash];
                        uint32_t found = UINT32_MAX;
                        for (uint32_t candidate_index : bucket) {
                            if (std::memcmp(&vertices[candidate_index], &v, sizeof(GeometryVertex)) == 0) {
                                found = candidate_index;
                                break;
                            }
                        }
                        if (found == UINT32_MAX) {
                            found = static_cast<uint32_t>(vertices.size());
                            vertices.push_back(v);
                            bucket.push_back(found);
                        }
                        indices.push_back(found);
                    }
                    ++blended;
                }
                out.index_count = static_cast<uint32_t>(indices.size()) - out.first_index;
                {
                    ranges.push_back(out);
                    sectors.push_back(sector);
                }
                i = j;
            }
        }
        cell.first_range = cell_first;
        cell.range_count = static_cast<uint32_t>(ranges.size()) - cell_first;
    }
    scene.world_indices = std::move(indices);
    scene.world_ranges = std::move(ranges);
    scene.world_range_sectors = std::move(sectors);
    return blended;
}

}
