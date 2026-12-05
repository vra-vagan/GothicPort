#pragma once

#include "gp/geometry.h"
#include "gp/mesh.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace gp {

struct SceneGeometry;

uint32_t pack_light(float r, float g, float b);

class StaticLight {
public:
    explicit StaticLight(const Mesh& mesh, float cell_size = 1000.0f);
    StaticLight(const Mesh& mesh, std::shared_ptr<const SceneGeometry> surface, float cell_size = 1000.0f);

    bool sample(const Vec3& origin, float max_drop, uint32_t& light) const;
    bool ground(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water = nullptr,
                Vec3* normal = nullptr, bool skip_water = false) const;
    bool floor(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water = nullptr,
               Vec3* normal = nullptr, bool skip_water = false) const;
    bool water_surface(const Vec3& origin, float& surface) const;
    bool segment_hits(const Vec3& from, const Vec3& to) const;
    bool occluded(const Vec3& from, const Vec3& to) const;
    bool trace(const Vec3& from, const Vec3& to, Vec3& hit, Vec3& normal, bool skip_water = false,
               bool* water_hit = nullptr, MaterialGroup* group = nullptr,
               bool* back_face = nullptr) const;
    bool limb_hit(const LimbBox& box, const Vec3* feet, MaterialGroup& group) const;
    MaterialGroup material_at(const Vec3& origin, float max_drop) const;
    const std::string* ground_material(const Vec3& origin, float max_drop) const;

private:
    struct Triangle {
        uint32_t polygon = 0;
        std::array<uint32_t, 3> corners{};
    };

    template <typename Cell, typename Column>
    void walk(const Vec3& from, const Vec3& to, Cell&& cell, Column&& column) const;
    bool any_hit(const Vec3& from, const Vec3& to, bool skip_water, bool skip_passable) const;
    bool find_ground(const Vec3& origin, float max_drop, float& height, uint32_t& light, bool* water_hit, Vec3* normal,
                     bool skip_water, bool skip_passable) const;
    void build_from_mesh();
    void add(const Triangle& triangle);
    Vec3 corner(const Triangle& triangle, int k) const;
    bool water(const Triangle& triangle) const;
    bool passable(const Triangle& triangle) const;
    MaterialGroup group_of(const Triangle& triangle) const;
    const Triangle* ground_triangle(const Vec3& origin, float max_drop) const;

    const Mesh& mesh_;
    std::shared_ptr<const SceneGeometry> surface_;
    float cell_size_;
    float origin_x_ = 0;
    float origin_z_ = 0;
    int cells_x_ = 0;
    int cells_z_ = 0;
    std::vector<Triangle> triangles_;
    std::vector<std::vector<uint32_t>> cells_;
};

}
