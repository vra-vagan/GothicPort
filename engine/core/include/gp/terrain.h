#pragma once

#include "gp/scene.h"
#include "gp/world.h"

#include <cstdint>
#include <string>
#include <vector>

namespace gp {

struct GroundHit {
    float height = 0;
    uint32_t triangle = 0;
    uint32_t material = 0;
    float weights[3] = {};
    bool natural = false;
};

class SceneGround {
public:
    explicit SceneGround(const SceneGeometry& scene, float cell_size = 1000.0f);

    bool ground(const Vec3& origin, float max_drop, GroundHit& hit, bool natural_only = false) const;
    bool nearest(const Vec3& point, float window, GroundHit& hit, bool natural_only = false) const;
    const SceneGeometry& scene() const { return scene_; }

private:
    bool search(const Vec3& origin, float low, float high, bool closest, GroundHit& hit, bool natural_only) const;

    const SceneGeometry& scene_;
    std::vector<uint32_t> triangle_material_;
    std::vector<bool> natural_;
    float cell_size_;
    float origin_x_ = 0;
    float origin_z_ = 0;
    int cells_x_ = 0;
    int cells_z_ = 0;
    std::vector<std::vector<uint32_t>> cells_;
};

struct SurfaceShift {
    int samples = 0;
    int terrain = 0;
    float min = 0;
    float max = 0;
    float mean = 0;
};

struct SettleStats {
    size_t instances = 0;
    size_t rigid = 0;
    size_t uneven = 0;
    size_t vobs = 0;
    size_t waypoints = 0;
    float largest = 0;
};

bool flexible_object(const std::string& asset_name);
bool foliage_material(const Material& material);
SceneGeometry world_surface(const SceneGeometry& scene);
SettleStats settle_on_surface(const SceneGeometry& before, SceneGeometry& after, const World& world, float limit = 150.0f);
void apply_settle(const SurfaceSettle& settle, World& world);
void shift_instance(MeshInstance& instance, float dy);
void refresh_lod(SceneGeometry& scene);
size_t weld_world(SceneGeometry& scene);
bool point_shift(const SceneGround& before, const SceneGround& after, const Vec3& point, float up, float down, float& delta,
                 float limit = 150.0f);
SurfaceShift footprint_shift(const SceneGround& before, const SceneGround& after, const Aabb& bounds, float up = 100.0f,
                             float down = 300.0f, float limit = 150.0f);

}
