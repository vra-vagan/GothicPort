#pragma once

#include "gp/math.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace gp {

struct BarrierVertex {
    Vec3 position;
    Vec2 uv;
    float alpha = 0;
};

struct BarrierMesh {
    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::vector<float> alphas;
    std::vector<Vec3> vertices;
    std::vector<std::vector<uint32_t>> neighbours;
    std::array<std::vector<uint32_t>, 4> sectors;
};

struct BarrierBolt {
    std::vector<Vec3> points;
    std::vector<float> alphas;
    Vec3 origin;
    float start = 0;
    float end = 0;
    int first = 0;
    int last = 0;
    int count = 0;
    float tail_cut = 0;
    int sector = 0;
    int parent = -1;
    float delay = 0;
    int children = 0;
    bool active = false;
    bool drawn = false;
};

constexpr int kBarrierMaxAlpha = 120;
constexpr float kBarrierHoldMs = 25000.0f;
constexpr float kBarrierFirstDelayMs = 8000.0f;
constexpr float kBarrierFarClip = 2000000.0f;
constexpr int kBarrierBoltSegments = 11;
constexpr int kBarrierBoltSlots = 20;
constexpr int kBarrierMaxBranches = 3;
constexpr float kBarrierBoltWidth = 3000.0f;
constexpr float kBarrierBoltInset = 4000.0f;
constexpr float kBarrierGlowSize = 5000.0f;
constexpr float kBarrierTopY = 35000.0f;
constexpr Vec3 kBarrierBoltTarget{-5008.4f, -10500.0f, -5597.02f};

bool load_barrier_mesh(std::span<const std::byte> data, BarrierMesh& mesh, std::string* error = nullptr);
void barrier_layer_vertices(const BarrierMesh& mesh, int layer, double time_ms, std::vector<BarrierVertex>& out);

class BarrierThunder {
public:
    explicit BarrierThunder(uint32_t seed = 7);

    void update(const BarrierMesh& mesh, float frame_ms, double time_ms, bool holding);
    const std::vector<BarrierBolt>& bolts() const { return bolts_; }
    int take_spawned() { return std::exchange(spawned_, 0); }

private:
    int rand15();
    int add_bolt(const BarrierMesh& mesh, uint32_t vertex, int sector);
    int add_branch(const BarrierMesh& mesh, int parent, uint32_t vertex);
    int free_slot() const;
    bool step(int index, float frame_ms);

    uint32_t seed_;
    std::vector<BarrierBolt> bolts_;
    std::array<bool, 4> busy_{};
    std::array<double, 4> last_spawn_{4000, 200, 6000, 10000};
    int spawned_ = 0;
};

class BarrierCycle {
public:
    explicit BarrierCycle(uint32_t seed = 1) : seed_(seed) {}

    bool update(float frame_ms, double time_ms);
    bool visible() const { return visible_; }
    bool holding() const { return hold_; }
    int alpha() const { return material_alpha_; }

private:
    int rand15();

    uint32_t seed_;
    float timer_ms_ = kBarrierFirstDelayMs;
    bool visible_ = false;
    bool active_ = false;
    bool fade_in_ = true;
    bool fade_out_ = false;
    bool hold_ = false;
    int alpha_ = 0;
    int material_alpha_ = 0;
    double last_step_ms_ = 0;
    double hold_start_ms_ = 0;
};

}
