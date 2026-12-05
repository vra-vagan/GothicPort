#include "gp/rooms.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <string>

namespace gp {

namespace {

Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 mul(const Vec3& a, float s) { return Vec3{a.x * s, a.y * s, a.z * s}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 position(const GeometryVertex& v) { return Vec3{v.position[0], v.position[1], v.position[2]}; }

uint64_t position_key(const Vec3& p) {
    auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 2.0f)) & 0x1FFFFF); };
    return q(p.x) | (q(p.y) << 21) | (q(p.z) << 42);
}

bool lightmapped(const SceneGeometry& scene, uint32_t t) {
    for (int k = 0; k < 3; ++k) {
        if (scene.world_vertices[scene.world_indices[t + k]].lightmap_layer == kNoLightmap) return false;
    }
    return true;
}

Vec3 closest_on_triangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = sub(b, a);
    const Vec3 ac = sub(c, a);
    const Vec3 ap = sub(p, a);
    const float d1 = dot(ab, ap);
    const float d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return a;
    const Vec3 bp = sub(p, b);
    const float d3 = dot(ab, bp);
    const float d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return b;
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return add(a, mul(ab, d1 / (d1 - d3)));
    const Vec3 cp = sub(p, c);
    const float d5 = dot(ab, cp);
    const float d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return c;
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return add(a, mul(ac, d2 / (d2 - d6)));
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) return add(b, mul(sub(c, b), (d4 - d3) / ((d4 - d3) + (d5 - d6))));
    const float denom = 1.0f / (va + vb + vc);
    return add(a, add(mul(ab, vb * denom), mul(ac, vc * denom)));
}

}

uint32_t vertex_room(const GeometryVertex& vertex) { return vertex.reserved >> kRoomShift; }

uint32_t assign_rooms(SceneGeometry& scene) {
    GeometryVertices& vertices = scene.world_vertices;
    std::unordered_map<uint64_t, uint32_t> ids;
    std::vector<uint32_t> vertex_id(vertices.size(), UINT32_MAX);
    const size_t count = scene.world_indices.size();
    for (uint32_t t = 0; t + 2 < count; t += 3) {
        if (!lightmapped(scene, t)) continue;
        for (int k = 0; k < 3; ++k) {
            const uint32_t index = scene.world_indices[t + k];
            if (vertex_id[index] != UINT32_MAX) continue;
            const auto [it, inserted] = ids.try_emplace(position_key(position(vertices[index])), uint32_t(ids.size()));
            vertex_id[index] = it->second;
        }
    }
    std::vector<uint32_t> parent(ids.size());
    std::iota(parent.begin(), parent.end(), 0u);
    auto find = [&](uint32_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    for (uint32_t t = 0; t + 2 < count; t += 3) {
        if (!lightmapped(scene, t)) continue;
        const uint32_t a = find(vertex_id[scene.world_indices[t]]);
        for (int k = 1; k < 3; ++k) {
            const uint32_t b = find(vertex_id[scene.world_indices[t + k]]);
            if (a != b) parent[b] = a;
        }
    }
    std::unordered_map<uint32_t, uint32_t> rooms;
    for (size_t i = 0; i < vertices.size(); ++i) {
        if (vertex_id[i] == UINT32_MAX) continue;
        const auto [it, inserted] = rooms.try_emplace(find(vertex_id[i]), uint32_t(rooms.size() + 1));
        const uint32_t room = std::min(it->second, kMaxRooms);
        vertices[i].reserved = static_cast<uint16_t>((vertices[i].reserved & ((1u << kRoomShift) - 1)) | (room << kRoomShift));
    }
    return static_cast<uint32_t>(rooms.size());
}

RoomIndex::RoomIndex(const SceneGeometry& scene, float cell_size) : scene_(&scene), cell_size_(cell_size) {
    const size_t count = scene.world_indices.size();
    triangle_material_.assign(count / 3, UINT32_MAX);
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t t = range.first_index; t + 2 < range.first_index + range.index_count + 0u; t += 3) triangle_material_[t / 3] = range.material;
    }
    for (uint32_t t = 0; t + 2 < count; t += 3) {
        if (!lightmapped(scene, t)) continue;
        float min_x = std::numeric_limits<float>::max(), max_x = -min_x, min_z = min_x, max_z = -min_x;
        for (int k = 0; k < 3; ++k) {
            const GeometryVertex& v = scene.world_vertices[scene.world_indices[t + k]];
            min_x = std::min(min_x, v.position[0]);
            max_x = std::max(max_x, v.position[0]);
            min_z = std::min(min_z, v.position[2]);
            max_z = std::max(max_z, v.position[2]);
        }
        for (int x = int(std::floor(min_x / cell_size)); x <= int(std::floor(max_x / cell_size)); ++x) {
            for (int z = int(std::floor(min_z / cell_size)); z <= int(std::floor(max_z / cell_size)); ++z) cells_[key(x, z)].push_back(t);
        }
    }
}

uint32_t RoomIndex::dominant_room(const Vec3& point, float radius, size_t& count) const {
    const SceneGeometry& scene = *scene_;
    std::unordered_map<uint32_t, size_t> tally;
    count = 0;
    const int x0 = int(std::floor((point.x - radius) / cell_size_));
    const int x1 = int(std::floor((point.x + radius) / cell_size_));
    const int z0 = int(std::floor((point.z - radius) / cell_size_));
    const int z1 = int(std::floor((point.z + radius) / cell_size_));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto found = cells_.find(key(x, z));
            if (found == cells_.end()) continue;
            for (uint32_t t : found->second) {
                Vec3 centroid{0, 0, 0};
                for (int k = 0; k < 3; ++k) centroid = add(centroid, position(scene.world_vertices[scene.world_indices[t + k]]));
                const Vec3 d = sub(mul(centroid, 1.0f / 3.0f), point);
                if (dot(d, d) > radius * radius) continue;
                ++tally[vertex_room(scene.world_vertices[scene.world_indices[t]])];
                ++count;
            }
        }
    }
    uint32_t best = 0;
    size_t most = 0;
    for (const auto& [room, n] : tally) {
        if (n > most || (n == most && room < best)) {
            most = n;
            best = room;
        }
    }
    return best;
}

Vec3 RoomIndex::baked_light(const Mesh& mesh, const Opening& opening, float radius,
                             const std::function<Vec3(const Vec3& point, const Vec3& baked)>& shade) const {
    const SceneGeometry& scene = *scene_;
    Vec3 sum{0, 0, 0};
    float count = 0;
    const Vec3& p = opening.center;
    const int x0 = int(std::floor((p.x - radius) / cell_size_));
    const int x1 = int(std::floor((p.x + radius) / cell_size_));
    const int z0 = int(std::floor((p.z - radius) / cell_size_));
    const int z1 = int(std::floor((p.z + radius) / cell_size_));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto found = cells_.find(key(x, z));
            if (found == cells_.end()) continue;
            for (uint32_t t : found->second) {
                const GeometryVertex& a = scene.world_vertices[scene.world_indices[t]];
                const GeometryVertex& b = scene.world_vertices[scene.world_indices[t + 1]];
                const GeometryVertex& c = scene.world_vertices[scene.world_indices[t + 2]];
                const Vec3 centroid = mul(add(add(position(a), position(b)), position(c)), 1.0f / 3.0f);
                const Vec3 d = sub(centroid, p);
                if (dot(d, d) > radius * radius || dot(d, opening.outward) > 0) continue;
                if (a.lightmap_layer >= mesh.lightmap_images.size()) continue;
                const Image& image = mesh.lightmap_images[a.lightmap_layer];
                if (image.width == 0 || image.height == 0) continue;
                const float lu = (float(a.lightmap_uv[0]) + b.lightmap_uv[0] + c.lightmap_uv[0]) / (3.0f * 65535.0f);
                const float lv = (float(a.lightmap_uv[1]) + b.lightmap_uv[1] + c.lightmap_uv[1]) / (3.0f * 65535.0f);
                const uint32_t u = std::min(image.width - 1, uint32_t(lu * image.width));
                const uint32_t w = std::min(image.height - 1, uint32_t(lv * image.height));
                const uint8_t* texel = &image.rgba[(size_t(w) * image.width + u) * 4];
                Vec3 color{texel[0] / 255.0f, texel[1] / 255.0f, texel[2] / 255.0f};
                if (shade) {
                    color = shade(centroid, color);
                    for (const GeometryVertex* v : {&a, &b, &c}) {
                        for (int k = 0; k < 3; ++k) {
                            const float channel = float((v->color >> (8 * k)) & 0xFFu) / (3.0f * 255.0f);
                            (k == 0 ? color.x : k == 1 ? color.y : color.z) += channel;
                        }
                    }
                }
                sum = add(sum, color);
                count += 1;
            }
        }
    }
    return count > 0 ? mul(sum, 1.0f / count) : Vec3{0, 0, 0};
}

bool RoomIndex::sector_side(const std::string& sector, const Vec3& center, const Vec3& normal, float radius, float& side,
                            uint32_t& room) const {
    const SceneGeometry& scene = *scene_;
    const std::string prefix = "S:" + sector + "_";
    std::unordered_map<uint32_t, size_t> tally;
    float sum = 0;
    size_t count = 0;
    const int x0 = int(std::floor((center.x - radius) / cell_size_));
    const int x1 = int(std::floor((center.x + radius) / cell_size_));
    const int z0 = int(std::floor((center.z - radius) / cell_size_));
    const int z1 = int(std::floor((center.z + radius) / cell_size_));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto found = cells_.find(key(x, z));
            if (found == cells_.end()) continue;
            for (uint32_t t : found->second) {
                const uint32_t material = triangle_material_[t / 3];
                if (material >= scene.materials.size() || !scene.materials[material].name.starts_with(prefix)) continue;
                Vec3 centroid{0, 0, 0};
                for (int k = 0; k < 3; ++k) centroid = add(centroid, position(scene.world_vertices[scene.world_indices[t + k]]));
                const Vec3 d = sub(mul(centroid, 1.0f / 3.0f), center);
                if (dot(d, d) > radius * radius) continue;
                sum += dot(d, normal);
                ++count;
                ++tally[vertex_room(scene.world_vertices[scene.world_indices[t]])];
            }
        }
    }
    if (count == 0 || std::fabs(sum) < 1.0f) return false;
    side = sum;
    size_t most = 0;
    for (const auto& [id, n] : tally) {
        if (n > most) {
            most = n;
            room = id;
        }
    }
    return room != 0;
}

bool outdoor_portal(const std::string& name) {
    if (name.size() < 4 || name[0] != 'P' || name[1] != ':') return false;
    return name[2] == '_' || name.back() == '_';
}

std::vector<Opening> find_openings(const Mesh& mesh, const RoomIndex& rooms) {
    std::vector<uint32_t> portals;
    for (uint32_t i = 0; i < mesh.polygons.size(); ++i) {
        const MeshPolygon& p = mesh.polygons[i];
        if (p.flags.portal == 0 || p.index_count < 3 || p.material >= mesh.materials.size()) continue;
        if (outdoor_portal(mesh.materials[p.material].name)) portals.push_back(i);
    }
    std::vector<uint32_t> parent(mesh.vertices.size());
    std::iota(parent.begin(), parent.end(), 0u);
    auto find = [&](uint32_t x) {
        while (parent[x] != x) {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    for (uint32_t i : portals) {
        const MeshPolygon& p = mesh.polygons[i];
        const uint32_t a = find(mesh.vertex_indices[p.first_index]);
        for (uint32_t k = 1; k < p.index_count; ++k) {
            const uint32_t b = find(mesh.vertex_indices[p.first_index + k]);
            if (a != b) parent[b] = a;
        }
    }
    struct Group {
        Vec3 weighted{0, 0, 0};
        Vec3 normal{0, 0, 0};
        float area = 0;
        std::vector<uint32_t> polygons;
    };
    std::unordered_map<uint32_t, Group> groups;
    for (uint32_t i : portals) {
        const MeshPolygon& p = mesh.polygons[i];
        const Vec3& a = mesh.vertices[mesh.vertex_indices[p.first_index]];
        Group& g = groups[find(mesh.vertex_indices[p.first_index])];
        g.polygons.push_back(i);
        for (uint32_t k = 1; k + 1 < p.index_count; ++k) {
            const Vec3& b = mesh.vertices[mesh.vertex_indices[p.first_index + k]];
            const Vec3& c = mesh.vertices[mesh.vertex_indices[p.first_index + k + 1]];
            const Vec3 n = cross(sub(b, a), sub(c, a));
            const float area = 0.5f * std::sqrt(dot(n, n));
            if (area <= 0) continue;
            if (g.area > 0 && dot(n, g.normal) < 0) g.normal = sub(g.normal, n);
            else g.normal = add(g.normal, n);
            g.weighted = add(g.weighted, mul(add(add(a, b), c), area / 3.0f));
            g.area += area;
        }
    }
    std::vector<Opening> openings;
    for (const auto& [root, g] : groups) {
        if (g.area < 2500.0f) continue;
        const float length = std::sqrt(dot(g.normal, g.normal));
        if (length <= 0) continue;
        const Vec3 n = mul(g.normal, 1.0f / length);
        const Vec3 center = mul(g.weighted, 1.0f / g.area);
        Opening opening;
        opening.center = center;
        const std::string& name = mesh.materials[mesh.polygons[g.polygons.front()].material].name;
        const std::string sector = name[2] == '_' ? name.substr(3) : name.substr(2, name.size() - 3);
        float inside = 0;
        uint32_t sector_room = 0;
        if (!sector.empty() && rooms.sector_side(sector, center, n, 400.0f, inside, sector_room)) {
            opening.outward = inside > 0 ? mul(n, -1.0f) : n;
            opening.room = sector_room;
        } else {
            size_t front = 0;
            size_t back = 0;
            const uint32_t front_room = rooms.dominant_room(add(center, mul(n, 250.0f)), 300.0f, front);
            const uint32_t back_room = rooms.dominant_room(sub(center, mul(n, 250.0f)), 300.0f, back);
            if (front == back) continue;
            opening.outward = front > back ? mul(n, -1.0f) : n;
            opening.room = front > back ? front_room : back_room;
        }
        opening.size = std::sqrt(g.area);
        Vec3 up = sub(Vec3{0, 1, 0}, mul(n, n.y));
        if (dot(up, up) < 0.01f) up = sub(Vec3{0, 0, 1}, mul(n, n.z));
        up = mul(up, 1.0f / std::sqrt(dot(up, up)));
        const Vec3 side = cross(up, n);
        float s0 = 1e30f, s1 = -1e30f, u0 = 1e30f, u1 = -1e30f;
        for (uint32_t index : g.polygons) {
            const MeshPolygon& p = mesh.polygons[index];
            for (uint32_t k = 0; k < p.index_count; ++k) {
                const Vec3 d = sub(mesh.vertices[mesh.vertex_indices[p.first_index + k]], center);
                s0 = std::min(s0, dot(d, side));
                s1 = std::max(s1, dot(d, side));
                u0 = std::min(u0, dot(d, up));
                u1 = std::max(u1, dot(d, up));
            }
        }
        opening.rect_center = add(center, add(mul(side, 0.5f * (s0 + s1)), mul(up, 0.5f * (u0 + u1))));
        opening.half_side = mul(side, 0.5f * (s1 - s0));
        opening.half_up = mul(up, 0.5f * (u1 - u0));
        if (opening.room != 0) openings.push_back(opening);
    }
    return openings;
}

uint64_t RoomIndex::key(int x, int z) const { return (uint64_t(uint32_t(x)) << 32) | uint32_t(z); }

uint32_t RoomIndex::room_at(const Vec3& point, float max_distance, Vec3* surface) const {
    const SceneGeometry& scene = *scene_;
    float best = max_distance * max_distance;
    uint32_t room = 0;
    const int x0 = int(std::floor((point.x - max_distance) / cell_size_));
    const int x1 = int(std::floor((point.x + max_distance) / cell_size_));
    const int z0 = int(std::floor((point.z - max_distance) / cell_size_));
    const int z1 = int(std::floor((point.z + max_distance) / cell_size_));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto found = cells_.find(key(x, z));
            if (found == cells_.end()) continue;
            for (uint32_t t : found->second) {
                const GeometryVertex& va = scene.world_vertices[scene.world_indices[t]];
                const Vec3 a = position(va);
                const Vec3 b = position(scene.world_vertices[scene.world_indices[t + 1]]);
                const Vec3 c = position(scene.world_vertices[scene.world_indices[t + 2]]);
                const Vec3 q = closest_on_triangle(point, a, b, c);
                const Vec3 d = sub(point, q);
                const float distance = dot(d, d);
                if (distance >= best) continue;
                Vec3 normal = cross(sub(b, a), sub(c, a));
                if (dot(normal, unpack_normal(va.normal)) < 0) normal = mul(normal, -1.0f);
                if (dot(normal, d) < 0) continue;
                best = distance;
                room = vertex_room(va);
                if (surface) *surface = q;
            }
        }
    }
    return room;
}

}
