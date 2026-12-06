#include "gp/barrier.h"

#include "gp/mesh.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kTopFade = 0.925f;
constexpr float kBottomFade = 1.0f / 8000.0f;

}

bool load_barrier_mesh(std::span<const std::byte> data, BarrierMesh& mesh, std::string* error) {
    Mesh source;
    if (data.empty() || !parse_mesh(data, source, error)) {
        if (error && error->empty()) *error = "no barrier mesh";
        return false;
    }
    const float top = source.bbox_max.y;
    const float fade = top * kTopFade;
    mesh = BarrierMesh{};
    for (const MeshPolygon& polygon : source.polygons) {
        if (polygon.index_count != 3) continue;
        for (uint32_t i = 0; i < 3; ++i) {
            const Vec3& p = source.vertices[source.vertex_indices[polygon.first_index + i]];
            const MeshFeature& feature = source.features[source.feature_indices[polygon.first_index + i]];
            float alpha = p.y > fade ? (top - p.y) * 255.0f / (top - fade) : p.y * kBottomFade * 255.0f;
            alpha = std::clamp(std::nearbyint(alpha), 0.0f, 255.0f);
            mesh.positions.push_back(p);
            mesh.uvs.push_back(feature.uv);
            mesh.alphas.push_back(alpha);
        }
    }
    if (mesh.positions.empty()) {
        if (error) *error = "barrier mesh has no triangles";
        return false;
    }
    mesh.vertices = source.vertices;
    mesh.neighbours.assign(mesh.vertices.size(), {});
    for (const MeshPolygon& polygon : source.polygons) {
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            const uint32_t v = source.vertex_indices[polygon.first_index + i];
            for (uint32_t j = 0; j < polygon.index_count; ++j) {
                const uint32_t w = source.vertex_indices[polygon.first_index + j];
                if (w == v) continue;
                auto& list = mesh.neighbours[v];
                if (std::find(list.begin(), list.end(), w) == list.end()) list.push_back(w);
            }
        }
    }
    for (uint32_t v = 0; v < mesh.vertices.size(); ++v) {
        const Vec3& p = mesh.vertices[v];
        if (p.y <= kBarrierTopY) continue;
        const bool west = p.x <= kBarrierBoltTarget.x;
        const bool north = p.z > kBarrierBoltTarget.z;
        if (p.x <= kBarrierBoltTarget.x && p.z < kBarrierBoltTarget.z) mesh.sectors[0].push_back(v);
        if (!west && p.z <= kBarrierBoltTarget.z) mesh.sectors[1].push_back(v);
        if (!west && north) mesh.sectors[2].push_back(v);
        if (p.x < kBarrierBoltTarget.x && north) mesh.sectors[3].push_back(v);
    }
    return true;
}

namespace {

Vec3 bolt_point(const Vec3& p) {
    const Vec3 d{kBarrierBoltTarget.x - p.x, kBarrierBoltTarget.y - p.y, kBarrierBoltTarget.z - p.z};
    const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const float k = length > 0 ? kBarrierBoltInset / length : 0.0f;
    return Vec3{p.x + d.x * k, p.y + d.y * k, p.z + d.z * k};
}

}

BarrierThunder::BarrierThunder(uint32_t seed) : seed_(seed), bolts_(kBarrierBoltSlots) {}

int BarrierThunder::rand15() {
    seed_ = seed_ * 214013u + 2531011u;
    return int((seed_ >> 16) & 0x7FFF);
}

int BarrierThunder::free_slot() const {
    for (int i = 0; i < int(bolts_.size()); ++i) {
        if (!bolts_[i].active) return i;
    }
    return -1;
}

int BarrierThunder::add_bolt(const BarrierMesh& mesh, uint32_t vertex, int sector) {
    const int slot = free_slot();
    if (slot < 0) return -1;
    BarrierBolt bolt;
    bolt.active = true;
    bolt.sector = sector;
    bolt.origin = bolt_point(mesh.vertices[vertex]);
    bolt.points.push_back(bolt.origin);
    const uint32_t seed_vertex = mesh.sectors[0].empty() ? vertex : mesh.sectors[0][0];
    uint32_t current = vertex;
    bolts_[slot] = bolt;
    for (int i = 0; i + 1 < kBarrierBoltSegments; ++i) {
        uint32_t best = seed_vertex;
        uint32_t second = seed_vertex;
        for (uint32_t n : mesh.neighbours[current]) {
            const float y = mesh.vertices[n].y;
            if (i == 0) {
                if (y < mesh.vertices[best].y) best = n;
                second = best;
            } else if (y < mesh.vertices[best].y) {
                second = best;
                best = n;
            } else if (y < mesh.vertices[second].y) {
                second = n;
            }
        }
        const int pick = rand15() & 1;
        const uint32_t next = pick ? second : best;
        if (best != second && (rand15() & 3) == 0 && bolts_[slot].children < kBarrierMaxBranches) {
            const int child = add_branch(mesh, slot, pick ? best : second);
            if (child >= 0) {
                bolts_[child].delay = float(i) / float(kBarrierBoltSegments);
                ++bolts_[slot].children;
            }
        }
        bolts_[slot].points.push_back(bolt_point(mesh.vertices[next]));
        current = next;
    }
    BarrierBolt& out = bolts_[slot];
    out.alphas.assign(out.points.size(), 255.0f);
    out.count = int(out.points.size());
    out.last = out.count - 1;
    return slot;
}

int BarrierThunder::add_branch(const BarrierMesh& mesh, int parent, uint32_t vertex) {
    const int slot = free_slot();
    if (slot < 0) return -1;
    BarrierBolt bolt;
    bolt.active = true;
    bolt.parent = parent;
    bolt.points.push_back(bolts_[parent].points.back());
    bolt.points.push_back(bolt_point(mesh.vertices[vertex]));
    uint32_t current = vertex;
    while (int(bolt.points.size()) < kBarrierBoltSegments) {
        uint32_t best = current;
        for (uint32_t n : mesh.neighbours[current]) {
            if (mesh.vertices[n].y < mesh.vertices[best].y) best = n;
        }
        if (best == current) break;
        bolt.points.push_back(bolt_point(mesh.vertices[best]));
        current = best;
    }
    bolt.alphas.assign(bolt.points.size(), 255.0f);
    bolt.count = int(bolt.points.size());
    bolt.last = bolt.count - 1;
    bolts_[slot] = bolt;
    return slot;
}

bool BarrierThunder::step(int index, float frame_ms) {
    BarrierBolt& bolt = bolts_[index];
    bolt.drawn = false;
    if (!bolt.active) return false;
    bolt.end = std::min(bolt.end + frame_ms * 0.005f, 0.9f);
    bolt.start = std::min(bolt.start, 0.9f);
    if (bolt.count <= 2) bolt.start = 0.9f;
    if (bolt.start >= 0.9f && bolt.end >= 0.9f && bolt.children <= 0) {
        if (bolt.parent < 0 && bolt.sector > 0) busy_[size_t(bolt.sector - 1)] = false;
        bolt.active = false;
        return false;
    }
    if (bolt.start != bolt.end) {
        const int n = kBarrierBoltSegments;
        const float a = bolt.start * float(n);
        const float b = bolt.end * float(n);
        bolt.first = std::min(int(std::floor(a)) % n, int(bolt.points.size()) - 1);
        bolt.last = std::min(int(std::ceil(b)) % n, int(bolt.points.size()) - 1);
        bolt.tail_cut = std::ceil(b) - b;
        bolt.count = bolt.last >= bolt.first ? bolt.last - bolt.first + 1 : 0;
        bolt.alphas[size_t(bolt.last)] = 255.0f;
        const float fade = frame_ms * 0.5f;
        int drop = -1;
        bolt.alphas[size_t(bolt.first)] -= fade;
        if (bolt.alphas[size_t(bolt.first)] < 0) drop = bolt.first;
        for (int i = bolt.first + 1; i <= bolt.last; ++i) {
            bolt.alphas[size_t(i)] -= fade;
            if (int(bolt.alphas[size_t(i)]) < 0) drop = i;
        }
        if (drop >= 0) {
            bolt.first = drop;
            bolt.count = bolt.last - drop + 1;
        }
        bolt.drawn = bolt.count >= 2;
    }
    for (int i = 0; i < int(bolts_.size()); ++i) {
        if (bolts_[i].parent != index || !bolts_[i].active) continue;
        if (bolt.end < bolts_[i].delay) continue;
        if (!step(i, frame_ms)) --bolts_[index].children;
    }
    return true;
}

void BarrierThunder::update(const BarrierMesh& mesh, float frame_ms, double time_ms, bool holding) {
    if (holding) {
        static constexpr double kIntervals[4] = {8000, 6000, 14000, 2000};
        for (size_t s = 0; s < 4; ++s) {
            const auto& list = mesh.sectors[s];
            if (busy_[s] || list.empty() || time_ms - last_spawn_[s] <= kIntervals[s]) continue;
            const int mask = s < 2 ? int(list.size()) : int(list.size()) - 1;
            const int pick = (rand15() & mask) % int(list.size());
            add_bolt(mesh, list[size_t(pick)], int(s) + 1);
            ++spawned_;
            busy_[s] = true;
            last_spawn_[s] = time_ms;
        }
    }
    for (int i = 0; i < int(bolts_.size()); ++i) {
        if (bolts_[i].parent < 0 && bolts_[i].active) step(i, frame_ms);
    }
}

void barrier_layer_vertices(const BarrierMesh& mesh, int layer, double time_ms, std::vector<BarrierVertex>& out) {
    const float s = layer > 0 ? 1.5f : 1.0f;
    const float amplitude = 0.15f * 0.7f * s;
    const float phase = 0.6f * 0.7f * s;
    const float frequency = 1.4f * 0.7f * s * 0.1f;
    const float t = float(time_ms * 0.001);
    const double scroll_raw = time_ms * 0.00015;
    const float scroll = float(scroll_raw - std::floor(scroll_raw));
    out.resize(mesh.positions.size());
    for (size_t i = 0; i < mesh.positions.size(); ++i) {
        const Vec3& p = mesh.positions[i];
        BarrierVertex& v = out[i];
        v.position = p;
        v.uv.x = mesh.uvs[i].x + std::sin((p.z + p.x) * frequency + phase + t) * amplitude + scroll + s;
        v.uv.y = mesh.uvs[i].y + std::sin(p.y * frequency + phase + t) * amplitude + s;
        const int wave = int(std::nearbyint((std::sin(p.z + p.x + t) + 1.0f) * 127.5f));
        v.alpha = float((int(mesh.alphas[i]) * wave) >> 8) / 255.0f;
    }
}

int BarrierCycle::rand15() {
    seed_ = seed_ * 214013u + 2531011u;
    return int((seed_ >> 16) & 0x7FFF);
}

bool BarrierCycle::update(float frame_ms, double time_ms) {
    if (!visible_) {
        timer_ms_ -= frame_ms;
        if (timer_ms_ <= 0) {
            timer_ms_ = float(rand15()) * 9.15555f + 1.2e6f;
            visible_ = true;
            active_ = true;
        }
        if (!visible_) return false;
    }
    if (active_) {
        bool check_hold = hold_;
        if (fade_in_) {
            material_alpha_ = alpha_;
            if (time_ms - last_step_ms_ > 1.0) {
                ++alpha_;
                last_step_ms_ = time_ms;
            }
            if (alpha_ > kBarrierMaxAlpha) {
                alpha_ = kBarrierMaxAlpha;
                fade_in_ = false;
                hold_ = true;
                hold_start_ms_ = time_ms;
                check_hold = true;
            } else {
                check_hold = false;
            }
        }
        if (check_hold && time_ms - hold_start_ms_ > kBarrierHoldMs) {
            fade_out_ = true;
            hold_ = false;
            hold_start_ms_ = time_ms;
        }
        if (fade_out_) {
            material_alpha_ = alpha_;
            if (time_ms - last_step_ms_ > 1.0) {
                --alpha_;
                last_step_ms_ = time_ms;
            }
            if (alpha_ < 1) {
                alpha_ = 0;
                fade_in_ = true;
                fade_out_ = false;
                active_ = false;
            }
        }
    }
    visible_ = active_;
    return true;
}

}
