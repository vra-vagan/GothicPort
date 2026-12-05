#pragma once

#include "gp/mesh.h"
#include "gp/texture.h"
#include "gp/scene.h"

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr uint16_t kRoomShift = 1;
constexpr uint32_t kMaxRooms = 0x7FFF;

uint32_t vertex_room(const GeometryVertex& vertex);
uint32_t assign_rooms(SceneGeometry& scene);
bool outdoor_portal(const std::string& material_name);

struct Opening {
    Vec3 center;
    Vec3 outward;
    float size = 0;
    uint32_t room = 0;
    Vec3 rect_center;
    Vec3 half_side;
    Vec3 half_up;
};

class RoomIndex {
public:
    explicit RoomIndex(const SceneGeometry& scene, float cell_size = 500.0f);
    uint32_t room_at(const Vec3& point, float max_distance, Vec3* surface = nullptr) const;
    uint32_t dominant_room(const Vec3& point, float radius, size_t& count) const;
    bool sector_side(const std::string& sector, const Vec3& center, const Vec3& normal, float radius, float& side,
                     uint32_t& room) const;
    Vec3 baked_light(const Mesh& mesh, const Opening& opening, float radius,
                     const std::function<Vec3(const Vec3& point, const Vec3& baked)>& shade = {}) const;

private:
    const SceneGeometry* scene_;
    float cell_size_;
    std::unordered_map<uint64_t, std::vector<uint32_t>> cells_;
    std::vector<uint32_t> triangle_material_;
    uint64_t key(int x, int z) const;
};

std::vector<Opening> find_openings(const Mesh& mesh, const RoomIndex& rooms);

}
