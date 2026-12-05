#include "gp/navigation.h"

#include "gp/mob.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <list>

namespace gp {

namespace {

float distance(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

int32_t manhattan(const Vec3& a, const Vec3& b) {
    return std::abs(int32_t(a.x - b.x)) + std::abs(int32_t(a.y - b.y)) + std::abs(int32_t(a.z - b.z));
}

int32_t manhattan_truncated(const Vec3& a, const Vec3& b) {
    return int32_t(std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z));
}

bool boxes_touch(const Aabb& a, const Aabb& b) {
    return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y && a.max.y >= b.min.y &&
           a.min.z <= b.max.z && a.max.z >= b.min.z;
}

bool segment_hits_box(const Vec3& from, const Vec3& to, const Aabb& box) {
    const float origin[3] = {from.x, from.y, from.z};
    const float delta[3] = {to.x - from.x, to.y - from.y, to.z - from.z};
    const float low[3] = {box.min.x, box.min.y, box.min.z};
    const float high[3] = {box.max.x, box.max.y, box.max.z};
    float enter = 0, leave = 1;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::fabs(delta[axis]) < 1e-6f) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) return false;
            continue;
        }
        float a = (low[axis] - origin[axis]) / delta[axis];
        float b = (high[axis] - origin[axis]) / delta[axis];
        if (a > b) std::swap(a, b);
        enter = std::max(enter, a);
        leave = std::min(leave, b);
        if (enter > leave) return false;
    }
    return true;
}

}

Navigator::Navigator(const World& world) : world_(world), adjacency_(world.waypoints.size()) {
    build_grid();
    for (uint32_t i = 0; i < world.waypoints.size(); ++i) {
        names_.try_emplace(world.waypoints[i].name, i);
    }
    for (uint32_t way = 0; way < world.ways.size(); ++way) {
        const auto [a, b] = world.ways[way];
        if (a >= adjacency_.size() || b >= adjacency_.size() || a == b) continue;
        const int32_t cost = manhattan(world.waypoints[a].position, world.waypoints[b].position);
        adjacency_[a].push_back(Edge{b, cost, way});
        adjacency_[b].push_back(Edge{a, cost, way});
        ++edges_;
    }
    way_ladders_.assign(world.ways.size(), -1);
}

void Navigator::set_gothic1(bool gothic1) {
    gothic1_ = gothic1;
    for (uint32_t node = 0; node < adjacency_.size(); ++node) {
        for (Edge& edge : adjacency_[node]) edge.cost = estimate(world_.waypoints[node].position, world_.waypoints[edge.to].position);
    }
}

int32_t Navigator::estimate(const Vec3& a, const Vec3& b) const {
    return gothic1_ ? manhattan_truncated(a, b) : manhattan(a, b);
}

size_t Navigator::attach_ladders(const std::vector<Mob>& mobs) {
    way_ladders_.assign(world_.ways.size(), -1);
    std::vector<uint32_t> ladders;
    for (uint32_t index = 0; index < mobs.size(); ++index) {
        const Mob& mob = mobs[index];
        if (mob.kind == MobKind::Ladder && mob.bbox.max.y > mob.bbox.min.y) ladders.push_back(index);
    }
    if (ladders.empty()) return 0;
    size_t attached = 0;
    for (size_t way = 0; way < world_.ways.size(); ++way) {
        const auto [a, b] = world_.ways[way];
        if (a >= world_.waypoints.size() || b >= world_.waypoints.size() || a == b) continue;
        const Vec3& first = world_.waypoints[a].position;
        const Vec3& second = world_.waypoints[b].position;
        Aabb box;
        box.extend(first);
        box.extend(second);
        const Vec3& low = first.y <= second.y ? first : second;
        const Vec3& high = first.y <= second.y ? second : first;
        for (const uint32_t index : ladders) {
            const Aabb& bounds = mobs[index].bbox;
            if (!boxes_touch(box, bounds) || !segment_hits_box(low, high, bounds)) continue;
            const float middle = (bounds.min.y + bounds.max.y) * 0.5f;
            if (middle <= low.y || middle >= high.y) continue;
            way_ladders_[way] = static_cast<int32_t>(index);
        }
        attached += way_ladders_[way] >= 0;
    }
    return attached;
}

size_t Navigator::ladder_way_count() const {
    return static_cast<size_t>(std::count_if(way_ladders_.begin(), way_ladders_.end(), [](int32_t l) { return l >= 0; }));
}

int32_t Navigator::find(std::string_view name) const {
    const auto it = names_.find(to_upper_ascii(name));
    return it == names_.end() ? -1 : static_cast<int32_t>(it->second);
}

void Navigator::build_grid() {
    grid_start_.clear();
    grid_points_.clear();
    const auto& points = world_.waypoints;
    if (points.empty()) return;
    float max_x = points[0].position.x, max_z = points[0].position.z;
    grid_min_x_ = max_x;
    grid_min_z_ = max_z;
    for (const auto& w : points) {
        grid_min_x_ = std::min(grid_min_x_, w.position.x);
        grid_min_z_ = std::min(grid_min_z_, w.position.z);
        max_x = std::max(max_x, w.position.x);
        max_z = std::max(max_z, w.position.z);
    }
    grid_width_ = int32_t((max_x - grid_min_x_) / kGridCell) + 1;
    grid_height_ = int32_t((max_z - grid_min_z_) / kGridCell) + 1;
    grid_start_.assign(size_t(grid_width_) * size_t(grid_height_) + 1, 0);
    auto cell_of = [&](const Vec3& p) {
        const int32_t cx = std::clamp(int32_t((p.x - grid_min_x_) / kGridCell), 0, grid_width_ - 1);
        const int32_t cz = std::clamp(int32_t((p.z - grid_min_z_) / kGridCell), 0, grid_height_ - 1);
        return size_t(cz) * size_t(grid_width_) + size_t(cx);
    };
    for (const auto& w : points) ++grid_start_[cell_of(w.position) + 1];
    for (size_t i = 1; i < grid_start_.size(); ++i) grid_start_[i] += grid_start_[i - 1];
    grid_points_.resize(points.size());
    std::vector<uint32_t> fill(grid_start_.begin(), grid_start_.end() - 1);
    for (uint32_t i = 0; i < points.size(); ++i) grid_points_[fill[cell_of(points[i].position)]++] = i;
}

int32_t Navigator::nearest_waynet(const Vec3& position) const {
    int32_t best = -1;
    float best_distance = std::numeric_limits<float>::max();
    auto consider = [&](uint32_t i) {
        const Vec3& p = world_.waypoints[i].position;
        const float d = std::fabs(p.z - position.z) + std::fabs(p.y - position.y) + std::fabs(p.x - position.x);
        if (d < best_distance || (d == best_distance && int32_t(i) < best)) {
            best_distance = d;
            best = static_cast<int32_t>(i);
        }
    };
    if (grid_width_ <= 0) {
        for (uint32_t i = 0; i < world_.waypoints.size(); ++i) consider(i);
        return best;
    }
    const float fx = (position.x - grid_min_x_) / kGridCell;
    const float fz = (position.z - grid_min_z_) / kGridCell;
    const int32_t cx = int32_t(std::floor(fx));
    const int32_t cz = int32_t(std::floor(fz));
    const int32_t rings = std::max(grid_width_, grid_height_) + std::max(std::abs(cx), std::abs(cz)) + 1;
    for (int32_t ring = 0; ring <= rings; ++ring) {
        if (best >= 0) {
            const float bound = float(ring - 1) * kGridCell;
            if (bound > best_distance) break;
        }
        for (int32_t z = cz - ring; z <= cz + ring; ++z) {
            if (z < 0 || z >= grid_height_) continue;
            const bool edge_row = z == cz - ring || z == cz + ring;
            for (int32_t x = cx - ring; x <= cx + ring; x += (edge_row ? 1 : 2 * std::max(ring, 1))) {
                if (x < 0 || x >= grid_width_) continue;
                const size_t cell = size_t(z) * size_t(grid_width_) + size_t(x);
                for (uint32_t k = grid_start_[cell]; k < grid_start_[cell + 1]; ++k) consider(grid_points_[k]);
                if (ring == 0) break;
            }
        }
    }
    return best;
}

int32_t Navigator::second_nearest_waynet(const Vec3& position) const {
    int64_t first_distance = std::numeric_limits<int64_t>::max();
    int64_t second_distance = std::numeric_limits<int64_t>::max();
    int32_t first = -1;
    int32_t second = -1;
    for (uint32_t i = 0; i < world_.waypoints.size(); ++i) {
        const Vec3& p = world_.waypoints[i].position;
        const int64_t d = gothic1_ ? int64_t(uint32_t(std::fabs(p.x - position.x) + std::fabs(p.y - position.y) +
                                                      std::fabs(p.z - position.z)))
                                   : std::llabs(int64_t(p.x - position.x)) + std::llabs(int64_t(p.y - position.y)) +
                                         std::llabs(int64_t(p.z - position.z));
        if (d < first_distance) {
            second = first;
            second_distance = first_distance;
            first = static_cast<int32_t>(i);
            first_distance = d;
        } else if (d < second_distance) {
            second = static_cast<int32_t>(i);
            second_distance = d;
        }
    }
    return second;
}

int32_t Navigator::nearest(const Vec3& position) const {
    int32_t best = -1;
    float best_distance = std::numeric_limits<float>::max();
    for (uint32_t i = 0; i < world_.waypoints.size(); ++i) {
        if (adjacency_[i].empty()) continue;
        const float d = distance(position, world_.waypoints[i].position);
        if (d < best_distance) {
            best_distance = d;
            best = static_cast<int32_t>(i);
        }
    }
    return best;
}

bool Navigator::path(int32_t from, int32_t to, std::vector<Vec3>& points, bool can_swim, bool can_dive, bool monster,
                     std::vector<int32_t>* ladders) const {
    points.clear();
    if (ladders) ladders->clear();
    const int32_t count = static_cast<int32_t>(world_.waypoints.size());
    if (from < 0 || to < 0 || from >= count || to >= count) return false;
    if (from == to) {
        points.push_back(world_.waypoints[to].position);
        if (ladders) ladders->push_back(-1);
        return true;
    }
    const Vec3& goal = world_.waypoints[to].position;
    enum : uint8_t { kUnseen, kOpen, kClosed };
    std::vector<int32_t> cost(size_t(count), 0);
    std::vector<int32_t> total(size_t(count), 0);
    std::vector<uint8_t> state(size_t(count), kUnseen);
    std::vector<int32_t> previous(size_t(count), -1);
    std::vector<int32_t> through(size_t(count), -1);
    std::vector<uint8_t> way_used(world_.ways.size(), 0);
    std::list<int32_t> open;
    auto insert_open = [&](int32_t node) {
        auto it = open.begin();
        while (it != open.end() && total[size_t(*it)] <= total[size_t(node)]) ++it;
        open.insert(it, node);
        state[size_t(node)] = kOpen;
    };
    cost[size_t(from)] = 0;
    total[size_t(from)] = estimate(world_.waypoints[size_t(from)].position, goal);
    insert_open(from);
    bool found = false;
    while (!open.empty()) {
        const int32_t node = open.front();
        open.pop_front();
        if (node == to) {
            found = true;
            break;
        }
        for (const Edge& edge : adjacency_[size_t(node)]) {
            if (way_used[edge.way]) continue;
            const uint32_t next = edge.to;
            const Waypoint& w = world_.waypoints[next];
            if (w.water_depth > 0 && !((w.under_water && can_dive) || can_swim)) continue;
            if (monster && way_ladders_[edge.way] >= 0) continue;
            way_used[edge.way] = 1;
            const int32_t candidate = cost[size_t(node)] + edge.cost;
            if (cost[next] <= candidate && state[next] != kUnseen) continue;
            previous[next] = node;
            through[next] = static_cast<int32_t>(edge.way);
            cost[next] = candidate;
            total[next] = candidate + estimate(w.position, goal);
            if (state[next] == kClosed) state[next] = kUnseen;
            if (state[next] == kOpen) continue;
            insert_open(int32_t(next));
        }
        state[size_t(node)] = kClosed;
    }
    if (!found) return false;
    if (previous[to] < 0) return false;
    for (int32_t node = to; node >= 0; node = previous[node]) {
        points.push_back(world_.waypoints[node].position);
        if (ladders) ladders->push_back(node == from || through[node] < 0 ? -1 : way_ladders_[size_t(through[node])]);
        if (node == from) break;
    }
    std::reverse(points.begin(), points.end());
    if (ladders) std::reverse(ladders->begin(), ladders->end());
    return true;
}

}
