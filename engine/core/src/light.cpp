#include "gp/light.h"

#include "gp/scene.h"

#include <cmath>
#include <limits>

namespace gp {

namespace {

float channel(uint32_t light, int shift) { return float((light >> shift) & 255); }

constexpr float kLimbGroundDrop = 50.0f;

}

bool aabb_overlap(const Aabb& a, const Aabb& b) {
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y && a.min.z <= b.max.z &&
           a.max.z >= b.min.z;
}

bool limb_box_touches(const LimbBox& box, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 center = box.oriented ? box.center : box.bounds.center();
    Vec3 half = box.half;
    if (!box.oriented) {
        const Vec3 e = box.bounds.extent();
        half = Vec3{e.x * 0.5f, e.y * 0.5f, e.z * 0.5f};
    }
    auto local = [&](const Vec3& p) {
        const Vec3 d{p.x - center.x, p.y - center.y, p.z - center.z};
        if (!box.oriented) return d;
        return Vec3{d.x * box.axes[0].x + d.y * box.axes[0].y + d.z * box.axes[0].z,
                    d.x * box.axes[1].x + d.y * box.axes[1].y + d.z * box.axes[1].z,
                    d.x * box.axes[2].x + d.y * box.axes[2].y + d.z * box.axes[2].z};
    };
    const Vec3 v[3] = {local(a), local(b), local(c)};
    const Vec3 e[3] = {{v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z},
                       {v[2].x - v[1].x, v[2].y - v[1].y, v[2].z - v[1].z},
                       {v[0].x - v[2].x, v[0].y - v[2].y, v[0].z - v[2].z}};
    auto separated = [&](const Vec3& axis) {
        if (std::fabs(axis.x) + std::fabs(axis.y) + std::fabs(axis.z) < 1e-6f) return false;
        float low = std::numeric_limits<float>::max();
        float high = -low;
        for (const Vec3& p : v) {
            const float d = p.x * axis.x + p.y * axis.y + p.z * axis.z;
            low = std::min(low, d);
            high = std::max(high, d);
        }
        const float r = half.x * std::fabs(axis.x) + half.y * std::fabs(axis.y) + half.z * std::fabs(axis.z);
        return low > r || high < -r;
    };
    const Vec3 units[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (const Vec3& u : units) {
        if (separated(u)) return false;
    }
    const Vec3 n{e[0].y * e[1].z - e[0].z * e[1].y, e[0].z * e[1].x - e[0].x * e[1].z, e[0].x * e[1].y - e[0].y * e[1].x};
    if (separated(n)) return false;
    for (const Vec3& u : units) {
        for (const Vec3& f : e) {
            if (separated(Vec3{u.y * f.z - u.z * f.y, u.z * f.x - u.x * f.z, u.x * f.y - u.y * f.x})) return false;
        }
    }
    return true;
}

uint32_t pack_light(float r, float g, float b) {
    auto to_byte = [](float v) { return uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
    return 0xFF000000u | (to_byte(r) << 16) | (to_byte(g) << 8) | to_byte(b);
}

StaticLight::StaticLight(const Mesh& mesh, float cell_size) : mesh_(mesh), cell_size_(cell_size) { build_from_mesh(); }

void StaticLight::build_from_mesh() {
    const Mesh& mesh = mesh_;
    if (mesh.vertices.empty()) {
        return;
    }
    origin_x_ = mesh.bbox_min.x;
    origin_z_ = mesh.bbox_min.z;
    cells_x_ = int((mesh.bbox_max.x - origin_x_) / cell_size_) + 1;
    cells_z_ = int((mesh.bbox_max.z - origin_z_) / cell_size_) + 1;
    cells_.resize(size_t(cells_x_) * cells_z_);

    for (uint32_t p = 0; p < mesh.polygons.size(); ++p) {
        const MeshPolygon& polygon = mesh.polygons[p];
        if (polygon.flags.portal != 0 || polygon.flags.ghost_occluder || polygon.flags.lod_only || polygon.index_count < 3) {
            continue;
        }
        for (uint32_t i = 1; i + 1 < polygon.index_count; ++i) {
            add(Triangle{p, {polygon.first_index, polygon.first_index + i, polygon.first_index + i + 1}});
        }
    }
}

StaticLight::StaticLight(const Mesh& mesh, std::shared_ptr<const SceneGeometry> surface, float cell_size)
    : mesh_(mesh), surface_(std::move(surface)), cell_size_(cell_size) {
    if (!surface_ || surface_->world_vertices.empty()) {
        surface_.reset();
        build_from_mesh();
        return;
    }
    Aabb bounds;
    for (const GeometryVertex& v : surface_->world_vertices) bounds.extend(Vec3{v.position[0], v.position[1], v.position[2]});
    origin_x_ = bounds.min.x;
    origin_z_ = bounds.min.z;
    cells_x_ = int((bounds.max.x - origin_x_) / cell_size_) + 1;
    cells_z_ = int((bounds.max.z - origin_z_) / cell_size_) + 1;
    cells_.resize(size_t(cells_x_) * cells_z_);
    for (const DrawRange& range : surface_->world_ranges) {
        for (uint32_t i = range.first_index; i + 2 < range.first_index + range.index_count + 0u; i += 3) {
            add(Triangle{range.material,
                         {surface_->world_indices[i], surface_->world_indices[i + 1], surface_->world_indices[i + 2]}});
        }
    }
}

void StaticLight::add(const Triangle& triangle) {
    float min_x = std::numeric_limits<float>::max(), max_x = -min_x;
    float min_z = min_x, max_z = -min_x;
    for (int k = 0; k < 3; ++k) {
        const Vec3 v = corner(triangle, k);
        min_x = std::min(min_x, v.x);
        max_x = std::max(max_x, v.x);
        min_z = std::min(min_z, v.z);
        max_z = std::max(max_z, v.z);
    }
    const auto index = static_cast<uint32_t>(triangles_.size());
    triangles_.push_back(triangle);
    const int x0 = std::clamp(int((min_x - origin_x_) / cell_size_), 0, cells_x_ - 1);
    const int x1 = std::clamp(int((max_x - origin_x_) / cell_size_), 0, cells_x_ - 1);
    const int z0 = std::clamp(int((min_z - origin_z_) / cell_size_), 0, cells_z_ - 1);
    const int z1 = std::clamp(int((max_z - origin_z_) / cell_size_), 0, cells_z_ - 1);
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            cells_[size_t(z) * cells_x_ + x].push_back(index);
        }
    }
}

Vec3 StaticLight::corner(const Triangle& triangle, int k) const {
    if (surface_) {
        const float* p = surface_->world_vertices[triangle.corners[k]].position;
        return Vec3{p[0], p[1], p[2]};
    }
    return mesh_.vertices[mesh_.vertex_indices[triangle.corners[k]]];
}

bool StaticLight::water(const Triangle& triangle) const {
    if (surface_) {
        return triangle.polygon < surface_->materials.size() && surface_->materials[triangle.polygon].group == MaterialGroup::Water;
    }
    const uint16_t material = mesh_.polygons[triangle.polygon].material;
    return material < mesh_.materials.size() && mesh_.materials[material].group == MaterialGroup::Water;
}

bool StaticLight::sample(const Vec3& origin, float max_drop, uint32_t& light) const {
    float height = 0;
    return ground(origin, max_drop, height, light);
}

bool StaticLight::water_surface(const Vec3& origin, float& surface) const {
    if (cells_.empty()) {
        return false;
    }
    const int cx = int(std::floor((origin.x - origin_x_) / cell_size_));
    const int cz = int(std::floor((origin.z - origin_z_) / cell_size_));
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) {
        return false;
    }
    bool found = false;
    float best_y = 0;
    for (uint32_t index : cells_[size_t(cz) * cells_x_ + cx]) {
        const Triangle& t = triangles_[index];
        if (!water(t)) {
            continue;
        }
        const Vec3 a = corner(t, 0);
        const Vec3 b = corner(t, 1);
        const Vec3 c = corner(t, 2);
        const float det = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (std::fabs(det) < 1e-6f) {
            continue;
        }
        const float wa = ((b.z - c.z) * (origin.x - c.x) + (c.x - b.x) * (origin.z - c.z)) / det;
        const float wb = ((c.z - a.z) * (origin.x - c.x) + (a.x - c.x) * (origin.z - c.z)) / det;
        const float wc = 1.0f - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) {
            continue;
        }
        const float y = wa * a.y + wb * b.y + wc * c.y;
        if (y < origin.y - 1.0f || (found && y >= best_y)) {
            continue;
        }
        found = true;
        best_y = y;
    }
    if (found) {
        surface = best_y;
    }
    return found;
}

bool StaticLight::ground(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water_hit,
                         Vec3* normal, bool skip_water) const {
    return find_ground(origin, max_drop, height, light, water_hit, normal, skip_water, false);
}

bool StaticLight::floor(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water_hit,
                        Vec3* normal, bool skip_water) const {
    return find_ground(origin, max_drop, height, light, water_hit, normal, skip_water, true);
}

bool StaticLight::find_ground(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water_hit,
                              Vec3* normal, bool skip_water, bool skip_passable) const {
    if (cells_.empty()) {
        return false;
    }
    const int cx = int(std::floor((origin.x - origin_x_) / cell_size_));
    const int cz = int(std::floor((origin.z - origin_z_) / cell_size_));
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) {
        return false;
    }

    const Triangle* best = nullptr;
    float best_y = -std::numeric_limits<float>::max();
    float best_weights[3] = {};
    for (uint32_t index : cells_[size_t(cz) * cells_x_ + cx]) {
        const Triangle& t = triangles_[index];
        if (skip_water && water(t)) {
            continue;
        }
        if (skip_passable && passable(t)) {
            continue;
        }
        const Vec3 a = corner(t, 0);
        const Vec3 b = corner(t, 1);
        const Vec3 c = corner(t, 2);
        const float det = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (std::fabs(det) < 1e-6f) {
            continue;
        }
        const float wa = ((b.z - c.z) * (origin.x - c.x) + (c.x - b.x) * (origin.z - c.z)) / det;
        const float wb = ((c.z - a.z) * (origin.x - c.x) + (a.x - c.x) * (origin.z - c.z)) / det;
        const float wc = 1.0f - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) {
            continue;
        }
        const float y = wa * a.y + wb * b.y + wc * c.y;
        if (y > origin.y + 1.0f || y < origin.y - max_drop || y <= best_y) {
            continue;
        }
        best = &t;
        best_y = y;
        best_weights[0] = wa;
        best_weights[1] = wb;
        best_weights[2] = wc;
    }
    if (!best) {
        return false;
    }
    height = best_y;
    if (normal) {
        const Vec3 a = corner(*best, 0);
        const Vec3 b = corner(*best, 1);
        const Vec3 c = corner(*best, 2);
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
        const Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
        Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
        const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        const float sign = n.y < 0 ? -1.0f : 1.0f;
        *normal = length > 0 ? Vec3{n.x * sign / length, n.y * sign / length, n.z * sign / length} : Vec3{0, 1, 0};
    }
    if (water_hit) {
        *water_hit = water(*best);
    }

    float rgb[3] = {};
    const float scale = kLightmapScale / kVertexLightScale;
    if (surface_) {
        const GeometryVertex* v[3] = {&surface_->world_vertices[best->corners[0]], &surface_->world_vertices[best->corners[1]],
                                      &surface_->world_vertices[best->corners[2]]};
        float u = 0;
        float w = 0;
        for (int k = 0; k < 3; ++k) {
            rgb[0] += channel(v[k]->color, 16) * best_weights[k];
            rgb[1] += channel(v[k]->color, 8) * best_weights[k];
            rgb[2] += channel(v[k]->color, 0) * best_weights[k];
            u += float(v[k]->lightmap_uv[0]) / 65535.0f * best_weights[k];
            w += float(v[k]->lightmap_uv[1]) / 65535.0f * best_weights[k];
        }
        const uint16_t layer = v[0]->lightmap_layer;
        if (layer != kNoLightmap && layer < mesh_.lightmap_images.size()) {
            const Image& image = mesh_.lightmap_images[layer];
            const int x = std::clamp(int(u * image.width), 0, int(image.width) - 1);
            const int y = std::clamp(int(w * image.height), 0, int(image.height) - 1);
            const uint8_t* texel = &image.rgba[(size_t(y) * image.width + x) * 4];
            for (int k = 0; k < 3; ++k) {
                rgb[k] += texel[k] * scale;
            }
        }
        light = pack_light(rgb[0], rgb[1], rgb[2]);
        if ((v[0]->reserved & kOutdoorVertex) == 0) light &= kIndoorLightMask;
        return true;
    }
    for (int k = 0; k < 3; ++k) {
        const uint32_t feature = mesh_.feature_indices[best->corners[k]];
        const uint32_t value = mesh_.features[feature].light;
        rgb[0] += channel(value, 16) * best_weights[k];
        rgb[1] += channel(value, 8) * best_weights[k];
        rgb[2] += channel(value, 0) * best_weights[k];
    }

    const MeshPolygon& polygon = mesh_.polygons[best->polygon];
    if (polygon.lightmap >= 0) {
        const Lightmap& lightmap = mesh_.lightmaps[polygon.lightmap];
        const Image& image = mesh_.lightmap_images[lightmap.texture];
        const Vec2 uv = lightmap.uv(Vec3{origin.x, best_y, origin.z});
        const int x = std::clamp(int(uv.x * image.width), 0, int(image.width) - 1);
        const int y = std::clamp(int(uv.y * image.height), 0, int(image.height) - 1);
        const uint8_t* texel = &image.rgba[(size_t(y) * image.width + x) * 4];
        for (int k = 0; k < 3; ++k) {
            rgb[k] += texel[k] * scale;
        }
    }
    light = pack_light(rgb[0], rgb[1], rgb[2]);
    if (mesh_.polygons[best->polygon].flags.sector) light &= kIndoorLightMask;
    return true;
}

namespace {

bool segment_triangle(const Vec3& from, const Vec3& d, const Vec3& a, const Vec3& b, const Vec3& c, float& t_hit) {
    const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
    const Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
    const Vec3 h{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
    const float det = e1.x * h.x + e1.y * h.y + e1.z * h.z;
    if (std::fabs(det) < 1e-6f) return false;
    const float inv = 1.0f / det;
    const Vec3 s{from.x - a.x, from.y - a.y, from.z - a.z};
    const float u = (s.x * h.x + s.y * h.y + s.z * h.z) * inv;
    if (u < 0 || u > 1) return false;
    const Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
    const float v = (d.x * q.x + d.y * q.y + d.z * q.z) * inv;
    if (v < 0 || u + v > 1) return false;
    t_hit = (e2.x * q.x + e2.y * q.y + e2.z * q.z) * inv;
    return t_hit >= 0 && t_hit <= 1;
}

}

template <typename Cell, typename Column>
void StaticLight::walk(const Vec3& from, const Vec3& to, Cell&& cell, Column&& column) const {
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float margin = cell_size_ * 1e-3f;
    const float inf = std::numeric_limits<float>::infinity();
    auto column_of = [&](float x) { return std::clamp(int((x - origin_x_) / cell_size_), 0, cells_x_ - 1); };
    auto row_of = [&](float z) { return std::clamp(int((z - origin_z_) / cell_size_), 0, cells_z_ - 1); };
    const int x0 = column_of(std::min(from.x, to.x));
    const int x1 = column_of(std::max(from.x, to.x));
    const bool ahead = dx >= 0;
    for (int i = 0; i <= x1 - x0; ++i) {
        const int cx = ahead ? x0 + i : x1 - i;
        float ta = 0;
        float tb = 1;
        float exit = 1;
        if (x1 > x0) {
            const float lo = cx == 0 ? -inf : origin_x_ + float(cx) * cell_size_;
            const float hi = cx == cells_x_ - 1 ? inf : origin_x_ + float(cx + 1) * cell_size_;
            float t_lo = (lo - margin - from.x) / dx;
            float t_hi = (hi + margin - from.x) / dx;
            if (t_lo > t_hi) std::swap(t_lo, t_hi);
            ta = std::max(0.0f, t_lo);
            tb = std::min(1.0f, t_hi);
            exit = ((ahead ? hi : lo) - from.x) / dx;
            if (ta > tb) continue;
        }
        const float za = from.z + dz * ta;
        const float zb = from.z + dz * tb;
        const int z0 = row_of(std::min(za, zb) - margin);
        const int z1 = row_of(std::max(za, zb) + margin);
        for (int j = 0; j <= z1 - z0; ++j) {
            const int cz = dz >= 0 ? z0 + j : z1 - j;
            if (cell(cells_[size_t(cz) * cells_x_ + cx])) return;
        }
        if (column(exit)) return;
    }
}

bool StaticLight::passable(const Triangle& triangle) const {
    if (surface_) {
        return triangle.polygon < surface_->materials.size() && surface_->materials[triangle.polygon].disable_collision;
    }
    const uint16_t material = mesh_.polygons[triangle.polygon].material;
    return material < mesh_.materials.size() && mesh_.materials[material].disable_collision;
}

bool StaticLight::any_hit(const Vec3& from, const Vec3& to, bool skip_water, bool skip_passable) const {
    if (cells_.empty()) return false;
    const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    bool found = false;
    walk(
        from, to,
        [&](const std::vector<uint32_t>& triangles) {
            for (uint32_t index : triangles) {
                const Triangle& t = triangles_[index];
                if (skip_water && water(t)) continue;
                if (skip_passable && passable(t)) continue;
                float t_hit = 0;
                if (segment_triangle(from, d, corner(t, 0), corner(t, 1), corner(t, 2), t_hit)) {
                    found = true;
                    return true;
                }
            }
            return false;
        },
        [](float) { return false; });
    return found;
}

bool StaticLight::segment_hits(const Vec3& from, const Vec3& to) const { return any_hit(from, to, true, true); }

bool StaticLight::occluded(const Vec3& from, const Vec3& to) const { return any_hit(from, to, false, false); }

bool StaticLight::trace(const Vec3& from, const Vec3& to, Vec3& hit, Vec3& normal, bool skip_water,
                        bool* water_hit, MaterialGroup* group, bool* back_face) const {
    if (cells_.empty()) {
        return false;
    }
    const Vec3 d{to.x - from.x, to.y - from.y, to.z - from.z};
    float best = 2.0f;
    Vec3 best_normal;
    bool best_water = false;
    const Triangle* best_triangle = nullptr;
    walk(
        from, to,
        [&](const std::vector<uint32_t>& triangles) {
            for (uint32_t index : triangles) {
                const Triangle& t = triangles_[index];
                if (passable(t) || (skip_water && water(t))) continue;
                const Vec3 a = corner(t, 0);
                const Vec3 b = corner(t, 1);
                const Vec3 c = corner(t, 2);
                float t_hit = 0;
                if (!segment_triangle(from, d, a, b, c, t_hit) || t_hit >= best) continue;
                const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
                const Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
                best = t_hit;
                best_normal = Vec3{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
                best_water = water(t);
                best_triangle = &t;
            }
            return false;
        },
        [&](float exit) { return best <= 1.0f && best < exit - 1e-4f; });
    if (best > 1.0f) {
        return false;
    }
    if (water_hit) *water_hit = best_water;
    if (group) *group = best_triangle ? group_of(*best_triangle) : MaterialGroup::Undefined;
    hit = Vec3{from.x + d.x * best, from.y + d.y * best, from.z + d.z * best};
    const float length = std::sqrt(best_normal.x * best_normal.x + best_normal.y * best_normal.y +
                                   best_normal.z * best_normal.z);
    const float sign = best_normal.x * d.x + best_normal.y * d.y + best_normal.z * d.z > 0 ? -1.0f : 1.0f;
    if (back_face) *back_face = sign > 0;
    normal = length > 0 ? Vec3{best_normal.x * sign / length, best_normal.y * sign / length, best_normal.z * sign / length}
                        : Vec3{0, 1, 0};
    return true;
}


MaterialGroup StaticLight::group_of(const Triangle& triangle) const {
    if (surface_) {
        return triangle.polygon < surface_->materials.size() ? surface_->materials[triangle.polygon].group
                                                            : MaterialGroup::Undefined;
    }
    const uint16_t material = mesh_.polygons[triangle.polygon].material;
    return material < mesh_.materials.size() ? mesh_.materials[material].group : MaterialGroup::Undefined;
}

bool StaticLight::limb_hit(const LimbBox& box, const Vec3* feet, MaterialGroup& group) const {
    if (cells_.empty() || box.bounds.empty()) return false;
    const Triangle* ground = feet ? ground_triangle(*feet, kLimbGroundDrop) : nullptr;
    const int x0 = std::clamp(int((box.bounds.min.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
    const int x1 = std::clamp(int((box.bounds.max.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
    const int z0 = std::clamp(int((box.bounds.min.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
    const int z1 = std::clamp(int((box.bounds.max.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
    for (int z = z0; z <= z1; ++z) {
        for (int x = x0; x <= x1; ++x) {
            for (uint32_t index : cells_[size_t(z) * cells_x_ + x]) {
                const Triangle& t = triangles_[index];
                if (&t == ground || passable(t)) continue;
                const Vec3 a = corner(t, 0);
                const Vec3 b = corner(t, 1);
                const Vec3 c = corner(t, 2);
                Aabb bounds;
                bounds.extend(a);
                bounds.extend(b);
                bounds.extend(c);
                if (!aabb_overlap(bounds, box.bounds) || !limb_box_touches(box, a, b, c)) continue;
                group = group_of(t);
                return true;
            }
        }
    }
    return false;
}

MaterialGroup StaticLight::material_at(const Vec3& origin, float max_drop) const {
    const Triangle* best = ground_triangle(origin, max_drop);
    return best ? group_of(*best) : MaterialGroup::Undefined;
}

const std::string* StaticLight::ground_material(const Vec3& origin, float max_drop) const {
    const Triangle* best = ground_triangle(origin, max_drop);
    if (!best) return nullptr;
    if (surface_) return best->polygon < surface_->materials.size() ? &surface_->materials[best->polygon].name : nullptr;
    const uint16_t material = mesh_.polygons[best->polygon].material;
    return material < mesh_.materials.size() ? &mesh_.materials[material].name : nullptr;
}

const StaticLight::Triangle* StaticLight::ground_triangle(const Vec3& origin, float max_drop) const {
    if (cells_.empty()) return nullptr;
    const int cx = int(std::floor((origin.x - origin_x_) / cell_size_));
    const int cz = int(std::floor((origin.z - origin_z_) / cell_size_));
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return nullptr;
    const Triangle* best = nullptr;
    float best_y = -std::numeric_limits<float>::max();
    for (uint32_t index : cells_[size_t(cz) * cells_x_ + cx]) {
        const Triangle& t = triangles_[index];
        const Vec3 a = corner(t, 0);
        const Vec3 b = corner(t, 1);
        const Vec3 c = corner(t, 2);
        const float det = (b.z - c.z) * (a.x - c.x) + (c.x - b.x) * (a.z - c.z);
        if (std::fabs(det) < 1e-6f) continue;
        const float wa = ((b.z - c.z) * (origin.x - c.x) + (c.x - b.x) * (origin.z - c.z)) / det;
        const float wb = ((c.z - a.z) * (origin.x - c.x) + (a.x - c.x) * (origin.z - c.z)) / det;
        const float wc = 1.0f - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) continue;
        const float y = wa * a.y + wb * b.y + wc * c.y;
        if (y > origin.y + 1.0f || y < origin.y - max_drop || y <= best_y) continue;
        best = &t;
        best_y = y;
    }
    return best;
}

}
