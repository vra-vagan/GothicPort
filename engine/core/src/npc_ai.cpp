#include "gp/npc_ai.h"

#include "gp/animation.h"
#include "gp/binary_reader.h"
#include "gp/char_collision.h"
#include "gp/dialogue.h"
#include "gp/face.h"
#include "gp/game_state.h"
#include "gp/ikarus_memory.h"
#include "gp/interaction.h"
#include "gp/script_libraries.h"
#include "gp/inventory.h"
#include "gp/visual_fx.h"
#include "gp/model.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace gp {

namespace {

constexpr uint32_t kVobTrafoOffset = 60;

constexpr float kMinutesPerDay = 24.0f * 60.0f;
constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kDefaultTurnSpeed = 240.0f;
constexpr float kSpotRange = 700.0f;
constexpr float kOnSpotRange = 100.0f;
constexpr float kSpotBoxSide = 50.0f;
constexpr float kSpotBoxHeight = 100.0f;
constexpr float kSpotReserve = 30.0f;
constexpr float kAlignSpotRange = 100.0f;
constexpr float kMobBox = 500.0f;
constexpr float kFaceTolerance = 3.0f * kDegrees;
constexpr int32_t kStandUpGuild = 33;
constexpr float kGridCell = 400.0f;
constexpr float kSearchCell = 1500.0f;
constexpr float kHeightTolerance = 150.0f;
constexpr float kMinRadius = 25.0f;
constexpr float kKneeHeight = 40.0f;
constexpr float kChestHeight = 120.0f;
constexpr float kEquipmentCheck = 0.25f;
constexpr float kWaterSolid = 999999.0f;
constexpr float kSwimFloorReach = 3000.0f;
constexpr float kModelSizeBase = 280.0f;
constexpr float kModelSizeFootprint = 0.8f;
constexpr float kNoModelSize = 1000.0f;
constexpr float kDefaultKnee = 50.0f;
constexpr float kDefaultChest = 151.0f;
constexpr float kSwimSurfaceProbe = 100.0f;
constexpr float kSwimExitStep = 10.0f;
constexpr float kFarDistance = 999999.0f;
constexpr float kRainingWeight = 0.3f;
constexpr const char* kTalkFace = "VISEME";
constexpr int kMessagesPerFrame = 8;
constexpr int32_t kBodyStateInterruptable = 0x8000;
constexpr float kFloorProbe = 100.0f;
constexpr float kFloorReach = 200.0f;
constexpr int32_t kBodyStateFlags = 0xBF80;
constexpr float kDodgeSpace = 100.0f;
constexpr float kSlotSightShare = 0.95f;
constexpr float kJumpGiveUp = 15.0f;
constexpr float kStatePerceptionTime = 5.0f;
constexpr int32_t kGuildNeverRemoved = 0x2f;
constexpr float kSpawnInsertTime = 1000.0f;
constexpr float kSpawnSleeperFactor = 2.0f;
constexpr float kRespawnHour = 250000.0f;
constexpr float kTakeOffset = 100.0f;
constexpr float kTakeScale = 0.005f;
constexpr float kRoutineSpeed = 0.5f;
constexpr float kPlaceLift = 50.0f;
constexpr float kSearchNpcStep = 100.0f;
constexpr float kSearchNpcGrowth = 1.5f;
constexpr int kSearchNpcRounds = 6;
constexpr float kSearchNpcDrop = 1000.0f;
constexpr float kSearchNpcLift = 4.0f;
constexpr float kSearchNpcHeight = 180.0f;
constexpr int32_t kRefreshMunition = 50;
constexpr int kUseLeaving = 4;

float distance_xz(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

float distance3(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::array<float, 9> yaw_rotation(float yaw) {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {c, 0, s, 0, 1, 0, -s, 0, c};
}

float yaw_of(const Transform& transform) { return std::atan2(transform.rotation[2], transform.rotation[8]); }

float wrap_angle(float angle) { return std::remainder(angle, 2.0f * kPi); }

int64_t grid_key(int64_t x, int64_t z) { return (x << 32) ^ (z & 0xFFFFFFFF); }

int64_t grid_coord(float v) { return static_cast<int64_t>(std::floor(v / kGridCell)); }

int64_t search_coord(float v) { return static_cast<int64_t>(std::floor(v / kSearchCell)); }

int64_t search_key(const Vec3& p) { return grid_key(search_coord(p.x), search_coord(p.z)); }

template <typename F>
void for_each_search(const std::unordered_map<int64_t, std::vector<uint32_t>>& grid, const Vec3& p, F&& visit) {
    const int64_t cx = search_coord(p.x);
    const int64_t cz = search_coord(p.z);
    for (int64_t dz = -1; dz <= 1; ++dz) {
        for (int64_t dx = -1; dx <= 1; ++dx) {
            const auto it = grid.find(grid_key(cx + dx, cz + dz));
            if (it == grid.end()) continue;
            for (uint32_t index : it->second) visit(index);
        }
    }
}

template <typename F>
void for_each_near(const std::unordered_map<int64_t, std::vector<uint32_t>>& grid, const Vec3& p, F&& visit) {
    const int64_t cx = grid_coord(p.x);
    const int64_t cz = grid_coord(p.z);
    for (int64_t dz = -1; dz <= 1; ++dz) {
        for (int64_t dx = -1; dx <= 1; ++dx) {
            const auto it = grid.find(grid_key(cx + dx, cz + dz));
            if (it == grid.end()) continue;
            for (uint32_t index : it->second) visit(index);
        }
    }
}

float collision_radius(const ActorAsset& asset, const Vec3& scale) {
    const Aabb& box = asset.hierarchy.collision_bbox;
    if (box.max.x < box.min.x) return kMinRadius;
    const float half_width = (box.max.x - box.min.x) * 0.5f;
    const float half_depth = (box.max.z - box.min.z) * 0.5f;
    return std::max(kMinRadius, std::max(half_width, half_depth) * std::max(scale.x, scale.z));
}

int32_t first_animation(ActorAsset& asset, const Vfs& vfs, std::initializer_list<const char*> names) {
    for (const char* name : names) {
        const int32_t index = asset.ensure_animation(vfs, name);
        if (index >= 0) return index;
    }
    return -1;
}

std::string scheme_of(const std::string& visual) {
    std::string upper = to_upper_ascii(visual);
    if (const auto dot = upper.rfind('.'); dot != std::string::npos) upper.resize(dot);
    if (const auto bar = upper.find('_'); bar != std::string::npos) upper.resize(bar);
    return upper;
}

std::string base_scheme(const std::string& scheme) {
    for (const char* suffix : {"_FRONT", "_BACK"}) {
        if (scheme.ends_with(suffix)) return scheme.substr(0, scheme.size() - std::strlen(suffix));
    }
    return scheme;
}

std::string state_name(int state) { return state < 0 ? std::string("STAND") : "S" + std::to_string(state); }

Vec3 rotate(const std::array<float, 9>& r, const Vec3& v) {
    return Vec3{r[0] * v.x + r[1] * v.y + r[2] * v.z, r[3] * v.x + r[4] * v.y + r[5] * v.z,
                r[6] * v.x + r[7] * v.y + r[8] * v.z};
}

float wav_seconds(std::span<const std::byte> data) {
    BinaryReader r(data);
    if (data.size() < 12) return 0;
    r.skip(12);
    uint32_t byte_rate = 0;
    while (r.remaining() >= 8) {
        const uint32_t id = r.u32();
        const uint32_t size = r.u32();
        if (id == 0x20746D66u && size >= 12) {
            r.skip(8);
            byte_rate = r.u32();
            r.skip(size - 12);
        } else if (id == 0x61746164u) {
            return byte_rate > 0 ? float(size) / float(byte_rate) : 0;
        } else {
            r.skip(std::min<size_t>(size + (size & 1), r.remaining()));
        }
    }
    return 0;
}

}

NpcSimulation::NpcSimulation(std::shared_ptr<const DaedalusScript> script, std::unique_ptr<DaedalusVm> vm,
                             Population population, std::vector<size_t> actor_npcs, const World& world,
                             const Vfs& vfs, ActorScene& scene, float minutes_of_day,
                             std::shared_ptr<const StaticLight> ground)
    : script_(std::move(script)),
      vm_(std::move(vm)),
      population_(std::move(population)),
      vfs_(vfs),
      scene_(scene),
      navigator_(world),
      light_(ground ? std::move(ground) : std::make_shared<const StaticLight>(world.mesh)),
      minutes_(std::fmod(minutes_of_day, kMinutesPerDay)) {
    vm_->libraries().set_npcs([this](std::vector<DaedalusInstance*>& out) {
        if (DaedalusInstance* player = player_instance()) out.push_back(player);
        for (const Agent& agent : agents_) {
            if (agent.removed || !agent.self || (!agent.active && !agent.controlled)) continue;
            out.push_back(agent.self);
        }
    });
    bs_stand_ = constant("BS_STAND", 98304);
    bs_swim_ = constant("BS_SWIM", 5);
    bs_walk_ = constant("BS_WALK", 32769);
    bs_sneak_ = constant("BS_SNEAK", 32770);
    bs_run_ = constant("BS_RUN", 3);
    bs_sit_ = constant("BS_SIT", 65547);
    bs_lie_ = constant("BS_LIE", 12);
    bs_item_ = constant("BS_ITEMINTERACT", 32782);
    bs_mob_ = constant("BS_MOBINTERACT_INTERRUPT", 32784);
    loop_end_ = constant("LOOP_END", 1);
    bs_free_hands_ = constant("BS_FLAG_FREEHANDS", 65536);
    bs_modifiers_ = 0;
    for (const char* name : {"BS_MOD_HIDDEN", "BS_MOD_DRUNK", "BS_MOD_NUTS", "BS_MOD_BURNING", "BS_MOD_CONTROLLED",
                             "BS_MOD_TRANSFORMED", "BS_MOD_CONTROLLING"}) {
        bs_modifiers_ |= constant(name, 0);
    }
    if (bs_modifiers_ == 0) bs_modifiers_ = 0x3F80;
    bs_climb_ = constant("BS_CLIMB", 32777);
    bs_mob_hard_ = constant("BS_MOBINTERACT", 15);
    auto mob_list = [this](const char* name) {
        std::vector<std::string> out;
        const int32_t symbol = script_->index_of(name);
        if (symbol < 0 || script_->symbols[symbol].strings.empty()) return out;
        const std::string& text = script_->symbols[symbol].strings[0];
        size_t begin = 0;
        while (begin <= text.size()) {
            const size_t comma = text.find(',', begin);
            const size_t end = comma == std::string::npos ? text.size() : comma;
            std::string item = text.substr(begin, end - begin);
            const size_t first = item.find_first_not_of(" \t");
            const size_t last = item.find_last_not_of(" \t");
            if (first != std::string::npos) out.push_back(to_upper_ascii(item.substr(first, last - first + 1)));
            if (comma == std::string::npos) break;
            begin = comma + 1;
        }
        return out;
    };
    mob_sit_ = mob_list("MOB_SIT");
    mob_lie_ = mob_list("MOB_LIE");
    mob_climb_ = mob_list("MOB_CLIMB");
    mob_hard_ = mob_list("MOB_NOTINTERRUPTABLE");

    for (const Waypoint& waypoint : world.waypoints) {
        waypoint_positions_[waypoint.name] = waypoint.position;
        waypoint_yaws_[waypoint.name] = std::atan2(waypoint.direction.x, waypoint.direction.z);
    }
    struct SlotNode {
        Vec3 position;
        Vec3 direction;
        std::string suffix;
        bool distance = false;
    };
    std::unordered_map<std::string, std::vector<SlotNode>> slot_cache;
    for (const Vob& vob : world.vobs) {
        const std::string name = to_upper_ascii(vob.name);
        const Vec3 forward = vob.transform.forward();
        if (!name.empty()) {
            waypoint_positions_.try_emplace(name, vob.transform.position);
            waypoint_yaws_.try_emplace(name, std::atan2(forward.x, forward.z));
        }
        if (vob.class_name.starts_with("zCVobSpot")) {
            spot_grid_[search_key(vob.transform.position)].push_back(static_cast<uint32_t>(spots_.size()));
            spots_.push_back(Spot{name, vob.transform.position, std::atan2(forward.x, forward.z)});
            continue;
        }
        const bool any_mob = vob.class_name.starts_with("oCMob") || vob.class_name.starts_with("oCMOB");
        if (any_mob) mob_by_vob_[size_t(&vob - world.vobs.data())] = -1;
        if (vob.class_name.starts_with("zCVobStair")) stairs_.insert(size_t(&vob - world.vobs.data()));
        if (!vob.class_name.starts_with("oCMob") || vob.visual.empty()) continue;
        const std::string visual = to_upper_ascii(vob.visual);
        auto cached = slot_cache.find(visual);
        if (cached == slot_cache.end()) {
            std::vector<SlotNode> nodes;
            std::string stem = visual;
            if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
            for (const char* ext : {".MDL", ".MDH"}) {
                ModelHierarchy hierarchy;
                const auto data = vfs.read(stem + ext);
                if (data.empty() || !parse_model_chunks(data, &hierarchy, nullptr)) continue;
                const auto pose = rest_pose(hierarchy, false);
                for (size_t n = 0; n < hierarchy.nodes.size(); ++n) {
                    const std::string& node = hierarchy.nodes[n].name;
                    if (!node.starts_with("ZS_POS")) continue;
                    const auto& m = pose[n].m;
                    std::string suffix;
                    if (node.find("_FRONT") != std::string::npos) suffix = "_FRONT";
                    if (node.find("_BACK") != std::string::npos) suffix = "_BACK";
                    nodes.push_back(SlotNode{Vec3{m[3], m[7], m[11]}, Vec3{m[2], m[6], m[10]}, suffix,
                                             node.find("DIST") != std::string::npos});
                }
                break;
            }
            cached = slot_cache.emplace(visual, std::move(nodes)).first;
        }
        Mob mob;
        mob.scheme = scheme_of(visual);
        mob.vob = size_t(&vob - world.vobs.data());
        mob.position = vob.transform.position;
        mob.door = vob.class_name.starts_with("oCMobDoor");
        if (!vob.use_with_item.empty()) mob.item = item_symbol(vob.use_with_item);
        const auto mob_index = static_cast<uint32_t>(mobs_.size());
        auto add_slot = [&](const Vec3& position, const Vec3& direction, const std::string& suffix, bool distance) {
            mob.slots.push_back(static_cast<uint32_t>(slots_.size()));
            slots_.push_back(MobSlot{mob_index, position, std::atan2(direction.x, direction.z), mob.scheme + suffix, -1, -1,
                                     distance});
        };
        if (cached->second.empty()) {
            add_slot(vob.transform.position, forward, "", false);
        } else {
            for (const SlotNode& node : cached->second) {
                const Vec3 offset = rotate(vob.transform.rotation, node.position);
                const Vec3 position{vob.transform.position.x + offset.x, vob.transform.position.y + offset.y,
                                    vob.transform.position.z + offset.z};
                add_slot(position, rotate(vob.transform.rotation, node.direction), node.suffix, node.distance);
            }
        }
        mob_by_vob_[mob.vob] = int32_t(mobs_.size());
        mob_grid_[search_key(mob.position)].push_back(static_cast<uint32_t>(mobs_.size()));
        mobs_.push_back(std::move(mob));
    }

    const int start = static_cast<int>(minutes_);
    for (uint32_t actor_index = 0; actor_index < actor_npcs.size() && actor_index < scene_.actors.size(); ++actor_index) {
        if (actor_npcs[actor_index] == population_.hero) {
            hero_actor_ = actor_index;
            continue;
        }
        add_agent(actor_index, actor_npcs[actor_index], start);
    }
    refuse_talk_.assign(scene_.actors.size(), 0.0f);
    sectors_ = world.sectors;
    for (const RoomAssignment& room : population_.rooms) room_guilds_[room.name] = room.guild;
    register_externals();
    register_fight_externals();
    register_magic_externals();
    register_sense_externals();
    register_news_externals();
    register_gothic1_externals();
    set_object_routines(population_.object_routines);
    for (const RoomOwner& owner : population_.room_owners) room_owners_[owner.name] = owner.npc;
    fight_setup();
}

void NpcSimulation::add_agent(uint32_t actor_index, size_t npc_index, int start) {
    Agent agent;
    agent.actor = actor_index;
    agent.npc = npc_index;
    const Npc& npc = population_.npcs[agent.npc];
    agent.self = npc.script_instance;
    Actor& actor = scene_.actors[actor_index];
    ActorAsset& asset = scene_.assets[actor.asset];
    agent.monster = npc.routine.empty() && asset.model != "HUMANS";
    init_agent_animations(agent);
    agent.radius = collision_radius(asset, actor.scale);
    agent.yaw = yaw_of(actor.transform);
    agent.body_state = bs_stand_;
    if (const RoutineEntry* entry = active_routine(npc, start)) {
        agent.routine = static_cast<int>(entry - npc.routine.data());
        if (agent.self) vm_->set_string(*agent.self, "C_NPC.WP", entry->waypoint);
    }
    actor.transform.position = free_position(agent, actor.transform.position);
    agent.home = actor.transform.position;
    actor.hidden = true;
    actor.animation = static_cast<uint32_t>(agent.stand_walk);
    if (agent.self) agent_index_[agent.self] = static_cast<uint32_t>(agents_.size());
    agents_.push_back(std::move(agent));
    const Vec3& p = actor.transform.position;
    grid_[grid_key(grid_coord(p.x), grid_coord(p.z))].push_back(static_cast<uint32_t>(agents_.size() - 1));
}

void NpcSimulation::init_agent_animations(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    const Npc& npc = population_.npcs[agent.npc];
    agent.walk = first_animation(asset, vfs_, {"S_WALKL", "S_FISTWALKL"});
    agent.run = first_animation(asset, vfs_, {"S_RUNL", "S_FISTRUNL"});
    if (agent.walk < 0) agent.walk = agent.run;
    if (agent.run < 0) agent.run = agent.walk;
    agent.stand_walk = std::max(0, first_animation(asset, vfs_, {"S_WALK", "S_FISTWALK", "S_RUN", "S_FISTRUN"}));
    agent.stand_run = std::max(0, first_animation(asset, vfs_, {"S_RUN", "S_FISTRUN", "S_WALK", "S_FISTWALK"}));
    agent.turn_left =
        first_animation(asset, vfs_, {"T_RUNTURNL", "T_FISTRUNTURNL", "T_FISTWALKTURNL", "T_WALKTURNL"});
    agent.turn_right =
        first_animation(asset, vfs_, {"T_RUNTURNR", "T_FISTRUNTURNR", "T_FISTWALKTURNR", "T_WALKTURNR"});
    if (agent.walk >= 0) agent.walk_speed = root_motion_speed(asset.animations[agent.walk]) * actor.scale.z;
    if (agent.run >= 0) agent.run_speed = root_motion_speed(asset.animations[agent.run]) * actor.scale.z;
    agent.walk_gait = gait(asset, agent.stand_walk, agent.walk, actor.scale.z);
    agent.run_gait = gait(asset, agent.stand_run, agent.run, actor.scale.z);
    agent.wade = asset.ensure_animation(vfs_, "S_WALKWL");
    agent.wade_speed = agent.wade >= 0 ? root_motion_speed(asset.animations[agent.wade]) * actor.scale.z : 0;
    const int32_t wade_stand = asset.ensure_animation(vfs_, "S_WALK");
    agent.wade_gait = gait(asset, wade_stand >= 0 ? wade_stand : agent.stand_walk, agent.wade, actor.scale.z);
    agent.jump_ani = -2;
    agent.stopping = -1;
    agent.swim = -2;
    agent.swim_idle = asset.ensure_animation(vfs_, "S_SWIM");
    const float turn_speed = population_.turn_speed_of(npc);
    agent.turn_speed = (turn_speed > 0 ? turn_speed : kDefaultTurnSpeed) * kDegrees;
}

void NpcSimulation::swap_asset(uint32_t actor_index, int64_t asset_index) {
    if (actor_index >= scene_.actors.size() || asset_index < 0 || size_t(asset_index) >= scene_.assets.size()) return;
    Actor& actor = scene_.actors[actor_index];
    if (actor.asset == uint32_t(asset_index)) return;
    const uint32_t old_index = actor.asset;
    const ActorAsset& old = scene_.assets[old_index];
    const std::string current = actor.animation < old.animations.size() ? old.animations[actor.animation].name : "";
    actor.asset = uint32_t(asset_index);
    ActorAsset& asset = scene_.assets[actor.asset];
    const bool shared = asset.animations.same(old.animations);
    actor.materials.clear();
    if (const Npc* npc = npc_of_actor(actor_index)) dress_npc(scene_, vfs_, npc->visual, actor);
    const int32_t same = shared ? int32_t(actor.animation) : current.empty() ? -1 : asset.ensure_animation(vfs_, current);
    if (!shared) {
        actor.overlay = -1;
        actor.look = ActorCombine{};
        actor.point = ActorCombine{};
        actor.body = ActorRowCombine{};
        actor.fades.clear();
        actor.overlay_fades.clear();
        actor.frozen.clear();
        actor.base_under_overlay.clear();
        actor.animation = same >= 0 ? uint32_t(same) : 0;
    }
    if (actor_index == hero_actor_) {
        if (!shared && hero_rebind_) hero_rebind_();
        return;
    }
    const auto moved = [&](int32_t index) {
        const ActorAsset& from = scene_.assets[old_index];
        if (index < 0 || size_t(index) >= from.animations.size()) return -1;
        const std::string name = from.animations[size_t(index)].name;
        return scene_.assets[actor.asset].ensure_animation(vfs_, name);
    };
    for (Agent& agent : agents_) {
        if (agent.actor != actor_index) continue;
        const int32_t loop = moved(agent.base_loop);
        agent.attack_animation = moved(agent.attack_animation);
        if (agent.attack_animation < 0) agent.attack = AttackTiming{};
        agent.fight_ani = moved(agent.fight_ani);
        for (Message& message : agent.queue) {
            if (message.stage < 1) continue;
            switch (message.kind) {
                case Ai::DrawWeapon:
                    if (message.other != kNone) {
                        const int32_t index = moved(int32_t(message.other));
                        message.other = index >= 0 ? uint32_t(index) : kNone;
                    }
                    break;
                case Ai::StandUp:
                case Ai::PlayAni:
                case Ai::Dodge:
                    message.a = moved(message.a);
                    break;
                case Ai::WhirlAround:
                    message.a = moved(message.a);
                    message.b = moved(message.b);
                    break;
                case Ai::TakeItem:
                case Ai::DropItem:
                case Ai::FinishingMove:
                    message.b = moved(message.b);
                    break;
                default: break;
            }
        }
        init_agent_animations(agent);
        agent.belt_emptied = -1;
        actor.hidden_node = -1;
        const WeaponMode mode = agent.weapon;
        agent.weapon = WeaponMode::None;
        if (mode != WeaponMode::None) set_fight_mode(agent, mode);
        agent.base_loop = loop;
        if (same < 0) play_stand(agent);
    }
}

void NpcSimulation::apply_overlay(DaedalusInstance* instance, const std::string& name, bool add) {
    Npc* npc = npc_of_instance(instance);
    if (!npc) return;
    const std::string overlay = name.substr(0, name.rfind('.') == std::string::npos ? name.size() : name.rfind('.'));
    auto& list = npc->visual.overlays;
    const auto found = std::find(list.begin(), list.end(), overlay);
    if (add == (found != list.end())) return;
    if (add) {
        list.push_back(overlay);
    } else {
        list.erase(found);
    }
    const uint32_t actor = actor_of(instance);
    if (actor >= scene_.actors.size()) return;
    swap_asset(actor, npc_asset(scene_, vfs_, npc->visual));
}

void NpcSimulation::talent_skill_changed(DaedalusInstance* instance, int32_t talent, int32_t old_skill,
                                         int32_t new_skill) {
    Npc* npc = npc_of_instance(instance);
    if (!npc) return;
    for (const OverlayChange& change : talent_skill_overlays(npc->visual.model, talent, old_skill, new_skill)) {
        apply_overlay(instance, change.name, change.add);
    }
    const bool hero = population_.hero < population_.npcs.size() && population_.npcs[population_.hero].script_instance == instance;
    if (talent == kTalentAcrobatic && hero && hero_) hero_->scale_fall_height(new_skill > old_skill ? 2.0f : 0.5f);
}

void NpcSimulation::random_ani_step(Agent& agent, float dt) {
    const auto table = random_anis_.find(agent.actor);
    if (table == random_anis_.end()) return;
    Actor& actor = scene_.actors[agent.actor];
    const int32_t current = int32_t(actor.animation);
    const auto entry = table->second.find(current);
    if (entry == table->second.end() || entry->second.anis.empty()) return;
    RandomAnis& random = entry->second;
    if (random.timer > 0) {
        random.timer -= dt;
        return;
    }
    const int32_t pick = random.anis[size_t(int32_t(random01() * 32768.0f) % int32_t(random.anis.size()))];
    ActorAsset& asset = scene_.assets[actor.asset];
    if (asset.animations[size_t(pick)].layer > 1) {
        start_overlay(actor, asset, pick);
    } else {
        play(agent, pick);
    }
    random.timer = random.frequency * 0.5f * (random01() * 2.0f - 1.0f) + random.frequency;
}

FaceAnimator* NpcSimulation::face_of(uint32_t actor_index) {
    if (actor_index >= scene_.actors.size()) return nullptr;
    Actor& actor = scene_.actors[actor_index];
    const ActorAsset& asset = scene_.assets[actor.asset];
    if (!asset.head_morph) return nullptr;
    if (actor.face && &actor.face->mesh() == asset.head_morph.get()) return actor.face.get();
    actor.face = std::make_shared<FaceAnimator>(asset.head_morph);
    if (const Npc* npc = npc_of_actor(actor_index)) {
        for (const NpcVisual::FaceRandom& random : npc->visual.face_randoms) {
            actor.face->add_random(random.name, random.min, random.min_variation, random.max, random.max_variation,
                                   random.probability);
        }
    }
    return actor.face.get();
}

void NpcSimulation::face_step(float dt) {
    for (const Agent& agent : agents_) {
        if (!agent.active || agent.dead) continue;
        if (FaceAnimator* face = face_of(agent.actor)) face->advance(dt * 1000.0f);
    }
    if (hero_actor_ != kNoHero) {
        if (FaceAnimator* face = face_of(uint32_t(hero_actor_))) face->advance(dt * 1000.0f);
    }
}

void NpcSimulation::timed_overlay_step(float dt) {
    for (TimedOverlay& timed : timed_overlays_) {
        timed.remaining -= dt;
        if (timed.remaining <= 0) apply_overlay(timed.npc, timed.overlay, false);
    }
    timed_overlays_.erase(std::remove_if(timed_overlays_.begin(), timed_overlays_.end(),
                                         [](const TimedOverlay& t) { return t.remaining <= 0; }),
                          timed_overlays_.end());
}

DaedalusInstance* NpcSimulation::insert_npc(int32_t symbol, const std::string& spawn) {
    if (symbol < 0 || static_cast<size_t>(symbol) >= script_->symbols.size()) return nullptr;
    population_.npcs.emplace_back();
    Npc& npc = population_.npcs.back();
    if (!construct_npc(*vm_, static_cast<uint32_t>(symbol), spawn, npc)) {
        population_.npcs.pop_back();
        return nullptr;
    }
    pending_spawns_.push_back(population_.npcs.size() - 1);
    return npc.script_instance;
}

void NpcSimulation::exchange_routine(DaedalusInstance* instance, const std::string& name) {
    Npc* npc = npc_of_instance(instance);
    if (!npc) return;
    const std::string function =
        "RTN_" + to_upper_ascii(name) + "_" + std::to_string(vm_->get_int(*instance, "C_NPC.ID"));
    const int32_t index = script_->index_of(function);
    if (index <= 0) return;
    Agent* agent = agent_of(instance);
    npc->routine.clear();
    if (agent) {
        agent->last_routine = -1;
        agent->route = Agent::RouteCache{};
    }
    vm_->set_int(*instance, "C_NPC.DAILY_ROUTINE", index);
    DaedalusInstance* previous = vm_->global_instance("SELF");
    vm_->set_global_instance("SELF", instance);
    vm_->call(static_cast<uint32_t>(index));
    vm_->set_global_instance("SELF", previous);
    if (!agent) return;
    update_single_routine(*agent);
}

bool NpcSimulation::detected_position(DaedalusInstance* npc, int32_t item, Vec3& position) const {
    const auto found = detected_items_.find(npc);
    if (found == detected_items_.end() || found->second.item != item) return false;
    position = found->second.position;
    return true;
}

bool NpcSimulation::spawn_point(const std::string& name, Vec3& position) const {
    const auto found = waypoint_positions_.find(to_upper_ascii(name));
    if (found == waypoint_positions_.end()) return false;
    position = found->second;
    return true;
}

uint32_t NpcSimulation::spawn_one(size_t npc_index, const Vec3& spawn_at, float spawn_yaw) {
    Npc& npc = population_.npcs[npc_index];
    const int64_t asset = npc_asset(scene_, vfs_, npc.visual);
    if (asset < 0) return kNone;
    Actor actor;
    actor.asset = static_cast<uint32_t>(asset);
    actor.scale = npc.visual.scale;
    actor.fatness = npc.visual.fatness;
    phase_seed_ = phase_seed_ * 1664525u + 1013904223u;
    actor.phase = float(phase_seed_ >> 8) / float(1 << 24) * 4.0f;
    actor.transform.position = spawn_at;
    const float c = std::cos(spawn_yaw);
    const float s = std::sin(spawn_yaw);
    actor.transform.rotation = {c, 0, s, 0, 1, 0, -s, 0, c};
    float ground = 0;
    uint32_t color = kNeutralLight;
    const Vec3& p = spawn_at;
    if (light_->floor(Vec3{p.x, p.y + 50.0f, p.z}, 400.0f, ground, color)) actor.transform.position.y = ground;
    actor.light = color;
    dress_npc(scene_, vfs_, npc.visual, actor);
    const auto actor_index = static_cast<uint32_t>(scene_.actors.size());
    scene_.actors.push_back(std::move(actor));
    add_agent(actor_index, npc_index, static_cast<int>(minutes_));
    fight_init(agents_.back());
    if (spawn_distance(scene_.actors[actor_index].transform.position, spawn_center()) < insert_range_) {
        set_in_world(agents_.back(), true);
    }
    if (refuse_talk_.size() < scene_.actors.size()) refuse_talk_.resize(scene_.actors.size(), 0.0f);
    return actor_index;
}

void NpcSimulation::spawn_pending() {
    std::vector<size_t> pending;
    pending.swap(pending_spawns_);
    for (const size_t npc_index : pending) {
        Npc& npc = population_.npcs[npc_index];
        if (catalog_) equipment_visuals(*catalog_, npc);
        Vec3 spawn_at;
        float spawn_yaw = 0.0f;
        bool summon = false;
        Summon placing;
        const auto summoned = pending_points_.find(npc_index);
        if (summoned != pending_points_.end()) {
            placing = summoned->second;
            spawn_at = placing.at;
            summon = true;
            pending_points_.erase(summoned);
        } else {
            const auto point = waypoint_positions_.find(npc.spawnpoint);
            if (point == waypoint_positions_.end()) continue;
            spawn_at = point->second;
            const auto facing = waypoint_yaws_.find(npc.spawnpoint);
            if (facing != waypoint_yaws_.end()) spawn_yaw = facing->second;
        }
        const uint32_t actor_index = spawn_one(npc_index, spawn_at, spawn_yaw);
        if (actor_index == kNone) continue;
        if (summon) {
            if (!place_summon(actor_index, placing)) {
                remove_agent(agents_.back());
                continue;
            }
            agents_.back().summoned = true;
            const int32_t appear = animation(agents_.back(), "T_SPAWN");
            if (appear >= 0) play(agents_.back(), appear);
        }

    }
    if (refuse_talk_.size() < scene_.actors.size()) refuse_talk_.resize(scene_.actors.size(), 0.0f);
}

int32_t NpcSimulation::constant(const char* name, int32_t fallback) const {
    const int32_t symbol = script_->index_of(name);
    if (symbol < 0 || script_->symbols[symbol].words.empty()) return fallback;
    return script_->symbols[symbol].words[0];
}

float NpcSimulation::random01() {
    random_ = random_ * 1664525u + 1013904223u;
    return float(random_ >> 8) * (1.0f / 16777216.0f);
}

void NpcSimulation::set_focus(const Vec3& position, float insert_range, float remove_range) {
    focus_ = position;
    insert_range_ = insert_range;
    remove_range_ = remove_range;
}

NpcSimulation::Agent* NpcSimulation::agent_of(DaedalusInstance* instance) {
    if (!instance) return nullptr;
    const auto it = agent_index_.find(instance);
    return it == agent_index_.end() ? nullptr : &agents_[it->second];
}

uint64_t NpcSimulation::enqueue(DaedalusInstance* instance, Message message) {
    message.id = ++message_serial_;
    const uint64_t id = message.id;
    if (Agent* agent = agent_of(instance)) {
        if (overlay_message(message.kind)) {
            agent->queue.push_front(std::move(message));
        } else {
            agent->queue.push_back(std::move(message));
        }
        return id;
    }
    if (instance && population_.hero < population_.npcs.size() && population_.npcs[population_.hero].script_instance == instance &&
        hero_message(message.kind)) {
        hero_queue_.push_back(std::move(message));
        return id;
    }
    return 0;
}

std::deque<NpcSimulation::Message>* NpcSimulation::queue_of_actor(uint32_t actor) {
    if (hero_actor_ != kNoHero && actor == hero_actor_) return &hero_queue_;
    for (Agent& agent : agents_) {
        if (agent.actor == actor) return &agent.queue;
    }
    return nullptr;
}

const std::deque<NpcSimulation::Message>* NpcSimulation::queue_of_actor(uint32_t actor) const {
    if (hero_actor_ != kNoHero && actor == hero_actor_) return &hero_queue_;
    for (const Agent& agent : agents_) {
        if (agent.actor == actor) return &agent.queue;
    }
    return nullptr;
}

bool NpcSimulation::message_queued(uint32_t actor, uint64_t id) const {
    const std::deque<Message>* queue = queue_of_actor(actor);
    if (!queue || id == 0) return false;
    return std::any_of(queue->begin(), queue->end(), [id](const Message& m) { return m.id == id; });
}

uint64_t NpcSimulation::talking_with_message(uint32_t target, uint32_t speaker) const {
    const std::deque<Message>* queue = queue_of_actor(target);
    if (!queue) return 0;
    uint64_t tail = 0;
    bool found = false;
    for (auto it = queue->rbegin(); it != queue->rend(); ++it) {
        if (tail == 0 && !overlay_message(it->kind)) tail = it->id;
        if (it->kind == Ai::Output && it->other == speaker) found = true;
        if (found && tail != 0) return tail;
    }
    return 0;
}

uint64_t NpcSimulation::enqueue_output(DaedalusInstance* speaker, DaedalusInstance* listener, Message message,
                                       bool reciprocal) {
    const uint32_t speaker_actor = actor_of(speaker);
    const uint32_t listener_actor = listener ? actor_of(listener) : kNone;
    const uint64_t tail =
        speaker_actor != kNone && listener_actor != kNone ? talking_with_message(listener_actor, speaker_actor) : 0;
    if (tail != 0) {
        Message wait;
        wait.kind = Ai::WaitTillEnd;
        wait.other = listener_actor;
        wait.wait = tail;
        enqueue(speaker, std::move(wait));
    }
    const uint64_t id = enqueue(speaker, std::move(message));
    if (tail != 0 && reciprocal && id != 0) {
        Message wait;
        wait.kind = Ai::WaitTillEnd;
        wait.other = speaker_actor;
        wait.wait = id;
        enqueue(listener, std::move(wait));
    }
    return id;
}

bool NpcSimulation::queue_dialogue_line(DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& name,
                                        bool svm, uint64_t serial) {
    Message message;
    message.kind = Ai::Output;
    message.text = to_upper_ascii(name);
    message.b = svm ? 1 : 0;
    message.other = listener ? actor_of(listener) : kNone;
    message.serial = serial;
    return enqueue_output(speaker, listener, std::move(message), !svm) != 0;
}

bool NpcSimulation::queue_stop_infos(DaedalusInstance* npc, uint64_t serial) {
    Message message;
    message.kind = Ai::StopProcessInfos;
    message.serial = serial;
    return enqueue(npc, std::move(message)) != 0;
}

bool NpcSimulation::queue_process_infos(DaedalusInstance* npc) {
    Message message;
    message.kind = Ai::ProcessInfos;
    return enqueue(npc, std::move(message)) != 0;
}

bool NpcSimulation::dialogue_idle(DaedalusInstance* npc) const {
    if (!hero_queue_.empty()) return false;
    const auto found = agent_index_.find(npc);
    if (found == agent_index_.end()) return true;
    const Agent& agent = agents_[found->second];
    if (!agent.active || agent.dead || agent.removed || agent.controlled) return true;
    for (const Message& message : agent.queue) {
        if (!overlay_message(message.kind)) return false;
    }
    return true;
}

bool NpcSimulation::dialogue_pending(uint64_t serial) const {
    auto holds = [serial](const std::deque<Message>& queue) {
        return std::any_of(queue.begin(), queue.end(), [serial](const Message& m) { return m.serial == serial; });
    };
    if (holds(hero_queue_)) return true;
    return std::any_of(agents_.begin(), agents_.end(), [&](const Agent& agent) {
        return agent.active && !agent.dead && !agent.removed && !agent.controlled && holds(agent.queue);
    });
}

void NpcSimulation::attach_dialogue(Dialogue* dialogue) {
    dialogue_ = dialogue;
    if (!dialogue) return;
    const std::shared_ptr<NpcSimulation*> self = self_;
    DialogueQueue queue;
    queue.line = [self](DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& name, bool svm,
                        uint64_t serial) { return *self && (*self)->queue_dialogue_line(speaker, listener, name, svm, serial); };
    queue.stop = [self](DaedalusInstance* npc, uint64_t serial) { return *self && (*self)->queue_stop_infos(npc, serial); };
    queue.process = [self](DaedalusInstance* npc) { return *self && (*self)->queue_process_infos(npc); };
    queue.idle = [self](DaedalusInstance* npc) { return !*self || (*self)->dialogue_idle(npc); };
    queue.pending = [self](uint64_t serial) { return *self && (*self)->dialogue_pending(serial); };
    queue.detach = [self]() {
        if (*self) (*self)->dialogue_ = nullptr;
    };
    dialogue->set_queue(std::move(queue));
}

NpcSimulation::~NpcSimulation() {
    *self_ = nullptr;
    if (vm_) vm_->libraries().set_npcs(nullptr);
}

bool NpcSimulation::hero_message(Ai kind) const {
    switch (kind) {
        case Ai::TurnToNpc:
        case Ai::Dodge:
        case Ai::PlayAni:
        case Ai::StandUp:
        case Ai::StandUpQuick:
        case Ai::Wait:
        case Ai::Output:
        case Ai::DrawWeapon:
        case Ai::FinishingMove:
        case Ai::WaitTillEnd:
        case Ai::StopProcessInfos:
        case Ai::PrintScreen:
        case Ai::Teleport: return true;
        default: return false;
    }
}

int32_t NpcSimulation::hero_call(int32_t function) {
    if (function < 0 || population_.hero >= population_.npcs.size()) return 0;
    DaedalusInstance* hero = population_.npcs[population_.hero].script_instance;
    if (!hero) return 0;
    const size_t depth = vm_->stack_size();
    vm_->set_global_instance("SELF", hero);
    vm_->set_global_instance("OTHER", hero_state_other_);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(uint32_t(function)) && vm_->stack_size() > depth) result = vm_->pop_int();
    vm_->truncate_stack(depth);
    vm_->clear_error();
    return result;
}

void NpcSimulation::start_hero_state(const char* name, uint32_t other) {
    const std::string base = name;
    hero_queue_.clear();
    hero_state_ = script_->index_of(base);
    hero_state_loop_ = script_->index_of(base + "_LOOP");
    hero_state_end_ = script_->index_of(base + "_END");
    hero_state_time_ = 0;
    hero_state_other_ = other == kNone ? nullptr : instance_of_actor(other);
    if (hero_state_ < 0) return;
    hero_call(hero_state_);
}

void NpcSimulation::hero_state_step(float dt) {
    if (hero_state_ < 0) return;
    if (hero_ && hero_->status().dead) {
        hero_state_ = -1;
        return;
    }
    hero_state_time_ += dt;
    if (hero_state_loop_ >= 0 && hero_call(hero_state_loop_) == 0) return;
    const int32_t end = hero_state_end_;
    hero_state_ = -1;
    hero_state_loop_ = -1;
    hero_state_end_ = -1;
    if (end >= 0) hero_call(end);
    hero_state_other_ = nullptr;
}

void NpcSimulation::hero_ai_step(float dt) {
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) {
        hero_queue_.clear();
        return;
    }
    hero_state_step(dt);
    if (hero_->take_script_interrupt() || hero_->status().dead) {
        hero_queue_.clear();
        return;
    }
    auto unequip = [this]() {
        if (population_.hero >= population_.npcs.size()) return;
        Inventory& bag = population_.npcs[population_.hero].inventory;
        bag.unequip(EquipSlot::Melee);
        bag.unequip(EquipSlot::Ranged);
    };
    if (hero_->status().down) {
        while (!hero_queue_.empty() && hero_queue_.front().kind != Ai::StandUp && hero_queue_.front().kind != Ai::StandUpQuick) {
            if (hero_queue_.front().kind == Ai::DrawWeapon && hero_queue_.front().text == "UNEQUIP") unequip();
            hero_queue_.pop_front();
        }
        if (hero_queue_.empty()) return;
    }
    for (int i = 0; i < kMessagesPerFrame && !hero_queue_.empty(); ++i) {
        if (!hero_run(hero_queue_.front(), dt)) return;
        hero_queue_.pop_front();
        dt = 0;
    }
}

bool NpcSimulation::hero_run(Message& message, float dt) {
    Actor& actor = scene_.actors[hero_actor_];
    switch (message.kind) {
        case Ai::TurnToNpc: {
            if (message.stage == 0) {
                if (message.other == kNone || message.other == hero_actor_ || message.other >= scene_.actors.size()) {
                    return true;
                }
                const Vec3& p = actor.transform.position;
                const Vec3& q = scene_.actors[message.other].transform.position;
                if (distance_xz(p, q) < 1.0f) return true;
                hero_->script_turn(std::atan2(q.x - p.x, q.z - p.z));
                message.stage = 1;
            }
            return !hero_->script_busy();
        }
        case Ai::Dodge: {
            if (message.stage == 0) {
                const Vec3& p = actor.transform.position;
                const float yaw = hero_->yaw();
                const Vec3 back{p.x - std::sin(yaw) * kDodgeSpace, p.y, p.z - std::cos(yaw) * kDodgeSpace};
                for (const float height : {kKneeHeight, kChestHeight}) {
                    const Vec3 from{p.x, p.y + height, p.z};
                    const Vec3 to{back.x, back.y + height, back.z};
                    if (light_->segment_hits(from, to) || (collision_ && collision_->segment_hits(from, to))) return true;
                }
                if (!hero_->script_animation(actor, "T_JUMPB", true)) return true;
                message.stage = 1;
            }
            return !hero_->script_busy();
        }
        case Ai::FinishingMove: return hero_finishing_move(message);
        case Ai::PlayAni:
            if (message.stage == 0) {
                if (!message.extra.empty() && vm_->libraries().ai_function(*vm_, message.extra)) return true;
                if (!hero_->script_animation(actor, message.text)) return true;
                message.stage = 1;
            }
            return !hero_->script_busy();
        case Ai::StandUp:
        case Ai::StandUpQuick:
            if (hero_->status().down) {
                hero_->stand_up(actor);
                return !hero_->status().down;
            }
            if (!mob_scene_ || !mob_scene_->busy(static_cast<uint32_t>(hero_actor_))) return true;
            if (message.stage == 0) {
                mob_scene_->leave(static_cast<uint32_t>(hero_actor_));
                message.stage = 1;
            }
            return false;
        case Ai::Wait:
            message.seconds -= dt;
            return message.seconds <= 0;
        case Ai::Output:
            if (message.stage == 0) {
                message.seconds = output_duration(population_.hero < population_.npcs.size()
                                                      ? population_.npcs[population_.hero].script_instance
                                                      : nullptr,
                                                  message.text, message.b != 0);
                if (message.serial != 0 && dialogue_) dialogue_->release(message.serial);
                if (FaceAnimator* face = face_of(uint32_t(hero_actor_))) face->start(kTalkFace, 1.0f, -2.0f);
                message.stage = 1;
            }
            if (message.serial != 0) {
                if (dialogue_ && !dialogue_->line_done(message.serial)) return false;
            } else {
                message.seconds -= dt;
                if (message.seconds > 0) return false;
            }
            if (FaceAnimator* face = face_of(uint32_t(hero_actor_))) face->stop(kTalkFace);
            return true;
        case Ai::WaitTillEnd:
            return !message_queued(message.other, message.wait);
        case Ai::StopProcessInfos:
            if (dialogue_) dialogue_->release(message.serial);
            return true;
        case Ai::PrintScreen:
            if (print_hook_) print_hook_(message.text, message.a, message.b, message.extra, int32_t(message.seconds));
            return true;
        case Ai::DrawWeapon:
            if (message.stage == 0) {
                hero_->script_weapon(message.a != 0);
                message.stage = 1;
            }
            if (hero_->script_busy()) return false;
            if (message.text == "UNEQUIP" && population_.hero < population_.npcs.size()) {
                Inventory& bag = population_.npcs[population_.hero].inventory;
                bag.unequip(EquipSlot::Melee);
                bag.unequip(EquipSlot::Ranged);
            }
            return true;
        case Ai::Teleport: {
            const auto spot = waypoint_positions_.find(message.text);
            if (spot == waypoint_positions_.end()) return true;
            Vec3 position = spot->second;
            float ground = 0;
            uint32_t color = 0;
            if (light_->floor(Vec3{position.x, position.y + 100.0f, position.z}, 300.0f, ground, color)) position.y = ground;
            hero_->teleport(actor, position, waypoint_yaws_[message.text]);
            return true;
        }
        default:
            return true;
    }
}

void NpcSimulation::teleport_to_waypoint(DaedalusInstance* instance, const std::string& name) {
    if (!instance) return;
    const auto spot = waypoint_positions_.find(to_upper_ascii(name));
    if (spot == waypoint_positions_.end()) return;
    const uint32_t actor = actor_of(instance);
    if (actor == kNone || actor >= scene_.actors.size()) return;
    if (int32_t(actor) == int32_t(hero_actor_) && hero_actor_ != kNoHero) {
        if (hero_) hero_->teleport(scene_.actors[actor], spot->second, hero_->yaw());
        else scene_.actors[actor].transform.position = spot->second;
        return;
    }
    Agent* agent = agent_of(instance);
    if (!agent) return;
    agent->path.clear();
    scene_.actors[actor].transform.position = spot->second;
    if (agent->active) follow_ground(*agent);
    else agent->restored = true;
}

void NpcSimulation::register_externals() {
    DaedalusVm& vm = *vm_;
    vm.override_function("TELEPORTNPCTOWP", [this](DaedalusVm& v) {
        const std::string name = v.pop_string();
        const int32_t symbol = v.pop_int();
        teleport_to_waypoint(symbol >= 0 ? v.instance_of(uint32_t(symbol)) : nullptr, name);
    });
    vm.override_function("_AI_TELEPORTALWAYS", [this](DaedalusVm& v) {
        const std::string name = v.pop_string();
        const int32_t pointer = v.pop_int();
        IkarusMemory* memory = v.libraries().memory();
        teleport_to_waypoint(memory ? memory->view(uint32_t(pointer)) : nullptr, name);
    });
    vm.register_external("WLD_DETECTITEM", [this](DaedalusVm& v) {
        const int32_t flags = v.pop_int();
        DaedalusInstance* self = v.pop_instance();
        Agent* agent = agent_of(self);
        int32_t item = -1;
        Vec3 position;
        const float range = agent && agent->self ? float(vm_->get_int(*agent->self, "C_NPC.SENSES_RANGE")) : 0.0f;
        if (!agent || !interaction_ ||
            !interaction_->find_item(scene_.actors[agent->actor].transform.position, range, flags, item, position)) {
            v.set_global_instance("ITEM", nullptr);
            v.push_int(0);
            return;
        }
        DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(item));
        if (!instance) instance = vm_->init_instance(static_cast<uint32_t>(item));
        detected_items_[self] = DetectedItem{item, position};
        v.set_global_instance("ITEM", instance);
        v.push_int(instance ? 1 : 0);
    });
    vm.register_external("NPC_GETDISTTOITEM", [this](DaedalusVm& v) {
        DaedalusInstance* item = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        const uint32_t actor = actor_of(self);
        Vec3 position;
        if (!item || actor == kNone || actor >= scene_.actors.size() ||
            !detected_position(self, static_cast<int32_t>(item->symbol), position)) {
            v.push_int(static_cast<int32_t>(kFarDistance));
            return;
        }
        v.push_int(static_cast<int32_t>(distance3(scene_.actors[actor].transform.position, position)));
    });
    vm.register_external("NPC_GETHEIGHTTOITEM", [this](DaedalusVm& v) {
        DaedalusInstance* item = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        const uint32_t actor = actor_of(self);
        Vec3 position;
        if (!item || actor == kNone || actor >= scene_.actors.size() ||
            !detected_position(self, static_cast<int32_t>(item->symbol), position)) {
            v.push_int(static_cast<int32_t>(kFarDistance));
            return;
        }
        v.push_int(static_cast<int32_t>(std::fabs(scene_.actors[actor].transform.position.y - position.y)));
    });
    auto item_message = [this](Ai kind) {
        return [this, kind](DaedalusVm& v) {
            DaedalusInstance* item = v.pop_instance();
            DaedalusInstance* self = v.pop_instance();
            Message message;
            message.kind = kind;
            if (!item || !detected_position(self, static_cast<int32_t>(item->symbol), message.at)) return;
            message.a = static_cast<int32_t>(item->symbol);
            enqueue(self, std::move(message));
        };
    };
    vm.register_external("AI_TAKEITEM", item_message(Ai::TakeItem));
    vm.register_external("AI_GOTOITEM", item_message(Ai::GotoItem));
    vm.register_external("NPC_EXCHANGEROUTINE", [this](DaedalusVm& v) {
        const std::string name = v.pop_string();
        exchange_routine(v.pop_instance(), name);
    });
    vm.register_external("WLD_GETDAY", [this](DaedalusVm& v) { v.push_int(day_); });
    vm.register_external("WLD_INSERTNPC", [this](DaedalusVm& v) {
        std::string spawn = v.pop_string();
        insert_npc(v.pop_int(), spawn);
    });
    vm.register_external("WLD_INSERTNPCANDRESPAWN", [this](DaedalusVm& v) {
        const int32_t delay = v.pop_int();
        std::string spawn = v.pop_string();
        DaedalusInstance* inserted = insert_npc(v.pop_int(), spawn);
        if (!inserted) return;
        vm_->set_int(*inserted, "C_NPC.SPAWNDELAY", delay);
        if (Npc* npc = npc_of_instance(inserted)) npc->respawn = true;
    });
    auto ai = [this](Ai kind) {
        return [this, kind](DaedalusVm& v) {
            Message message;
            message.kind = kind;
            enqueue(v.pop_instance(), std::move(message));
        };
    };
    auto ai_text = [this](Ai kind) {
        return [this, kind](DaedalusVm& v) {
            Message message;
            message.kind = kind;
            message.text = to_upper_ascii(v.pop_string());
            enqueue(v.pop_instance(), std::move(message));
        };
    };
    auto ai_other = [this](Ai kind) {
        return [this, kind](DaedalusVm& v) {
            Message message;
            message.kind = kind;
            message.other = actor_of(v.pop_instance());
            enqueue(v.pop_instance(), std::move(message));
        };
    };
    vm.register_external("AI_SETWALKMODE", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::WalkMode;
        message.a = v.pop_int();
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_GOTOWP", ai_text(Ai::GotoWp));
    vm.register_external("AI_GOTOFP", ai_text(Ai::GotoFp));
    vm.register_external("AI_GOTONEXTFP", ai_text(Ai::GotoNextFp));
    vm.register_external("AI_GOTONPC", ai_other(Ai::GotoNpc));
    vm.register_external("AI_ALIGNTOWP", ai(Ai::AlignToWp));
    vm.register_external("AI_ALIGNTOFP", ai(Ai::AlignToFp));
    vm.register_external("AI_TURNTONPC", ai_other(Ai::TurnToNpc));
    vm.register_external("AI_STANDUP", ai(Ai::StandUp));
    vm.register_external("AI_STANDUPQUICK", ai(Ai::StandUpQuick));
    vm.register_external("AI_PLAYANI", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::PlayAni;
        std::string text = v.pop_string();
        if (text.starts_with("CALL ")) message.extra = text;
        message.text = to_upper_ascii(text);
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_PLAYANIBS", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::PlayAni;
        message.b = v.pop_int();
        message.a = 1;
        message.text = to_upper_ascii(v.pop_string());
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_WAIT", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::Wait;
        message.seconds = v.pop_float();
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_WAITMS", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::Wait;
        message.seconds = float(v.pop_int()) / 1000.0f;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_USEMOB", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::UseMob;
        message.a = v.pop_int();
        message.text = to_upper_ascii(v.pop_string());
        enqueue(v.pop_instance(), std::move(message));
        v.push_int(0);
    });
    vm.register_external("AI_USEITEMTOSTATE", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::UseItem;
        message.a = v.pop_int();
        message.b = v.pop_int();
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_STARTSTATE", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::StartState;
        message.text = to_upper_ascii(v.pop_string());
        message.b = v.pop_int();
        message.a = v.pop_int();
        DaedalusInstance* self = v.pop_instance();
        message.other_instance = v.global_instance("OTHER");
        message.victim_instance = v.global_instance("VICTIM");
        enqueue(self, std::move(message));
    });
    vm.register_external("AI_CONTINUEROUTINE", ai(Ai::ContinueRoutine));
    vm.register_external("AI_TELEPORT", ai_text(Ai::Teleport));
    vm.register_external("AI_OUTPUTSVM_OVERLAY", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::OutputOverlay;
        message.text = to_upper_ascii(v.pop_string());
        DaedalusInstance* listener = v.pop_instance();
        message.other = listener ? actor_of(listener) : kNone;
        enqueue(v.pop_instance(), std::move(message));
    });
    for (const char* name : {"AI_OUTPUTSVM", "AI_OUTPUT"}) {
        const bool svm = std::string_view(name) != "AI_OUTPUT";
        vm.register_external(name, [this, svm](DaedalusVm& v) {
            Message message;
            message.kind = Ai::Output;
            message.text = to_upper_ascii(v.pop_string());
            message.b = svm ? 1 : 0;
            DaedalusInstance* listener = v.pop_instance();
            message.other = listener ? actor_of(listener) : kNone;
            enqueue_output(v.pop_instance(), listener, std::move(message), !svm);
        });
    }
    vm.register_external("AI_PRINTSCREEN", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::PrintScreen;
        message.seconds = float(v.pop_int());
        message.extra = v.pop_string();
        message.b = v.pop_int();
        message.a = v.pop_int();
        message.text = v.pop_string();
        DaedalusInstance* hero = population_.hero < population_.npcs.size() ? population_.npcs[population_.hero].script_instance : nullptr;
        if (hero_actor_ == kNoHero || enqueue(hero, message) == 0) {
            if (print_hook_) print_hook_(message.text, message.a, message.b, message.extra, int32_t(message.seconds));
        }
        v.push_int(1);
    });

    vm.register_external("NPC_GETDISTTOWP", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        const uint32_t actor = actor_of(v.pop_instance());
        const auto it = waypoint_positions_.find(name);
        if (actor >= scene_.actors.size() || it == waypoint_positions_.end()) {
            v.push_int(static_cast<int32_t>(kFarDistance));
            return;
        }
        v.push_int(static_cast<int32_t>(distance3(scene_.actors[actor].transform.position, it->second)));
    });
    vm.register_external("NPC_GETNEARESTWP", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor >= scene_.actors.size()) {
            v.push_string("");
            return;
        }
        const int32_t index = navigator_.nearest_waynet(scene_.actors[actor].transform.position);
        v.push_string(index >= 0 ? navigator_.name(index) : std::string());
    });
    vm.register_external("NPC_GETNEXTWP", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor >= scene_.actors.size()) {
            v.push_string("");
            return;
        }
        const int32_t index = navigator_.second_nearest_waynet(scene_.actors[actor].transform.position);
        v.push_string(index >= 0 ? navigator_.name(index) : std::string());
    });
    vm.register_external("NPC_ISONFP", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && find_spot_exe(*agent, name, true, kOnSpotRange) >= 0);
    });
    vm.register_external("WLD_ISFPAVAILABLE", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && find_spot_exe(*agent, name, true, kSpotRange) >= 0);
    });
    vm.register_external("WLD_ISNEXTFPAVAILABLE", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && find_spot_exe(*agent, name, false, kSpotRange) >= 0);
    });
    vm.register_external("WLD_ISMOBAVAILABLE", [this](DaedalusVm& v) {
        const std::string scheme = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && find_slot(*agent, scheme) >= 0);
    });
    vm.register_external("NPC_GETSTATETIME", [this](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            v.push_int(static_cast<int32_t>(agent->state_time));
            return;
        }
        const bool hero = instance && population_.hero < population_.npcs.size() &&
                          population_.npcs[population_.hero].script_instance == instance;
        v.push_int(hero && hero_state_ >= 0 ? static_cast<int32_t>(hero_state_time_) : 0);
    });
    vm.register_external("NPC_SETSTATETIME", [this](DaedalusVm& v) {
        const int32_t seconds = v.pop_int();
        if (Agent* agent = agent_of(v.pop_instance())) agent->state_time = float(seconds);
    });
    vm.register_external("NPC_GETBODYSTATE", [this](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            v.push_int(agent->body_state);
            return;
        }
        v.push_int(hero_ ? hero_body_state() : 0);
    });
    vm.register_external("NPC_ISINSTATE", [this](DaedalusVm& v) {
        const int32_t state = v.pop_int();
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            v.push_int((agent->state >= 0 ? agent->state : agent->next_state) == state);
            return;
        }
        const bool hero = instance && population_.hero < population_.npcs.size() &&
                          population_.npcs[population_.hero].script_instance == instance;
        v.push_int(hero && hero_state_ >= 0 && hero_state_ == state);
    });
    vm.register_external("NPC_GETDISTTONPC", [this](DaedalusVm& v) {
        const uint32_t b = actor_of(v.pop_instance());
        const uint32_t a = actor_of(v.pop_instance());
        if (a == kNone || b == kNone || a >= scene_.actors.size() || b >= scene_.actors.size()) {
            v.push_int(0x7FFFFFFF);
            return;
        }
        v.push_int(static_cast<int32_t>(
            distance3(scene_.actors[a].transform.position, scene_.actors[b].transform.position)));
    });
    vm.register_external("NPC_GETDISTTOPLAYER", [this](DaedalusVm& v) {
        const uint32_t a = actor_of(v.pop_instance());
        if (a == kNone || a >= scene_.actors.size() || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) {
            v.push_int(0x7FFFFFFF);
            return;
        }
        const Vec3& p = scene_.actors[a].transform.position;
        const Vec3& q = scene_.actors[hero_actor_].transform.position;
        v.push_int(static_cast<int32_t>(approx_length(Vec3{q.x - p.x, q.y - p.y, q.z - p.z})));
    });
    vm.register_external("NPC_CLEARAIQUEUE", [this](DaedalusVm& v) {
        if (Agent* agent = agent_of(v.pop_instance())) clear_queue(*agent);
    });
    vm.register_external("WLD_DETECTNPC", [this](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        const int32_t state = v.pop_int();
        const int32_t instance = v.pop_int();
        DaedalusInstance* self = v.pop_instance();
        Agent* agent = agent_of(self);
        if (!agent) {
            v.push_int(0);
            return;
        }
        const float range = float(vm_->get_int(*self, "C_NPC.SENSES_RANGE"));
        const Vec3& p = scene_.actors[agent->actor].transform.position;
        DaedalusInstance* best = nullptr;
        float best_distance = std::numeric_limits<float>::max();
        auto consider = [&](DaedalusInstance* other, uint32_t actor, bool in_state) {
            if (!other || actor >= scene_.actors.size()) return;
            const Vec3& q = scene_.actors[actor].transform.position;
            if (std::fabs(q.x - p.x) > range || std::fabs(q.y - p.y) > range || std::fabs(q.z - p.z) > range) return;
            if (instance >= 0 && other->symbol != static_cast<uint32_t>(instance)) return;
            if (guild >= 0 && vm_->get_int(*other, "C_NPC.GUILD") != guild) return;
            if (state >= 0 && !in_state) return;
            const float dx = q.x - p.x, dy = q.y - p.y, dz = q.z - p.z;
            const float d = dx * dx + dy * dy + dz * dz;
            if (d < best_distance) {
                best_distance = d;
                best = other;
            }
        };
        for (const Agent& other : agents_) {
            if (&other == agent || !other.self || !other.active || other.removed) continue;
            consider(other.self, other.actor, other.state == state);
        }
        if (hero_actor_ != kNoHero && population_.hero < population_.npcs.size() && !transform_.active) {
            consider(population_.npcs[population_.hero].script_instance, uint32_t(hero_body_actor()),
                     hero_state_ >= 0 && hero_state_ == state);
        }
        if (best) v.set_global_instance("OTHER", best);
        v.push_int(best != nullptr);
    });
    vm.register_external("MDL_STARTFACEANI", [this](DaedalusVm& v) {
        const float hold = v.pop_float();
        const float intensity = v.pop_float();
        const std::string name = to_upper_ascii(v.pop_string());
        if (FaceAnimator* face = face_of(actor_of(v.pop_instance()))) face->start(name, intensity, hold);
    });
    vm.register_external("MDL_APPLYRANDOMFACEANI", [this](DaedalusVm& v) {
        NpcVisual::FaceRandom random;
        random.probability = v.pop_float();
        random.max_variation = v.pop_float();
        random.max = v.pop_float();
        random.min_variation = v.pop_float();
        random.min = v.pop_float();
        random.name = to_upper_ascii(v.pop_string());
        DaedalusInstance* instance = v.pop_instance();
        if (FaceAnimator* face = face_of(actor_of(instance))) {
            face->add_random(random.name, random.min, random.min_variation, random.max, random.max_variation,
                             random.probability);
        }
        if (Npc* npc = npc_of_instance(instance)) npc->visual.face_randoms.push_back(std::move(random));
    });
    vm.register_external("MDL_APPLYRANDOMANI", [this](DaedalusVm& v) {
        const std::string random = to_upper_ascii(v.pop_string());
        const std::string base = to_upper_ascii(v.pop_string());
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor >= scene_.actors.size()) return;
        ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
        const int32_t from = asset.ensure_animation(vfs_, base);
        const int32_t to = asset.ensure_animation(vfs_, random);
        if (from < 0 || to < 0) return;
        random_anis_[actor][from].anis.push_back(to);
    });
    vm.register_external("MDL_APPLYRANDOMANIFREQ", [this](DaedalusVm& v) {
        const float frequency = v.pop_float();
        const std::string base = to_upper_ascii(v.pop_string());
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor >= scene_.actors.size()) return;
        ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
        const int32_t from = asset.ensure_animation(vfs_, base);
        if (from >= 0) random_anis_[actor][from].frequency = frequency;
    });
    vm.register_external("WLD_ISRAINING", [this](DaedalusVm& v) { v.push_int(rain_weight_ > kRainingWeight ? 1 : 0); });
    vm.register_external("MDL_APPLYOVERLAYMDS", [this](DaedalusVm& v) {
        const std::string overlay = to_upper_ascii(v.pop_string());
        apply_overlay(v.pop_instance(), overlay, true);
    });
    vm.register_external("MDL_REMOVEOVERLAYMDS", [this](DaedalusVm& v) {
        const std::string overlay = to_upper_ascii(v.pop_string());
        DaedalusInstance* npc = v.pop_instance();
        timed_overlays_.erase(std::remove_if(timed_overlays_.begin(), timed_overlays_.end(),
                                             [&](const TimedOverlay& t) { return t.npc == npc && t.overlay == overlay; }),
                              timed_overlays_.end());
        apply_overlay(npc, overlay, false);
    });
    vm.register_external("MDL_APPLYOVERLAYMDSTIMED", [this](DaedalusVm& v) {
        const float ms = v.pop_float();
        const std::string overlay = to_upper_ascii(v.pop_string());
        DaedalusInstance* npc = v.pop_instance();
        if (!npc) return;
        apply_overlay(npc, overlay, true);
        timed_overlays_.push_back(TimedOverlay{npc, overlay, ms / 1000.0f});
    });
    vm.register_external("MDL_SETMODELFATNESS", [this](DaedalusVm& v) {
        const float fatness = v.pop_float();
        DaedalusInstance* instance = v.pop_instance();
        if (Npc* npc = npc_of_instance(instance)) npc->visual.fatness = fatness;
        const uint32_t actor = actor_of(instance);
        if (actor < scene_.actors.size()) scene_.actors[actor].fatness = fatness;
    });
    vm.register_external("MDL_SETMODELSCALE", [this](DaedalusVm& v) {
        const float z = v.pop_float();
        const float y = v.pop_float();
        const float x = v.pop_float();
        DaedalusInstance* instance = v.pop_instance();
        if (Npc* npc = npc_of_instance(instance)) npc->visual.scale = Vec3{x, y, z};
        const uint32_t actor_index = actor_of(instance);
        if (actor_index >= scene_.actors.size()) return;
        Actor& actor = scene_.actors[actor_index];
        const float before = actor.scale.z;
        actor.scale = Vec3{x, y, z};
        Agent* agent = agent_of(instance);
        if (!agent) return;
        ActorAsset& asset = scene_.assets[actor.asset];
        const float ratio = before > 0 ? z / before : 1.0f;
        agent->walk_speed *= ratio;
        agent->run_speed *= ratio;
        agent->wade_speed *= ratio;
        agent->swim_speed *= ratio;
        agent->walk_gait = gait(asset, agent->stand_walk, agent->walk, z);
        agent->run_gait = gait(asset, agent->stand_run, agent->run, z);
        agent->wade_gait = gait(asset, agent->wade_gait.stand, agent->wade, z);
        agent->radius = collision_radius(asset, actor.scale);
    });
    vm.register_external("SND_PLAY3D", [this](DaedalusVm& v) {
        const std::string sound = v.pop_string();
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor >= scene_.actors.size()) return;
        script_sounds_.push_back(ScriptSound{sound, scene_.actors[actor].transform.position});
    });
    vm.register_external("WLD_DETECTNPCEX", [this](DaedalusVm& v) {
        const int32_t detect_player = v.pop_int();
        const int32_t guild = v.pop_int();
        const int32_t state = v.pop_int();
        const int32_t instance = v.pop_int();
        DaedalusInstance* self = v.pop_instance();
        Agent* agent = agent_of(self);
        if (!agent) {
            v.push_int(0);
            return;
        }
        const float range = float(vm_->get_int(*self, "C_NPC.SENSES_RANGE"));
        const Vec3& p = scene_.actors[agent->actor].transform.position;
        DaedalusInstance* best = nullptr;
        float best_distance = std::numeric_limits<float>::max();
        auto consider = [&](DaedalusInstance* candidate, uint32_t actor, int32_t ai_state) {
            if (!candidate || actor >= scene_.actors.size()) return;
            const Vec3& q = scene_.actors[actor].transform.position;
            if (std::fabs(q.x - p.x) > range || std::fabs(q.y - p.y) > range || std::fabs(q.z - p.z) > range) return;
            if (instance >= 0 && candidate->symbol != static_cast<uint32_t>(instance)) return;
            const Npc* npc = npc_of_instance(candidate);
            if (guild >= 0 && (!npc || npc->true_guild != guild)) return;
            if (state >= 0 && ai_state != state) return;
            if (!condition_valid(actor)) return;
            const float d = distance3(p, q);
            if (d >= best_distance) return;
            best_distance = d;
            best = candidate;
        };
        for (const Agent& other : agents_) {
            if (&other == agent || other.dead) continue;
            consider(other.self, other.actor, other.state);
        }
        if (detect_player != 0 && hero_ && hero_actor_ != kNoHero) {
            consider(hero_instance(), uint32_t(hero_actor_), hero_state_);
        }
        if (best) v.set_global_instance("OTHER", best);
        v.push_int(best != nullptr);
    });
    vm.register_external("WLD_ISTIME", [this](DaedalusVm& v) {
        const int32_t stop_minute = v.pop_int();
        const int32_t stop_hour = v.pop_int();
        const int32_t start_minute = v.pop_int();
        const int32_t start_hour = v.pop_int();
        v.push_int(world_time_between(minutes_, start_hour * 60 + start_minute, stop_hour * 60 + stop_minute));
    });
    vm.register_external("WLD_SETTIME", [this](DaedalusVm& v) {
        const int32_t minute = v.pop_int();
        const int32_t hour = v.pop_int();
        set_time(hour, minute);
    });
    vm.register_external("HLP_RANDOM", [this](DaedalusVm& v) {
        const int32_t bound = v.pop_int();
        v.push_int(bound > 0 ? static_cast<int32_t>(random01() * float(bound)) % bound : 0);
    });
    vm.register_external("HLP_GETNPC", [](DaedalusVm& v) {
        const int32_t symbol = v.pop_int();
        v.push_instance(symbol >= 0 ? v.instance_of(static_cast<uint32_t>(symbol)) : nullptr);
    });
    vm.register_external("HLP_ISVALIDNPC", [this](DaedalusVm& v) { v.push_int(actor_of(v.pop_instance()) != kNone); });
    vm.register_external("HLP_ISVALIDITEM", [](DaedalusVm& v) { v.push_int(v.pop_instance() != nullptr); });
    vm.register_external("HLP_GETINSTANCEID", [](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        v.push_int(instance ? static_cast<int32_t>(instance->symbol) : -1);
    });
    vm.register_external("HLP_STRCMP", [](DaedalusVm& v) {
        const std::string b = v.pop_string();
        const std::string a = v.pop_string();
        v.push_int(to_upper_ascii(a) == to_upper_ascii(b));
    });
    vm.register_external("CONCATSTRINGS", [](DaedalusVm& v) {
        const std::string b = v.pop_string();
        const std::string a = v.pop_string();
        v.push_string(a + b);
    });
    vm.register_external("INTTOSTRING", [](DaedalusVm& v) { v.push_string(std::to_string(v.pop_int())); });
    vm.register_external("FLOATTOSTRING", [](DaedalusVm& v) { v.push_string(std::to_string(v.pop_float())); });
    vm.register_external("INTTOFLOAT", [](DaedalusVm& v) { v.push_float(static_cast<float>(v.pop_int())); });
    vm.register_external("FLOATTOINT", [](DaedalusVm& v) { v.push_int(static_cast<int32_t>(v.pop_float())); });
}

int32_t NpcSimulation::call(Agent& agent, int32_t function) {
    if (function < 0 || !agent.self) return 0;
    const size_t depth = vm_->stack_size();
    vm_->set_global_instance("SELF", agent.self);
    vm_->set_global_instance("OTHER", agent.other_instance ? agent.other_instance : agent.self);
    vm_->set_global_instance("VICTIM", agent.victim_instance ? agent.victim_instance : agent.self);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(static_cast<uint32_t>(function)) && (script_->symbols[function].flags & kDaedalusReturn) &&
        vm_->stack_size() > depth) {
        result = vm_->pop_int();
    }
    vm_->truncate_stack(depth);
    return result;
}

void NpcSimulation::end_state(Agent& agent) {
    agent.unconscious = false;
    agent.state = -1;
    agent.next_state = -1;
    agent.state_started = false;
    agent.state_ending = false;
}

bool NpcSimulation::queue_empty(const Agent& agent) const {
    return std::all_of(agent.queue.begin(), agent.queue.end(),
                       [](const Message& message) { return overlay_message(message.kind); });
}

void NpcSimulation::clear_queue(Agent& agent, bool keep_overlay) {
    std::deque<Message> kept;
    if (keep_overlay && !agent.queue.empty() && agent.queue.front().kind == Ai::OutputOverlay) {
        kept.push_back(std::move(agent.queue.front()));
        agent.queue.pop_front();
    }
    for (const Message& message : agent.queue) {
        if ((message.kind != Ai::Output && message.kind != Ai::OutputOverlay) || message.stage == 0) continue;
        if (FaceAnimator* face = face_of(agent.actor)) face->stop(kTalkFace);
    }
    agent.queue = std::move(kept);
    agent.queue_cut = true;
    agent.move = FightMove::None;
    agent.move_rest = 0;
    agent.combo.clear();
    agent.path.clear();
    agent.next = 0;
    agent.stopping = -1;
    const auto current = static_cast<int32_t>(scene_.actors[agent.actor].animation);
    if (current >= 0 && (current == agent.walk || current == agent.run || current == agent.wade ||
                         current == agent.walk_gait.start.animation || current == agent.run_gait.start.animation ||
                         current == agent.wade_gait.start.animation)) {
        stop_walking(agent);
        agent.body_state = bs_stand_;
    } else if (agent.diving) {
        play_stand(agent);
    }
    stop_turn(agent);
}

void NpcSimulation::interrupt(Agent& agent, bool keep_mob) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    leave_aim(agent);
    if (!interruptable_override(agent)) {
        const bool swinging = agent.attack_animation >= 0 && playing(agent, agent.attack_animation);
        agent.attack_animation = -1;
        agent.attack = AttackTiming{};
        agent.attack_cut = false;
        agent.attack_end = 0;
        agent.combo.clear();
        agent.run_attack = false;
        agent.casting = false;
        if (swinging) play_stand(agent);
    }
    if (!agent.interaction.empty() && (agent.slot < 0 || !keep_mob || body_interruptable(agent))) {
        drop_items(agent, "");
        agent.item = -1;
        release_slot(agent);
        agent.mob_state = -1;
        agent.interaction.clear();
        agent.base_loop = -1;
        agent.body_state = bs_stand_;
        play_stand(agent);
    }
    stop_overlay(actor, asset);
    if (FaceAnimator* face = face_of(agent.actor)) face->stop(kTalkFace);
    agent.rbt = Agent::Robust{};
}

bool NpcSimulation::interruptable_override(const Agent& agent) const {
    return !gothic1_ && agent.self && vm_->get_int(*agent.self, "C_NPC.BODYSTATEINTERRUPTABLEOVERRIDE") != 0;
}

bool NpcSimulation::body_interruptable(const Agent& agent) const {
    return (agent.body_state & kBodyStateFlags) == kBodyStateInterruptable;
}

void NpcSimulation::set_waypoint(Agent& agent, const std::string& waypoint) {
    if (!waypoint.empty() && agent.self) vm_->set_string(*agent.self, "C_NPC.WP", waypoint);
}

bool NpcSimulation::start_ai_state(Agent& agent, int32_t function, bool end_old, bool routine) {
    if (function < 0 || static_cast<size_t>(function) >= script_->symbols.size() || !agent.self) return false;
    if (!script_->symbols[size_t(function)].name.starts_with("ZS_")) {
        const size_t depth = vm_->stack_size();
        const bool before = agent.state_routine;
        agent.state_routine = routine;
        vm_->set_global_instance("SELF", agent.self);
        ++script_calls_;
        const bool ok = vm_->call(uint32_t(function));
        vm_->truncate_stack(depth);
        vm_->clear_error();
        agent.state_routine = before;
        return ok;
    }
    DaedalusInstance* const other = vm_->global_instance("OTHER");
    DaedalusInstance* const victim = vm_->global_instance("VICTIM");
    const bool late = gothic1_ && end_old && agent.state >= 0;
    if (!late) {
        agent.other_instance = other;
        agent.victim_instance = victim;
    }
    agent.next_state = function;
    agent.next_routine = routine;
    if (end_old) {
        agent.state_ending = true;
    } else {
        agent.state = -1;
        agent.state_ending = false;
        if (function != unconscious_state()) agent.unconscious = false;
        if (agent.interaction.empty()) {
            interrupt(agent, false);
            clear_queue(agent, gothic1_);
        }
    }
    if (!agent.active || agent.removed) return false;
    do_ai_state(agent);
    if (late) {
        agent.other_instance = other;
        agent.victim_instance = victim;
    }
    return true;
}

bool NpcSimulation::activate_rtn_state(Agent& agent, bool force) {
    if (agent.npc >= population_.npcs.size() || !condition_valid(agent.actor)) return false;
    const Npc& npc = population_.npcs[agent.npc];
    if (npc.routine.empty()) {
        if (npc.start_state <= 0) return false;
        if (force) {
            agent.state = -1;
            agent.next_state = -1;
        }
        if (agent.state >= 0 || agent.next_state >= 0) return false;
        return start_ai_state(agent, npc.start_state, true, false);
    }
    const RoutineEntry* entry = active_routine(npc, static_cast<int>(minutes_));
    if (!entry) return false;
    if (!force) {
        if (!queue_empty(agent)) return false;
        if (agent.state >= 0 && agent.state == entry->state_symbol) return true;
        if (agent.state >= 0 ? !agent.state_routine : agent.next_state >= 0) return false;
    }
    set_waypoint(agent, entry->waypoint);
    return start_ai_state(agent, entry->state_symbol, true, true);
}

void NpcSimulation::start_rtn_state(Agent& agent, bool force) {
    agent.routine_pending = false;
    agent.routine_pending = !activate_rtn_state(agent, force);
}

void NpcSimulation::update_single_routine(Agent& agent) {
    if (agent.npc >= population_.npcs.size()) return;
    const Npc& npc = population_.npcs[agent.npc];
    const bool routine = in_routine(agent);
    const RoutineEntry* entry = npc.routine.empty() ? nullptr : active_routine(npc, static_cast<int>(minutes_));
    agent.routine = entry ? static_cast<int>(entry - npc.routine.data()) : -1;
    if (!npc.routine.empty() && !entry) return;
    if (entry) set_waypoint(agent, entry->waypoint);
    if (!routine) return;
    if (!agent.active) {
        if (entry) beam_to_routine(agent, *entry);
        return;
    }
    if (entry && !queue_empty(agent)) return;
    DaedalusInstance* const self = vm_->global_instance("SELF");
    DaedalusInstance* const other = vm_->global_instance("OTHER");
    DaedalusInstance* const victim = vm_->global_instance("VICTIM");
    clear_queue(agent);
    interrupt(agent, false);
    start_rtn_state(agent, entry != nullptr);
    vm_->set_global_instance("SELF", self);
    vm_->set_global_instance("OTHER", other);
    vm_->set_global_instance("VICTIM", victim);
}

int32_t NpcSimulation::unconscious_state() const { return script_->index_of("ZS_UNCONSCIOUS"); }

void NpcSimulation::enter_state(Agent& agent, int32_t function, bool routine) {
    agent.state = function;
    agent.left_state = function;
    agent.state_routine = routine;
    const std::string& name = script_->symbols[size_t(function)].name;
    agent.state_loop = script_->index_of(name + "_LOOP");
    agent.state_end = script_->index_of(name + "_END");
    agent.state_started = false;
    agent.state_ending = false;
    agent.state_time = 0;
}

void NpcSimulation::do_ai_state(Agent& agent) {
    if (!queue_empty(agent)) return;
    if (agent.routine_pending && (agent.state >= 0 ? agent.state_routine : agent.next_state < 0)) {
        start_rtn_state(agent, false);
    }
    if (agent.state < 0) {
        if (agent.next_state < 0) {
            start_rtn_state(agent, false);
        } else {
            agent.last_state = agent.left_state;
            enter_state(agent, agent.next_state, agent.next_routine);
            agent.next_state = -1;
            release_spot(agent);
            std::fill(agent.perceptions.begin(), agent.perceptions.end(), 0);
            agent.perception_order.clear();
        }
    }
    if (agent.state < 0) return;
    if (agent.state_ending) {
        if (agent.state_end >= 0) call(agent, agent.state_end);
        agent.state_ending = false;
        agent.state = -1;
        if (agent.next_state != unconscious_state()) agent.unconscious = false;
        return;
    }
    if (!agent.state_started) {
        agent.state_started = true;
        set_perception_time(agent, kStatePerceptionTime);
        call(agent, agent.state);
        return;
    }
    if (agent.state_loop < 0 || call(agent, agent.state_loop) != 0) agent.state_ending = true;
}

void NpcSimulation::check_routine(Agent& agent, int now) {
    const Npc& npc = population_.npcs[agent.npc];
    if (npc.routine.empty()) return;
    const RoutineEntry* entry = active_routine(npc, now);
    const int routine = entry ? static_cast<int>(entry - npc.routine.data()) : -1;
    if (routine == agent.routine) return;
    if (agent.routine >= 0) agent.last_routine = agent.routine;
    agent.routine = routine;
    if (!entry) return;
    set_waypoint(agent, entry->waypoint);
    if (!in_routine(agent)) return;
    if (!agent.active) {
        beam_to_routine(agent, *entry);
        return;
    }
    start_rtn_state(agent, true);
}

void NpcSimulation::beam_to_routine(Agent& agent, const RoutineEntry& entry) {
    Actor& actor = scene_.actors[agent.actor];
    abort_climb(agent);
    if (agent.diving) {
        actor.lock_root_height = false;
        actor.root_height = std::numeric_limits<float>::quiet_NaN();
        agent.diving = false;
    }
    agent.jumping = false;
    agent.queue.clear();
    agent.path.clear();
    release_spot(agent);
    release_slot(agent);
    drop_items(agent, "");
    agent.item = -1;
    agent.mob_state = -1;
    agent.interaction.clear();
    agent.body_state = bs_stand_;
    end_state(agent);
    if (agent.self) vm_->set_string(*agent.self, "C_NPC.WP", entry.waypoint);
    const auto position = waypoint_positions_.find(entry.waypoint);
    if (position != waypoint_positions_.end()) {
        actor.transform.position = position->second;
        follow_ground(agent);
        agent.yaw = waypoint_yaws_[entry.waypoint];
        actor.transform.rotation = yaw_rotation(agent.yaw);
    }
    play_stand(agent);
}

void NpcSimulation::set_time(int hour, int minute) {
    const int total = std::max(0, hour) * 60 + std::clamp(minute, 0, 59);
    day_ += total / int(kMinutesPerDay);
    minutes_ = float(total % int(kMinutesPerDay));
    const int now = static_cast<int>(minutes_);
    for (Agent& agent : agents_) {
        if (agent.dead) continue;
        const Npc& npc = population_.npcs[agent.npc];
        const RoutineEntry* entry = active_routine(npc, now);
        if (!entry) continue;
        const int routine = static_cast<int>(entry - npc.routine.data());
        if (agent.routine >= 0 && agent.routine != routine) agent.last_routine = agent.routine;
        agent.routine = routine;
        agent.look_order = kNone;
        agent.point_order = kNone;
        agent.point_at_spot = false;
        agent.look_target = kNone;
        aim_combine(scene_.actors[agent.actor].look, 0.5f, 0.5f);
        stop_combine(scene_.actors[agent.actor].point);
        beam_to_routine(agent, *entry);
    }
}

void NpcSimulation::equipment_step(float dt) {
    equipment_rest_ -= dt;
    if (equipment_rest_ > 0 || !catalog_) return;
    equipment_rest_ = kEquipmentCheck;
    for (Agent& agent : agents_) {
        if (!agent.unconscious || agent.dead) continue;
        water_depths(agent);
        if (agent.water_knee >= kWaterSolid) continue;
        const Vec3& p = scene_.actors[agent.actor].transform.position;
        float surface = 0;
        if (light_->water_surface(Vec3{p.x, p.y + 1.0f, p.z}, surface) && surface - p.y >= agent.water_knee) {
            kill_agent(agent, kNone, agent.yaw);
        }
    }
    for (Npc& npc : population_.npcs) {
        std::vector<int32_t> now = npc.inventory.equipment();
        std::sort(now.begin(), now.end());
        if (!npc.equipment_seen) {
            npc.shown_equipment = std::move(now);
            npc.shown_body_revision = npc.body_revision;
            npc.equipment_seen = true;
            continue;
        }
        const bool body = npc.body_revision != npc.shown_body_revision;
        if (now == npc.shown_equipment && !body) continue;
        npc.shown_equipment = std::move(now);
        npc.shown_body_revision = npc.body_revision;
        const std::string armor = npc.visual.armor;
        const auto attachments = npc.visual.attachments;
        refresh_equipment_visual(*catalog_, npc);
        if (!body && npc.visual.armor == armor && npc.visual.attachments == attachments) continue;
        const uint32_t actor = actor_of(npc.script_instance);
        if (actor >= scene_.actors.size()) continue;
        const int64_t asset = npc_asset(scene_, vfs_, npc.visual);
        if (asset >= 0 && scene_.actors[actor].asset == uint32_t(asset)) {
            scene_.actors[actor].materials.clear();
            dress_npc(scene_, vfs_, npc.visual, scene_.actors[actor]);
            continue;
        }
        swap_asset(actor, asset);
    }
}

void NpcSimulation::sync_hero_trafo() {
    if (hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    DaedalusInstance* hero = player_instance();
    if (!hero || !vm_->libraries().ikarus()) return;
    const Transform& t = scene_.actors[hero_actor_].transform;
    const auto& m = t.rotation;
    const std::array<float, 16> trafo{m[0], m[1], m[2], t.position.x, m[3], m[4], m[5], t.position.y,
                                      m[6], m[7], m[8], t.position.z, 0, 0, 0, 1};
    for (uint32_t k = 0; k < trafo.size(); ++k) {
        *vm_->foreign_word(*hero, -1, kVobTrafoOffset + 4 * k) = std::bit_cast<int32_t>(trafo[k]);
    }
}

void NpcSimulation::update(float dt, float time_scale) {
    frame_dt_ = dt;
    sync_hero_trafo();
    vm_->libraries().update(*vm_, dt, false);
    spawn_pending();
    item_effects_step();
    blood_step(dt);
    equipment_step(dt);
    regeneration_step(dt);
    news_step(dt);
    if (hero_ && hero_->status().falls != hero_falls_) {
        hero_falls_ = hero_->status().falls;
        fall_hero(hero_->status().fall_damage);
    }
    if (hero_ && hero_->status().drown_hits != hero_drowns_) {
        const uint32_t hits = hero_->status().drown_hits - hero_drowns_;
        hero_drowns_ = hero_->status().drown_hits;
        drown_hero(hits);
    }
    clock_ += double(std::max(dt, 0.0f));
    const float advanced = minutes_ + dt * time_scale / 60.0f;
    const bool new_day = advanced >= kMinutesPerDay;
    if (new_day) day_ += static_cast<int>(advanced / kMinutesPerDay);
    minutes_ = std::fmod(advanced, kMinutesPerDay);
    const int now = static_cast<int>(minutes_);
    if (new_day) refresh_npcs();
    if (mob_scene_) mob_scene_->update_routines(day_, minutes_);
    object_routine_step();
    overlay_step();
    build_grid();
    for (float& rest : refuse_talk_) rest = std::max(0.0f, rest - dt);
    spawn_step(dt);
    for (Agent& agent : agents_) {
        if (agent.controlled || agent.removed) continue;
        if (climb_step(agent) || jump_step(agent, dt)) {
            check_routine(agent, now);
            if (agent.active) perceive(agent, dt);
            continue;
        }
        advance_animation(agent, dt);
        if (agent.dead) continue;
        agent.parry_rest = std::max(0.0f, agent.parry_rest - dt);
        advance_attack(agent, dt);
        check_routine(agent, now);
        if (!agent.active) continue;
        random_ani_step(agent, dt);
        think(agent, dt);
        perceive(agent, dt);
        gesture_step(agent, dt);
    }
    update_arrows(dt);
    timed_overlay_step(dt);
    face_step(dt);
    hero_magic_step(dt);
    magic_hands_step();
    hero_ai_step(dt);
    hero_noise_step(dt);
    hero_observe_step();
    hero_room_step();
    hero_weapon_step();
    hero_fight_step(dt);
    frontier_step(dt);
    animation_events_.update(scene_, dt, [this](size_t actor, const AnimationEvent& event) {
        munition_event(uint32_t(actor), event);
    });
}

float NpcSimulation::spawn_distance(const Vec3& a, const Vec3& b) const {
    float d[3] = {std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.z - b.z)};
    std::sort(d, d + 3);
    return (d[2] - d[2] * 0.0625f) + (d[0] + d[1]) * 0.25f + (d[0] + d[1]) * 0.125f;
}

bool NpcSimulation::dead_removable(const Agent& agent) const {
    if (!agent.dead || agent.removed || agent.npc >= population_.npcs.size() || !agent.self) return false;
    if (!gothic1_ && vm_->get_int(*agent.self, "C_NPC.GUILD") == kGuildNeverRemoved) return false;
    const Npc& npc = population_.npcs[agent.npc];
    if (catalog_) {
        const int32_t mission = catalog_->constants().mission;
        for (const InventoryStack& stack : npc.inventory.stacks()) {
            const ItemDef* def = catalog_->def(stack.item);
            if (stack.count > 0 && def && (def->flags & mission) != 0) return false;
        }
    }
    const Vec3 center = spawn_center();
    const float range = remove_range_ * spawn_factor(agent);
    if (spawn_distance(scene_.actors[agent.actor].transform.position, center) < range) return false;
    if (gothic1_) return true;
    return spawn_distance(spawn_home(agent), center) >= range;
}

float NpcSimulation::spawn_factor(const Agent& agent) const {
    if (!gothic1_ || agent.npc >= population_.npcs.size()) return 1.0f;
    const uint32_t symbol = population_.npcs[agent.npc].instance;
    if (symbol >= script_->symbols.size() || to_upper_ascii(script_->symbols[symbol].name) != "SLEEPER") return 1.0f;
    return kSpawnSleeperFactor;
}

Vec3 NpcSimulation::spawn_center() const {
    if (hero_actor_ != kNoHero && hero_actor_ < scene_.actors.size()) return scene_.actors[hero_actor_].transform.position;
    return focus_;
}

bool NpcSimulation::going(size_t agent) const {
    if (agent >= agents_.size() || agents_[agent].queue.empty()) return false;
    switch (agents_[agent].queue.front().kind) {
        case Ai::GotoWp:
        case Ai::GotoFp:
        case Ai::GotoNextFp:
        case Ai::GotoNpc:
        case Ai::GotoItem:
        case Ai::GoRoute: return true;
        default: return false;
    }
}

bool NpcSimulation::routine_place(size_t agent, Vec3& place) const {
    if (agent >= agents_.size() || agents_[agent].npc >= population_.npcs.size()) return false;
    const Agent& a = agents_[agent];
    if (a.dead || a.removed || !a.state_routine) return false;
    const RoutineEntry* entry = active_routine(population_.npcs[a.npc], static_cast<int>(minutes_));
    if (!entry) return false;
    const auto found = waypoint_positions_.find(entry->waypoint);
    if (found == waypoint_positions_.end()) return false;
    place = found->second;
    return true;
}

Vec3 NpcSimulation::spawn_home(const Agent& agent) const { return routine_position(agent); }

Vec3 NpcSimulation::routine_position(const Agent& agent) const {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    if (agent.npc >= population_.npcs.size()) return p;
    const Npc& npc = population_.npcs[agent.npc];
    if (npc.routine.empty()) return agent.home;
    const int now = static_cast<int>(minutes_);
    const RoutineEntry* current = active_routine(npc, now);
    const RoutineEntry* last = agent.last_routine >= 0 && size_t(agent.last_routine) < npc.routine.size()
                                   ? &npc.routine[size_t(agent.last_routine)]
                                   : nullptr;
    if (last == current) last = nullptr;
    const auto waypoint = [this](const RoutineEntry* entry, Vec3& out) {
        if (!entry) return false;
        const auto found = waypoint_positions_.find(entry->waypoint);
        if (found == waypoint_positions_.end()) return false;
        out = found->second;
        return true;
    };
    Vec3 out = p;
    if (!current) {
        waypoint(last, out);
        return out;
    }
    const int from = last ? navigator_.find(last->waypoint) : -1;
    const int to = navigator_.find(current->waypoint);
    if (from < 0 || to < 0) {
        if (!waypoint(current, out)) waypoint(last, out);
        return out;
    }
    if (agent.route.from != from || agent.route.to != to) {
        agent.route.from = from;
        agent.route.to = to;
        agent.route.points.clear();
        if (!navigator_.path(from, to, agent.route.points)) agent.route.points.clear();
    }
    const std::vector<Vec3>& points = agent.route.points;
    if (points.empty()) {
        if (!waypoint(current, out)) waypoint(last, out);
        return out;
    }
    int hour = now / 60;
    const int start_hour = current->start / 60;
    if (hour < start_hour) hour += 24;
    const int elapsed = (hour - start_hour) * 60 - current->start % 60 + now % 60;
    float remaining = kRoutineSpeed * 100000.0f * (1.0f / 60.0f) * float(elapsed);
    for (size_t i = 1; i < points.size(); ++i) {
        const float length = spawn_distance(points[i - 1], points[i]);
        remaining -= length;
        if (remaining > 0) continue;
        const float t = length > 0 ? (remaining + length) / length : 0.0f;
        const Vec3& a = points[i - 1];
        const Vec3& b = points[i];
        return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
    }
    return points.back();
}

void NpcSimulation::spawn_step(float dt) {
    const Vec3 center = spawn_center();
    for (Agent& agent : agents_) {
        if (agent.controlled || agent.removed || !agent.active) continue;
        spawn_check_remove(agent, center);
    }
    spawn_timer_ += std::max(dt, 0.0f) * 1000.0f;
    if (spawn_timer_ < kSpawnInsertTime) return;
    spawn_timer_ -= kSpawnInsertTime;
    spawn_check_insert(center);
    respawn_check_insert(center);
}

void NpcSimulation::respawn_npc(Agent& agent) {
    if (agent.npc >= population_.npcs.size() || !agent.self) return;
    Npc& dead = population_.npcs[agent.npc];
    if (!dead.respawn) return;
    dead.respawn = false;
    const int32_t delay = vm_->get_int(*agent.self, "C_NPC.SPAWNDELAY");
    const uint32_t symbol = dead.instance;
    const std::string spawn = dead.spawnpoint;
    population_.npcs.emplace_back();
    Npc& npc = population_.npcs.back();
    if (!construct_npc(*vm_, symbol, spawn, npc)) {
        population_.npcs.pop_back();
        return;
    }
    npc.respawn = true;
    if (npc.script_instance) vm_->set_int(*npc.script_instance, "C_NPC.SPAWNDELAY", delay);
    respawns_.push_back(Respawn{population_.npcs.size() - 1, float(delay) * kRespawnHour, false});
}

void NpcSimulation::respawn_check_insert(const Vec3& center) {
    for (size_t i = 0; i < respawns_.size();) {
        Respawn& respawn = respawns_[i];
        if (respawn.timer > 0) {
            respawn.timer -= kSpawnInsertTime;
            ++i;
            continue;
        }
        const auto point = waypoint_positions_.find(population_.npcs[respawn.npc].spawnpoint);
        if (point == waypoint_positions_.end()) {
            respawns_.erase(respawns_.begin() + std::ptrdiff_t(i));
            continue;
        }
        if (spawn_distance(point->second, center) >= insert_range_) {
            respawn.insertable = true;
            ++i;
            continue;
        }
        if (!respawn.insertable) {
            ++i;
            continue;
        }
        pending_spawns_.push_back(respawn.npc);
        respawns_.erase(respawns_.begin() + std::ptrdiff_t(i));
    }
}

void NpcSimulation::spawn_check_remove(Agent& agent, const Vec3& center) {
    if (!agent.dead && agent.unconscious) return;
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const float range = remove_range_ * spawn_factor(agent);
    if (spawn_distance(p, center) <= range) return;
    if (spawn_distance(spawn_home(agent), center) < range) return;
    interrupt(agent, false);
    set_in_world(agent, false);
    agent.spawn_flag = true;
    agent.spawned_out = true;
}

void NpcSimulation::set_in_world(Agent& agent, bool in_world) {
    agent.active = in_world;
    if (!agent.removed) scene_.actors[agent.actor].hidden = !in_world;
}

void NpcSimulation::spawn_check_insert(const Vec3& center) {
    for (Agent& agent : agents_) {
        if (agent.controlled || agent.removed || agent.active) continue;
        if (agent.dead && dead_removable(agent)) {
            remove_agent(agent);
            continue;
        }
        Actor& actor = scene_.actors[agent.actor];
        const Vec3 at = agent.restored ? actor.transform.position : spawn_home(agent);
        agent.restored = false;
        if (spawn_distance(at, center) >= insert_range_ * spawn_factor(agent)) {
            agent.spawn_flag = true;
            continue;
        }
        if (!agent.spawn_flag) continue;
        set_in_world(agent, true);
        if (!agent.spawned_out) {
            if (!agent.dead) equip_at_insert(agent);
            continue;
        }
        agent.spawned_out = false;
        if (!agent.dead) {
            if (agent.diving) {
                actor.lock_root_height = false;
                actor.root_height = std::numeric_limits<float>::quiet_NaN();
                agent.diving = false;
            }
            abort_climb(agent);
            agent.jumping = false;
            release_spot(agent);
            interrupt(agent, false);
            clear_queue(agent);
            if (!agent.monster && agent.weapon != WeaponMode::None) set_fight_mode(agent, WeaponMode::None);
            agent.walk_mode = 0;
            agent.body_state = bs_stand_;
        }
        actor.transform.position = at;
        follow_ground(agent);
        actor.transform.position = free_position(agent, actor.transform.position);
        follow_ground(agent);
        if (agent.dead) continue;
        equip_at_insert(agent);
        play_stand(agent);
        start_rtn_state(agent, true);
        refresh_at_insert(agent);
    }
}

void NpcSimulation::equip_at_insert(Agent& agent) {
    if (!agent.self || !catalog_) return;
    if (mod_.best_weapons_skip_immortal && vm_->get_int(*agent.self, "C_NPC.FLAGS") == mod_.npc_flag_immortal) return;
    equip_best(agent.self, catalog_->constants().kat_melee);
    equip_best(agent.self, catalog_->constants().kat_ranged);
}

void NpcSimulation::refresh_at_insert(Agent& agent) {
    if (gothic1_ || !agent.self) return;
    const int32_t function = script_->index_of("B_REFRESHATINSERT");
    if (function < 0) return;
    vm_->set_global_instance("SELF", agent.self);
    ++script_calls_;
    vm_->call(uint32_t(function));
    vm_->clear_error();
}

void NpcSimulation::remove_agent(Agent& agent) {
    agent.removed = true;
    agent.active = false;
    agent.queue.clear();
    agent.path.clear();
    release_slot(agent);
    scene_.actors[agent.actor].hidden = true;
}

void NpcSimulation::refresh_npcs() {
    for (Agent& agent : agents_) refresh_npc(agent);
    delete_torches();
}

void NpcSimulation::delete_torches() {
    if (!interaction_) return;
    const int32_t torch = script_->index_of("ITLSTORCHBURNING");
    if (torch >= 0) interaction_->remove_moved_items(torch);
}

void NpcSimulation::refresh_npc(Agent& agent) {
    if (!agent.self || agent.dead || agent.removed || agent.npc >= population_.npcs.size()) return;
    if (vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints) <= 0 || is_monster(agent)) return;
    if (gothic1_ && agent.active) return;
    Npc& npc = population_.npcs[agent.npc];
    if (catalog_) {
        const ItemConstants& constants = catalog_->constants();
        if (npc.inventory.equipped(EquipSlot::Armor) < 0) {
            for (const InventoryStack& stack : npc.inventory.stacks()) {
                const ItemDef* def = catalog_->def(stack.item);
                if (!def || !npc_can_use(agent.self, *def) || ((def->flags | def->main_flag) & constants.kat_armor) == 0) {
                    continue;
                }
                if (!npc.inventory.is_equipped(def->symbol)) npc.inventory.equip(*catalog_, def->symbol);
                break;
            }
        }
        if (npc.inventory.equipped(EquipSlot::Armor) < 0) {
            const int32_t refresh = script_->index_of("B_REFRESHARMOR");
            if (refresh >= 0) call(agent, refresh);
        }
        for (const InventoryStack& stack : npc.inventory.stacks()) {
            const ItemDef* def = catalog_->def(stack.item);
            if (!def || ((def->flags | def->main_flag) & constants.kat_ranged) == 0 || !npc_can_use(agent.self, *def)) {
                continue;
            }
            if (def->munition >= 0 && npc.inventory.count(def->munition) <= 0) {
                npc.inventory.add(def->munition, kRefreshMunition);
            }
            break;
        }
    }
    vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpointsMax),
                 AttrHitpoints);
    vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrManaMax), AttrMana);
}

void NpcSimulation::capture_ai(uint32_t actor, NpcRecord& record) const {
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        record.attitude = agent.attitude;
        record.temp_attitude = agent.temp_attitude;
        if (agent.state >= 0 && size_t(agent.state) < script_->symbols.size()) {
            record.state = script_->symbols[size_t(agent.state)].name;
            record.state_routine = agent.state_routine;
        }
        if (agent.last_state >= 0 && size_t(agent.last_state) < script_->symbols.size()) {
            record.last_state = script_->symbols[size_t(agent.last_state)].name;
        }
        if (agent.next_state >= 0 && size_t(agent.next_state) < script_->symbols.size()) {
            record.next_state = script_->symbols[size_t(agent.next_state)].name;
            record.next_routine = agent.next_routine;
        }
        record.routine_pending = agent.routine_pending;
        record.in_world_known = true;
        record.in_world = agent.active;
        record.home = agent.home;
        record.enemy = agent.enemy == kNone ? -1 : news_ref(agent.enemy);
        record.weapon = static_cast<int32_t>(agent.weapon);
        record.removed = agent.removed;
        record.spawn_state = true;
        record.spawn_flag = agent.spawn_flag;
        record.spawned_out = agent.spawned_out;
        if (const auto overlay = overlays_.find(agent.self); overlay != overlays_.end()) {
            record.routine.clear();
            for (const RoutineEntry& entry : overlay->second.saved) {
                record.routine.push_back(RoutineRecord{entry.start, entry.stop, entry.waypoint, entry.state});
            }
            record.has_routine = !record.routine.empty();
        }
        capture_news(actor, record);
        return;
    }
}

void NpcSimulation::restore_ai(uint32_t actor, const NpcRecord& record, bool reentry) {
    if (!record.extended) return;
    for (Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        agent.attitude = record.attitude;
        agent.temp_attitude = record.temp_attitude;
        agent.last_state = record.last_state.empty() ? -1 : script_->index_of(record.last_state);
        if (record.spawn_state) {
            agent.spawn_flag = record.spawn_flag;
            agent.spawned_out = record.spawned_out;
        }
        restore_news(actor, record);
        if (record.removed) {
            remove_agent(agent);
            return;
        }
        if (record.in_world_known) agent.home = record.home;
        const Npc& npc = population_.npcs[agent.npc];
        if (reentry && (!npc.routine.empty() || agent.dead)) return;
        if (!reentry) {
            if (record.in_world_known) {
                set_in_world(agent, record.in_world);
            } else if (!agent.spawned_out) {
                agent.restored = true;
            }
        }
        if (agent.dead) return;
        const int32_t state = record.state.empty() ? -1 : script_->index_of(record.state);
        const int32_t next = record.next_state.empty() ? -1 : script_->index_of(record.next_state);
        if (state >= 0 && (record.in_world_known || !record.state_routine)) enter_state(agent, state, record.state_routine);
        if (next >= 0) {
            agent.next_state = next;
            agent.next_routine = record.next_routine;
        }
        agent.routine_pending = record.routine_pending;
        agent.enemy = record.enemy == -1 ? kNone : news_actor(record.enemy);
        if (record.in_world_known && record.weapon != 0 && !agent.monster) {
            set_fight_mode(agent, static_cast<WeaponMode>(record.weapon));
        }
        return;
    }
}

void NpcSimulation::think(Agent& agent, float dt) {
    if (agent.state >= 0 && agent.state_started && !agent.state_ending) agent.state_time += dt;
    for (Message& message : agent.queue) {
        if (message.id == 0) message.id = ++message_serial_;
    }
    agent.queue_cut = false;
    size_t index = 0;
    while (index < agent.queue.size()) {
        const uint64_t id = agent.queue[index].id;
        const bool overlay = overlay_message(agent.queue[index].kind);
        const bool done = run(agent, agent.queue[index], dt);
        const auto it = std::find_if(agent.queue.begin(), agent.queue.end(), [id](const Message& m) { return m.id == id; });
        if (it == agent.queue.end() || agent.queue_cut) break;
        index = size_t(it - agent.queue.begin());
        if (done) {
            agent.queue.erase(it);
        } else {
            ++index;
        }
        if (!overlay) break;
    }
    if (agent.dead) return;
    do_ai_state(agent);
}

bool NpcSimulation::waypoint_place(const std::string& name, Vec3& position, float& yaw) const {
    const auto found = waypoint_positions_.find(to_upper_ascii(name));
    if (found == waypoint_positions_.end()) return false;
    position = found->second;
    const auto heading = waypoint_yaws_.find(found->first);
    yaw = heading == waypoint_yaws_.end() ? 0.0f : heading->second;
    return true;
}

void NpcSimulation::set_perception_time(Agent& agent, float seconds) {
    agent.perception_time = seconds;
    if (seconds <= 0 || agent.perception_rest <= seconds) return;
    while (agent.perception_rest > seconds) agent.perception_rest -= seconds;
}

bool NpcSimulation::stand_reached(Agent& agent) {
    if (agent.water_level >= 2) return true;
    if (!gothic1_ && agent.npc < population_.npcs.size() && population_.npcs[agent.npc].true_guild == kStandUpGuild) return true;
    const Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    const int32_t current = static_cast<int32_t>(actor.animation);
    int32_t stand = agent.walk_mode == 0 ? agent.stand_run : agent.stand_walk;
    if (agent.water_level == 1 && agent.wade_gait.stand >= 0 && agent.wade >= 0) stand = agent.wade_gait.stand;
    if (stand < 0 || current == stand || current == agent.stand_run || current == agent.stand_walk) return true;
    if (current < 0 || size_t(current) >= asset.animations.size()) return true;
    const Animation& a = asset.animations[size_t(current)];
    if (a.next == a.name || a.next.empty() || actor.animation_time >= a.duration()) play_stand(agent);
    return false;
}

bool NpcSimulation::run(Agent& agent, Message& message, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    switch (message.kind) {
        case Ai::Attack:
            return fight_action(agent, dt);
        case Ai::DrawWeapon:
            return run_draw(agent, message);
        case Ai::WalkMode:
            agent.walk_mode = message.a;
            return true;
        case Ai::GotoWp:
            if (message.stage == 0) message.a = navigator_.find(message.text);
            return go_route(agent, message.a, message.stage, dt);
        case Ai::GotoFp:
        case Ai::GotoNextFp: {
            if (message.stage == 0) {
                const int32_t spot = find_spot_exe(agent, message.text, message.kind == Ai::GotoFp, kSpotRange);
                if (spot < 0) return true;
                agent.spot = spot;
                spots_[size_t(spot)].owner = static_cast<int32_t>(agent.actor);
                spots_[size_t(spot)].reserved_until = clock_ + kSpotReserve;
                message.a = spot;
                message.stage = 1;
            }
            if (message.a < 0 || size_t(message.a) >= spots_.size()) return true;
            if (message.stage == 1) {
                if (!goto_spot(agent, spots_[size_t(message.a)].position, message.sub, dt)) return false;
                message.stage = 2;
            }
            if (message.a < 0 || size_t(message.a) >= spots_.size()) return true;
            return turn_to(agent, spots_[size_t(message.a)].yaw, dt);
        }
        case Ai::GotoNpc: {
            if (message.other == kNone || message.other >= scene_.actors.size()) return true;
            if (message.stage == 0) {
                if (agent.rbt.vob != message.other) rbt_reset(agent);
                message.stage = 1;
            }
            return goto_vob(agent, message.other, nullptr, dt);
        }
        case Ai::AlignToWp: {
            const int32_t nearest = navigator_.nearest_waynet(actor.transform.position);
            if (nearest < 0) return true;
            return turn_to(agent, waypoint_yaws_[navigator_.name(nearest)], dt);
        }
        case Ai::AlignToFp: {
            if (message.stage == 0) {
                message.a = -1;
                const Vec3& p = actor.transform.position;
                for_each_search(spot_grid_, p, [&](uint32_t i) {
                    if (message.a >= 0) return;
                    const Spot& spot = spots_[i];
                    if (std::abs(spot.position.x - p.x) > kAlignSpotRange || std::abs(spot.position.y - p.y) > kAlignSpotRange ||
                        std::abs(spot.position.z - p.z) > kAlignSpotRange) {
                        return;
                    }
                    if (spot.owner == static_cast<int32_t>(agent.actor)) message.a = int32_t(i);
                });
                if (message.a < 0) return true;
                message.stage = 1;
            }
            return turn_to(agent, spots_[size_t(message.a)].yaw, dt);
        }
        case Ai::TurnToNpc: {
            if (message.other == kNone || message.other == agent.actor) return true;
            const Vec3& target = scene_.actors[message.other].transform.position;
            const Vec3& p = actor.transform.position;
            if (distance_xz(p, target) < 1.0f) return true;
            return turn_to(agent, std::atan2(target.x - p.x, target.z - p.z), dt);
        }
        case Ai::StandUp: {
            if (!agent.interaction.empty()) {
                message.a = -1;
                return run_use(agent, message, dt);
            }
            if (message.stage == 0) {
                agent.body_state = bs_stand_;
                const ActorAsset& asset = scene_.assets[actor.asset];
                int32_t exit = -1;
                if (agent.base_loop >= 0) {
                    const std::string& current = asset.animations[agent.base_loop].name;
                    if (current.starts_with("S_")) exit = animation(agent, "T_" + current.substr(2) + "_2_STAND");
                }
                if (exit < 0) {
                    const int32_t current = static_cast<int32_t>(actor.animation);
                    if (agent.base_loop >= 0) {
                        play_stand(agent);
                    } else if (current == agent.walk || current == agent.run ||
                               current == agent.walk_gait.start.animation || current == agent.run_gait.start.animation) {
                        stop_turn(agent);
                        stop_walking(agent);
                    }
                    if (agent.move == FightMove::Run || agent.move == FightMove::Turn) {
                        agent.move = FightMove::None;
                        agent.move_rest = 0;
                    }
                    message.stage = 2;
                    return stand_reached(agent);
                }
                agent.base_loop = -1;
                play(agent, exit);
                message.a = exit;
                message.stage = 1;
            }
            if (message.stage == 1) {
                if (playing(agent, message.a)) return false;
                message.stage = 2;
            }
            return stand_reached(agent);
        }
        case Ai::StandUpQuick:
            drop_items(agent, "");
            agent.item = -1;
            release_slot(agent);
            agent.mob_state = -1;
            agent.interaction.clear();
            agent.body_state = bs_stand_;
            play_stand(agent);
            return true;
        case Ai::PlayAni: {
            if (message.stage == 0) {
                if (!message.extra.empty() && vm_->libraries().ai_function(*vm_, message.extra)) return true;
                const auto shown = static_cast<int32_t>(actor.animation);
                const size_t to_stand = message.text.find("_2_STAND");
                if (to_stand != std::string::npos && to_stand > 0 && (shown == agent.stand_walk || shown == agent.stand_run)) {
                    play_stand(agent);
                    return true;
                }
                const int32_t index = animation(agent, message.text);
                if (index < 0) return true;
                play(agent, index);
                if (agent.slot < 0 || agent.interaction.empty()) agent.body_state = message.a == 1 ? message.b : bs_stand_;
                message.a = index;
                message.stage = 1;
                const Animation& a = scene_.assets[actor.asset].animations[index];
                if (a.next == a.name) return true;
            }
            return !playing(agent, message.a);
        }
        case Ai::Wait:
            message.seconds -= dt;
            return message.seconds <= 0;
        case Ai::TakeItem: {
            const Vec3& p = actor.transform.position;
            if (agent.water_level >= 2 && message.stage < 2) {
                if (interaction_ && interaction_->claim_item(message.a, message.at)) {
                    population_.npcs[agent.npc].inventory.add(message.a, 1);
                }
                if (message.extra == "row") stop_row_combine(actor);
                return true;
            }
            if (message.stage == 0) {
                if (distance_xz(p, message.at) >= 1.0f &&
                    !turn_to(agent, std::atan2(message.at.x - p.x, message.at.z - p.z), dt)) {
                    return false;
                }
                message.stage = 1;
                ActorAsset& asset = scene_.assets[actor.asset];
                const float root =
                    asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
                message.extra.clear();
                message.seconds = std::clamp((message.at.y - (p.y + root * actor.scale.y) + kTakeOffset) * kTakeScale, 0.0f, 1.0f);
                if (start_row_combine(actor, asset, vfs_, "C_STAND_2_IGET_", message.seconds)) {
                    message.extra = "row";
                    message.b = int32_t(actor.animation);
                    message.timer = asset.animations[actor.animation].duration();
                    return false;
                }
                message.b = animation(agent, "T_STAND_2_IGET");
                if (message.b >= 0) {
                    play(agent, message.b);
                    return false;
                }
            }
            const bool row = message.extra == "row";
            if (message.stage == 1) {
                if (row) {
                    message.timer -= dt;
                    if (message.timer > 0) return false;
                } else if (message.b >= 0 && playing(agent, message.b)) {
                    return false;
                }
                if (interaction_ && interaction_->claim_item(message.a, message.at)) {
                    population_.npcs[agent.npc].inventory.add(message.a, 1);
                }
                message.stage = 2;
                if (row) {
                    ActorAsset& asset = scene_.assets[actor.asset];
                    if (start_row_combine(actor, asset, vfs_, "C_IGET_2_STAND_", message.seconds)) {
                        message.timer = asset.animations[actor.animation].duration();
                        return false;
                    }
                    stop_row_combine(actor);
                    play_stand(agent);
                    return true;
                }
                message.b = animation(agent, "T_IGET_2_STAND");
                if (message.b < 0) return true;
                play(agent, message.b);
                return false;
            }
            if (row) {
                message.timer -= dt;
                if (message.timer > 0) return false;
                stop_row_combine(actor);
                play_stand(agent);
                return true;
            }
            return !playing(agent, message.b);
        }
        case Ai::ReadySpell:
            return ready_spell(agent, message.a, message.b);
        case Ai::UnreadySpell:
            if (MagicBook* book = book_of(agent.actor, false)) book_hand(agent.actor, *book, false);
            play_stand(agent);
            set_fight_mode(agent, WeaponMode::None);
            return true;
        case Ai::SetNpcsToState: {
            const Vec3& p = actor.transform.position;
            for (Agent& other : agents_) {
                if (&other == &agent || other.dead || !other.self) continue;
                if (vm_->get_int(*other.self, "C_NPC.ATTRIBUTE", 0) <= 0) continue;
                if (distance3(p, scene_.actors[other.actor].transform.position) > float(message.b)) continue;
                vm_->set_global_instance("OTHER", agent.self);
                vm_->set_global_instance("VICTIM", agent.self);
                start_ai_state(other, message.a, false, false);
            }
            return true;
        }
        case Ai::ItemEffect:
            if (item_actions_ && agent.self) {
                if (Npc* npc = npc_of_instance(agent.self)) item_actions_->use(agent.self, npc->inventory, message.b, 0);
            }
            return true;
        case Ai::StopFx:
            if (fx_) fx_->stop_by_name(message.text);
            return true;
        case Ai::FinishingMove:
            return run_finishing_move(agent, message);
        case Ai::EquipBest:
            equip_best(agent.self, message.a);
            return true;
        case Ai::UnequipArmor:
            if (Npc* npc = npc_of_instance(agent.self)) npc->inventory.unequip(EquipSlot::Armor);
            return true;
        case Ai::GoRoute:
            if (message.stage == 0) message.a = navigator_.nearest_waynet(message.at);
            return go_route(agent, message.a, message.stage, dt);
        case Ai::GotoItem:
            if (message.stage == 0) {
                rbt_reset(agent);
                message.stage = 1;
            }
            return goto_vob(agent, kNone, &message.at, dt);
        case Ai::UseMob:
        case Ai::UseItem:
            return run_use(agent, message, dt);
        case Ai::StartState: {
            const Message order = message;
            set_waypoint(agent, order.text);
            vm_->set_global_instance("OTHER", order.other_instance);
            vm_->set_global_instance("VICTIM", order.victim_instance);
            clear_queue(agent, gothic1_);
            start_ai_state(agent, order.a, order.b != 0, false);
            return true;
        }
        case Ai::ContinueRoutine:
            clear_queue(agent, gothic1_);
            end_state(agent);
            start_rtn_state(agent, false);
            return true;
        case Ai::StopLookAt:
            agent.look_order = kNone;
            agent.look_target = kNone;
            agent.look_at_spot = false;
            aim_combine(actor.look, 0.5f, 0.5f);
            return true;
        case Ai::LookAt: {
            if (navigator_.find(message.text) >= 0) return true;
            const auto spot = waypoint_positions_.find(message.text);
            if (spot == waypoint_positions_.end()) return true;
            if (!prepare_combine(scene_.assets[actor.asset], vfs_, "T_LOOK", actor.look)) return true;
            agent.look_order = kNone;
            agent.look_target = kNone;
            agent.look_at_spot = true;
            agent.look_spot = spot->second;
            return true;
        }
        case Ai::StopPointAt:
            agent.point_order = kNone;
            agent.point_at_spot = false;
            stop_combine(actor.point);
            return true;
        case Ai::Teleport: {
            const auto spot = waypoint_positions_.find(message.text);
            if (spot == waypoint_positions_.end()) return true;
            agent.path.clear();
            actor.transform.position = spot->second;
            follow_ground(agent);
            agent.yaw = waypoint_yaws_[message.text];
            actor.transform.rotation = yaw_rotation(agent.yaw);
            play_stand(agent);
            return true;
        }
        case Ai::Dodge: {
            if (message.stage == 0) {
                if (!agent.interaction.empty()) return true;
                const int32_t jump = animation(agent, "T_JUMPB");
                if (jump < 0) return true;
                const Vec3& p = actor.transform.position;
                const Vec3 back{p.x - std::sin(agent.yaw) * kDodgeSpace, p.y, p.z - std::cos(agent.yaw) * kDodgeSpace};
                for (const float height : {kKneeHeight, kChestHeight}) {
                    const Vec3 from{p.x, p.y + height, p.z};
                    const Vec3 to{back.x, back.y + height, back.z};
                    if (light_->segment_hits(from, to) || (collision_ && collision_->segment_hits(from, to))) return true;
                }
                stop_walking(agent);
                play(agent, jump);
                message.a = jump;
                message.stage = 1;
                return false;
            }
            if (!playing(agent, message.a)) return true;
            apply_fight_motion(agent, dt);
            return false;
        }
        case Ai::Output: {
            if (message.stage == 0) {
                message.seconds = output_duration(agent.self, message.text, message.b != 0);
                if (message.serial != 0 && dialogue_) dialogue_->release(message.serial);
                const int gesture = 1 + static_cast<int>(random01() * 21.0f);
                char name[32];
                std::snprintf(name, sizeof(name), "T_DIALOGGESTURE_%02d", gesture);
                const int32_t index = animation(agent, name);
                if (index >= 0 && agent.interaction.empty()) play(agent, index);
                if (FaceAnimator* face = face_of(agent.actor)) face->start(kTalkFace, 1.0f, -2.0f);
                message.stage = 1;
            }
            if (message.serial != 0) {
                if (dialogue_ && !dialogue_->line_done(message.serial)) return false;
            } else {
                message.seconds -= dt;
                if (message.seconds > 0) return false;
            }
            stop_overlay(actor, scene_.assets[actor.asset]);
            if (FaceAnimator* face = face_of(agent.actor)) face->stop(kTalkFace);
            return true;
        }
        case Ai::WaitTillEnd:
            return !message_queued(message.other, message.wait);
        case Ai::PrintScreen:
            if (print_hook_) print_hook_(message.text, message.a, message.b, message.extra, int32_t(message.seconds));
            return true;
        case Ai::ProcessInfos:
            if (!dialogue_) return true;
            if (message.stage == 0) {
                dialogue_->request_talk(agent.self);
                message.stage = 1;
            }
            return !dialogue_->talk_active();
        case Ai::StopProcessInfos:
            if (dialogue_) dialogue_->release(message.serial);
            return true;
        case Ai::QuickLook:
            return run_quick_look(agent, message, dt);
        case Ai::TurnAway:
            return run_turn_away(agent, message, dt);
        case Ai::WhirlAround:
            return run_whirl_around(agent, message, dt);
        case Ai::StopAim:
            leave_aim(agent);
            return true;
        case Ai::DropItem:
            return run_drop_item(agent, message);
        case Ai::PlayOverlay: {
            ActorAsset& asset = scene_.assets[actor.asset];
            const int32_t index = asset.ensure_animation(vfs_, message.text);
            if (index >= 0) start_overlay(actor, asset, index);
            if (agent.slot < 0 || agent.interaction.empty()) agent.body_state = bs_stand_;
            return true;
        }
        case Ai::OutputOverlay: {
            FaceAnimator* face = face_of(agent.actor);
            if (message.stage == 0) {
                message.seconds = output_duration(agent.self, message.text, true);
                if (face) face->start(kTalkFace, 1.0f, -2.0f);
                message.stage = 1;
                return false;
            }
            message.seconds -= dt;
            if (message.seconds > 0) return false;
            if (face) face->stop(kTalkFace);
            return true;
        }
    }
    return true;
}

bool NpcSimulation::run_draw(Agent& agent, Message& message) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    auto finish = [&]() {
        const WeaponMode wanted = static_cast<WeaponMode>(message.b);
        if (agent.weapon != wanted) set_fight_mode(agent, wanted);
        if (message.text == "UNEQUIP") unequip_weapons(agent);
        play_stand(agent);
        return true;
    };
    auto start = [&](const std::string& name, int next) {
        const int32_t index = asset.ensure_animation(vfs_, name);
        message.stage = next;
        message.other = index >= 0 ? uint32_t(index) : kNone;
        message.seconds = 0;
        if (index >= 0) play(agent, index);
        return index >= 0;
    };
    if (message.stage == 0) {
        if (message.a == 0 && message.text != "UNEQUIP" && is_monster(agent)) return true;
        WeaponMode target = WeaponMode::None;
        if (message.a != 0 && message.text == "RANGED") {
            const ItemDef* bow = ranged_weapon(agent.actor);
            if (!bow || !has_munition(agent.actor)) return true;
            target = bow->kind == ItemKind::Crossbow ? WeaponMode::Crossbow : WeaponMode::Bow;
        } else if (message.a != 0) {
            target = agent.melee;
        }
        message.b = static_cast<int32_t>(target);
        leave_aim(agent);
        if (agent.weapon == WeaponMode::Magic && target != WeaponMode::Magic) {
            if (MagicBook* book = book_of(agent.actor, false)) book_hand(agent.actor, *book, false);
        }
        if (agent.weapon == target) {
            if (message.text == "UNEQUIP") unequip_weapons(agent);
            return true;
        }
        message.a = static_cast<int32_t>(agent.weapon);
        const std::string from = weapon_mode_prefix(agent.weapon);
        const std::string to = weapon_mode_prefix(target);
        const bool started = agent.weapon != WeaponMode::None ? start("T_" + from + "RUN_2_" + from, 1)
                                                              : start("T_RUN_2_" + to, 2);
        if (!started) return finish();
        return false;
    }
    if (message.other != kNone) {
        const Animation& animation = asset.animations[message.other];
        const float now = actor.animation_time;
        for (const AnimationEvent& event : animation.events) {
            if (event.type != "DEF_FIGHTMODE" || event.time < message.seconds || event.time > now) continue;
            set_fight_mode(agent, weapon_mode_of_tag(event.slot), false);
        }
        message.seconds = now;
        if (int32_t(actor.animation) == int32_t(message.other) && playing(agent, int32_t(message.other))) return false;
    }
    const std::string from = weapon_mode_prefix(static_cast<WeaponMode>(message.a));
    const WeaponMode wanted = static_cast<WeaponMode>(message.b);
    const std::string to = weapon_mode_prefix(wanted);
    if (message.stage == 1) {
        if (wanted == WeaponMode::None) {
            if (start("T_" + from + "_2_RUN", 3)) return false;
            return finish();
        }
        if (start("T_" + from + "_2_" + to, 2)) return false;
        message.stage = 2;
    }
    if (message.stage == 2 && wanted != WeaponMode::None) {
        if (start("T_" + to + "_2_" + to + "RUN", 3)) return false;
    }
    return finish();
}

bool NpcSimulation::run_use(Agent& agent, Message& message, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    const int target = message.a;
    if (message.stage == 0) {
        if (target < 0) {
            if (agent.interaction.empty()) return true;
            message.stage = 3;
        } else {
            std::string scheme;
            if (message.kind == Ai::UseItem) {
                auto it = item_schemes_.find(message.b);
                if (it == item_schemes_.end()) {
                    std::string value;
                    if (message.b >= 0 && static_cast<size_t>(message.b) < script_->symbols.size()) {
                        if (DaedalusInstance* item = vm_->init_instance(static_cast<uint32_t>(message.b))) {
                            value = to_upper_ascii(vm_->get_string(*item, "C_ITEM.SCEMENAME"));
                        }
                    }
                    it = item_schemes_.emplace(message.b, value).first;
                }
                scheme = it->second;
            } else {
                scheme = message.text;
            }
            if (scheme.empty()) return true;
            if (!agent.interaction.empty() && base_scheme(agent.interaction) == scheme) {
                message.stage = 3;
            } else {
                if (!agent.interaction.empty()) {
                    release_slot(agent);
                    agent.interaction.clear();
                    agent.mob_state = -1;
                }
                if (message.kind == Ai::UseItem) {
                    agent.interaction = scheme;
                    agent.mob_state = -1;
                    agent.body_state = bs_item_;
                    agent.item = message.b;
                    message.stage = 3;
                } else {
                    const int32_t slot = find_slot(agent, scheme);
                    if (slot < 0) return true;
                    release_spot(agent);
                    agent.slot = slot;
                    agent.item = mobs_[slots_[slot].mob].item;
                    slots_[slot].owner = static_cast<int32_t>(agent.actor);
                    if (slots_[slot].shared >= 0 && mob_scene_) mob_scene_->claim_slot(uint32_t(slots_[slot].shared), agent.actor);
                    message.sub = 0;
                    message.stage = 1;
                }
            }
        }
    }
    if (message.stage == 1) {
        if (!goto_position(agent, slots_[agent.slot].position, message.sub, dt)) return false;
        message.stage = 2;
    }
    if (message.stage == 2) {
        const MobSlot& slot = slots_[agent.slot];
        if (!turn_to(agent, slot.yaw, dt)) return false;
        stop_overlay(actor, scene_.assets[actor.asset]);
        float ground = 0;
        uint32_t color = 0;
        Vec3 position = slot.position;
        if (light_->floor(Vec3{position.x, position.y + 20.0f, position.z}, 250.0f, ground, color)) position.y = ground;
        agent.yaw = slot.yaw;
        actor.transform.rotation = yaw_rotation(agent.yaw);
        int32_t entry = animation(agent, "T_" + slot.scheme + "_STAND_2_S0");
        if (entry < 0) entry = animation(agent, "S_" + slot.scheme + "_S0");
        if (entry < 0) entry = animation(agent, "S_" + slot.scheme + "_S1");
        if (entry >= 0) {
            const ActorAsset& asset = scene_.assets[actor.asset];
            const Vec3 start = root_start(asset.animations[entry]);
            const Vec3 shift = rotate(actor.transform.rotation,
                                      Vec3{(asset.stand_root.x - start.x) * actor.scale.x, 0,
                                           (asset.stand_root.z - start.z) * actor.scale.z});
            position.x += shift.x;
            position.z += shift.z;
        }
        actor.transform.position = position;
        agent.interaction = slot.scheme;
        agent.mob_state = -1;
        agent.body_state = body_state_for(slot.scheme);
        message.stage = 3;
    }
    for (int guard = 0; guard < 4; ++guard) {
        if (message.other != kNone) {
            if (playing(agent, static_cast<int32_t>(message.other))) return false;
            if (message.stage == kUseLeaving) {
                agent.mob_state = target;
            } else {
                agent.mob_state += target > agent.mob_state ? 1 : -1;
            }
            message.other = kNone;
            share_door_state(agent);
        }
        if (agent.mob_state == target) {
            if (target < 0) {
                if (agent.slot >= 0) {
                    actor.transform.position = slots_[agent.slot].position;
                    follow_ground(agent);
                }
                drop_items(agent, "");
                agent.item = -1;
                release_slot(agent);
                agent.interaction.clear();
                agent.body_state = bs_stand_;
                play_stand(agent);
                return true;
            }
            const int32_t loop = animation(agent, "S_" + agent.interaction + "_S" + std::to_string(target));
            if (loop >= 0 && !playing(agent, loop)) play(agent, loop);
            return true;
        }
        const int from = agent.mob_state;
        if (target < 0 && from >= 0) {
            const int32_t leave = animation(agent, "T_" + agent.interaction + "_" + state_name(from) + "_2_STAND");
            if (leave >= 0) {
                play(agent, leave);
                message.other = static_cast<uint32_t>(leave);
                message.stage = kUseLeaving;
                return false;
            }
        }
        const int to = from + (target > from ? 1 : -1);
        const int32_t transition =
            animation(agent, "T_" + agent.interaction + "_" + state_name(from) + "_2_" + state_name(to));
        if (transition < 0) {
            agent.mob_state = to;
            share_door_state(agent);
            continue;
        }
        play(agent, transition);
        message.other = static_cast<uint32_t>(transition);
        return false;
    }
    return false;
}

int32_t NpcSimulation::animation(Agent& agent, const std::string& name) {
    return scene_.assets[scene_.actors[agent.actor].asset].ensure_animation(vfs_, name);
}

void NpcSimulation::play(Agent& agent, int32_t index, float blend_in, float blend_out) {
    if (index < 0) return;
    Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    const Animation& a = asset.animations[index];
    const bool loop = a.loops();
    if (a.layer > 1) {
        start_overlay(actor, asset, index);
        return;
    }
    const bool locomotion = index == agent.walk || index == agent.run || index == agent.turn_left ||
                            index == agent.turn_right || index == agent.stand_walk || index == agent.stand_run ||
                            index == agent.wade || index == agent.swim || index == agent.swim_idle;
    if (index == agent.walk || index == agent.run || index == agent.turn_left || index == agent.turn_right) {
        stop_overlay(actor, asset);
    }
    if (loop) agent.base_loop = locomotion ? -1 : index;
    if (loop && actor.animation == static_cast<uint32_t>(index)) return;
    start_animation(actor, asset, static_cast<uint32_t>(index), 0, !(agent.slot >= 0 && !agent.interaction.empty()),
                    blend_in, blend_out);
}

void NpcSimulation::play_stand(Agent& agent) {
    if (agent.water_level >= 2 && agent.swim_idle >= 0) {
        play(agent, agent.swim_idle);
        return;
    }
    if (agent.water_level == 1 && agent.wade_gait.stand >= 0 && agent.wade >= 0) {
        play(agent, agent.wade_gait.stand);
        return;
    }
    play(agent, agent.walk_mode == 0 ? agent.stand_run : agent.stand_walk);
}

void NpcSimulation::stop_walking(Agent& agent) {
    const Actor& actor = scene_.actors[agent.actor];
    const int32_t current = static_cast<int32_t>(actor.animation);
    if (agent.water_level >= 1) {
        play_stand(agent);
        return;
    }
    for (const Gait* gait : {&agent.walk_gait, &agent.run_gait}) {
        if (current < 0 || current != gait->start.animation || gait->loop < 0) continue;
        const float blend_out = scene_.assets[actor.asset].animations[gait->loop].blend_out;
        play(agent, agent.walk_mode == 0 ? agent.stand_run : agent.stand_walk, -1, blend_out);
        return;
    }
    play_stand(agent);
}

bool NpcSimulation::playing(const Agent& agent, int32_t index) const {
    const Actor& actor = scene_.actors[agent.actor];
    return index >= 0 && (actor.animation == static_cast<uint32_t>(index) || actor.overlay == index);
}

void NpcSimulation::advance_animation(Agent& agent, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    advance_blending(actor, asset, dt);
    if (actor.animation < asset.animations.size()) {
        const Animation& base = asset.animations[actor.animation];
        if (!base.events.empty() && agent.active) {
            const bool loop = base.next == base.name;
            const float duration = base.duration();
            if (loop && duration > 0) {
                const float from = std::fmod(actor.animation_time + actor.phase, duration);
                fire_events(agent, base, from, std::min(from + dt, duration), false);
                if (from + dt >= duration) fire_events(agent, base, 0, from + dt - duration, false);
            } else {
                const float to = actor.animation_time + dt;
                fire_events(agent, base, actor.animation_time, std::min(to, duration), to >= duration);
            }
        }
    }
    actor.animation_time += dt;
    if (actor.overlay >= 0) {
        const Animation& overlay = asset.animations[actor.overlay];
        if (!overlay.events.empty() && agent.active && overlay.next != overlay.name) {
            const float to = actor.overlay_time + dt;
            fire_events(agent, overlay, actor.overlay_time, std::min(to, overlay.duration()), to >= overlay.duration());
        }
    }
    if (actor.overlay >= 0) {
        actor.overlay_time += dt;
        const Animation& o = asset.animations[actor.overlay];
        if (o.next != o.name && actor.overlay_time >= o.duration()) {
            const int32_t next = o.next.empty() ? -1 : asset.ensure_animation(vfs_, o.next);
            if (next >= 0 && asset.animations[next].layer > 1) {
                start_overlay(actor, asset, next);
            } else {
                stop_overlay(actor, asset);
            }
        }
    }
    if (actor.animation >= asset.animations.size()) return;
    const Animation& a = asset.animations[actor.animation];
    if (a.next == a.name || actor.animation_time < a.duration()) return;
    const bool to_stand = a.name.ends_with("_2_STAND");
    if (!a.next.empty()) {
        const int32_t next = asset.ensure_animation(vfs_, a.next);
        if (next >= 0) {
            play(agent, next);
            return;
        }
    }
    if (!agent.interaction.empty() && agent.mob_state >= 0) {
        const int32_t loop = animation(agent, "S_" + agent.interaction + "_S" + std::to_string(agent.mob_state));
        if (loop >= 0) {
            play(agent, loop);
            return;
        }
    }
    if (to_stand) agent.base_loop = -1;
    if (agent.base_loop >= 0) {
        play(agent, agent.base_loop);
        return;
    }
    play_stand(agent);
}

void NpcSimulation::fire_events(Agent& agent, const Animation& animation, float from, float to, bool inclusive_end) {
    for (const AnimationEvent& event : animation.events) {
        if (event.time >= from && (event.time < to || (inclusive_end && event.time <= to))) apply_event(agent, event);
    }
}

void NpcSimulation::apply_event(Agent& agent, const AnimationEvent& event) {
    if (event.type == "DEF_CREATE_ITEM") {
        put_item(agent, event.slot, item_symbol(event.item));
    } else if (event.type == "DEF_INSERT_ITEM") {
        put_item(agent, event.slot, agent.item);
    } else if (event.type == "DEF_EXCHANGE_ITEM") {
        const int32_t item = item_symbol(event.item);
        drop_items(agent, event.slot);
        put_item(agent, event.slot, item);
        if (item >= 0) agent.item = item;
    } else if (event.type == "DEF_REMOVE_ITEM") {
        drop_items(agent, event.slot);
    } else if (event.type == "DEF_DESTROY_ITEM") {
        drop_items(agent, "");
    }
}

void NpcSimulation::put_item(Agent& agent, const std::string& slot, int32_t item) {
    if (item < 0 || slot.empty()) return;
    Actor& actor = scene_.actors[agent.actor];
    const int node = scene_.assets[actor.asset].hierarchy.find(slot);
    if (node < 0) return;
    const std::string& visual = item_visual(item);
    if (visual.empty()) return;
    const int32_t mesh = scene_.ensure_held_mesh(vfs_, visual, node);
    if (mesh < 0) return;
    drop_items(agent, slot);
    actor.held.push_back(HeldItem{mesh, item, slot});
}

void NpcSimulation::drop_items(Agent& agent, const std::string& slot) {
    auto& held = scene_.actors[agent.actor].held;
    if (slot.empty()) {
        held.erase(std::remove_if(held.begin(), held.end(), [](const HeldItem& h) { return h.item != kHandWeapon; }), held.end());
        return;
    }
    held.erase(std::remove_if(held.begin(), held.end(), [&](const HeldItem& h) { return h.slot == slot; }), held.end());
}

int32_t NpcSimulation::item_symbol(const std::string& name) const {
    if (name.empty()) return -1;
    return script_->index_of(to_upper_ascii(name));
}

const std::string& NpcSimulation::item_visual(int32_t item) {
    auto it = item_visuals_.find(item);
    if (it == item_visuals_.end()) {
        std::string visual;
        if (item >= 0 && static_cast<size_t>(item) < script_->symbols.size() &&
            script_->symbols[item].type == DaedalusType::Instance) {
            if (DaedalusInstance* instance = vm_->init_instance(static_cast<uint32_t>(item))) {
                visual = vm_->get_string(*instance, "C_ITEM.VISUAL");
            }
        }
        it = item_visuals_.emplace(item, to_upper_ascii(visual)).first;
    }
    return it->second;
}

bool NpcSimulation::is_monster(const Agent& agent) const {
    if (agent.npc >= population_.npcs.size()) return false;
    return monster_guild(population_.npcs[agent.npc].true_guild);
}

void NpcSimulation::set_mob_scene(MobScene* mobs) {
    mob_scene_ = mobs;
    for (MobSlot& slot : slots_) slot.shared = -1;
    for (Mob& mob : mobs_) mob.shared = -1;
    if (!mob_scene_) return;
    mod_lock_setup();
    navigator_.attach_ladders(mob_scene_->mobs());
    for (MobSlot& slot : slots_) slot.shared = mob_scene_->slot_at(mobs_[slot.mob].vob, slot.position);
    for (Mob& mob : mobs_) mob.shared = mob_scene_->find_by_vob(mob.vob);
    const std::shared_ptr<NpcSimulation*> self = self_;
    mob_scene_->set_interaction_state([self](uint32_t actor) -> int {
        if (!*self) return -1;
        for (const Agent& agent : (*self)->agents_) {
            if (agent.actor != actor) continue;
            return agent.slot >= 0 && !agent.interaction.empty() ? agent.mob_state : -1;
        }
        return -1;
    });
}

int32_t NpcSimulation::path_ladder(const Agent& agent, size_t index) const {
    if (agent.path_ladders.size() != agent.path.size() || index >= agent.path_ladders.size()) return -1;
    return agent.path_ladders[index];
}

bool NpcSimulation::climbing(size_t agent) const { return agent < agents_.size() && agents_[agent].climb.stage == 4; }

int32_t NpcSimulation::ladder_slot(const Agent& agent, uint32_t mob) const {
    if (!mob_scene_ || mob >= mob_scene_->mobs().size()) return -1;
    const Actor& actor = scene_.actors[agent.actor];
    Vec3 origin = actor.transform.position;
    if (actor.asset < scene_.assets.size()) origin.y += scene_.assets[actor.asset].stand_root.y * actor.scale.y;
    const auto me = static_cast<int32_t>(agent.actor);
    int32_t best_slot = -1;
    float best = std::numeric_limits<float>::max();
    for (const uint32_t index : mob_scene_->mobs()[mob].slots) {
        const gp::MobSlot& slot = mob_scene_->slots()[index];
        if (slot.owner == me) return static_cast<int32_t>(index);
        if (slot.owner >= 0) continue;
        const float dx = slot.position.x - origin.x, dy = slot.position.y - origin.y, dz = slot.position.z - origin.z;
        const float distance = dx * dx + dy * dy + dz * dz;
        if (distance >= best) continue;
        if (!slot.distance) {
            const Vec3 end{origin.x + dx * kSlotSightShare, origin.y + dy * kSlotSightShare,
                           origin.z + dz * kSlotSightShare};
            if (light_->segment_hits(origin, end) || (collision_ && collision_->segment_hits(origin, end))) continue;
        }
        best = distance;
        best_slot = static_cast<int32_t>(index);
    }
    return best_slot;
}

int NpcSimulation::climb_leg(Agent& agent, float dt) {
    Agent::Climb& climb = agent.climb;
    const int32_t ladder = path_ladder(agent, agent.next);
    if (!mob_scene_ || ladder < 0 || static_cast<size_t>(ladder) >= mob_scene_->mobs().size() || agent.next == 0) {
        climb = Agent::Climb{};
        return -1;
    }
    const auto mob_index = static_cast<uint32_t>(ladder);
    const gp::Mob& mob = mob_scene_->mobs()[mob_index];
    Actor& actor = scene_.actors[agent.actor];
    if (climb.stage == 0) {
        stop_walking(agent);
        agent.body_state = bs_stand_;
        const bool occupied = mob.user >= 0 && mob.user != static_cast<int32_t>(agent.actor);
        if (!mob.interactive || mob.destroyed || occupied || ladder_slot(agent, mob_index) < 0) {
            climb = Agent::Climb{};
            return -1;
        }
        climb.mob = ladder;
        climb.up = agent.path[agent.next].y > agent.path[agent.next - 1].y;
        climb.approach = Vec3{mob.position.x, climb.up ? mob.bbox.min.y : mob.bbox.max.y, mob.position.z};
        climb.walk = 0;
        climb.stage = 1;
        return 0;
    }
    if (climb.stage == 1) {
        if (!goto_position(agent, climb.approach, climb.walk, dt)) return 0;
        climb.stage = 2;
    }
    if (climb.stage == 2) {
        const Vec3& p = actor.transform.position;
        if (distance_xz(p, mob.position) >= 1.0f &&
            !turn_to(agent, std::atan2(mob.position.x - p.x, mob.position.z - p.z), dt)) {
            return 0;
        }
        climb.stage = 3;
    }
    if (climb.stage == 3) {
        climb.slot = ladder_slot(agent, mob_index);
        if (Npc* npc = agent.npc < population_.npcs.size() ? &population_.npcs[agent.npc] : nullptr) {
            mob_scene_->set_user(agent.actor, &npc->inventory, npc->script_instance);
        }
        if (climb.slot < 0 ||
            mob_scene_->begin_use(mob_index, agent.actor, climb.up ? 100 : 1, climb.slot) != MobUseResult::Ok) {
            climb = Agent::Climb{};
            return -1;
        }
        stop_overlay(actor, scene_.assets[actor.asset]);
        if (const MobUse* use = mob_scene_->use_of(agent.actor)) agent.yaw = use->place_yaw;
        agent.body_state = bs_climb_;
        climb.stage = 4;
        return 0;
    }
    if (climb.stage == 4) return 0;
    climb = Agent::Climb{};
    agent.body_state = bs_stand_;
    ++agent.next;
    return 1;
}

bool NpcSimulation::climb_step(Agent& agent) {
    if (agent.climb.stage != 4) return false;
    if (!mob_scene_ || agent.dead || agent.unconscious) {
        abort_climb(agent);
        return false;
    }
    if (mob_scene_->busy(agent.actor)) {
        agent.body_state = bs_climb_;
        mob_scene_->ladder_input(agent.actor, agent.climb.up ? 1 : -1, false);
        return true;
    }
    agent.climb.stage = 5;
    agent.body_state = bs_stand_;
    follow_ground(agent);
    return false;
}

bool NpcSimulation::jumping(size_t agent) const { return agent < agents_.size() && agents_[agent].jumping; }

bool NpcSimulation::jump_forward(size_t agent) {
    if (agent >= agents_.size() || agents_[agent].jumping || agents_[agent].climb.stage == 4) return false;
    return start_npc_jump(agents_[agent]);
}

bool NpcSimulation::jump_ledge(size_t agent) {
    return agent < agents_.size() && try_ledge(agents_[agent], agents_[agent].yaw);
}

const HeroWorld& NpcSimulation::jump_world() {
    if (!jump_world_) jump_world_ = std::make_unique<StaticHeroWorld>(light_, nullptr);
    return *jump_world_;
}

bool NpcSimulation::start_drop(Agent& agent, const Vec3& velocity) {
    HeroController* jumper = jumper_of(agent);
    if (!jumper) return false;
    Actor& actor = scene_.actors[agent.actor];
    stop_turn(agent);
    agent.attack_animation = -1;
    agent.attack = AttackTiming{};
    agent.move = FightMove::None;
    agent.fight_ani = -1;
    jumper->drop(actor, drop_world(agent), agent.yaw, velocity);
    agent.jumping = true;
    agent.dropping = true;
    agent.jump_time = 0;
    agent.body_state = constant("BS_FALL", 10);
    return true;
}

HeroController* NpcSimulation::jumper_of(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    if (actor.asset >= scene_.assets.size()) return nullptr;
    ActorAsset& asset = scene_.assets[actor.asset];
    if (!agent.jumper || agent.jumper_asset != &asset) {
        const GuildMovement movement =
            agent.npc < population_.npcs.size() ? population_.movement_of(population_.npcs[agent.npc]) : GuildMovement{};
        agent.jumper = std::make_shared<HeroController>(asset, vfs_, movement, actor.scale);
        agent.jumper_asset = &asset;
        if (asset.ensure_animation(vfs_, "S_RUN") < 0) agent.jumper->set_monster(actor);
    }
    return agent.jumper.get();
}

bool NpcSimulation::in_routine(const Agent& agent) const {
    return agent.state >= 0 ? agent.state_routine : agent.next_state < 0;
}

bool NpcSimulation::try_ledge(Agent& agent, float yaw) {
    if (agent.jumping || agent.climb.stage == 4 || agent.water_level >= 2) return false;
    HeroController* jumper = jumper_of(agent);
    if (!jumper) return false;
    const HeroLedge ledge = jumper->find_ledge(scene_.actors[agent.actor], jump_world(), yaw);
    const char* start = nullptr;
    switch (ledge.kind) {
        case HeroLedgeKind::Low: start = "T_STAND_2_JUMPUPLOW"; break;
        case HeroLedgeKind::Mid: start = "T_STAND_2_JUMPUPMID"; break;
        case HeroLedgeKind::Hang:
            if (in_routine(agent)) return false;
            start = "T_STAND_2_JUMPUP";
            break;
        default: return false;
    }
    if (animation(agent, start) < 0) return false;
    agent.yaw = yaw;
    return start_npc_jump(agent);
}

bool NpcSimulation::start_npc_jump(Agent& agent) {
    HeroController* jumper = jumper_of(agent);
    if (!jumper) return false;
    Actor& actor = scene_.actors[agent.actor];
    stop_turn(agent);
    stop_overlay(actor, scene_.assets[actor.asset]);
    jumper->place(actor, jump_world(), agent.yaw);
    if (!jumper->jump_from_stand(actor, jump_world())) {
        play_stand(agent);
        return false;
    }
    agent.jumping = true;
    agent.dropping = false;
    agent.jump_time = 0;
    agent.body_state = constant("BS_JUMP", 8);
    return true;
}

bool NpcSimulation::jump_step(Agent& agent, float dt) {
    if (!agent.jumping) return false;
    Actor& actor = scene_.actors[agent.actor];
    HeroController* jumper = agent.dead || agent.unconscious ? nullptr : jumper_of(agent);
    if (!jumper) {
        agent.jumping = false;
        return false;
    }
    HeroInput input;
    input.tank = true;
    input.facing = jumper->yaw();
    if (jumper->animation_is(actor, "S_FALLEN") || jumper->animation_is(actor, "S_FALLENB")) {
        input.move = Vec2{std::sin(jumper->yaw()), std::cos(jumper->yaw())};
    }
    input.surface = jumper->status().state == HeroState::Dive;
    const uint32_t falls = jumper->status().falls;
    const uint32_t drowns = jumper->status().drown_hits;
    jumper->update(actor, input, agent.dropping ? drop_world(agent) : jump_world(), dt);
    if (jumper->status().falls != falls) agent_fall_damage(agent, jumper->status().fall_damage);
    if (jumper->status().drown_hits != drowns) drown_agent(agent, jumper->status().drown_hits - drowns);
    if (agent.dead || agent.unconscious) {
        agent.jumping = false;
        agent.diving = false;
        return true;
    }
    agent.jump_time += dt;
    const HeroState state = jumper->status().state;
    agent.yaw = jumper->yaw();
    if (state == HeroState::Dive && animation(agent, "S_DIVEF") < 0) {
        float surface = 0;
        Vec3& p = actor.transform.position;
        if (light_->water_surface(p, surface)) {
            jumper->place(actor, drop_world(agent), agent.yaw);
            p.y = surface;
            agent.jumping = false;
            agent.diving = false;
            agent.base_loop = -1;
            agent.water_level = 2;
            agent.body_state = bs_swim_;
            swim_animation(agent);
            play_stand(agent);
            return true;
        }
    }
    if (state == HeroState::Dive) {
        agent.diving = true;
        agent.jump_time = 0;
        agent.water_level = 2;
        agent.body_state = constant("BS_DIVE", 6);
        return true;
    }
    agent.diving = false;
    if (state == HeroState::Swim) {
        float surface = 0;
        Vec3& p = actor.transform.position;
        if (light_->water_surface(Vec3{p.x, p.y - kSwimSurfaceProbe, p.z}, surface)) p.y = surface;
        agent.jumping = false;
        agent.base_loop = -1;
        agent.water_level = 2;
        agent.body_state = bs_swim_;
        return true;
    }
    if (state == HeroState::Stand || state == HeroState::Move || agent.jump_time > kJumpGiveUp) {
        agent.jumping = false;
        agent.base_loop = -1;
        agent.body_state = bs_stand_;
        play_stand(agent);
        return true;
    }
    agent.body_state = state == HeroState::Fall ? constant("BS_FALL", 10) : constant("BS_JUMP", 8);
    return true;
}

void NpcSimulation::abort_climb(Agent& agent) {
    if (agent.climb.stage == 4 && mob_scene_) mob_scene_->abort(agent.actor);
    agent.climb = Agent::Climb{};
}

NpcSimulation::Transition NpcSimulation::transition(ActorAsset& asset, const std::string& name, float scale) {
    return resolve_transition(asset, vfs_, name, scale);
}

NpcSimulation::Gait NpcSimulation::gait(ActorAsset& asset, int32_t stand, int32_t loop, float scale) {
    Gait result;
    result.stand = stand;
    result.loop = loop;
    if (stand < 0 || loop < 0 || stand == loop) return result;
    const std::string stand_name = asset.animations[stand].name;
    const std::string loop_name = asset.animations[loop].name;
    if (!stand_name.starts_with("S_") || !loop_name.starts_with("S_") || !loop_name.ends_with("L")) return result;
    const std::string a = stand_name.substr(2);
    const std::string b = loop_name.substr(2);
    result.start = transition(asset, "T_" + a + "_2_" + b, scale);
    result.stop_left = transition(asset, "T_" + b + "_2_" + a, scale);
    result.stop_right = transition(asset, "T_" + b.substr(0, b.size() - 1) + "R_2_" + a, scale);
    return result;
}

const NpcSimulation::Transition* NpcSimulation::stop_transition(const Agent& agent, const Gait& gait) const {
    const Actor& actor = scene_.actors[agent.actor];
    if (gait.loop < 0 || static_cast<int32_t>(actor.animation) != gait.loop) return nullptr;
    const float duration = scene_.assets[actor.asset].animations[gait.loop].duration();
    if (duration <= 0) return nullptr;
    const float progress = std::fmod(actor.animation_time + actor.phase, duration) / duration;
    const int foot = foot_window(progress);
    const Transition* result = foot == 1 ? &gait.stop_left : foot == 2 ? &gait.stop_right : nullptr;
    return result && result->valid() ? result : nullptr;
}

float NpcSimulation::root_step(const Agent& agent, int32_t animation, float dt) const {
    const Actor& actor = scene_.actors[agent.actor];
    const Animation& a = scene_.assets[actor.asset].animations[animation];
    const Vec3 travel = root_travel(a, std::max(0.0f, actor.animation_time - dt), actor.animation_time);
    return std::hypot(travel.x, travel.z) * actor.scale.z;
}

void NpcSimulation::water_depths(Agent& agent) {
    if (agent.water_knee >= 0) return;
    const GuildMovement movement = agent.npc < population_.npcs.size() ? population_.movement_of(population_.npcs[agent.npc])
                                                                       : GuildMovement{};
    const Actor& actor = scene_.actors[agent.actor];
    float size = kNoModelSize / kModelSizeBase;
    if (actor.asset < scene_.assets.size()) {
        const Aabb& box = scene_.assets[actor.asset].hierarchy.bbox;
        if (box.max.x >= box.min.x) {
            const float height = (box.max.y - box.min.y) * actor.scale.y;
            const float footprint = (box.max.x - box.min.x) * actor.scale.x + (box.max.z - box.min.z) * actor.scale.z;
            size = (height + kModelSizeFootprint * footprint) / kModelSizeBase;
        }
    }
    agent.water_knee = movement.water_knee != 0 ? movement.water_knee : kDefaultKnee * size;
    agent.water_chest = movement.water_chest != 0 ? movement.water_chest : kDefaultChest * size;
}

void NpcSimulation::swim_animation(Agent& agent) {
    if (agent.swim != -2) return;
    agent.swim = animation(agent, "S_SWIMF");
    agent.swim_speed = 0;
    if (agent.swim < 0) return;
    const Actor& actor = scene_.actors[agent.actor];
    const Animation& a = scene_.assets[actor.asset].animations[size_t(agent.swim)];
    const float duration = a.duration();
    if (duration <= 0) return;
    const Vec3 travel = root_travel(a, 0, duration);
    agent.swim_speed = std::hypot(travel.x * actor.scale.x, travel.z * actor.scale.z) / duration;
}

bool NpcSimulation::agent_floor(const Agent& agent, const Vec3& at, float drop, float& height, uint32_t& color) const {
    const bool solid = agent.water_knee >= kWaterSolid;
    bool found = light_->floor(Vec3{at.x, at.y + kFloorProbe, at.z}, kFloorProbe + drop, height, color, nullptr, nullptr, !solid);
    if (!collision_) return found;
    const float step = agent.npc < population_.npcs.size() ? population_.movement_of(population_.npcs[agent.npc]).step_height : 0.0f;
    const Vec3 from{at.x, at.y + step, at.z};
    const Vec3 to{at.x, at.y - drop, at.z};
    float t = 0;
    if (!collision_->first_hit(from, to, t)) return found;
    const float h = from.y + (to.y - from.y) * t;
    if (found && h <= height) return true;
    height = h;
    return true;
}

void NpcSimulation::follow_ground(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    Vec3& p = actor.transform.position;
    water_depths(agent);
    const bool solid = agent.water_knee >= kWaterSolid;
    float ground = 0;
    uint32_t color = 0;
    const float reach = agent.water_level >= 2 ? kSwimFloorReach : kFloorReach;
    if (!agent_floor(agent, p, reach, ground, color)) {
        if (agent.water_level < 2) return;
        ground = p.y - kSwimFloorReach;
    } else if (color != 0) {
        actor.light = color;
    }
    float surface = 0;
    int level = 0;
    if (!solid && light_->water_surface(Vec3{p.x, ground + 1.0f, p.z}, surface) && surface > ground) {
        const float depth = surface - ground;
        level = depth < agent.water_knee ? 0 : depth < agent.water_chest ? 1 : 2;
    }
    const int before = agent.water_level;
    agent.water_level = level;
    if (level >= 2) {
        p.y = surface;
        agent.body_state = bs_swim_;
    } else {
        p.y = ground;
    }
    if (level != before) water_change(agent, before);
}

void NpcSimulation::water_change(Agent& agent, int before) {
    if (agent.dead || agent.unconscious || agent.jumping || agent.climb.stage != 0) return;
    Actor& actor = scene_.actors[agent.actor];
    const int32_t current = static_cast<int32_t>(actor.animation);
    const bool walking = current >= 0 && (current == agent.walk || current == agent.run || current == agent.wade ||
                                          current == agent.walk_gait.start.animation ||
                                          current == agent.run_gait.start.animation ||
                                          current == agent.wade_gait.start.animation);
    if (agent.water_level >= 2) {
        if (!agent.monster && agent.weapon != WeaponMode::None) set_fight_mode(agent, WeaponMode::None);
        swim_animation(agent);
        stop_turn(agent);
        if (walking && agent.swim >= 0) {
            play(agent, agent.swim);
        } else if (agent.swim_idle >= 0) {
            play(agent, agent.swim_idle);
        }
        return;
    }
    if (before < 2) return;
    swim_animation(agent);
    const bool swimming = current >= 0 && current == agent.swim;
    if (agent.water_level == 1) {
        if (swimming) {
            Vec3& p = actor.transform.position;
            p.x += std::sin(agent.yaw) * kSwimExitStep;
            p.z += std::cos(agent.yaw) * kSwimExitStep;
        }
        if (swimming && agent.wade >= 0) {
            play(agent, agent.wade);
            return;
        }
    }
    if (current >= 0 && (current == agent.swim || current == agent.swim_idle)) play_stand(agent);
}

bool NpcSimulation::turn_to(Agent& agent, float yaw, float dt) {
    const float difference = wrap_angle(yaw - agent.yaw);
    if (std::abs(difference) <= kFaceTolerance) {
        stop_turn(agent);
        return true;
    }
    turn_in_place(agent, difference, dt);
    return false;
}

void NpcSimulation::stop_turn(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    if (actor.overlay >= 0) {
        const ActorAsset& asset = scene_.assets[actor.asset];
        const std::string& name = size_t(actor.overlay) < asset.animations.size() ? asset.animations[size_t(actor.overlay)].name : std::string();
        if (actor.overlay == agent.turn_left || actor.overlay == agent.turn_right || name.starts_with("T_SWIMTURN") ||
            name.starts_with("T_WALKWTURN")) {
            stop_overlay(actor, asset);
        }
    }
    agent.turning = false;
}

void NpcSimulation::turn_in_place(Agent& agent, float difference, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    const int32_t current = static_cast<int32_t>(actor.animation);
    if (current == agent.walk || current == agent.run || (current >= 0 && (current == agent.wade || current == agent.swim ||
                                                                           current == agent.walk_gait.start.animation ||
                                                                           current == agent.run_gait.start.animation ||
                                                                           current == agent.wade_gait.start.animation))) {
        stop_walking(agent);
    }
    agent.turning = true;
    if (agent.water_level >= 2) {
        const int32_t swim_turn = animation(agent, difference > 0 ? "T_SWIMTURNR" : "T_SWIMTURNL");
        if (swim_turn >= 0) play(agent, swim_turn);
    } else if (agent.water_level == 1 && agent.wade >= 0) {
        const int32_t wade_turn = animation(agent, difference > 0 ? "T_WALKWTURNR" : "T_WALKWTURNL");
        play(agent, wade_turn >= 0 ? wade_turn : difference > 0 ? agent.turn_right : agent.turn_left);
    } else {
        play(agent, difference > 0 ? agent.turn_right : agent.turn_left);
    }
    const float step = std::min(std::abs(difference), agent.turn_speed * dt);
    agent.yaw = wrap_angle(agent.yaw + (difference > 0 ? step : -step));
    actor.transform.rotation = yaw_rotation(agent.yaw);
}

void NpcSimulation::build_grid() {
    for (auto& [key, cell] : grid_) cell.clear();
    for (uint32_t i = 0; i < agents_.size(); ++i) {
        const Vec3& p = scene_.actors[agents_[i].actor].transform.position;
        grid_[grid_key(grid_coord(p.x), grid_coord(p.z))].push_back(i);
    }
}

void NpcSimulation::set_collision(std::shared_ptr<const StaticCollision> collision) {
    collision_ = std::move(collision);
    solid_water_world_.reset();
    drop_world_.reset();
    if (collision_ && clock_ <= 0) place_on_objects();
}

void NpcSimulation::place_on_objects() {
    for (Agent& agent : agents_) {
        if (agent.npc >= population_.npcs.size()) continue;
        const Npc& npc = population_.npcs[agent.npc];
        const RoutineEntry* entry = active_routine(npc, static_cast<int>(minutes_));
        const auto point = waypoint_positions_.find(entry ? entry->waypoint : npc.spawnpoint);
        if (point == waypoint_positions_.end()) continue;
        Vec3& p = scene_.actors[agent.actor].transform.position;
        const Vec3 from{p.x, point->second.y + kPlaceLift, p.z};
        if (from.y <= p.y) continue;
        float t = 0;
        if (!collision_->first_hit(from, p, t)) continue;
        p.y = from.y + (p.y - from.y) * t;
        agent.home = p;
    }
}

void NpcSimulation::near_agents(const Vec3& at, std::vector<uint32_t>& out) const {
    for_each_near(grid_, at, [&](uint32_t index) { out.push_back(index); });
}

bool NpcSimulation::occupied(const Agent& agent, const Vec3& position) const {
    bool taken = false;
    for_each_near(grid_, position, [&](uint32_t index) {
        const Agent& other = agents_[index];
        if (taken || other.actor == agent.actor || other.slot >= 0) return;
        const Vec3& q = scene_.actors[other.actor].transform.position;
        if (std::abs(q.y - position.y) > kHeightTolerance) return;
        if (distance_xz(q, position) < agent.radius + other.radius - 1.0f) taken = true;
    });
    return taken;
}

bool NpcSimulation::body_overlaps(const Agent& agent) const {
    const Actor& actor = scene_.actors[agent.actor];
    if (actor.hidden || actor.dead || actor.asset >= scene_.assets.size()) return false;
    const CharBody own = char_body(scene_.assets[actor.asset], actor);
    bool taken = false;
    for_each_near(grid_, actor.transform.position, [&](uint32_t index) {
        const Agent& other = agents_[index];
        if (taken || other.actor == agent.actor || other.slot >= 0) return;
        const Actor& body = scene_.actors[other.actor];
        if (body.hidden || body.dead || body.asset >= scene_.assets.size()) return;
        if (std::abs(body.transform.position.y - actor.transform.position.y) > kHeightTolerance) return;
        Vec3 normal;
        float gap = 0;
        taken = char_contact(own, char_body(scene_.assets[body.asset], body), normal, gap);
    });
    return taken;
}

Vec3 NpcSimulation::free_position(const Agent& agent, const Vec3& desired) const {
    const Actor& body = scene_.actors[agent.actor];
    const Aabb& box = scene_.assets[body.asset].hierarchy.collision_bbox;
    const bool boxed = box.max.x >= box.min.x;
    const float half_x = boxed ? (box.max.x - box.min.x) * 0.5f * body.scale.x : agent.radius;
    const float half_z = boxed ? (box.max.z - box.min.z) * 0.5f * body.scale.z : agent.radius;
    const float height = boxed ? (box.max.y - box.min.y) * body.scale.y : kSearchNpcHeight;
    const float extent = std::max(half_x, half_z) * 2.0f * kSearchNpcGrowth;
    auto space = [&](const Vec3& feet) {
        const float middle = feet.y + height * 0.5f;
        const Vec3 x0{feet.x - half_x, middle, feet.z}, x1{feet.x + half_x, middle, feet.z};
        const Vec3 z0{feet.x, middle, feet.z - half_z}, z1{feet.x, middle, feet.z + half_z};
        const Vec3 y0{feet.x, feet.y + kSearchNpcLift, feet.z}, y1{feet.x, feet.y + height, feet.z};
        for (const auto& [from, to] : {std::pair{x0, x1}, std::pair{z0, z1}, std::pair{y0, y1}}) {
            if (light_ && light_->segment_hits(from, to)) return false;
            if (collision_ && collision_->segment_hits(from, to)) return false;
        }
        return !occupied(agent, feet);
    };
    float step_x = kSearchNpcStep;
    float step_z = kSearchNpcStep;
    for (int round = 0; round < kSearchNpcRounds; ++round) {
        const std::array<Vec3, 9> candidates{Vec3{desired.x, desired.y, desired.z},
                                             Vec3{desired.x, desired.y, desired.z + step_z},
                                             Vec3{desired.x + step_x, desired.y, desired.z},
                                             Vec3{desired.x, desired.y, desired.z - step_z},
                                             Vec3{desired.x - step_x, desired.y, desired.z},
                                             Vec3{desired.x + step_x, desired.y, desired.z + step_z},
                                             Vec3{desired.x - step_x, desired.y, desired.z + step_z},
                                             Vec3{desired.x - step_x, desired.y, desired.z - step_z},
                                             Vec3{desired.x + step_x, desired.y, desired.z - step_z}};
        for (Vec3 candidate : candidates) {
            HeroRay hit;
            const Vec3 from{candidate.x, candidate.y + std::max(height * 0.5f, vob_height(agent.actor)), candidate.z};
            if (!light_ || !walk_ray(from, Vec3{from.x, from.y - kSearchNpcDrop, from.z}, true, true, true, hit)) continue;
            candidate.y = hit.point.y;
            if (space(candidate)) return candidate;
        }
        step_x += extent;
        step_z += extent;
    }
    return desired;
}

int32_t NpcSimulation::open_door_mob(uint32_t instance) const {
    if (!collision_ || !mob_scene_) return -1;
    const SceneGeometry* scene = collision_->scene();
    if (!scene || instance >= scene->instance_vob.size()) return -1;
    const auto found = mob_by_vob_.find(scene->instance_vob[instance]);
    if (found == mob_by_vob_.end() || found->second < 0) return -1;
    const Mob& mob = mobs_[size_t(found->second)];
    if (!mob.door || mob.shared < 0 || mob_scene_->state_of(uint32_t(mob.shared)) == 0) return -1;
    return found->second;
}

void NpcSimulation::share_door_state(const Agent& agent) {
    if (!mob_scene_ || agent.slot < 0 || agent.mob_state < 0) return;
    const Mob& mob = mobs_[slots_[size_t(agent.slot)].mob];
    if (!mob.door || mob.shared < 0 || mob_scene_->state_of(uint32_t(mob.shared)) == agent.mob_state) return;
    if (agent.npc < population_.npcs.size()) {
        Npc& npc = population_.npcs[agent.npc];
        mob_scene_->set_user(agent.actor, &npc.inventory, npc.script_instance);
    }
    mob_scene_->set_state(uint32_t(mob.shared), agent.mob_state);
}

bool NpcSimulation::free_line_of_sight(const Agent& agent, const Vec3& point) const {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const Vec3 from{p.x, p.y + center_height(agent.actor), p.z};
    const Vec3 to{from.x + (point.x - from.x) * kSlotSightShare, from.y + (point.y - from.y) * kSlotSightShare,
                  from.z + (point.z - from.z) * kSlotSightShare};
    if (light_ && light_->segment_hits(from, to)) return false;
    if (collision_ && collision_->segment_hits(from, to)) return false;
    return true;
}

bool NpcSimulation::spot_available(int32_t index, const Agent& agent) {
    Spot& spot = spots_[size_t(index)];
    const int32_t self = static_cast<int32_t>(agent.actor);
    if (spot.owner >= 0 && spot.owner != self && spot.reserved_until > clock_) return false;
    if (spot.owner >= 0 && size_t(spot.owner) < scene_.actors.size()) {
        const uint32_t owner = uint32_t(spot.owner);
        const Vec3& q = scene_.actors[owner].transform.position;
        const float top = q.y + 2.0f * center_height(owner);
        const bool inside = std::abs(q.x - spot.position.x) <= kSpotBoxSide + kMinRadius &&
                            std::abs(q.z - spot.position.z) <= kSpotBoxSide + kMinRadius &&
                            q.y <= spot.position.y + kSpotBoxHeight && top >= spot.position.y - kSpotBoxHeight;
        if (inside) return spot.owner == self;
        spot.owner = -1;
    }
    return true;
}

int32_t NpcSimulation::find_spot_exe(const Agent& agent, const std::string& name, bool nearest, float range) {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    std::vector<std::pair<float, uint32_t>> candidates;
    for_each_search(spot_grid_, p, [&](uint32_t i) {
        const Spot& spot = spots_[i];
        const Vec3 delta{spot.position.x - p.x, spot.position.y - p.y, spot.position.z - p.z};
        if (std::abs(delta.x) > range || std::abs(delta.y) > range || std::abs(delta.z) > range) return;
        candidates.emplace_back(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z, i);
    });
    if (nearest) {
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
    } else {
        std::sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    }
    for (const auto& [distance, index] : candidates) {
        if (spots_[index].name.find(name) == std::string::npos) continue;
        if (!spot_available(int32_t(index), agent)) continue;
        if (!free_line_of_sight(agent, spots_[index].position)) continue;
        if (nearest || spots_[index].owner != static_cast<int32_t>(agent.actor)) return int32_t(index);
    }
    return -1;
}

int32_t NpcSimulation::free_mob_slot(const Agent& agent, const Mob& mob) const {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const auto me = static_cast<int32_t>(agent.actor);
    int32_t best = -1;
    float best_distance = std::numeric_limits<float>::max();
    for (uint32_t index : mob.slots) {
        const MobSlot& slot = slots_[index];
        if (slot.owner == me) return static_cast<int32_t>(index);
        if (slot.owner >= 0) continue;
        if (slot.shared >= 0 && mob_scene_ && !mob_scene_->slot_free(uint32_t(slot.shared), agent.actor)) continue;
        const float d = distance3(slot.position, p);
        if (d >= best_distance) continue;
        if (!slot.distance && !free_line_of_sight(agent, slot.position)) continue;
        best_distance = d;
        best = static_cast<int32_t>(index);
    }
    return best;
}

int32_t NpcSimulation::find_slot(const Agent& agent, const std::string& scheme) const {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const Mob* best = nullptr;
    float best_distance = std::numeric_limits<float>::max();
    for_each_search(mob_grid_, p, [&](uint32_t m) {
        const Mob& mob = mobs_[m];
        if (std::fabs(mob.position.x - p.x) > kMobBox || std::fabs(mob.position.y - p.y) > kMobBox ||
            std::fabs(mob.position.z - p.z) > kMobBox) {
            return;
        }
        if (mob.scheme.find(scheme) == std::string::npos) return;
        const float d = distance3(mob.position, p);
        if (d >= best_distance) return;
        if (free_mob_slot(agent, mob) < 0) return;
        Vec3 center = mob.position;
        if (mob_scene_ && mob.shared >= 0) {
            const Aabb& box = mob_scene_->mobs()[size_t(mob.shared)].bbox;
            if (box.max.x >= box.min.x) center = box.center();
        }
        const Vec3 from{p.x, p.y + center_height(agent.actor), p.z};
        const Vec3 to{from.x + (center.x - from.x) * kSlotSightShare, from.y + (center.y - from.y) * kSlotSightShare,
                      from.z + (center.z - from.z) * kSlotSightShare};
        if (light_ && light_->segment_hits(from, to)) return;
        if (collision_ && collision_->segment_hits_except(from, to, uint32_t(mob.vob))) return;
        best_distance = d;
        best = &mob;
    });
    return best ? free_mob_slot(agent, *best) : -1;
}

void NpcSimulation::release_spot(Agent& agent) { agent.spot = -1; }

void NpcSimulation::release_slot(Agent& agent) {
    if (agent.slot >= 0 && slots_[agent.slot].owner == static_cast<int32_t>(agent.actor)) slots_[agent.slot].owner = -1;
    if (agent.slot >= 0 && slots_[agent.slot].shared >= 0 && mob_scene_) {
        mob_scene_->free_slot(uint32_t(slots_[agent.slot].shared), agent.actor);
    }
    agent.slot = -1;
}

int32_t NpcSimulation::body_state_for(const std::string& scheme) const {
    const std::string base = base_scheme(to_upper_ascii(scheme));
    auto listed = [&base](const std::vector<std::string>& list) {
        return std::find(list.begin(), list.end(), base) != list.end();
    };
    if (listed(mob_hard_)) return bs_mob_hard_;
    if (listed(mob_sit_)) return bs_sit_;
    if (listed(mob_lie_)) return bs_lie_;
    if (listed(mob_climb_)) return bs_climb_;
    return bs_mob_;
}

float NpcSimulation::output_duration(DaedalusInstance* speaker, const std::string& name, bool svm) {
    std::string wave = name;
    if (svm && speaker) {
        const int32_t voice = vm_->get_int(*speaker, "C_NPC.VOICE");
        const int32_t symbol = script_->index_of("SVM_" + std::to_string(voice));
        const std::string field = name.starts_with("$") ? name.substr(1) : name;
        wave.clear();
        if (symbol >= 0) {
            DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(symbol));
            if (!instance) instance = vm_->init_instance(static_cast<uint32_t>(symbol));
            if (instance) wave = to_upper_ascii(vm_->get_string(*instance, "C_SVM." + field));
        }
    }
    const float seconds = wave.empty() ? 0 : wav_seconds(vfs_.read(wave + ".WAV"));
    return seconds > 0 ? seconds : 2.0f;
}

size_t NpcSimulation::nearest_agent(const Vec3& position) const {
    size_t best = 0;
    float best_distance = std::numeric_limits<float>::max();
    for (size_t i = 0; i < agents_.size(); ++i) {
        const float d = distance_xz(scene_.actors[agents_[i].actor].transform.position, position);
        if (d < best_distance) {
            best_distance = d;
            best = i;
        }
    }
    return best;
}

std::string NpcSimulation::agent_name(size_t agent) const { return population_.npcs[agents_[agent].npc].name; }

bool NpcSimulation::no_focus(size_t agent) const {
    return agent < agents_.size() && agents_[agent].self && vm_->get_int(*agents_[agent].self, "C_NPC.NOFOCUS") != 0;
}

std::string NpcSimulation::describe_hero() const {
    std::string out = "[";
    for (const Message& message : hero_queue_) out += " kind" + std::to_string(int(message.kind)) + "/" + std::to_string(message.stage);
    return out + " ]";
}

std::string NpcSimulation::describe(size_t index) const {
    static const char* kinds[] = {"WalkMode", "GotoWp", "GotoFp", "GotoNextFp", "GotoNpc", "AlignToWp",
                                  "AlignToFp", "TurnToNpc", "StandUp", "StandUpQuick", "PlayAni", "Wait",
                                  "UseMob", "UseItem", "Attack", "DrawWeapon", "StartState", "ContinueRoutine",
                                  "Output", "StopLookAt", "StopPointAt", "Dodge", "Teleport", "TakeItem",
                                  "ReadySpell", "UnreadySpell", "SetNpcsToState", "GotoItem", "GoRoute",
                                  "EquipBest", "UnequipArmor", "FinishingMove", "StopFx", "ItemEffect",
                                  "WaitTillEnd", "ProcessInfos", "StopProcessInfos", "PrintScreen", "QuickLook",
                                  "TurnAway", "WhirlAround", "StopAim", "DropItem", "LookAt", "OutputOverlay", "PlayOverlay"};
    const Agent& agent = agents_[index];
    const Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    std::string out = population_.npcs[agent.npc].name;
    out += agent.active ? " " : " (inactive) ";
    out += agent.state >= 0 ? script_->symbols[agent.state].name : std::string("-");
    char buffer[200];
    std::snprintf(buffer, sizeof(buffer), " t=%.0f bs=%d ani=%s at %.0f %.0f %.0f yaw %.2f", agent.state_time,
                  agent.body_state,
                  actor.animation < asset.animations.size() ? asset.animations[actor.animation].name.c_str() : "?",
                  actor.transform.position.x, actor.transform.position.y, actor.transform.position.z, agent.yaw);
    out += buffer;
    if (agent.spot >= 0) out += " spot=" + spots_[agent.spot].name;
    if (!agent.interaction.empty()) out += " use=" + agent.interaction + "/" + std::to_string(agent.mob_state);
    if (agent.climb.stage > 0) {
        const int ladder_state = mob_scene_ && agent.climb.mob >= 0 ? mob_scene_->state_of(uint32_t(agent.climb.mob)) : -1;
        std::snprintf(buffer, sizeof(buffer), " climb=%s/%d/S%d", agent.climb.up ? "up" : "down", agent.climb.stage,
                      ladder_state);
        out += buffer;
    }
    if (agent.look_target != kNone) {
        std::snprintf(buffer, sizeof(buffer), " look=%u(%.2f %.2f w%.2f)", agent.look_target, actor.look.x, actor.look.y,
                      actor.look.weight);
        out += buffer;
    }
    if (actor.point.weight > 0) out += " point";
    for (const HeldItem& held : actor.held) {
        out += " " + held.slot + ":" + (held.item >= 0 ? script_->symbols[held.item].name : std::string("?"));
    }
    if (going(index)) {
        const Agent::Robust& r = agent.rbt;
        std::snprintf(buffer, sizeof(buffer), " rbt to %.0f %.0f %.0f d=%.0f/%.0f t=%.0f code=%d hard=%x ray=%x list=%zu %s", r.target.x,
                      r.target.y, r.target.z, std::sqrt(std::min(r.distance2, 1e12f)), std::sqrt(r.reach2), r.timer, r.code,
                      agent.motor.hard_flags, agent.motor.ray_flags, r.directions.size(), agent.leg ? "leg" : "");
        out += buffer;
    }
    if (!agent.queue.empty()) {
        out += " q=[";
        for (size_t i = 0; i < agent.queue.size() && i < 4; ++i) {
            const Message& m = agent.queue[i];
            out += (i ? " " : "") + std::string(kinds[static_cast<size_t>(m.kind)]);
            if (!m.text.empty()) out += "(" + m.text + ")";
        }
        out += "]";
    }
    return out;
}

NpcSimulationStats NpcSimulation::stats() const {
    NpcSimulationStats stats;
    stats.agents = agents_.size();
    stats.script_calls = script_calls_;
    for (const Agent& agent : agents_) {
        const Actor& actor = scene_.actors[agent.actor];
        stats.active += agent.active;
        stats.walking += going(size_t(&agent - agents_.data()));
        stats.on_mob += agent.slot >= 0 && agent.mob_state >= 0;
        stats.on_spot += agent.spot >= 0;
        stats.monsters += agent.monster;
        stats.turning += agent.turning;
        stats.in_state += agent.state >= 0;
        stats.queued += !agent.queue.empty();
        stats.holding += !actor.held.empty();
        stats.blending += !actor.fades.empty() || !actor.overlay_fades.empty();
        stats.state_animations += actor.animation != static_cast<uint32_t>(agent.stand_walk) &&
                                  actor.animation != static_cast<uint32_t>(agent.stand_run) &&
                                  actor.animation != static_cast<uint32_t>(agent.walk);
        if (agent.slot < 0 && occupied(agent, actor.transform.position)) ++stats.overlapping;
        if (agent.slot < 0 && body_overlaps(agent)) ++stats.body_overlapping;
    }
    return stats;
}

}
