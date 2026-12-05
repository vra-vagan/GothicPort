#pragma once

#include "gp/math.h"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace gp {

class DaedalusVm;
struct Vob;

enum class FocusKind : uint8_t { None, Npc, Item, Mob };

struct FocusRule {
    float range_near = 0;
    float range_far = 0;
    float azimuth = 0;
    float elevation_down = 0;
    float elevation_up = 0;
    int32_t priority = 0;
};

struct FocusSetup {
    float npc_long_range = 500;
    float raise = 0.25f;
    bool fight = false;
    FocusRule npc{0, 300, 30, -45, 30, 1};
    FocusRule item{0, 300, 30, -89, 60, 1};
    FocusRule mob{0, 350, 30, -89, 89, 0};
};

bool read_focus_setup(DaedalusVm& vm, std::string_view instance, FocusSetup& setup, std::string* error = nullptr);

struct FocusCandidate {
    Vec3 position;
    FocusKind kind = FocusKind::None;
    uint32_t index = 0;
    float half_extent = 0;
    float height = 0;
    FocusKind rule = FocusKind::None;
    bool box = false;
};

struct FocusPick {
    FocusKind kind = FocusKind::None;
    uint32_t index = 0;
    float distance = 0;
    float angle = 0;
};

FocusCandidate focus_candidate(const Vob& vob, FocusKind kind, uint32_t index);

const FocusRule& focus_rule(const FocusSetup& setup, FocusKind kind);

using FocusFilter = std::function<bool(const FocusCandidate& candidate)>;
using FocusSight = std::function<bool(const Vec3& from, const Vec3& to, const FocusCandidate& candidate)>;

FocusPick pick_focus(const FocusSetup& setup, const Vec3& eye, const Vec3& forward,
                     std::span<const FocusCandidate> candidates, const FocusSight& sight = {},
                     const FocusFilter& filter = {});

}
