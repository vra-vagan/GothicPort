#include "gp/focus.h"

#include "gp/daedalus.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <algorithm>
#include <cmath>

namespace gp {
namespace {

constexpr float kDegrees = 3.14159265f / 180.0f;
constexpr float kRaiseGothic1 = 0.2f;
constexpr float kBoxBottom = 180.0f;
constexpr float kBoxTop = 10.0f;
constexpr float kSightShare = 0.95f;
constexpr float kFightRangeSlack = 62500.0f;
constexpr float kFightAzimuthSlack = 30.0f;

void read_rule(DaedalusVm& vm, const DaedalusInstance& values, const char* prefix, FocusRule& rule) {
    const std::string base = std::string("C_Focus.") + prefix;
    rule.range_near = vm.get_float(values, base + "_range1");
    rule.range_far = vm.get_float(values, base + "_range2");
    rule.azimuth = vm.get_float(values, base + "_azi");
    rule.elevation_down = vm.get_float(values, base + "_elevdo");
    rule.elevation_up = vm.get_float(values, base + "_elevup");
    rule.priority = vm.get_int(values, base + "_prio");
}

}

bool read_focus_setup(DaedalusVm& vm, std::string_view instance, FocusSetup& setup, std::string* error) {
    const int32_t symbol = vm.script().index_of(instance);
    if (symbol < 0) {
        if (error) *error = "no focus instance " + std::string(instance);
        return false;
    }
    const DaedalusInstance* values = vm.init_instance(static_cast<uint32_t>(symbol));
    if (!values) {
        if (error) *error = "cannot initialise " + std::string(instance);
        return false;
    }
    setup.npc_long_range = vm.get_float(*values, "C_Focus.npc_longrange");
    if (vm.script().index_of("C_NPC.HITCHANCE") < 0) {
        setup.raise = kRaiseGothic1;
        setup.fight = to_upper_ascii(std::string(instance)) == "FOCUS_MELEE";
    }
    read_rule(vm, *values, "npc", setup.npc);
    read_rule(vm, *values, "item", setup.item);
    read_rule(vm, *values, "mob", setup.mob);
    return true;
}

FocusCandidate focus_candidate(const Vob& vob, FocusKind kind, uint32_t index) {
    const Vec3& p = vob.transform.position;
    const Aabb& b = vob.bbox;
    const bool known = b.max.y > b.min.y;
    FocusCandidate candidate{p, kind, index};
    if (!known) return candidate;
    candidate.position.y = (b.min.y + b.max.y) * 0.5f;
    candidate.half_extent = std::max(b.max.x - b.min.x, b.max.z - b.min.z) * 0.5f;
    candidate.height = b.max.y - b.min.y;
    if (to_upper_ascii(vob.class_name).starts_with("OCMOBLADDER")) {
        candidate.box = true;
        candidate.position.x = (b.min.x + b.max.x) * 0.5f;
        candidate.position.z = (b.min.z + b.max.z) * 0.5f;
    }
    return candidate;
}

const FocusRule& focus_rule(const FocusSetup& setup, FocusKind kind) {
    switch (kind) {
        case FocusKind::Item: return setup.item;
        case FocusKind::Mob: return setup.mob;
        default: return setup.npc;
    }
}

FocusPick pick_focus(const FocusSetup& setup, const Vec3& eye, const Vec3& forward,
                     std::span<const FocusCandidate> candidates, const FocusSight& sight,
                     const FocusFilter& filter) {
    FocusPick best;
    int32_t best_priority = 0;
    float best_azimuth = 0;
    bool found = false;
    const float widest = std::max({setup.npc_long_range, setup.npc.range_far, setup.item.range_far, setup.mob.range_far, 1.0f});
    float best_range = widest * widest;
    float best_score = 1.0f;
    const float ahead = std::sqrt(forward.x * forward.x + forward.z * forward.z);
    if (ahead < 1e-4f) return best;
    const float fx = forward.x / ahead;
    const float fz = forward.z / ahead;
    for (const FocusCandidate& candidate : candidates) {
        if (candidate.kind == FocusKind::None) continue;
        const FocusKind rule_kind = candidate.rule != FocusKind::None ? candidate.rule : candidate.kind;
        const FocusRule& rule = focus_rule(setup, rule_kind);
        if (rule.priority < 0 || rule.range_far <= 0) continue;
        if (found && rule.priority < best_priority) continue;
        const float dx = candidate.position.x - eye.x;
        const float dz = candidate.position.z - eye.z;
        float range = dx * dx + dz * dz - candidate.half_extent * candidate.half_extent;
        if (setup.fight && range > best_range + kFightRangeSlack) continue;
        range = std::max(range, 0.0f);
        const float flat_range = range;
        if (setup.fight) range *= 0.5f;
        const float far = rule_kind == FocusKind::Npc ? std::max(setup.npc_long_range, rule.range_far) : rule.range_far;
        if (range < rule.range_near * rule.range_near || range > far * far) continue;
        if (filter && !filter(candidate)) continue;
        const float middle = candidate.position.y;
        const float points[2] = {candidate.box ? middle - candidate.height * 0.5f + kBoxBottom
                                               : middle + candidate.height * setup.raise,
                                 middle + candidate.height * 0.5f - kBoxTop};
        for (int k = 0; k < (candidate.box ? 2 : 1); ++k) {
            const Vec3 to{candidate.position.x - eye.x, points[k] - eye.y, candidate.position.z - eye.z};
            const float flat = std::sqrt(to.x * to.x + to.z * to.z);
            const float elevation = std::atan2(to.y, std::max(flat, 1e-3f)) / kDegrees;
            if (elevation < rule.elevation_down || elevation > rule.elevation_up) continue;
            const float along = (to.x * fx + to.z * fz) / std::max(flat, 1e-3f);
            const float exact = std::acos(std::clamp(along, -1.0f, 1.0f)) / kDegrees;
            const float azimuth = setup.fight ? exact : std::trunc(exact);
            if (azimuth > rule.azimuth) continue;
            float score = 0;
            if (setup.fight) {
                if (found && rule.priority == best_priority && best_azimuth + kFightAzimuthSlack < azimuth) continue;
                score = std::max(azimuth / 180.0f, range / (widest * widest));
                if (score >= best_score) continue;
            } else if (found && rule.priority == best_priority && best_azimuth <= azimuth) {
                continue;
            }
            if (sight) {
                const Vec3 end{eye.x + to.x * kSightShare, eye.y + to.y * kSightShare, eye.z + to.z * kSightShare};
                if (!sight(eye, end, candidate)) continue;
            }
            found = true;
            best_priority = rule.priority;
            best_azimuth = azimuth;
            best_range = range;
            best_score = score;
            best.kind = candidate.kind;
            best.index = candidate.index;
            best.distance = std::sqrt(flat_range);
            best.angle = azimuth;
            break;
        }
    }
    return best;
}

}
