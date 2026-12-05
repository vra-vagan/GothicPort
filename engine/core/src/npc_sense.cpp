#include "gp/npc_ai.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kViewAzimuth = 90.0f;
constexpr float kViewElevation = 90.0f;
constexpr float kLookAzimuth = 90.0f;
constexpr float kLookAzimuthSpan = 180.0f;
constexpr float kLookElevationSpan = 120.0f;
constexpr float kPointAzimuth = 90.0f;
constexpr float kPointElevation = 45.0f;
constexpr float kDefaultCenter = 90.0f;
constexpr float kSightHeight = 150.0f;
constexpr int32_t kSenseSee = 1;
constexpr int32_t kSenseSmell = 4;
constexpr float kStepNoiseInterval = 1.0f;
constexpr float kObserveSuspectInterval = 3.0f;
constexpr float kSectorProbeLift = 50.0f;
constexpr float kSectorProbeDrop = 1000.0f;

float distance3(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float yaw_of(const Transform& transform) { return std::atan2(transform.rotation[2], transform.rotation[8]); }

bool in_box(const Vec3& center, const Vec3& p, float range) {
    return std::fabs(p.x - center.x) <= range && std::fabs(p.y - center.y) <= range && std::fabs(p.z - center.z) <= range;
}

float wrap_angle(float angle) { return std::remainder(angle, 2.0f * kPi); }

}

float NpcSimulation::center_height(uint32_t actor) const {
    if (actor >= scene_.actors.size()) return kDefaultCenter;
    const Actor& body = scene_.actors[actor];
    const ModelHierarchy& hierarchy = scene_.assets[body.asset].hierarchy;
    const Aabb& box = hierarchy.collision_bbox;
    if (box.max.y < box.min.y) return kDefaultCenter;
    return (hierarchy.root_translation.y + (box.min.y + box.max.y) * 0.5f) * body.scale.y;
}

void NpcSimulation::angles_to(uint32_t from, uint32_t to, float& azimuth, float& elevation) const {
    const Actor& self = scene_.actors[from];
    const Vec3& p = self.transform.position;
    const Vec3& q = scene_.actors[to].transform.position;
    const float dx = q.x - p.x;
    const float dz = q.z - p.z;
    const float dy = (q.y + center_height(to)) - (p.y + center_height(from));
    azimuth = wrap_angle(std::atan2(dx, dz) - yaw_of(self.transform)) / kDegrees;
    elevation = std::atan2(dy, std::sqrt(dx * dx + dz * dz)) / kDegrees;
}

void NpcSimulation::angles_to_point(uint32_t from, const Vec3& point, float& azimuth, float& elevation) const {
    const Actor& self = scene_.actors[from];
    const Vec3& p = self.transform.position;
    const float dx = point.x - p.x;
    const float dz = point.z - p.z;
    const float dy = point.y - (p.y + center_height(from));
    azimuth = wrap_angle(std::atan2(dx, dz) - yaw_of(self.transform)) / kDegrees;
    elevation = std::atan2(dy, std::sqrt(dx * dx + dz * dz)) / kDegrees;
}

bool NpcSimulation::can_see(uint32_t from, uint32_t to, bool free_los) const {
    if (from >= scene_.actors.size() || to >= scene_.actors.size() || from == to) return false;
    const Vec3& p = scene_.actors[from].transform.position;
    const Vec3& q = scene_.actors[to].transform.position;
    float range = 2000.0f;
    if (DaedalusInstance* self = instance_of_actor(from)) range = float(vm_->get_int(*self, "C_NPC.SENSES_RANGE"));
    if (distance3(p, q) > range) return false;
    const Vec3 eye{p.x, p.y + kSightHeight, p.z};
    const Vec3 head{q.x, q.y + kSightHeight, q.z};
    if (light_ && light_->segment_hits(eye, head)) return false;
    if (collision_ && collision_->segment_hits(eye, head)) return false;
    if (free_los) return true;
    float azimuth = 0, elevation = 0;
    angles_to(from, to, azimuth, elevation);
    return std::fabs(azimuth) <= kViewAzimuth && std::fabs(elevation) <= kViewElevation;
}

bool NpcSimulation::can_see_point(uint32_t from, const Vec3& point, bool free_los) const {
    if (from >= scene_.actors.size()) return false;
    const Vec3& p = scene_.actors[from].transform.position;
    float range = 2000.0f;
    if (DaedalusInstance* self = instance_of_actor(from)) range = float(vm_->get_int(*self, "C_NPC.SENSES_RANGE"));
    if (distance3(p, point) > range) return false;
    const Vec3 eye{p.x, p.y + kSightHeight, p.z};
    if (light_ && light_->segment_hits(eye, point)) return false;
    if (collision_ && collision_->segment_hits(eye, point)) return false;
    if (free_los) return true;
    float azimuth = 0, elevation = 0;
    angles_to_point(from, point, azimuth, elevation);
    return std::fabs(azimuth) <= kViewAzimuth && std::fabs(elevation) <= kViewElevation;
}

bool NpcSimulation::hero_party(const Agent& agent) const {
    if (!agent.self) return false;
    const int32_t member = constant("AIV_PARTYMEMBER", -1);
    if (member >= 0 && vm_->get_int(*agent.self, "C_NPC.AIVAR", member) != 0) return true;
    const int32_t monster_member = agent.monster ? constant("AIV_MM_PARTYMEMBER", -1) : -1;
    return monster_member >= 0 && vm_->get_int(*agent.self, "C_NPC.AIVAR", monster_member) != 0;
}

bool NpcSimulation::can_sense(const Agent& agent, uint32_t target) const {
    if (!agent.self || target >= scene_.actors.size()) return false;
    if (hero_ignored_ && target == hero_actor_ && !hero_party(agent)) return false;
    const int32_t senses = vm_->get_int(*agent.self, "C_NPC.SENSES");
    const float range = float(vm_->get_int(*agent.self, "C_NPC.SENSES_RANGE"));
    if ((senses & kSenseSmell) &&
        distance3(scene_.actors[agent.actor].transform.position, scene_.actors[target].transform.position) <= range) {
        return true;
    }
    return (senses & kSenseSee) && can_see(agent.actor, target, false);
}

bool NpcSimulation::segment_blocked(const Vec3& from, const Vec3& to) const {
    return (light_ && light_->segment_hits(from, to)) || (collision_ && collision_->segment_hits(from, to));
}

bool NpcSimulation::segment_trace(const Vec3& from, const Vec3& to, Vec3& hit) const {
    bool found = false;
    Vec3 normal;
    if (light_ && light_->trace(from, to, hit, normal)) found = true;
    float fraction = 1;
    const Vec3 end = found ? hit : to;
    if (collision_ && collision_->first_hit(from, end, fraction)) {
        hit = Vec3{from.x + (end.x - from.x) * fraction, from.y + (end.y - from.y) * fraction, from.z + (end.z - from.z) * fraction};
        found = true;
    }
    return found;
}

bool NpcSimulation::can_sense_point(const Agent& agent, const Vec3& point) const {
    if (!agent.self) return false;
    const int32_t senses = vm_->get_int(*agent.self, "C_NPC.SENSES");
    const float range = float(vm_->get_int(*agent.self, "C_NPC.SENSES_RANGE"));
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    if (distance3(p, point) > range) return false;
    if (senses & kSenseSmell) return true;
    if ((senses & kSenseSee) == 0) return false;
    const Vec3 eye{p.x, p.y + kSightHeight, p.z};
    if (light_ && light_->segment_hits(eye, point)) return false;
    if (collision_ && collision_->segment_hits(eye, point)) return false;
    float azimuth = 0, elevation = 0;
    angles_to_point(agent.actor, point, azimuth, elevation);
    return std::fabs(azimuth) <= kViewAzimuth && std::fabs(elevation) <= kViewElevation;
}

bool NpcSimulation::free_hands(const Agent& agent) const {
    return (agent.body_state & bs_modifiers_) == 0 && (agent.body_state & bs_free_hands_) != 0;
}

void NpcSimulation::gesture_step(Agent& agent, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    const bool look_actor = agent.look_order != kNone && agent.look_order < scene_.actors.size();
    if ((look_actor || agent.look_at_spot) && free_hands(agent)) {
        float azimuth = 0, elevation = 0;
        if (look_actor) {
            agent.look_target = agent.look_order;
            angles_to(agent.actor, agent.look_order, azimuth, elevation);
        } else {
            angles_to_point(agent.actor, agent.look_spot, azimuth, elevation);
        }
        if (std::fabs(azimuth) >= kLookAzimuth) {
            aim_combine(actor.look, 0.5f, 0.5f);
        } else {
            aim_combine(actor.look, 0.5f + azimuth / kLookAzimuthSpan, 0.5f - elevation / kLookElevationSpan);
        }
    }
    advance_combine(actor.look, dt);
    const bool pointing = agent.point_at_spot || (agent.point_order != kNone && agent.point_order < scene_.actors.size());
    if (pointing) {
        if (!free_hands(agent)) {
            agent.point_order = kNone;
            agent.point_at_spot = false;
        } else {
            float azimuth = 0, elevation = 0;
            if (agent.point_at_spot) {
                angles_to_point(agent.actor, agent.point_spot, azimuth, elevation);
            } else {
                angles_to(agent.actor, agent.point_order, azimuth, elevation);
            }
            if (std::fabs(azimuth) <= kPointAzimuth && std::fabs(elevation) <= kPointElevation) {
                aim_combine(actor.point, 0.5f + azimuth / kPointAzimuth, 0.5f - elevation / kPointElevation);
            } else {
                stop_combine(actor.point);
            }
        }
    }
    advance_combine(actor.point, dt, agent.point_order != kNone || agent.point_at_spot);
}

void NpcSimulation::register_sense_externals() {
    DaedalusVm& vm = *vm_;
    vm.register_external("NPC_CANSEENPC", [this](DaedalusVm& v) {
        const uint32_t b = actor_of(v.pop_instance());
        const uint32_t a = actor_of(v.pop_instance());
        v.push_int(a != kNone && b != kNone && can_see(a, b, false) ? 1 : 0);
    });
    vm.register_external("NPC_CANSEENPCFREELOS", [this](DaedalusVm& v) {
        const uint32_t b = actor_of(v.pop_instance());
        const uint32_t a = actor_of(v.pop_instance());
        v.push_int(a != kNone && b != kNone && can_see(a, b, true) ? 1 : 0);
    });
    vm.register_external("AI_LOOKATNPC", [this](DaedalusVm& v) {
        const uint32_t other = actor_of(v.pop_instance());
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || other == kNone) return;
        Actor& actor = scene_.actors[agent->actor];
        if (!prepare_combine(scene_.assets[actor.asset], vfs_, "T_LOOK", actor.look)) return;
        if (agent->look_target != other) {
            agent->look_target = kNone;
            aim_combine(actor.look, 0.5f, 0.5f);
        }
        agent->look_order = other;
        agent->look_at_spot = false;
    });
    vm.register_external("AI_STOPLOOKAT", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::StopLookAt;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("NPC_GETLOOKATTARGET", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        v.push_instance(agent && agent->look_target != kNone ? instance_of_actor(agent->look_target) : nullptr);
    });
    vm.register_external("AI_POINTATNPC", [this](DaedalusVm& v) {
        const uint32_t other = actor_of(v.pop_instance());
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || other == kNone) return;
        Actor& actor = scene_.actors[agent->actor];
        if (!prepare_combine(scene_.assets[actor.asset], vfs_, "T_POINT", actor.point)) return;
        agent->point_order = other;
        agent->point_at_spot = false;
    });
    vm.register_external("AI_POINTAT", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        const auto spot = waypoint_positions_.find(name);
        if (!agent || spot == waypoint_positions_.end()) return;
        Actor& actor = scene_.actors[agent->actor];
        if (!prepare_combine(scene_.assets[actor.asset], vfs_, "T_POINT", actor.point)) return;
        agent->point_order = kNone;
        agent->point_at_spot = true;
        agent->point_spot = spot->second;
    });
    vm.register_external("AI_STOPPOINTAT", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::StopPointAt;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("WLD_ASSIGNROOMTOGUILD", [this](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        room_guilds_[to_upper_ascii(v.pop_string())] = guild;
    });
    vm.register_external("WLD_GETPLAYERPORTALGUILD", [this](DaedalusVm& v) {
        const int32_t guild = room_guild(hero_sector_);
        v.push_int(guild < 0 ? 0 : guild);
    });
    vm.register_external("WLD_GETFORMERPLAYERPORTALGUILD", [this](DaedalusVm& v) {
        const int32_t guild = room_guild(former_sector_);
        v.push_int(guild < 0 ? 0 : guild);
    });
    vm.register_external("NPC_GETPORTALGUILD", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        v.push_int(actor == kNone ? -1 : room_guild(sector_of(actor)));
    });
    vm.register_external("NPC_ISINPLAYERSROOM", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        const int32_t player = hero_actor_ == kNoHero ? -1 : sector_of(static_cast<uint32_t>(hero_actor_));
        v.push_int(actor != kNone && sector_of(actor) == player ? 1 : 0);
    });
    vm.register_external("NPC_OWNEDBYNPC", [](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        DaedalusInstance* item = v.pop_instance();
        v.push_int(npc && item && v.get_int(*item, "C_ITEM.OWNER") == static_cast<int32_t>(npc->symbol) ? 1 : 0);
    });
    vm.register_external("NPC_OWNEDBYGUILD", [](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        DaedalusInstance* item = v.pop_instance();
        v.push_int(item && v.get_int(*item, "C_ITEM.OWNERGUILD") == guild ? 1 : 0);
    });
    vm.register_external("HLP_ISITEM", [](DaedalusVm& v) {
        const int32_t symbol = v.pop_int();
        DaedalusInstance* item = v.pop_instance();
        v.push_int(item && static_cast<int32_t>(item->symbol) == symbol ? 1 : 0);
    });
    vm.register_external("AI_DODGE", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::Dodge;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("NPC_CANSEESOURCE", [this](DaedalusVm& v) {
        const uint32_t self = actor_of(v.pop_instance());
        v.push_int(self != kNone && sound_source_ != kNone && can_see(self, sound_source_, false) ? 1 : 0);
    });
    vm.register_external("NPC_WASINSTATE", [this](DaedalusVm& v) {
        const int32_t state = v.pop_int();
        Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && agent->last_state >= 0 && agent->last_state == state ? 1 : 0);
    });
    vm.register_external("NPC_REFUSETALK", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        v.push_int(actor < refuse_talk_.size() && refuse_talk_[actor] > 0 ? 1 : 0);
    });
    vm.register_external("NPC_SETREFUSETALK", [this](DaedalusVm& v) {
        const int32_t seconds = v.pop_int();
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor < refuse_talk_.size()) refuse_talk_[actor] = float(std::max(0, seconds));
    });
}

void NpcSimulation::sound_perception(int32_t perception, uint32_t source, const Vec3& at, uint32_t other,
                                     uint32_t victim) {
    if (perception < 0) return;
    const bool about_hero = hero_ignored_ && (source == hero_actor_ || other == hero_actor_);
    const float range =
        size_t(perception) < perception_ranges_.size() ? perception_ranges_[size_t(perception)] : kPerceptionRange;
    const uint32_t saved = sound_source_;
    sound_source_ = source;
    for (Agent& agent : agents_) {
        if (agent.actor == source || agent.dead || agent.removed || !agent.active || !agent.self) continue;
        if (about_hero && !hero_party(agent)) continue;
        if (size_t(perception) >= agent.perceptions.size() || agent.perceptions[size_t(perception)] <= 0) continue;
        if (!in_box(at, scene_.actors[agent.actor].transform.position, range)) continue;
        sound_sources_[agent.actor] = source;
        send_perception(agent, perception, other, victim);
    }
    sound_source_ = saved;
}

void NpcSimulation::item_landed(int32_t owner) {
    if (owner < 0 || size_t(owner) >= scene_.actors.size()) return;
    const uint32_t source = uint32_t(owner);
    sound_perception(perc_quiet_sound_, source, scene_.actors[source].transform.position, source, kNone);
}

void NpcSimulation::passive_perception(int32_t perception, uint32_t sender, uint32_t other, uint32_t victim) {
    if (perception < 0 || sender >= scene_.actors.size()) return;
    const bool about_hero = hero_ignored_ && (sender == hero_actor_ || other == hero_actor_);
    const float range =
        size_t(perception) < perception_ranges_.size() ? perception_ranges_[size_t(perception)] : kPerceptionRange;
    const Vec3 origin = scene_.actors[sender].transform.position;
    for (Agent& agent : agents_) {
        if (agent.actor == sender || agent.dead || agent.removed || !agent.active) continue;
        if (about_hero && !hero_party(agent)) continue;
        if (!in_box(origin, scene_.actors[agent.actor].transform.position, range)) continue;
        send_perception(agent, perception, other, victim);
    }
}

int32_t NpcSimulation::sector_of(uint32_t actor) const {
    if (actor >= scene_.actors.size() || sectors_.empty() || !light_) return -1;
    const Vec3& p = scene_.actors[actor].transform.position;
    const std::string* material = light_->ground_material(Vec3{p.x, p.y + kSectorProbeLift, p.z}, kSectorProbeDrop);
    if (!material) return -1;
    if (const auto cached = material_sectors_.find(material); cached != material_sectors_.end()) return cached->second;
    int32_t found = -1;
    size_t length = 0;
    const std::string& name = *material;
    if (name.size() > 3 && name[0] == 'S' && name[1] == ':') {
        for (size_t i = 0; i < sectors_.size(); ++i) {
            const std::string& sector = sectors_[i];
            if (sector.size() <= length || name.size() <= sector.size() + 2) continue;
            if (name.compare(2, sector.size(), sector) != 0 || name[2 + sector.size()] != '_') continue;
            found = int32_t(i);
            length = sector.size();
        }
    }
    material_sectors_.emplace(material, found);
    return found;
}

std::string NpcSimulation::sector_name(int32_t sector) const {
    return sector >= 0 && size_t(sector) < sectors_.size() ? sectors_[size_t(sector)] : std::string();
}

int32_t NpcSimulation::room_guild(int32_t sector) const {
    if (sector < 0 || size_t(sector) >= sectors_.size()) return -1;
    const auto room = room_guilds_.find(sectors_[size_t(sector)]);
    return room == room_guilds_.end() ? -1 : room->second;
}

void NpcSimulation::hero_room_step() {
    if (hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    const int32_t sector = sector_of(hero);
    if (hero_sector_ == -2) {
        hero_sector_ = sector;
        return;
    }
    if (sector == hero_sector_) return;
    former_sector_ = hero_sector_;
    hero_sector_ = sector;
    passive_perception(perc_enter_room_, hero, hero, kNone);
}

void NpcSimulation::hero_weapon_step() {
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    const WeaponMode weapon = hero_->weapon();
    const bool drawn = weapon != WeaponMode::None && hero_weapon_seen_ == WeaponMode::None;
    const bool removed = weapon == WeaponMode::None && hero_weapon_seen_ != WeaponMode::None;
    hero_weapon_seen_ = weapon;
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    if (drawn) passive_perception(perc_draw_weapon_, hero, hero, kNone);
    if (removed) passive_perception(perc_remove_weapon_, hero, hero, kNone);
}

void NpcSimulation::hero_observe_step() {
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    const HeroStatus& status = hero_->status();
    if (status.state == HeroState::Move || status.state == HeroState::Backward) {
        hero_went_ = true;
        return;
    }
    if (!hero_went_ || status.state != HeroState::Stand) return;
    hero_went_ = false;
    if (status.gait == HeroGait::Sneak) return;
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    passive_perception(perc_observe_intruder_, hero, hero, kNone);
}

void NpcSimulation::others_damage(uint32_t victim, uint32_t attacker) {
    if (victim >= scene_.actors.size()) return;
    passive_perception(perc_others_damage_, victim, attacker, victim);
}

void NpcSimulation::hero_took_item(int32_t item, bool dropped) {
    if (hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size() || item < 0 ||
        size_t(item) >= script_->symbols.size()) {
        return;
    }
    DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(item));
    if (!instance) instance = vm_->init_instance(static_cast<uint32_t>(item));
    if (!instance) return;
    const int32_t flags = vm_->get_int(*instance, "C_ITEM.FLAGS");
    vm_->set_int(*instance, "C_ITEM.FLAGS", dropped ? flags | item_dropped_flag_ : flags & ~item_dropped_flag_);
    DaedalusInstance* const saved = vm_->global_instance("ITEM");
    vm_->set_global_instance("ITEM", instance);
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    passive_perception(perc_theft_, hero, hero, kNone);
    vm_->set_global_instance("ITEM", saved);
    vm_->set_int(*instance, "C_ITEM.FLAGS", flags);
}

bool NpcSimulation::hero_talks_to(size_t index) {
    if (index >= agents_.size() || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return false;
    Agent& agent = agents_[index];
    if (agent.dead) return false;
    if (hero_ && hero_->status().gait == HeroGait::Sneak) return false;
    const float distance = distance3(scene_.actors[hero_actor_].transform.position, scene_.actors[agent.actor].transform.position);
    auto in_range = [&](int32_t perception) {
        if (perception < 0 || size_t(perception) >= agent.perceptions.size() || agent.perceptions[size_t(perception)] <= 0) {
            return false;
        }
        const float range =
            size_t(perception) < perception_ranges_.size() ? perception_ranges_[size_t(perception)] : kPerceptionRange;
        return distance <= range;
    };
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    if (in_range(perc_assess_talk_)) return send_perception(agent, perc_assess_talk_, hero, agent.actor);
    if (in_range(perc_assess_call_)) return send_perception(agent, perc_assess_call_, hero, agent.actor);
    return false;
}

void NpcSimulation::mob_used(uint32_t actor, uint32_t) {
    if (hero_actor_ == kNoHero || actor != hero_actor_) return;
    passive_perception(perc_use_mob_, actor, actor, kNone);
}

void NpcSimulation::hero_noise_step(float dt) {
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    const HeroStatus& status = hero_->status();
    const bool moving = status.state == HeroState::Move || status.state == HeroState::Backward ||
                        status.state == HeroState::Strafe;
    const bool sneaking = status.gait == HeroGait::Sneak;
    if (sneaking && !hero_was_sneaking_) hero_observe_suspect_ = kObserveSuspectInterval;
    hero_was_sneaking_ = sneaking;
    if (sneaking && status.state != HeroState::Stand) {
        hero_observe_suspect_ += dt;
        if (hero_observe_suspect_ >= kObserveSuspectInterval) {
            hero_observe_suspect_ -= kObserveSuspectInterval;
            const uint32_t hero = static_cast<uint32_t>(hero_actor_);
            passive_perception(perc_observe_suspect_, hero, hero, kNone);
        }
    }
    if (!moving || sneaking) return;
    hero_step_noise_ += dt;
    if (hero_step_noise_ < kStepNoiseInterval) return;
    hero_step_noise_ -= kStepNoiseInterval;
    const uint32_t hero = static_cast<uint32_t>(hero_actor_);
    sound_perception(perc_quiet_sound_, hero, scene_.actors[hero].transform.position, hero, hero);
}

std::string NpcSimulation::agent_state(size_t agent) const {
    if (agent >= agents_.size() || agents_[agent].state < 0) return {};
    return script_->symbols[size_t(agents_[agent].state)].name;
}

uint32_t NpcSimulation::agent_look_target(size_t agent) const {
    return agent < agents_.size() ? agents_[agent].look_target : kNone;
}

bool NpcSimulation::agent_pointing(size_t agent) const {
    return agent < agents_.size() && scene_.actors[agents_[agent].actor].point.weight > 0;
}

bool NpcSimulation::sees(size_t agent, uint32_t actor) const {
    return agent < agents_.size() && can_sense(agents_[agent], actor);
}

}
