#include "gp/npc_ai.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kBloodVobArea = 250000.0f;
constexpr size_t kBloodVobsKept = 3;
constexpr float kBloodFadePerMs = 1e-5f;
constexpr float kBloodLift = 3.0f;
constexpr float kQuadAxisPole = 0.99f;
constexpr float kWallNormal = 0.05f;
constexpr float kFlowScale = 2.0f;
constexpr float kFlowFloor = 0.9f;
constexpr float kFlowSpeed = 0.8f;
constexpr float kFinishSize = 100.0f;
constexpr float kFinishDrop = 1000.0f;
constexpr float kBleedDrop = 500.0f;
constexpr float kBleedModelScale = 0.0225178f;
constexpr float kBleedSize = 7.0f;
constexpr float kBleedSizeRandom = 0.0012207404f;
constexpr float kBleedMinimum = 0.6f;
constexpr float kBleedSpacingRandom = 1.2207404f;
constexpr float kBleedSpacing = 900.0f;

float length3(const Vec3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

}

int NpcSimulation::blood_rand() {
    blood_seed_ = blood_seed_ * 214013u + 2531011u;
    return int((blood_seed_ >> 16) & 0x7FFFu);
}

GuildBlood NpcSimulation::blood_of_actor(uint32_t actor) const {
    const Npc* npc = npc_of_actor(actor);
    return npc ? population_.blood_of(*npc) : GuildBlood{};
}

void NpcSimulation::spill_blood(uint32_t attacker, uint32_t victim, const Attack& attack, int32_t damage, bool immortal) {
    if (victim >= scene_.actors.size()) return;
    if (immortal) return;
    if (attack.damage_type & (1 << DamageFire)) return;
    if (damage <= 0) return;
    if (attack.mode == WeaponMode::Fist) return;
    const bool has_attacker = attacker < scene_.actors.size();
    if (has_attacker && fighter_of_actor(attacker).monster) return;
    const GuildBlood blood = blood_of_actor(victim);
    if (!blood.enabled) return;
    if (blood_mode_ < 1) return;
    const Vec3 position = vob_position(victim);
    sparks_.push_back(Spark{blood.emitter, position});
    if (blood_mode_ < 2) return;
    Vec3 direction = position;
    if (has_attacker && attacker == victim) {
        direction = Vec3{-position.x, -position.y, -position.z};
    } else if (has_attacker) {
        const Vec3 from = vob_position(attacker);
        direction = Vec3{position.x - from.x, position.y - from.y, position.z - from.z};
        const float l = length3(direction);
        if (l > 0) direction = Vec3{direction.x / l, direction.y / l, direction.z / l};
    }
    direction = Vec3{direction.x * blood.distance, direction.y * blood.distance, direction.z * blood.distance};
    const int32_t capped = std::min(damage, population_.blood_damage_max);
    const int32_t divisor = population_.blood_size_divisor != 0 ? population_.blood_size_divisor : 1;
    float size = float(capped) * blood.amount / float(divisor);
    const int spread = int(size * 0.1f);
    if (spread > 0) size += float(blood_rand() % spread);
    add_blood(victim, position, direction, size, blood.flow, blood.texture);
}

void NpcSimulation::finish_blood(uint32_t attacker, uint32_t victim) {
    if (victim >= scene_.actors.size()) return;
    const GuildBlood blood = blood_of_actor(attacker < scene_.actors.size() ? attacker : victim);
    add_blood(victim, vob_position(victim), Vec3{0, -kFinishDrop, 0}, kFinishSize, true, blood.texture);
}

void NpcSimulation::add_blood(uint32_t owner, const Vec3& position, const Vec3& ray, float size, bool flow,
                              const std::string& texture) {
    if (!light_ || size <= 0) return;
    Vec3 hit;
    Vec3 normal;
    MaterialGroup group = MaterialGroup::Undefined;
    const Vec3 end{position.x + ray.x, position.y + ray.y, position.z + ray.z};
    if (!light_->trace(position, end, hit, normal, false, nullptr, &group)) return;
    if (group == MaterialGroup::Water) return;
    Vec3 v{0, 1, 0};
    if (std::fabs(normal.y) >= kQuadAxisPole) v = std::fabs(normal.x) >= kQuadAxisPole ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    const float along = -(normal.x * v.x + normal.y * v.y + normal.z * v.z);
    v = Vec3{v.x + normal.x * along, v.y + normal.y * along, v.z + normal.z * along};
    const float vl = length3(v);
    if (vl <= 0) return;
    v = Vec3{v.x / vl, v.y / vl, v.z / vl};
    const Vec3 u{normal.z * v.y - normal.y * v.z, normal.x * v.z - normal.z * v.x, normal.y * v.x - normal.x * v.y};
    BloodMark mark;
    mark.quad.position = Vec3{hit.x + normal.x * kBloodLift, hit.y + normal.y * kBloodLift, hit.z + normal.z * kBloodLift};
    mark.quad.axis_u = Vec3{u.x * size, u.y * size, u.z * size};
    mark.quad.axis_v = Vec3{v.x * size, v.y * size, v.z * size};
    mark.texture = texture;
    mark.wall = std::fabs(normal.y) < kWallNormal;
    if (flow) {
        mark.scale = kFlowScale;
        mark.initial = kFlowScale;
    }
    BloodVob* vob = nullptr;
    for (auto it = blood_vobs_.rbegin(); it != blood_vobs_.rend(); ++it) {
        if (it->owner != owner) continue;
        if ((it->max_x - it->min_x) * (it->max_z - it->min_z) <= kBloodVobArea) vob = &*it;
        break;
    }
    if (!vob) {
        BloodVob fresh;
        fresh.owner = owner;
        fresh.min_x = fresh.max_x = mark.quad.position.x;
        fresh.min_z = fresh.max_z = mark.quad.position.z;
        blood_vobs_.push_back(std::move(fresh));
        vob = &blood_vobs_.back();
    }
    const float reach = size;
    vob->min_x = std::min(vob->min_x, mark.quad.position.x - reach);
    vob->max_x = std::max(vob->max_x, mark.quad.position.x + reach);
    vob->min_z = std::min(vob->min_z, mark.quad.position.z - reach);
    vob->max_z = std::max(vob->max_z, mark.quad.position.z + reach);
    vob->marks.push_back(std::move(mark));
}

void NpcSimulation::bleed_step(uint32_t actor, int32_t hitpoints, int32_t hitpoints_max, bool in_water) {
    if (blood_mode_ < 3 || actor >= scene_.actors.size() || hitpoints_max <= 0) {
        bleed_.erase(actor);
        return;
    }
    const float bleed = std::max(0.0f, 1.0f - float(hitpoints) / (float(hitpoints_max) * 0.5f));
    if (bleed <= 0 || in_water) return;
    const Actor& a = scene_.actors[actor];
    const Aabb& box = scene_.assets[a.asset].hierarchy.bbox;
    const float scale = box.max.x > box.min.x ? ((box.max.x - box.min.x) + (box.max.z - box.min.z)) * 0.5f * kBleedModelScale : 1.0f;
    Bleed& state = bleed_[actor];
    const Vec3 position = vob_position(actor);
    const float dx = position.x - state.last.x;
    const float dz = position.z - state.last.z;
    if (dx * dx + dz * dz <= state.threshold) return;
    const float size = (kBleedSize + float(blood_rand()) * kBleedSizeRandom) * std::max(bleed, kBleedMinimum) * scale;
    add_blood(actor, position, Vec3{0, -kBleedDrop, 0}, size, false, blood_of_actor(actor).texture);
    state.last = position;
    state.threshold = ((1.0f - bleed) * float(blood_rand()) * kBleedSpacingRandom + kBleedSpacing) * scale * scale;
}

void NpcSimulation::blood_step(float dt) {
    const float ms = std::max(dt, 0.0f) * 1000.0f;
    for (BloodVob& vob : blood_vobs_) {
        for (BloodMark& mark : vob.marks) {
            if (mark.scale <= 1.0f || mark.initial <= kFlowFloor) continue;
            const float f = (mark.scale - kFlowFloor) / (mark.initial - kFlowFloor) * kFlowSpeed;
            mark.scale = std::max(1.0f, mark.scale * (1.0f - ms * f * 0.001f));
        }
    }
    std::unordered_map<uint32_t, size_t> newer;
    for (size_t i = blood_vobs_.size(); i-- > 0;) {
        BloodVob& vob = blood_vobs_[i];
        if (newer[vob.owner]++ < kBloodVobsKept) continue;
        vob.alpha -= ms * kBloodFadePerMs;
    }
    std::erase_if(blood_vobs_, [](const BloodVob& vob) { return vob.alpha < 0; });
    if (blood_mode_ < 3) {
        bleed_.clear();
        return;
    }
    if (hero_ && hero_actor_ < scene_.actors.size()) {
        const HeroState state = hero_->status().state;
        const bool wet = state == HeroState::Swim || state == HeroState::Dive || hero_->status().gait == HeroGait::Wade;
        bleed_step(uint32_t(hero_actor_), hero_fighter_.attribute[AttrHitpoints], hero_fighter_.attribute[AttrHitpointsMax], wet);
    }
    for (const Agent& agent : agents_) {
        if (agent.dead || agent.removed || !agent.self) continue;
        bleed_step(agent.actor, vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints),
                   vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpointsMax), agent.water_level > 0);
    }
}

}
