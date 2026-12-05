#pragma once

#include "gp/mesh.h"
#include "gp/vob.h"

#include <span>
#include <string>
#include <vector>

namespace gp {

constexpr uint32_t kBspVersionGothic1 = 0x02090000;
constexpr uint32_t kBspVersionGothic2 = 0x04090000;

struct StartPoint {
    bool found = false;
    Vec3 position;
    Vec3 forward{0, 0, 1};
};

struct Waypoint {
    std::string name;
    Vec3 position;
    Vec3 direction{0, 0, 1};
    int32_t water_depth = 0;
    bool under_water = false;
};

struct World {
    uint32_t bsp_version = 0;
    Mesh mesh;
    std::vector<Vob> vobs;
    std::vector<Waypoint> waypoints;
    std::vector<std::pair<uint32_t, uint32_t>> ways;
    std::vector<std::string> sectors;
    StartPoint start;
};

bool load_world(std::span<const std::byte> data, World& world, std::string* error = nullptr);
bool load_vob_archive(std::span<const std::byte> data, std::vector<Vob>& vobs, std::string* error = nullptr);

}
