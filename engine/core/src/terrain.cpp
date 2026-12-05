#include "gp/terrain.h"

#include "gp/smooth.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace gp {

SceneGround::SceneGround(const SceneGeometry& scene, float cell_size) : scene_(scene), cell_size_(cell_size) {
    natural_.resize(scene.materials.size());
    for (size_t i = 0; i < scene.materials.size(); ++i) natural_[i] = natural_ground(scene.materials[i]);
    const size_t triangles = scene.world_indices.size() / 3;
    triangle_material_.assign(triangles, UINT32_MAX);
    for (const DrawRange& range : scene.world_ranges) {
        for (uint32_t i = range.first_index; i + 2 < range.first_index + range.index_count + 0u; i += 3) {
            triangle_material_[i / 3] = range.material;
        }
    }
    if (scene.world_vertices.empty()) return;
    Aabb bounds;
    for (const GeometryVertex& v : scene.world_vertices) bounds.extend(Vec3{v.position[0], v.position[1], v.position[2]});
    origin_x_ = bounds.min.x;
    origin_z_ = bounds.min.z;
    cells_x_ = int((bounds.max.x - origin_x_) / cell_size_) + 1;
    cells_z_ = int((bounds.max.z - origin_z_) / cell_size_) + 1;
    cells_.resize(size_t(cells_x_) * cells_z_);
    for (uint32_t t = 0; t < triangles; ++t) {
        if (triangle_material_[t] == UINT32_MAX) continue;
        float min_x = std::numeric_limits<float>::max(), max_x = -min_x;
        float min_z = min_x, max_z = -min_x;
        for (int k = 0; k < 3; ++k) {
            const float* p = scene.world_vertices[scene.world_indices[t * 3 + k]].position;
            min_x = std::min(min_x, p[0]);
            max_x = std::max(max_x, p[0]);
            min_z = std::min(min_z, p[2]);
            max_z = std::max(max_z, p[2]);
        }
        const int x0 = std::clamp(int((min_x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int x1 = std::clamp(int((max_x - origin_x_) / cell_size_), 0, cells_x_ - 1);
        const int z0 = std::clamp(int((min_z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        const int z1 = std::clamp(int((max_z - origin_z_) / cell_size_), 0, cells_z_ - 1);
        for (int z = z0; z <= z1; ++z) {
            for (int x = x0; x <= x1; ++x) cells_[size_t(z) * cells_x_ + x].push_back(t);
        }
    }
}

bool SceneGround::ground(const Vec3& origin, float max_drop, GroundHit& hit, bool natural_only) const {
    return search(origin, origin.y - max_drop, origin.y + 1.0f, false, hit, natural_only);
}

bool SceneGround::nearest(const Vec3& point, float window, GroundHit& hit, bool natural_only) const {
    return search(point, point.y - window, point.y + window, true, hit, natural_only);
}

bool SceneGround::search(const Vec3& origin, float low, float high, bool closest, GroundHit& hit, bool natural_only) const {
    if (cells_.empty()) return false;
    const int cx = int(std::floor((origin.x - origin_x_) / cell_size_));
    const int cz = int(std::floor((origin.z - origin_z_) / cell_size_));
    if (cx < 0 || cz < 0 || cx >= cells_x_ || cz >= cells_z_) return false;
    bool found = false;
    float best = std::numeric_limits<float>::max();
    for (uint32_t t : cells_[size_t(cz) * cells_x_ + cx]) {
        const uint32_t material = triangle_material_[t];
        const bool natural = material < natural_.size() && natural_[material];
        if (natural_only && !natural) continue;
        const float* a = scene_.world_vertices[scene_.world_indices[t * 3]].position;
        const float* b = scene_.world_vertices[scene_.world_indices[t * 3 + 1]].position;
        const float* c = scene_.world_vertices[scene_.world_indices[t * 3 + 2]].position;
        const float det = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
        if (std::fabs(det) < 1e-6f) continue;
        const float wa = ((b[2] - c[2]) * (origin.x - c[0]) + (c[0] - b[0]) * (origin.z - c[2])) / det;
        const float wb = ((c[2] - a[2]) * (origin.x - c[0]) + (a[0] - c[0]) * (origin.z - c[2])) / det;
        const float wc = 1.0f - wa - wb;
        if (wa < 0 || wb < 0 || wc < 0) continue;
        const float y = wa * a[1] + wb * b[1] + wc * c[1];
        if (y > high || y < low) continue;
        const float score = closest ? std::fabs(y - origin.y) : -y;
        if (score >= best) continue;
        best = score;
        found = true;
        hit.height = y;
        hit.triangle = t;
        hit.material = material;
        hit.weights[0] = wa;
        hit.weights[1] = wb;
        hit.weights[2] = wc;
        hit.natural = natural;
    }
    return found;
}

bool flexible_object(const std::string& asset_name) {
    const std::string name = to_upper_ascii(asset_name);
    for (const char* word : {"TREE", "BAUM", "TANNE", "BUSH", "STRAUCH", "FARN", "FERN", "GRASS", "PLANT", "PFLANZE", "LEAF",
                             "LEAVES", "BLUME", "FLOWER", "LILI", "DUCKWEED", "SEEROSE", "MOOS", "MOSS", "IVY", "EFEU", "ROOT",
                             "WURZEL", "PILZ", "MUSHROOM", "SHRUB", "REED", "SCHILF", "WEB", "VINE"}) {
        if (name.find(word) != std::string::npos) return true;
    }
    return false;
}

bool foliage_material(const Material& material) {
    if (material.group != MaterialGroup::Undefined && material.group != MaterialGroup::None) return false;
    const std::string texture = to_upper_ascii(material.texture);
    for (const char* word : {"BARK", "ROOT", "STAMM", "RINDE", "WOOD", "TRUNK", "HOLZ"}) {
        if (texture.find(word) != std::string::npos) return false;
    }
    for (const char* word : {"TREE", "BRANCH", "LEAVE", "LEAF", "NEEDLE", "BUSH", "GRASS", "PLANT", "FARN", "FERN", "TANNE",
                             "BLATT", "LAUB", "SCHILF", "REED", "FLOWER", "BLUME", "STRAUCH"}) {
        if (texture.find(word) != std::string::npos) return true;
    }
    return false;
}

bool point_shift(const SceneGround& before, const SceneGround& after, const Vec3& point, float up, float down, float& delta,
                 float limit) {
    GroundHit first;
    if (!before.ground(Vec3{point.x, point.y + up, point.z}, up + down, first) || !first.natural) return false;
    GroundHit moved;
    if (!after.nearest(Vec3{point.x, first.height, point.z}, limit, moved, true)) return false;
    delta = moved.height - first.height;
    return true;
}

SurfaceShift footprint_shift(const SceneGround& before, const SceneGround& after, const Aabb& bounds, float up, float down,
                             float limit) {
    SurfaceShift shift;
    if (bounds.empty()) return shift;
    const Vec3 c = bounds.center();
    const float hx = (bounds.max.x - bounds.min.x) * 0.35f;
    const float hz = (bounds.max.z - bounds.min.z) * 0.35f;
    const float points[5][2] = {{c.x, c.z}, {c.x - hx, c.z - hz}, {c.x + hx, c.z - hz}, {c.x - hx, c.z + hz}, {c.x + hx, c.z + hz}};
    float sum = 0;
    for (const auto& p : points) {
        ++shift.samples;
        float delta = 0;
        if (!point_shift(before, after, Vec3{p[0], bounds.min.y, p[1]}, up, down, delta, limit)) continue;
        shift.min = shift.terrain == 0 ? delta : std::min(shift.min, delta);
        shift.max = shift.terrain == 0 ? delta : std::max(shift.max, delta);
        sum += delta;
        ++shift.terrain;
    }
    if (shift.terrain > 0) shift.mean = sum / float(shift.terrain);
    return shift;
}

SceneGeometry world_surface(const SceneGeometry& scene) {
    SceneGeometry out;
    out.materials = scene.materials;
    out.world_vertices = scene.world_vertices;
    out.world_indices = scene.world_indices;
    out.world_ranges = scene.world_ranges;
    return out;
}

void shift_instance(MeshInstance& instance, float dy) {
    instance.rows[7] += dy;
    if (!instance.bounds.empty()) {
        instance.bounds.min.y += dy;
        instance.bounds.max.y += dy;
    }
}

SettleStats settle_on_surface(const SceneGeometry& before, SceneGeometry& after, const World& world, float limit) {
    SettleStats stats;
    const SceneGround old_ground(before);
    const SceneGround new_ground(after);
    SurfaceSettle& settle = after.settle;
    settle.instance_shift.assign(after.instances.size(), 0.0f);
    for (size_t i = 0; i < after.instances.size(); ++i) {
        MeshInstance& instance = after.instances[i];
        const Aabb& b = instance.bounds;
        if (b.empty() || std::max(b.max.x - b.min.x, b.max.z - b.min.z) > 3000.0f) continue;
        const bool flexible = instance.wind_mode != 0 ||
                              (instance.asset < after.assets.size() && flexible_object(after.assets[instance.asset].name));
        float delta = 0;
        if (flexible) {
            const Vec3 origin{instance.rows[3], instance.rows[7], instance.rows[11]};
            if (!point_shift(old_ground, new_ground, origin, 100.0f, 300.0f, delta, limit)) continue;
        } else {
            const SurfaceShift shift = footprint_shift(old_ground, new_ground, b, 100.0f, 300.0f, limit);
            if (shift.terrain == 0) continue;
            ++stats.rigid;
            if (shift.max - shift.min > 10.0f) {
                ++stats.uneven;
                delta = shift.min;
            } else {
                delta = shift.mean;
            }
        }
        if (std::fabs(delta) < 0.5f) continue;
        shift_instance(instance, delta);
        settle.instance_shift[i] = delta;
        ++stats.instances;
        stats.largest = std::max(stats.largest, std::fabs(delta));
    }
    settle.vob_shift.assign(world.vobs.size(), 0.0f);
    for (size_t i = 0; i < world.vobs.size(); ++i) {
        float delta = 0;
        if (!point_shift(old_ground, new_ground, world.vobs[i].transform.position, 50.0f, 350.0f, delta, limit) ||
            std::fabs(delta) < 0.5f) {
            continue;
        }
        settle.vob_shift[i] = delta;
        ++stats.vobs;
    }
    for (size_t i = 0; i < after.instances.size() && i < after.instance_vob.size(); ++i) {
        const uint32_t vob = after.instance_vob[i];
        if (vob == kNoVob || vob >= settle.vob_shift.size()) continue;
        if (settle.vob_shift[vob] == 0.0f && settle.instance_shift[i] != 0.0f) ++stats.vobs;
        settle.vob_shift[vob] = settle.instance_shift[i];
    }
    settle.waypoint_shift.assign(world.waypoints.size(), 0.0f);
    for (size_t i = 0; i < world.waypoints.size(); ++i) {
        float delta = 0;
        if (!point_shift(old_ground, new_ground, world.waypoints[i].position, 50.0f, 250.0f, delta, limit) ||
            std::fabs(delta) < 0.5f) {
            continue;
        }
        settle.waypoint_shift[i] = delta;
        ++stats.waypoints;
    }
    return stats;
}

void apply_settle(const SurfaceSettle& settle, World& world) {
    if (settle.vob_shift.size() == world.vobs.size()) {
        for (size_t i = 0; i < world.vobs.size(); ++i) {
            const float dy = settle.vob_shift[i];
            if (dy == 0.0f) continue;
            Vob& vob = world.vobs[i];
            vob.transform.position.y += dy;
            if (!vob.bbox.empty()) {
                vob.bbox.min.y += dy;
                vob.bbox.max.y += dy;
            }
        }
    }
    if (settle.waypoint_shift.size() == world.waypoints.size()) {
        for (size_t i = 0; i < world.waypoints.size(); ++i) world.waypoints[i].position.y += settle.waypoint_shift[i];
    }
}

namespace {

struct WeldKey {
    uint32_t material;
    uint32_t blend;
    GeometryVertex vertex;
};

struct WeldHash {
    size_t operator()(const WeldKey& key) const {
        const auto* bytes = reinterpret_cast<const unsigned char*>(&key);
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < sizeof(WeldKey); ++i) h = (h ^ bytes[i]) * 1099511628211ull;
        return size_t(h);
    }
};

struct WeldEqual {
    bool operator()(const WeldKey& a, const WeldKey& b) const { return std::memcmp(&a, &b, sizeof(WeldKey)) == 0; }
};

static_assert(sizeof(WeldKey) == 8 + sizeof(GeometryVertex));

size_t weld(GeometryVertices& vertices, GeometryIndices& indices, const std::vector<DrawRange>& ranges) {
    std::unordered_map<WeldKey, uint32_t, WeldHash, WeldEqual> ids;
    ids.reserve(vertices.size());
    GeometryVertices out;
    out.reserve(vertices.size());
    for (const DrawRange& range : ranges) {
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            const WeldKey key{range.material, range.blend_material, vertices[indices[i]]};
            const auto [it, inserted] = ids.try_emplace(key, uint32_t(out.size()));
            if (inserted) out.push_back(vertices[indices[i]]);
            indices[i] = it->second;
        }
    }
    const size_t merged = vertices.size() - out.size();
    vertices = std::move(out);
    return merged;
}

uint64_t point_key(const float* p) {
    auto q = [](float v) { return uint64_t(int64_t(std::lround(v * 2.0f)) & 0x1FFFFF); };
    return q(p[0]) | (q(p[1]) << 21) | (q(p[2]) << 42);
}

}

void refresh_lod(SceneGeometry& scene) {
    TerrainLod& lod = scene.lod;
    if (lod.vertices.empty()) return;
    std::vector<std::pair<uint64_t, uint32_t>> fine;
    fine.reserve(scene.world_vertices.size());
    for (uint32_t i = 0; i < scene.world_vertices.size(); ++i) fine.emplace_back(point_key(scene.world_vertices[i].position), i);
    std::sort(fine.begin(), fine.end());
    auto refresh = [&](GeometryVertex& v) {
        const uint64_t key = point_key(v.position);
        auto it = std::lower_bound(fine.begin(), fine.end(), std::pair<uint64_t, uint32_t>{key, 0});
        const Vec3 own = unpack_normal(v.normal);
        float best = -2.0f;
        const GeometryVertex* match = nullptr;
        for (; it != fine.end() && it->first == key; ++it) {
            const GeometryVertex& f = scene.world_vertices[it->second];
            const Vec3 n = unpack_normal(f.normal);
            const float d = n.x * own.x + n.y * own.y + n.z * own.z;
            if (d > best) {
                best = d;
                match = &f;
            }
        }
        if (!match) return;
        v.color = match->color;
        v.sunlit = match->sunlit;
        v.normal = match->normal;
    };
    const uint32_t skirts = std::min<uint32_t>(lod.skirt_vertices, uint32_t(lod.vertices.size()));
    for (uint32_t i = 0; i < skirts; ++i) refresh(lod.vertices[i]);
    for (uint32_t i = skirts; i + 3 < lod.vertices.size(); i += 4) {
        refresh(lod.vertices[i]);
        refresh(lod.vertices[i + 1]);
        for (const auto [low, high] : {std::pair{i + 2, i + 1}, std::pair{i + 3, i}}) {
            lod.vertices[low].color = lod.vertices[high].color;
            lod.vertices[low].sunlit = lod.vertices[high].sunlit;
            lod.vertices[low].normal = lod.vertices[high].normal;
        }
    }
}

size_t weld_world(SceneGeometry& scene) {
    const size_t merged = weld(scene.world_vertices, scene.world_indices, scene.world_ranges);
    if (!scene.lod.vertices.empty()) {
        weld(scene.lod.vertices, scene.lod.indices, scene.lod.ranges);
        scene.lod.skirt_vertices = 0;
    }
    return merged;
}

}
