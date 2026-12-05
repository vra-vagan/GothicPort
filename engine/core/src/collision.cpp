#include "gp/collision.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kLimbVobHalfSize = 300.0f;

bool invert(const std::array<float, 12>& rows, std::array<float, 12>& out) {
    const float a = rows[0], b = rows[1], c = rows[2];
    const float d = rows[4], e = rows[5], f = rows[6];
    const float g = rows[8], h = rows[9], i = rows[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::fabs(det) < 1e-8f) return false;
    const float s = 1.0f / det;
    const float m[9] = {(e * i - f * h) * s, (c * h - b * i) * s, (b * f - c * e) * s,
                        (f * g - d * i) * s, (a * i - c * g) * s, (c * d - a * f) * s,
                        (d * h - e * g) * s, (b * g - a * h) * s, (a * e - b * d) * s};
    const float tx = rows[3], ty = rows[7], tz = rows[11];
    for (int r = 0; r < 3; ++r) {
        out[r * 4 + 0] = m[r * 3 + 0];
        out[r * 4 + 1] = m[r * 3 + 1];
        out[r * 4 + 2] = m[r * 3 + 2];
        out[r * 4 + 3] = -(m[r * 3 + 0] * tx + m[r * 3 + 1] * ty + m[r * 3 + 2] * tz);
    }
    return true;
}

Vec3 apply(const std::array<float, 12>& m, const Vec3& p) {
    return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
                m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

bool segment_triangle_at(const Vec3& from, const Vec3& d, const float* a, const float* b, const float* c, float& t) {
    const Vec3 e1{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const Vec3 e2{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const Vec3 h{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
    const float det = e1.x * h.x + e1.y * h.y + e1.z * h.z;
    if (std::fabs(det) < 1e-8f) return false;
    const float inv = 1.0f / det;
    const Vec3 s{from.x - a[0], from.y - a[1], from.z - a[2]};
    const float u = (s.x * h.x + s.y * h.y + s.z * h.z) * inv;
    if (u < 0 || u > 1) return false;
    const Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
    const float v = (d.x * q.x + d.y * q.y + d.z * q.z) * inv;
    if (v < 0 || u + v > 1) return false;
    t = (e2.x * q.x + e2.y * q.y + e2.z * q.z) * inv;
    return t >= 0 && t <= 1;
}

bool segment_triangle(const Vec3& from, const Vec3& d, const float* a, const float* b, const float* c) {
    const Vec3 e1{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const Vec3 e2{c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const Vec3 h{d.y * e2.z - d.z * e2.y, d.z * e2.x - d.x * e2.z, d.x * e2.y - d.y * e2.x};
    const float det = e1.x * h.x + e1.y * h.y + e1.z * h.z;
    if (std::fabs(det) < 1e-8f) return false;
    const float inv = 1.0f / det;
    const Vec3 s{from.x - a[0], from.y - a[1], from.z - a[2]};
    const float u = (s.x * h.x + s.y * h.y + s.z * h.z) * inv;
    if (u < 0 || u > 1) return false;
    const Vec3 q{s.y * e1.z - s.z * e1.y, s.z * e1.x - s.x * e1.z, s.x * e1.y - s.y * e1.x};
    const float v = (d.x * q.x + d.y * q.y + d.z * q.z) * inv;
    if (v < 0 || u + v > 1) return false;
    const float t = (e2.x * q.x + e2.y * q.y + e2.z * q.z) * inv;
    return t >= 0 && t <= 1;
}

}

StaticCollision::StaticCollision(std::shared_ptr<const SceneGeometry> scene, float cell_size, bool every_instance)
    : scene_(std::move(scene)), cell_size_(cell_size) {
    Aabb all;
    std::vector<bool> morph(scene_->assets.size(), false);
    for (const MorphAsset& m : scene_->morph_assets) {
        if (m.asset < morph.size()) morph[m.asset] = true;
    }
    for (uint32_t i = 0; i < scene_->instances.size(); ++i) {
        const MeshInstance& instance = scene_->instances[i];
        if (instance.bounds.empty() || (instance.asset < morph.size() && morph[instance.asset])) continue;
        if (!every_instance && !instance.collides) continue;
        Entry entry;
        entry.instance = i;
        if (!invert(instance.rows, entry.inverse)) continue;
        if (instance.moving) {
            moving_.push_back(uint32_t(instances_.size()));
            instances_.push_back(entry);
            continue;
        }
        instances_.push_back(entry);
        all.extend(instance.bounds.min);
        all.extend(instance.bounds.max);
    }
    if (instances_.empty()) return;
    origin_x_ = all.min.x;
    origin_z_ = all.min.z;
    cells_x_ = int((all.max.x - origin_x_) / cell_size_) + 1;
    cells_z_ = int((all.max.z - origin_z_) / cell_size_) + 1;
    cells_.resize(size_t(cells_x_) * cells_z_);
    for (uint32_t k = 0; k < instances_.size(); ++k) {
        if (scene_->instances[instances_[k].instance].moving) continue;
        const Aabb& b = scene_->instances[instances_[k].instance].bounds;
        const int x0 = std::clamp(int((b.min.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int x1 = std::clamp(int((b.max.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int z0 = std::clamp(int((b.min.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        const int z1 = std::clamp(int((b.max.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        for (int z = z0; z <= z1; ++z) {
            for (int x = x0; x <= x1; ++x) cells_[size_t(z) * cells_x_ + x].push_back(k);
        }
    }
}

StaticCollision::Entry StaticCollision::live(uint32_t index) const {
    Entry entry = instances_[index];
    invert(scene_->instances[entry.instance].rows, entry.inverse);
    return entry;
}

void StaticCollision::ignore_vob(uint32_t vob, bool on) const {
    const auto found = std::find(ignored_.begin(), ignored_.end(), vob);
    if (on && found == ignored_.end()) ignored_.push_back(vob);
    if (!on && found != ignored_.end()) ignored_.erase(found);
}

bool StaticCollision::ignored(uint32_t instance) const {
    if (ignored_.empty() || instance >= scene_->instance_vob.size()) return false;
    return std::find(ignored_.begin(), ignored_.end(), scene_->instance_vob[instance]) != ignored_.end();
}

bool StaticCollision::hits_instance(const Entry& entry, const Vec3& from, const Vec3& to) const {
    if (ignored(entry.instance)) return false;
    const MeshInstance& instance = scene_->instances[entry.instance];
    const Aabb& b = instance.bounds;
    if (std::max(from.x, to.x) < b.min.x || std::min(from.x, to.x) > b.max.x || std::max(from.y, to.y) < b.min.y ||
        std::min(from.y, to.y) > b.max.y || std::max(from.z, to.z) < b.min.z || std::min(from.z, to.z) > b.max.z) {
        return false;
    }
    const Vec3 a = apply(entry.inverse, from);
    const Vec3 c = apply(entry.inverse, to);
    const Vec3 d{c.x - a.x, c.y - a.y, c.z - a.z};
    const MeshAsset& asset = scene_->assets[instance.asset];
    for (uint32_t r = 0; r < asset.range_count; ++r) {
        const DrawRange& range = scene_->asset_ranges[asset.first_range + r];
        if (range.material < scene_->materials.size() && scene_->materials[range.material].disable_collision) continue;
        for (uint32_t i = 0; i + 2 < range.index_count; i += 3) {
            const uint32_t* index = &scene_->asset_indices[range.first_index + i];
            const float* p0 = scene_->asset_vertices[asset.base_vertex + index[0]].position;
            const float* p1 = scene_->asset_vertices[asset.base_vertex + index[1]].position;
            const float* p2 = scene_->asset_vertices[asset.base_vertex + index[2]].position;
            if (segment_triangle(a, d, p0, p1, p2)) return true;
        }
    }
    return false;
}

bool StaticCollision::nearest_in_instance(const Entry& entry, const Vec3& from, const Vec3& to, float& best,
                                          Vec3& normal, uint32_t* hit) const {
    if (ignored(entry.instance)) return false;
    const MeshInstance& instance = scene_->instances[entry.instance];
    const Aabb& b = instance.bounds;
    if (std::max(from.x, to.x) < b.min.x || std::min(from.x, to.x) > b.max.x || std::max(from.y, to.y) < b.min.y ||
        std::min(from.y, to.y) > b.max.y || std::max(from.z, to.z) < b.min.z || std::min(from.z, to.z) > b.max.z) {
        return false;
    }
    const Vec3 a = apply(entry.inverse, from);
    const Vec3 c = apply(entry.inverse, to);
    const Vec3 d{c.x - a.x, c.y - a.y, c.z - a.z};
    const MeshAsset& asset = scene_->assets[instance.asset];
    bool found = false;
    for (uint32_t r = 0; r < asset.range_count; ++r) {
        const DrawRange& range = scene_->asset_ranges[asset.first_range + r];
        if (range.material < scene_->materials.size() && scene_->materials[range.material].disable_collision) continue;
        for (uint32_t i = 0; i + 2 < range.index_count; i += 3) {
            const uint32_t* index = &scene_->asset_indices[range.first_index + i];
            const float* p0 = scene_->asset_vertices[asset.base_vertex + index[0]].position;
            const float* p1 = scene_->asset_vertices[asset.base_vertex + index[1]].position;
            const float* p2 = scene_->asset_vertices[asset.base_vertex + index[2]].position;
            float t = 0;
            if (!segment_triangle_at(a, d, p0, p1, p2, t) || t >= best) continue;
            best = t;
            found = true;
            if (hit) *hit = entry.instance;
            const Vec3 e1{p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
            const Vec3 e2{p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
            const Vec3 n{e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x};
            const auto& m = entry.inverse;
            normal = Vec3{m[0] * n.x + m[4] * n.y + m[8] * n.z, m[1] * n.x + m[5] * n.y + m[9] * n.z,
                          m[2] * n.x + m[6] * n.y + m[10] * n.z};
        }
    }
    return found;
}

bool StaticCollision::first_hit(const Vec3& from, const Vec3& to, float& fraction, Vec3* normal,
                                uint32_t* instance) const {
    if (cells_.empty() && moving_.empty()) return false;
    const int cx = std::max(cells_x_, 1);
    const int cz = std::max(cells_z_, 1);
    const int x0 = std::clamp(int((std::min(from.x, to.x) - origin_x_) / cell_size_), 0, cx - 1);
    const int x1 = std::clamp(int((std::max(from.x, to.x) - origin_x_) / cell_size_), 0, cx - 1);
    const int z0 = std::clamp(int((std::min(from.z, to.z) - origin_z_) / cell_size_), 0, cz - 1);
    const int z1 = std::clamp(int((std::max(from.z, to.z) - origin_z_) / cell_size_), 0, cz - 1);
    float best = 2.0f;
    Vec3 best_normal{0, 1, 0};
    uint32_t best_instance = 0;
    for (int z = z0; z <= z1 && !cells_.empty(); ++z) {
        for (int x = x0; x <= x1; ++x) {
            for (uint32_t k : cells_[size_t(z) * cells_x_ + x]) {
                nearest_in_instance(instances_[k], from, to, best, best_normal, &best_instance);
            }
        }
    }
    for (uint32_t k : moving_) nearest_in_instance(live(k), from, to, best, best_normal, &best_instance);
    if (best > 1.0f) return false;
    fraction = best;
    if (instance) *instance = best_instance;
    if (normal) {
        const float length = std::sqrt(best_normal.x * best_normal.x + best_normal.y * best_normal.y + best_normal.z * best_normal.z);
        *normal = length > 0 ? Vec3{best_normal.x / length, best_normal.y / length, best_normal.z / length} : Vec3{0, 1, 0};
    }
    return true;
}

bool StaticCollision::limb_touches_instance(uint32_t index, const LimbBox& box, MaterialGroup& group) const {
    const MeshInstance& instance = scene_->instances[index];
    if (!instance.collides || !aabb_overlap(instance.bounds, box.bounds)) return false;
    const Vec3 size = instance.bounds.extent();
    if (std::max({size.x, size.y, size.z}) * 0.5f >= kLimbVobHalfSize) return false;
    const MeshAsset& asset = scene_->assets[instance.asset];
    if (visual_kind(asset.name) != VisualKind::Mesh) return false;
    const auto& m = instance.rows;
    auto world = [&](const float* p) {
        return Vec3{m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
                    m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11]};
    };
    const Material* first = nullptr;
    bool touched = false;
    for (uint32_t r = 0; r < asset.range_count && !touched; ++r) {
        const DrawRange& range = scene_->asset_ranges[asset.first_range + r];
        const Material* material = range.material < scene_->materials.size() ? &scene_->materials[range.material] : nullptr;
        if (material && material->disable_collision) continue;
        if (!first) first = material;
        for (uint32_t i = 0; i + 2 < range.index_count; i += 3) {
            const uint32_t* corner = &scene_->asset_indices[range.first_index + i];
            const Vec3 a = world(scene_->asset_vertices[asset.base_vertex + corner[0]].position);
            const Vec3 b = world(scene_->asset_vertices[asset.base_vertex + corner[1]].position);
            const Vec3 c = world(scene_->asset_vertices[asset.base_vertex + corner[2]].position);
            if (limb_box_touches(box, a, b, c)) {
                touched = true;
                break;
            }
        }
    }
    if (!touched) return false;
    group = first ? first->group : MaterialGroup::Undefined;
    return true;
}

bool StaticCollision::limb_hit(const LimbBox& box, MaterialGroup& group) const {
    if (!box.oriented || box.bounds.empty() || (cells_.empty() && moving_.empty())) return false;
    bool found = false;
    if (!cells_.empty()) {
        const int x0 = std::clamp(int((box.bounds.min.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int x1 = std::clamp(int((box.bounds.max.x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int z0 = std::clamp(int((box.bounds.min.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        const int z1 = std::clamp(int((box.bounds.max.z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        for (int z = z0; z <= z1; ++z) {
            for (int x = x0; x <= x1; ++x) {
                for (uint32_t k : cells_[size_t(z) * cells_x_ + x]) {
                    if (limb_touches_instance(instances_[k].instance, box, group)) found = true;
                }
            }
        }
    }
    for (uint32_t k : moving_) {
        if (limb_touches_instance(instances_[k].instance, box, group)) found = true;
    }
    return found;
}

bool StaticCollision::segment_hits(const Vec3& from, const Vec3& to, const Vec3* skip_around) const {
    return segment_hits_skipping(from, to, skip_around, kNoVob);
}

bool StaticCollision::segment_hits_except(const Vec3& from, const Vec3& to, uint32_t vob) const {
    return segment_hits_skipping(from, to, nullptr, vob);
}

bool StaticCollision::owned_by(uint32_t instance, uint32_t vob) const {
    return vob != kNoVob && instance < scene_->instance_vob.size() && scene_->instance_vob[instance] == vob;
}

bool StaticCollision::segment_hits_skipping(const Vec3& from, const Vec3& to, const Vec3* skip_around,
                                            uint32_t skip_vob) const {
    if (cells_.empty() && moving_.empty()) return false;
    const int cx = std::max(cells_x_, 1);
    const int cz = std::max(cells_z_, 1);
    const int x0 = std::clamp(int((std::min(from.x, to.x) - origin_x_) / cell_size_), 0, cx - 1);
    const int x1 = std::clamp(int((std::max(from.x, to.x) - origin_x_) / cell_size_), 0, cx - 1);
    const int z0 = std::clamp(int((std::min(from.z, to.z) - origin_z_) / cell_size_), 0, cz - 1);
    const int z1 = std::clamp(int((std::max(from.z, to.z) - origin_z_) / cell_size_), 0, cz - 1);
    for (int z = z0; z <= z1 && !cells_.empty(); ++z) {
        for (int x = x0; x <= x1; ++x) {
            for (uint32_t k : cells_[size_t(z) * cells_x_ + x]) {
                if (skip_around) {
                    const Aabb& b = scene_->instances[instances_[k].instance].bounds;
                    const Vec3& p = *skip_around;
                    if (p.x > b.min.x - 15.0f && p.x < b.max.x + 15.0f && p.y > b.min.y - 15.0f && p.y < b.max.y + 15.0f &&
                        p.z > b.min.z - 15.0f && p.z < b.max.z + 15.0f) {
                        continue;
                    }
                }
                if (owned_by(instances_[k].instance, skip_vob)) continue;
                if (hits_instance(instances_[k], from, to)) return true;
            }
        }
    }
    for (uint32_t k : moving_) {
        if (owned_by(instances_[k].instance, skip_vob)) continue;
        if (hits_instance(live(k), from, to)) return true;
    }
    return false;
}

}
