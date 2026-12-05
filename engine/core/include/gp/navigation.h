#pragma once

#include "gp/world.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gp {

struct Mob;

class Navigator {
public:
    explicit Navigator(const World& world);
    void set_gothic1(bool gothic1);

    int32_t find(std::string_view name) const;
    int32_t nearest(const Vec3& position) const;
    int32_t nearest_waynet(const Vec3& position) const;
    int32_t second_nearest_waynet(const Vec3& position) const;
    size_t waypoint_count() const { return world_.waypoints.size(); }
    const Vec3& position(int32_t index) const { return world_.waypoints[static_cast<size_t>(index)].position; }
    bool path(int32_t from, int32_t to, std::vector<Vec3>& points, bool can_swim = true, bool can_dive = true,
              bool monster = false, std::vector<int32_t>* ladders = nullptr) const;
    size_t edge_count() const { return edges_; }
    size_t attach_ladders(const std::vector<Mob>& mobs);
    int32_t ladder_of_way(size_t way) const { return way < way_ladders_.size() ? way_ladders_[way] : -1; }
    size_t ladder_way_count() const;
    const std::string& name(int32_t index) const { return world_.waypoints[static_cast<size_t>(index)].name; }

private:
    int32_t estimate(const Vec3& a, const Vec3& b) const;
    void build_grid();

    static constexpr float kGridCell = 2000.0f;
    float grid_min_x_ = 0;
    float grid_min_z_ = 0;
    int32_t grid_width_ = 0;
    int32_t grid_height_ = 0;
    std::vector<uint32_t> grid_start_;
    std::vector<uint32_t> grid_points_;

    const World& world_;
    bool gothic1_ = false;
    struct Edge {
        uint32_t to = 0;
        int32_t cost = 0;
        uint32_t way = 0;
    };

    std::vector<std::vector<Edge>> adjacency_;
    std::vector<int32_t> way_ladders_;
    std::unordered_map<std::string, uint32_t> names_;
    size_t edges_ = 0;
};

}
