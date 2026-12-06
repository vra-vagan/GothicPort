#include "gp/npc_ai.h"
#include "gp/audio.h"
#include "gp/interaction.h"
#include "gp/inventory.h"
#include "gp/visual_fx.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gp {

namespace {

constexpr int32_t kFinishBlow = 1000000;

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kHitHeight = 200.0f;
constexpr float kWoundedBackAngle = 91.0f * kDegrees;
constexpr float kFleeReach2 = 10000.0f;
constexpr int kFleeAttempts = 4;
constexpr int32_t kFinishDistance = 180;
constexpr int32_t kUnconsciousTime = 20;
constexpr float kFinishArrive = 100.0f;
constexpr float kThreatRange = 1000.0f;
constexpr int32_t kThreatHitpoints = 6;
constexpr int32_t kNoArmourSound = 3;
constexpr float kHitAzimuth = 60.0f * kDegrees;
constexpr float kWaitShort = 0.2f;
constexpr float kWaitLong = 0.4f;
constexpr FightMove kNoFightAction = static_cast<FightMove>(22);
constexpr float kFightChasmProbe = 100.0f;
constexpr float kFightChasmDrop = 50.0f;
constexpr float kFightMoveLength = 150.0f;
constexpr float kFightMoveMargin = 20.0f;
constexpr float kFightBackProbe = 100.0f;
constexpr float kFightFarStop = 1000.0f;
constexpr float kGothic1RangeG = 3.0f;
constexpr float kFaceTolerance = 3.0f * kDegrees;
constexpr float kFightFocusAzimuth = 30.0f * kDegrees;
constexpr float kFightFocusElevation = 50.0f * kDegrees;
constexpr float kFightFocusRange = 3000.0f;
constexpr float kFaceAzimuth = 90.0f * kDegrees;
constexpr float kRbtStepUp = 50.0f;
constexpr float kRbtDefaultHeight = 180.0f;
constexpr int32_t kStumbleDamage = 2;
constexpr int kParadeAnimations = 3;
constexpr float kParadeSight = 3000.0f;
constexpr int kParadeAzimuth = 30;
constexpr int kParadeElevation = 50;
constexpr int32_t kTacticTurnWithoutSight = 1;
constexpr int32_t kCollDoEverything = 1;
constexpr uint32_t kAttrRegenerateHp = 6;
constexpr uint32_t kAttrRegenerateMana = 7;
constexpr int32_t kSpellSendCast = 2;
constexpr float kFlyMeters = 100.0f;
constexpr float kFlyMass = 80.0f;
constexpr float kFlyLiftShare = 0.8f;
constexpr float kFlyGravity = 981.0f;
constexpr int kFlyForwardLimit = 91;
constexpr float kFightGrid = 400.0f;
constexpr int32_t kChangeForced = -999;
constexpr float kLimbPoint = 20.0f;
constexpr float kLimbBoxScale = 0.8f;
constexpr uint32_t kLevelCheckFrames = 2;
constexpr float kSlideAngleDefault = 50.0f;
constexpr const char* kSndMaterialNames[] = {"WOOD", "STONE", "METAL", "LEATHER", "CLAY", "GLAS"};

float distance_xz(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

float yaw_of(const Transform& transform) { return std::atan2(transform.rotation[2], transform.rotation[8]); }

float wrap_angle(float angle) { return std::remainder(angle, 2.0f * kPi); }

}

size_t NpcSimulation::hero_body_actor() const {
    if (transform_.active) return transform_.hero;
    if (control_.active) return control_.caster;
    return hero_actor_;
}

DaedalusInstance* NpcSimulation::player_instance() const {
    return hero_actor_ == kNoHero ? hero_instance() : instance_of_actor(uint32_t(hero_actor_));
}

uint32_t NpcSimulation::actor_of(DaedalusInstance* instance) const {
    if (!instance) return kNone;
    if (population_.hero < population_.npcs.size() && population_.npcs[population_.hero].script_instance == instance) {
        return static_cast<uint32_t>(hero_body_actor());
    }
    const auto it = agent_index_.find(instance);
    return it == agent_index_.end() ? kNone : agents_[it->second].actor;
}

int32_t NpcSimulation::actor_of_instance(const DaedalusInstance* instance) const {
    const uint32_t actor = actor_of(const_cast<DaedalusInstance*>(instance));
    return actor == kNone ? -1 : static_cast<int32_t>(actor);
}

void NpcSimulation::register_fight_externals() {
    DaedalusVm& vm = *vm_;
    vm.register_external("AI_ATTACK", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::Attack;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_READYRANGEDWEAPON", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::DrawWeapon;
        message.a = 1;
        message.text = "RANGED";
        enqueue(v.pop_instance(), std::move(message));
    });
    for (const char* name : {"AI_READYMELEEWEAPON", "AI_DRAWWEAPON"}) {
        vm.register_external(name, [this](DaedalusVm& v) {
            Message message;
            message.kind = Ai::DrawWeapon;
            message.a = 1;
            enqueue(v.pop_instance(), std::move(message));
        });
    }
    for (const char* name : {"AI_REMOVEWEAPON", "AI_UNREADYSPELL"}) {
        vm.register_external(name, [this](DaedalusVm& v) {
            Message message;
            message.kind = Ai::DrawWeapon;
            message.a = 0;
            enqueue(v.pop_instance(), std::move(message));
        });
    }
    auto equip_message = [this](Ai kind, int32_t ItemConstants::*flag) {
        return [this, kind, flag](DaedalusVm& v) {
            Message message;
            message.kind = kind;
            message.a = catalog_ ? catalog_->constants().*flag : 0;
            enqueue(v.pop_instance(), std::move(message));
        };
    };
    vm.register_external("AI_EQUIPBESTMELEEWEAPON", equip_message(Ai::EquipBest, &ItemConstants::kat_melee));
    vm.register_external("AI_EQUIPBESTRANGEDWEAPON", equip_message(Ai::EquipBest, &ItemConstants::kat_ranged));
    vm.register_external("AI_EQUIPBESTARMOR", equip_message(Ai::EquipBest, &ItemConstants::kat_armor));
    vm.register_external("AI_UNEQUIPARMOR", equip_message(Ai::UnequipArmor, &ItemConstants::kat_armor));
    auto equipped_item = [](DaedalusInstance* instance, EquipSlot slot) {
        const Npc* npc = npc_of_instance(instance);
        return npc ? npc->inventory.equipped(slot) : -1;
    };
    vm.register_external("NPC_HASEQUIPPEDWEAPON", [equipped_item](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        v.push_int(equipped_item(npc, EquipSlot::Melee) >= 0 || equipped_item(npc, EquipSlot::Ranged) >= 0);
    });
    vm.register_external("NPC_HASEQUIPPEDMELEEWEAPON", [equipped_item](DaedalusVm& v) {
        v.push_int(equipped_item(v.pop_instance(), EquipSlot::Melee) >= 0);
    });
    vm.register_external("NPC_HASEQUIPPEDRANGEDWEAPON", [equipped_item](DaedalusVm& v) {
        v.push_int(equipped_item(v.pop_instance(), EquipSlot::Ranged) >= 0);
    });
    vm.register_external("NPC_GETEQUIPPEDMELEEWEAPON", [this, equipped_item](DaedalusVm& v) {
        v.push_instance(item_instance(equipped_item(v.pop_instance(), EquipSlot::Melee)));
    });
    vm.register_external("NPC_GETEQUIPPEDRANGEDWEAPON", [this, equipped_item](DaedalusVm& v) {
        v.push_instance(item_instance(equipped_item(v.pop_instance(), EquipSlot::Ranged)));
    });
    vm.register_external("NPC_HASEQUIPPEDARMOR", [equipped_item](DaedalusVm& v) {
        v.push_int(equipped_item(v.pop_instance(), EquipSlot::Armor) >= 0);
    });
    vm.register_external("NPC_GETEQUIPPEDARMOR", [this, equipped_item](DaedalusVm& v) {
        v.push_instance(item_instance(equipped_item(v.pop_instance(), EquipSlot::Armor)));
    });
    vm.register_external("NPC_GETREADIEDWEAPON", [this, equipped_item](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        WeaponMode mode = WeaponMode::None;
        if (const Agent* agent = agent_of(instance)) {
            mode = agent->weapon;
        } else if (hero_ && population_.hero < population_.npcs.size() &&
                   population_.npcs[population_.hero].script_instance == instance) {
            mode = hero_->weapon();
        }
        int32_t item = -1;
        if (mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H) item = equipped_item(instance, EquipSlot::Melee);
        if (mode == WeaponMode::Bow || mode == WeaponMode::Crossbow) item = equipped_item(instance, EquipSlot::Ranged);
        v.push_instance(item_instance(item));
    });
    vm.register_external("NPC_ISDRAWINGWEAPON", [this](DaedalusVm& v) {
        const Agent* agent = agent_of(v.pop_instance());
        v.push_int(agent && !agent->queue.empty() && agent->queue.front().kind == Ai::DrawWeapon &&
                   agent->queue.front().a != 0);
    });
    vm.register_external("AI_FINISHINGMOVE", [this](DaedalusVm& v) {
        const uint32_t target = actor_of(v.pop_instance());
        Message message;
        message.kind = Ai::FinishingMove;
        message.other = target;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("NPC_CLEARINVENTORY", [this](DaedalusVm& v) {
        Npc* npc = npc_of_instance(v.pop_instance());
        if (!npc || !catalog_) return;
        const int32_t mission = catalog_->constants().mission;
        const std::vector<InventoryStack> stacks = npc->inventory.stacks();
        for (const InventoryStack& stack : stacks) {
            const ItemDef* def = catalog_->def(stack.item);
            if (def && (def->flags & mission) != 0) continue;
            const int32_t free = npc->inventory.free_count(*catalog_, stack.item);
            if (free > 0) npc->inventory.remove(stack.item, free);
        }
    });
    vm.register_external("NPC_STOPANI", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        Agent* agent = agent_of(v.pop_instance());
        if (!agent) return;
        const Actor& actor = scene_.actors[agent->actor];
        const ActorAsset& asset = scene_.assets[actor.asset];
        if (actor.animation < asset.animations.size() && asset.animations[actor.animation].name == name) play_stand(*agent);
    });
    auto fx_vob = [this](DaedalusInstance* instance) {
        const uint32_t actor = actor_of(instance);
        return actor == kNone ? VisualFxVob{} : VisualFxVob::of_actor(int32_t(actor));
    };
    vm.register_external("WLD_PLAYEFFECT", [this, fx_vob](DaedalusVm& v) {
        const int32_t projectile = v.pop_int();
        const int32_t damage_type = v.pop_int();
        const int32_t damage = v.pop_int();
        const int32_t level = v.pop_int();
        DaedalusInstance* target = v.pop_instance();
        DaedalusInstance* origin = v.pop_instance();
        const std::string effect = v.pop_string();
        if (!fx_ || !origin) return;
        const VisualFxVob from = fx_vob(origin);
        if (from.actor < 0) return;
        fx_->create_and_play(to_upper_ascii(effect), from, target ? fx_vob(target) : from, level, float(damage), damage_type,
                             projectile != 0);
    });
    vm.register_external("WLD_STOPEFFECT", [this](DaedalusVm& v) {
        const std::string effect = v.pop_string();
        if (fx_) fx_->stop_by_name(to_upper_ascii(effect));
    });
    vm.register_external("AI_STOPFX", [this](DaedalusVm& v) {
        const std::string effect = v.pop_string();
        DaedalusInstance* npc = v.pop_instance();
        if (agent_of(npc)) {
            Message message;
            message.kind = Ai::StopFx;
            message.text = to_upper_ascii(effect);
            enqueue(npc, std::move(message));
        } else if (fx_) {
            fx_->stop_by_name(to_upper_ascii(effect));
        }
    });
    auto last_spell = [this](bool category) {
        return [this, category](DaedalusVm& v) {
            const uint32_t actor = actor_of(v.pop_instance());
            const auto found = last_spell_hit_.find(actor);
            v.push_int(found == last_spell_hit_.end() ? (category ? 0 : -1) : (category ? found->second.category : found->second.id));
        };
    };
    vm.register_external("NPC_GETLASTHITSPELLID", last_spell(false));
    vm.register_external("NPC_GETLASTHITSPELLCAT", last_spell(true));
    vm.register_external("AI_USEITEM", [this](DaedalusVm& v) {
        DaedalusInstance* item = v.pop_instance();
        DaedalusInstance* npc = v.pop_instance();
        if (!item || !agent_of(npc)) return;
        const int32_t symbol = static_cast<int32_t>(item->symbol);
        Message use;
        use.kind = Ai::UseItem;
        use.a = 0;
        use.b = symbol;
        enqueue(npc, use);
        Message effect;
        effect.kind = Ai::ItemEffect;
        effect.b = symbol;
        enqueue(npc, std::move(effect));
        use.a = -1;
        enqueue(npc, std::move(use));
    });
    vm.register_external("AI_FLEE", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        if (agent && agent->queue.empty()) think_flee(*agent);
    });
    vm.register_external("NPC_GETTRUEGUILD", [](DaedalusVm& v) {
        const Npc* npc = npc_of_instance(v.pop_instance());
        v.push_int(npc ? npc->true_guild : 0);
    });
    vm.register_external("NPC_SETTRUEGUILD", [](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        Npc* npc = npc_of_instance(v.pop_instance());
        if (npc) npc->true_guild = guild;
        v.push_int(npc ? 1 : 0);
    });
    vm.register_external("AI_UNEQUIPWEAPONS", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::DrawWeapon;
        message.a = 0;
        message.text = "UNEQUIP";
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("NPC_PERCENABLE", [this](DaedalusVm& v) {
        const int32_t function = v.pop_int();
        const int32_t perception = v.pop_int();
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || perception < 0) return;
        if (agent->perceptions.size() <= size_t(perception)) agent->perceptions.resize(size_t(perception) + 1, 0);
        agent->perceptions[size_t(perception)] = function;
        auto& order = agent->perception_order;
        if (std::find(order.begin(), order.end(), perception) != order.end()) return;
        const auto free = std::find(order.begin(), order.end(), 0);
        if (free != order.end()) {
            *free = perception;
        } else if (order.size() < size_t(kPerceptionSlots)) {
            order.push_back(perception);
        }
    });
    vm.register_external("NPC_PERCDISABLE", [this](DaedalusVm& v) {
        const int32_t perception = v.pop_int();
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || perception < 0 || agent->perceptions.size() <= size_t(perception)) return;
        agent->perceptions[size_t(perception)] = 0;
        auto& order = agent->perception_order;
        for (size_t slot = 0; slot < order.size(); ++slot) {
            if (order[slot] != perception) continue;
            order[slot] = 0;
            if (slot + 1 == order.size()) order.pop_back();
        }
    });
    vm.register_external("NPC_SETPERCTIME", [this](DaedalusVm& v) {
        const float seconds = v.pop_float();
        if (Agent* agent = agent_of(v.pop_instance())) set_perception_time(*agent, seconds);
    });
    vm.register_external("NPC_PERCEIVEALL", [](DaedalusVm& v) { v.pop_instance(); });
    vm.register_external("PERC_SETRANGE", [this](DaedalusVm& v) {
        const int32_t range = v.pop_int();
        const int32_t perception = v.pop_int();
        if (perception < 0 || perception >= kPerceptionSlots) return;
        if (perception_ranges_.size() <= size_t(perception)) perception_ranges_.resize(size_t(kPerceptionSlots), kPerceptionRange);
        perception_ranges_[size_t(perception)] = float(range);
    });
    vm.register_external("NPC_SENDPASSIVEPERC", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        DaedalusInstance* victim = v.pop_instance();
        const int32_t perception = v.pop_int();
        Agent* self = agent_of(v.pop_instance());
        if (!self) return;
        passive_perception(perception, self->actor, actor_of(other), actor_of(victim));
    });
    vm.register_external("NPC_SENDSINGLEPERC", [this](DaedalusVm& v) {
        const int32_t perception = v.pop_int();
        DaedalusInstance* target = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        Agent* agent = agent_of(target);
        if (!agent) return;
        send_perception(*agent, perception, actor_of(self), agent->actor);
    });
    vm.register_external("NPC_GETATTITUDE", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        const uint32_t a = actor_of(self);
        const uint32_t b = actor_of(other);
        v.push_int(a == kNone || b == kNone ? kAttitudeNeutral : attitude_between(a, b));
    });
    vm.register_external("NPC_GETPERMATTITUDE", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        Agent* agent = agent_of(self);
        const uint32_t b = actor_of(other);
        if (agent && agent->attitude >= 0 && hero_actor_ != kNoHero && b == uint32_t(hero_actor_)) {
            v.push_int(agent->attitude);
            return;
        }
        if (!self || !other) {
            v.push_int(kAttitudeNeutral);
            return;
        }
        v.push_int(attitudes_.get(vm_->get_int(*self, "C_NPC.GUILD"), vm_->get_int(*other, "C_NPC.GUILD")));
    });
    vm.register_external("NPC_SETATTITUDE", [this](DaedalusVm& v) {
        const int32_t attitude = v.pop_int();
        if (Agent* agent = agent_of(v.pop_instance())) agent->attitude = attitude;
    });
    vm.register_external("NPC_SETTEMPATTITUDE", [this](DaedalusVm& v) {
        const int32_t attitude = v.pop_int();
        if (Agent* agent = agent_of(v.pop_instance())) agent->temp_attitude = attitude;
    });
    vm.register_external("WLD_GETGUILDATTITUDE", [this](DaedalusVm& v) {
        const int32_t second = v.pop_int();
        const int32_t first = v.pop_int();
        v.push_int(attitudes_.get(first, second));
    });
    vm.register_external("WLD_SETGUILDATTITUDE", [this](DaedalusVm& v) {
        const int32_t second = v.pop_int();
        const int32_t attitude = v.pop_int();
        const int32_t first = v.pop_int();
        attitudes_.set(first, second, attitude);
    });
    vm.register_external("NPC_SETTARGET", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        Agent* agent = agent_of(v.pop_instance());
        if (!agent) return;
        agent->enemy = actor_of(other);
    });
    vm.register_external("NPC_GETTARGET", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || agent->enemy == kNone) {
            v.push_int(0);
            return;
        }
        vm_->set_global_instance("other", instance_of_actor(agent->enemy));
        v.push_int(1);
    });
    vm.register_external("NPC_GETNEXTTARGET", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        if (!agent) {
            v.push_int(0);
            return;
        }
        const uint32_t enemy = nearest_enemy(*agent);
        if (enemy == kNone || !hostile(agent->actor, enemy)) {
            v.push_int(0);
            return;
        }
        agent->enemy = enemy;
        vm_->set_global_instance("other", instance_of_actor(enemy));
        v.push_int(1);
    });
    vm.register_external("NPC_GETHEIGHTTONPC", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        const uint32_t a = actor_of(self);
        const uint32_t b = actor_of(other);
        if (a == kNone || b == kNone) {
            v.push_int(0);
            return;
        }
        v.push_int(int32_t(std::fabs(scene_.actors[a].transform.position.y - scene_.actors[b].transform.position.y)));
    });
    vm.register_external("NPC_ISPLAYER", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        v.push_int(actor != kNone && actor == hero_actor_ ? 1 : 0);
    });
    vm.register_external("NPC_ISDEAD", [this](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            v.push_int(agent->dead ? 1 : 0);
            return;
        }
        if (instance && population_.hero < population_.npcs.size() &&
            population_.npcs[population_.hero].script_instance == instance && hero_) {
            v.push_int(hero_->status().dead ? 1 : 0);
            return;
        }
        v.push_int(0);
    });
    vm.register_external("NPC_ISINFIGHTMODE", [this](DaedalusVm& v) {
        const int32_t mode = v.pop_int();
        DaedalusInstance* instance = v.pop_instance();
        WeaponMode weapon = WeaponMode::None;
        if (Agent* agent = agent_of(instance)) {
            weapon = agent->weapon;
        } else if (hero_ && instance && population_.hero < population_.npcs.size() &&
                   population_.npcs[population_.hero].script_instance == instance) {
            weapon = hero_->weapon();
        }
        v.push_int(fight_mode_value(weapon) == mode ? 1 : 0);
    });
    vm.register_external("NPC_SETTOFISTMODE", [this](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            agent->melee = WeaponMode::Fist;
            set_fight_mode(*agent, WeaponMode::Fist);
        } else if (instance && instance->user) {
            static_cast<Npc*>(instance->user)->fist_mode = true;
        }
    });
    vm.register_external("NPC_SETTOFIGHTMODE", [this](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            set_to_fight_mode(*agent, item);
        } else if (instance && instance->user) {
            static_cast<Npc*>(instance->user)->fight_item = item;
        }
    });
    vm.register_external("NPC_CHANGEATTRIBUTE", [this](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        const int32_t index = v.pop_int();
        DaedalusInstance* instance = v.pop_instance();
        if (!instance || index < 0 || index >= int32_t(kAttributeMax)) return;
        if (god_mode_ && value < 0 && index == int32_t(AttrHitpoints) && instance == hero_instance()) return;
        const int32_t before = vm_->get_int(*instance, "C_NPC.ATTRIBUTE", uint32_t(index));
        int32_t after = before + (index == int32_t(AttrHitpoints) ? mod_hitpoints_change(instance, value) : value);
        if (index == int32_t(AttrHitpoints)) {
            after = std::clamp(after, 0, vm_->get_int(*instance, "C_NPC.ATTRIBUTE", AttrHitpointsMax));
        }
        vm_->set_int(*instance, "C_NPC.ATTRIBUTE", after, uint32_t(index));
        Agent* agent = agent_of(instance);
        if (agent && index == int32_t(AttrHitpoints) && after <= 0 && !agent->dead) {
            kill_agent(*agent, kNone, agent->yaw);
        }
    });
}

void NpcSimulation::fight_setup() {
    std::string error;
    if (!vfs_.game_dir().empty()) load_fight_table(vfs_.game_dir(), fight_, &error);
    gothic1_ = script_->index_of("C_NPC.HITCHANCE") < 0;
    navigator_.set_gothic1(gothic1_);
    gil_human_last_ = constant("GIL_SEPERATOR_HUM", 16);
    gil_max_ = constant("GIL_MAX", 66);
    npc_flag_immortal_ = constant("NPC_FLAG_IMMORTAL", 2);
    damage_rules_.gothic1 = gothic1_;
    damage_rules_.minimal_damage = constant("NPC_MINIMAL_DAMAGE", 0);
    damage_rules_.minimal_percent = constant("NPC_MINIMAL_PERCENT", 0);
    damage_rules_.critical_multiplier = constant("DAM_CRITICAL_MULTIPLIER", 1);
    if (gothic1_) {
        gil_orc_first_ = constant("GIL_SEPERATOR_ORC", 37);
        gil_goblins_ = {constant("GIL_GOBBO", 19)};
        gil_skeletons_ = {constant("GIL_SKELETON", 32)};
    } else {
        gil_orc_first_ = 58;
        gil_goblins_ = {19, 20, 21};
        gil_skeletons_ = {31, 32};
    }
    mod_rules_setup();
    perception_count_ = constant("PERC_COUNT", 32);
    perc_assess_enemy_ = constant("PERC_ASSESSENEMY", 2);
    perc_assess_damage_ = constant("PERC_ASSESSDAMAGE", 8);
    perc_assess_fighter_ = constant("PERC_ASSESSFIGHTER", 3);
    perc_assess_player_ = constant("PERC_ASSESSPLAYER", 1);
    perc_assess_murder_ = constant("PERC_ASSESSMURDER", 6);
    perc_assess_defeat_ = constant("PERC_ASSESSDEFEAT", 7);
    perc_quiet_sound_ = constant("PERC_ASSESSQUIETSOUND", 14);
    perc_fight_sound_ = constant("PERC_ASSESSFIGHTSOUND", 13);
    perc_enter_room_ = constant("PERC_ASSESSENTERROOM", 31);
    perc_theft_ = constant("PERC_ASSESSTHEFT", 17);
    perc_use_mob_ = constant("PERC_ASSESSUSEMOB", 32);
    perc_draw_weapon_ = constant("PERC_DRAWWEAPON", 24);
    perc_assess_talk_ = constant("PERC_ASSESSTALK", 19);
    perc_assess_call_ = constant("PERC_ASSESSCALL", 18);
    perc_observe_suspect_ = constant("PERC_OBSERVESUSPECT", 25);
    perc_others_damage_ = constant("PERC_ASSESSOTHERSDAMAGE", 9);
    perc_remove_weapon_ = constant("PERC_ASSESSREMOVEWEAPON", 11);
    perc_observe_intruder_ = constant("PERC_OBSERVEINTRUDER", 12);
    perc_assess_item_ = constant("PERC_ASSESSITEM", 5);
    item_dropped_flag_ = constant("ITEM_DROPPED", 1024);
    bs_unconscious_ = constant("BS_UNCONSCIOUS", 22);
    perception_ranges_.assign(size_t(kPerceptionSlots), kPerceptionRange);
    if (script_->index_of("INITPERCEPTIONS") >= 0) vm_->call("INITPERCEPTIONS");
    attitudes_.reset(gil_max_, gil_human_last_);
    const int32_t table = script_->index_of("GIL_ATTITUDES");
    if (table >= 0) attitudes_.seed(script_->symbols[table].words);
    for (const char* name : {"B_INITMONSTERATTITUDES", "B_INITGUILDATTITUDES"}) {
        if (script_->index_of(name) >= 0) vm_->call(name);
    }
    read_focus_setup(*vm_, "FOCUS_NORMAL", focus_setup_);
    catalog_ = std::make_unique<ItemCatalog>(*vm_);
    item_actions_ = std::make_unique<ItemActions>(*vm_, *catalog_);
    item_actions_->load_consuming_schemes(vfs_);
    for (Agent& agent : agents_) fight_init(agent);
    item_effects_step();
    if (population_.hero < population_.npcs.size()) {
        const Npc& hero = population_.npcs[population_.hero];
        hero_fighter_ = fighter_of(hero.script_instance);
        const int32_t equipped = hero.inventory.equipped(EquipSlot::Melee);
        if (equipped >= 0) hero_weapon_ = catalog_->def(equipped);
        set_hero_ranges(hero);
    }
}

void NpcSimulation::set_hero_ranges(const Npc& npc) {
    const GuildMovement movement = population_.movement_of(npc);
    hero_ranges_.base = movement.fight_range_base;
    hero_ranges_.fist = movement.fight_range_fist;
    hero_ranges_.away = movement.fight_range_away;
    hero_ranges_.sword_1h = movement.fight_range_1hs;
    hero_ranges_.axe_1h = movement.fight_range_1ha;
    hero_ranges_.sword_2h = movement.fight_range_2hs;
    hero_ranges_.axe_2h = movement.fight_range_2ha;
}

void NpcSimulation::fight_init(Agent& agent) {
    agent.perceptions.assign(size_t(perception_count_) + 1, 0);
    agent.perception_order.clear();
    if (!agent.self || !catalog_) return;
    agent.fight_tactic = vm_->get_int(*agent.self, "C_NPC.FIGHT_TACTIC");
    const Npc& npc = population_.npcs[agent.npc];
    const int32_t equipped = npc.inventory.equipped(EquipSlot::Melee);
    const ItemDef* weapon = equipped >= 0 ? catalog_->def(equipped) : nullptr;
    if (weapon && weapon->weapon()) {
        agent.weapon_item = weapon;
        agent.melee = weapon_mode_of_item(*weapon);
    }
    if (agent.dead) return;
    if (npc.fight_item >= 0) {
        set_to_fight_mode(agent, npc.fight_item);
    } else if (npc.fist_mode) {
        agent.melee = WeaponMode::Fist;
        set_fight_mode(agent, WeaponMode::Fist);
    }
}

void NpcSimulation::set_to_fight_mode(Agent& agent, int32_t item) {
    WeaponMode mode = WeaponMode::Fist;
    if (const ItemDef* weapon = catalog_ ? catalog_->def(item) : nullptr) {
        mode = weapon_mode_of_item(*weapon);
        agent.weapon_item = weapon;
        if (agent.npc < population_.npcs.size()) {
            Inventory& inventory = population_.npcs[agent.npc].inventory;
            if (inventory.count(item) <= 0) inventory.add(item, 1);
            inventory.equip(*catalog_, item);
        }
    }
    agent.melee = melee_mode(mode) ? mode : WeaponMode::Fist;
    set_fight_mode(agent, agent.melee);
}

bool NpcSimulation::set_hero_weapon(std::string_view instance) {
    if (!catalog_) return false;
    const ItemDef* weapon = catalog_->def(instance);
    if (!weapon) return false;
    hero_weapon_ = weapon;
    return true;
}

void NpcSimulation::set_god_mode(bool on) {
    god_mode_ = on;
    if (hero_) hero_->set_god_mode(on);
}

void NpcSimulation::set_hero(HeroController* hero, size_t actor) {
    hero_ = hero;
    if (hero_) hero_->set_god_mode(god_mode_);
    if (actor < scene_.actors.size()) hero_actor_ = actor;
    if (hero_actor_ != kNoHero) {
        if (const Npc* npc = npc_of_actor(uint32_t(hero_actor_))) set_hero_ranges(*npc);
    }
    hero_falls_ = hero_ ? hero_->status().falls : 0;
    hero_drowns_ = hero_ ? hero_->status().drown_hits : 0;
    if (population_.hero < population_.npcs.size()) hero_disguises_ = population_.npcs[population_.hero].inventory.disguise_events();
}

void NpcSimulation::drown_hero(uint32_t hits) {
    if (god_mode_ || !hero_ || hero_->status().dead || hero_actor_ >= scene_.actors.size() || hits == 0) return;
    DaedalusInstance* instance = instance_of_actor(uint32_t(hero_actor_));
    if (instance) hero_fighter_ = fighter_of(instance);
    hero_fighter_.attribute[AttrHitpoints] = std::max(0, hero_fighter_.attribute[AttrHitpoints] - int32_t(hits));
    if (instance) vm_->set_int(*instance, "C_NPC.ATTRIBUTE", hero_fighter_.attribute[AttrHitpoints], AttrHitpoints);
    if (hero_fighter_.attribute[AttrHitpoints] <= 0) hero_->drown(scene_.actors[hero_actor_]);
}

void NpcSimulation::drown_agent(Agent& agent, uint32_t hits) {
    if (!agent.self || agent.dead || hits == 0) return;
    const int32_t before = vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints);
    const int32_t left = std::max(0, before - int32_t(hits));
    vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", left, AttrHitpoints);
    if (left > 0) return;
    Actor& actor = scene_.actors[agent.actor];
    HeroController* jumper = jumper_of(agent);
    kill_agent(agent, kNone, agent.yaw);
    agent.jumping = false;
    agent.diving = false;
    if (jumper) jumper->drown(actor);
}

void NpcSimulation::fall_hero(float damage) {
    if (god_mode_ || !hero_ || hero_->status().dead || hero_actor_ >= scene_.actors.size()) return;
    DaedalusInstance* instance = instance_of_actor(uint32_t(hero_actor_));
    if (instance) hero_fighter_ = fighter_of(instance);
    Attack attack;
    attack.damage_type = 1 << DamageFall;
    attack.total = damage;
    const Hit hit = resolve_hit(attack, hero_fighter_, random_, damage_rules_, nullptr);
    reset_regeneration(instance);
    if (!hit.hit || hit.damage <= 0) return;
    hero_fighter_.attribute[AttrHitpoints] = std::max(0, hero_fighter_.attribute[AttrHitpoints] - hit.damage);
    if (instance) vm_->set_int(*instance, "C_NPC.ATTRIBUTE", hero_fighter_.attribute[AttrHitpoints], AttrHitpoints);
    if (hero_fighter_.attribute[AttrHitpoints] <= 0) hero_dies(kNone, hero_->yaw());
}

Fighter NpcSimulation::fighter_of(DaedalusInstance* instance) const {
    Fighter fighter;
    if (!instance) return fighter;
    for (size_t i = 0; i < kAttributeMax; ++i) {
        fighter.attribute[i] = vm_->get_int(*instance, "C_NPC.ATTRIBUTE", uint32_t(i));
    }
    for (size_t i = 0; i < kDamageIndexMax; ++i) {
        fighter.protection[i] = vm_->get_int(*instance, "C_NPC.PROTECTION", uint32_t(i));
        fighter.damage[i] = vm_->get_int(*instance, "C_NPC.DAMAGE", uint32_t(i));
    }
    for (size_t i = 0; i < kHitChanceMax; ++i) {
        fighter.hitchance[i] = gothic1_ ? talent_value(instance, int32_t(i))
                                        : vm_->get_int(*instance, "C_NPC.HITCHANCE", uint32_t(i));
    }
    fighter.damage_type = vm_->get_int(*instance, "C_NPC.DAMAGETYPE");
    fighter.guild = vm_->get_int(*instance, "C_NPC.GUILD");
    fighter.level = vm_->get_int(*instance, "C_NPC.LEVEL");
    const Npc* npc = npc_of_instance(instance);
    fighter.true_guild = npc ? npc->true_guild : fighter.guild;
    fighter.human = human_guild(fighter.true_guild);
    fighter.semi_human = fighter.human || orc_guild(fighter.true_guild) || goblin_guild(fighter.true_guild) ||
                         skeleton_guild(fighter.true_guild);
    fighter.monster = monster_guild(fighter.true_guild);
    fighter.immortal = (vm_->get_int(*instance, "C_NPC.FLAGS") & npc_flag_immortal_) != 0;
    fighter.player = instance == hero_instance();
    return fighter;
}

int32_t NpcSimulation::talent_value(DaedalusInstance* npc, int32_t talent) const {
    const int32_t symbol = script_->index_of("NPC_GETTALENTVALUE");
    if (!npc || symbol < 0 || script_->symbols[size_t(symbol)].type != DaedalusType::Function) return 0;
    const size_t depth = vm_->stack_size();
    vm_->push_instance(npc);
    vm_->push_int(talent);
    int32_t result = 0;
    if (vm_->call(uint32_t(symbol)) && vm_->stack_size() > depth) result = vm_->pop_int();
    vm_->truncate_stack(depth);
    vm_->clear_error();
    return result;
}

bool NpcSimulation::human_guild(int32_t guild) const { return guild <= gil_human_last_; }

bool NpcSimulation::orc_guild(int32_t guild) const { return guild >= gil_orc_first_; }

bool NpcSimulation::goblin_guild(int32_t guild) const {
    return std::find(gil_goblins_.begin(), gil_goblins_.end(), guild) != gil_goblins_.end();
}

bool NpcSimulation::skeleton_guild(int32_t guild) const {
    return std::find(gil_skeletons_.begin(), gil_skeletons_.end(), guild) != gil_skeletons_.end();
}

bool NpcSimulation::monster_guild(int32_t guild) const {
    if (human_guild(guild) || orc_guild(guild)) return false;
    if (!gothic1_ && (guild == 47 || guild == 40 || guild == 41)) return false;
    return true;
}

DaedalusInstance* NpcSimulation::instance_of_actor(uint32_t actor) const {
    if (actor == hero_body_actor() && population_.hero < population_.npcs.size()) {
        return population_.npcs[population_.hero].script_instance;
    }
    for (const Agent& agent : agents_) {
        if (agent.actor == actor) return agent.self;
    }
    return nullptr;
}

Fighter NpcSimulation::fighter_of_actor(uint32_t actor) const { return fighter_of(instance_of_actor(actor)); }

float NpcSimulation::reach_of(uint32_t actor) const {
    if (actor == hero_actor_) {
        return hero_ranges_.reach(hero_ ? hero_->weapon() : WeaponMode::Fist, hero_weapon_);
    }
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        const GuildMovement movement = population_.movement_of(population_.npcs[agent.npc]);
        FightRanges ranges;
        ranges.base = movement.fight_range_base;
        ranges.fist = movement.fight_range_fist;
        ranges.away = movement.fight_range_away;
        ranges.sword_1h = movement.fight_range_1hs;
        ranges.axe_1h = movement.fight_range_1ha;
        ranges.sword_2h = movement.fight_range_2hs;
        ranges.axe_2h = movement.fight_range_2ha;
        return ranges.reach(agent.weapon, agent.weapon_item);
    }
    return 0;
}

float NpcSimulation::hero_double_fight_range(uint32_t target) const {
    if (hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size() || target >= scene_.actors.size()) return 0;
    const WeaponMode mode = hero_ ? hero_->weapon() : WeaponMode::Fist;
    const float range = hero_ranges_.base + 2.0f * hero_ranges_.weapon_reach(mode, hero_weapon_);
    const Vec3& p = scene_.actors[hero_actor_].transform.position;
    const Actor& other = scene_.actors[target];
    const Vec3& q = other.transform.position;
    const float dx = q.x - p.x;
    const float dz = q.z - p.z;
    const float distance = std::sqrt(dx * dx + dz * dz);
    if (distance <= 0.0f || other.asset >= scene_.assets.size()) return range;
    const Aabb& box = scene_.assets[other.asset].hierarchy.collision_bbox;
    if (box.max.x <= box.min.x) return range;
    const float hx = (box.max.x - box.min.x) * 0.5f * other.scale.x;
    const float hz = (box.max.z - box.min.z) * 0.5f * other.scale.z;
    const float ux = std::fabs(dx) / distance;
    const float uz = std::fabs(dz) / distance;
    float depth = std::numeric_limits<float>::max();
    if (ux > 0.0f) depth = std::min(depth, hx / ux);
    if (uz > 0.0f) depth = std::min(depth, hz / uz);
    if (depth == std::numeric_limits<float>::max()) depth = 0;
    return range + std::min(depth, distance);
}

float NpcSimulation::approach_of(uint32_t actor) const {
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        const GuildMovement movement = population_.movement_of(population_.npcs[agent.npc]);
        return movement.fight_range_base + movement.fight_range_away;
    }
    return hero_ranges_.approach();
}

bool NpcSimulation::in_focus(uint32_t actor, uint32_t target, float azimuth) const {
    if (actor >= scene_.actors.size() || target >= scene_.actors.size()) return false;
    const Vec3& from = scene_.actors[actor].transform.position;
    const Vec3& to = scene_.actors[target].transform.position;
    const float yaw = yaw_of(scene_.actors[actor].transform);
    const float angle = std::atan2(to.x - from.x, to.z - from.z);
    return std::fabs(wrap_angle(angle - yaw)) <= azimuth;
}

int32_t NpcSimulation::attitude_between(uint32_t a, uint32_t b) {
    Agent* first = nullptr;
    for (Agent& agent : agents_) {
        if (agent.actor == a) first = &agent;
    }
    if (first && hero_actor_ != kNoHero && b == uint32_t(hero_actor_)) {
        if (first->temp_attitude >= 0) return first->temp_attitude;
        if (first->attitude >= 0) return first->attitude;
    }
    DaedalusInstance* one = instance_of_actor(a);
    DaedalusInstance* two = instance_of_actor(b);
    if (!one || !two) return kAttitudeNeutral;
    return attitudes_.get(vm_->get_int(*one, "C_NPC.GUILD"), vm_->get_int(*two, "C_NPC.GUILD"));
}

bool NpcSimulation::hostile(uint32_t a, uint32_t b) { return attitude_between(a, b) == kAttitudeHostile; }

uint32_t NpcSimulation::nearest_enemy(Agent& agent, bool sensed) {
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const float range = agent.self ? float(vm_->get_int(*agent.self, "C_NPC.SENSES_RANGE")) : 1500.0f;
    float best = range;
    uint32_t found = kNone;
    std::vector<std::pair<float, uint32_t>> candidates;
    if (!hero_ignored_ && hero_actor_ != kNoHero && hero_actor_ < scene_.actors.size() &&
        !(hero_ && (hero_->status().dead || hero_->status().down))) {
        const float d = distance_xz(p, scene_.actors[hero_actor_].transform.position);
        if (d <= best && hostile(agent.actor, static_cast<uint32_t>(hero_actor_)) &&
            (!sensed || can_sense(agent, static_cast<uint32_t>(hero_actor_)))) {
            if (mod_.next_enemy) {
                candidates.emplace_back(d, static_cast<uint32_t>(hero_actor_));
            } else {
                best = d;
                found = static_cast<uint32_t>(hero_actor_);
            }
        }
    }
    const int64_t cells = int64_t(range / kFightGrid) + 1;
    const int64_t cx = int64_t(std::floor(p.x / kFightGrid));
    const int64_t cz = int64_t(std::floor(p.z / kFightGrid));
    for (int64_t dz = -cells; dz <= cells; ++dz) {
        for (int64_t dx = -cells; dx <= cells; ++dx) {
            const auto it = grid_.find(((cx + dx) << 32) ^ ((cz + dz) & 0xFFFFFFFF));
            if (it == grid_.end()) continue;
            for (uint32_t index : it->second) {
                const Agent& other = agents_[index];
                if (other.actor == agent.actor || other.dead || other.unconscious || !other.active) continue;
                const float d = distance_xz(p, scene_.actors[other.actor].transform.position);
                if (d > best || !hostile(agent.actor, other.actor)) continue;
                if (sensed && !can_sense(agent, other.actor)) continue;
                if (mod_.next_enemy) {
                    candidates.emplace_back(d, other.actor);
                    continue;
                }
                best = d;
                found = other.actor;
            }
        }
    }
    if (!candidates.empty()) {
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [d, actor] : candidates) {
            if (!mod_skips_enemy(agent, actor)) return actor;
        }
        return kNone;
    }
    return found;
}

bool NpcSimulation::send_perception(Agent& agent, int32_t perception, uint32_t other, uint32_t victim) {
    if (perception < 0 || size_t(perception) >= agent.perceptions.size()) return false;
    const int32_t handler = agent.perceptions[size_t(perception)];
    if (handler <= 0 || !agent.self) return false;
    DaedalusInstance* const other_instance = other == kNone ? nullptr : instance_of_actor(other);
    DaedalusInstance* const victim_instance = victim == kNone ? nullptr : instance_of_actor(victim);
    DaedalusInstance* const saved_self = vm_->global_instance("SELF");
    DaedalusInstance* const saved_other = vm_->global_instance("OTHER");
    DaedalusInstance* const saved_victim = vm_->global_instance("VICTIM");
    vm_->set_global_instance("SELF", agent.self);
    vm_->set_global_instance("OTHER", other_instance);
    vm_->set_global_instance("VICTIM", victim_instance);
    const bool ok = start_ai_state(agent, handler, false, false);
    vm_->set_global_instance("SELF", saved_self);
    vm_->set_global_instance("OTHER", saved_other);
    vm_->set_global_instance("VICTIM", saved_victim);
    return ok;
}

void NpcSimulation::perceive(Agent& agent, float dt) {
    if (agent.dead || !agent.self) return;
    agent.perception_rest += dt;
    if (agent.perception_rest < agent.perception_time) return;
    agent.perception_rest -= agent.perception_time;
    if (agent.perceptions.empty()) return;
    const int32_t perc_body = constant("PERC_ASSESSBODY", 4);
    auto enabled = [&](int32_t perception) {
        return perception >= 0 && size_t(perception) < agent.perceptions.size() && agent.perceptions[size_t(perception)] > 0;
    };
    const bool actors_wanted =
        enabled(perc_assess_player_) || enabled(perc_assess_enemy_) || enabled(perc_assess_fighter_) || enabled(perc_body);
    const bool items_wanted = enabled(perc_assess_item_) && interaction_ && catalog_;
    if (!actors_wanted && !items_wanted) return;
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const float range = float(vm_->get_int(*agent.self, "C_NPC.SENSES_RANGE"));
    struct Candidate {
        uint32_t actor = kNone;
        float distance = std::numeric_limits<float>::max();
    };
    Candidate player;
    Candidate enemy;
    Candidate fighter;
    Candidate body;
    auto consider = [&](uint32_t actor, bool down, WeaponMode weapon, bool is_hero) {
        const Vec3& q = scene_.actors[actor].transform.position;
        if (std::fabs(q.x - p.x) > range || std::fabs(q.y - p.y) > range || std::fabs(q.z - p.z) > range) return;
        const float d = std::sqrt((q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y) + (q.z - p.z) * (q.z - p.z));
        if (down) {
            if (d < body.distance && can_sense(agent, actor)) body = Candidate{actor, d};
            return;
        }
        if (is_hero && can_sense(agent, actor)) player = Candidate{actor, d};
        if (hostile(agent.actor, actor)) {
            if (d < enemy.distance && can_sense(agent, actor)) enemy = Candidate{actor, d};
        } else if (weapon != WeaponMode::None && d < fighter.distance && can_sense(agent, actor)) {
            fighter = Candidate{actor, d};
        }
    };
    if (actors_wanted) {
        for (const Agent& other : agents_) {
            if (&other == &agent || !other.self || other.controlled || other.removed || !other.active) continue;
            const bool down = other.dead || other.unconscious || vm_->get_int(*other.self, "C_NPC.ATTRIBUTE", AttrHitpoints) < 1;
            consider(other.actor, down, other.weapon, false);
        }
        if ((!hero_ignored_ || hero_party(agent)) && hero_ && hero_actor_ != kNoHero && hero_actor_ < scene_.actors.size()) {
            const bool down = hero_->status().dead || hero_->status().down;
            consider(uint32_t(hero_actor_), down, hero_->weapon(), true);
        }
    }
    int32_t item = -1;
    Vec3 item_at;
    if (items_wanted) {
        const int32_t no_focus = catalog_->constants().no_focus;
        float best = std::numeric_limits<float>::max();
        interaction_->visit_items([&](int32_t symbol, const Vec3& q) {
            if (std::fabs(q.x - p.x) > range || std::fabs(q.y - p.y) > range || std::fabs(q.z - p.z) > range) return;
            const ItemDef* def = catalog_->def(symbol);
            if (!def || (def->flags & no_focus) != 0) return;
            const float d = (q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y) + (q.z - p.z) * (q.z - p.z);
            if (d >= best || !can_sense_point(agent, q)) return;
            best = d;
            item = symbol;
            item_at = q;
        });
    }
    const std::vector<int32_t> order = agent.perception_order;
    for (const int32_t perception : order) {
        if (!enabled(perception)) continue;
        if (perception == perc_assess_item_) {
            if (item < 0) continue;
            send_item_perception(agent, item, item_at);
            if (agent.dead || gothic1_) return;
            continue;
        }
        uint32_t target = kNone;
        if (perception == perc_assess_player_) target = player.actor;
        if (perception == perc_assess_enemy_) target = enemy.actor;
        if (perception == perc_assess_fighter_) target = fighter.actor;
        if (perception == perc_body) target = body.actor;
        if (target == kNone) continue;
        send_perception(agent, perception, target, perception == perc_body ? target : agent.actor);
        if (agent.dead || gothic1_) return;
    }
}

bool NpcSimulation::send_item_perception(Agent& agent, int32_t item, const Vec3& position) {
    if (perc_assess_item_ < 0 || size_t(perc_assess_item_) >= agent.perceptions.size()) return false;
    const int32_t handler = agent.perceptions[size_t(perc_assess_item_)];
    if (handler <= 0 || !agent.self) return false;
    DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(item));
    if (!instance) instance = vm_->init_instance(static_cast<uint32_t>(item));
    if (!instance) return false;
    detected_items_[agent.self] = DetectedItem{item, position};
    DaedalusInstance* const saved_self = vm_->global_instance("SELF");
    DaedalusInstance* const saved_item = vm_->global_instance("ITEM");
    vm_->set_global_instance("SELF", agent.self);
    vm_->set_global_instance("ITEM", instance);
    const bool ok = start_ai_state(agent, handler, false, false);
    vm_->set_global_instance("SELF", saved_self);
    vm_->set_global_instance("ITEM", saved_item);
    return ok;
}

void NpcSimulation::hand_weapon(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    auto& held = actor.held;
    held.erase(std::remove_if(held.begin(), held.end(), [](const HeldItem& item) { return item.item == kHandWeapon; }),
               held.end());
    actor.hidden_node = agent.belt_emptied;
    const bool melee = agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H;
    const bool bow = agent.weapon == WeaponMode::Bow;
    const bool crossbow = agent.weapon == WeaponMode::Crossbow;
    if (!melee && !bow && !crossbow) return;
    const ItemDef* def = melee ? agent.weapon_item : ranged_weapon(agent.actor);
    if (!def || def->visual.empty()) return;
    const char* belt = melee ? (agent.weapon == WeaponMode::Melee2H ? "ZS_LONGSWORD" : "ZS_SWORD") : bow ? "ZS_BOW" : "ZS_CROSSBOW";
    const char* hand = bow ? "ZS_LEFTHAND" : "ZS_RIGHTHAND";
    const int node = asset.hierarchy.find(hand);
    if (node < 0) return;
    const int32_t mesh = scene_.ensure_held_mesh(vfs_, def->visual, node);
    if (mesh < 0) return;
    actor.hidden_node = asset.hierarchy.find(belt);
    held.push_back(scene_.make_held(mesh, kHandWeapon, hand));
}

void NpcSimulation::set_fight_mode(Agent& agent, WeaponMode mode, bool stand) {
    if (agent.weapon == mode) return;
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    agent.weapon = mode;
    hand_weapon(agent);
    if (mode == WeaponMode::None) {
        init_agent_animations(agent);
        if (stand) play_stand(agent);
        return;
    }
    const std::string prefix = weapon_mode_prefix(mode);
    const int32_t run_stand = asset.ensure_animation(vfs_, "S_" + prefix + "RUN");
    const int32_t run = asset.ensure_animation(vfs_, "S_" + prefix + "RUNL");
    const int32_t walk_stand = asset.ensure_animation(vfs_, "S_" + prefix + "WALK");
    const int32_t walk = asset.ensure_animation(vfs_, "S_" + prefix + "WALKL");
    if (run_stand >= 0) {
        agent.stand_run = run_stand;
        agent.stand_walk = walk_stand >= 0 ? walk_stand : run_stand;
    }
    if (run >= 0) {
        agent.run = run;
        agent.walk = walk >= 0 && walk_stand >= 0 ? walk : run;
        agent.run_speed = root_motion_speed(asset.animations[run]) * actor.scale.z;
        agent.walk_speed = root_motion_speed(asset.animations[agent.walk]) * actor.scale.z;
    }
    agent.run_gait = gait(asset, agent.stand_run, agent.run, actor.scale.z);
    agent.walk_gait = gait(asset, agent.stand_walk, agent.walk, actor.scale.z);
    agent.turn_left = asset.ensure_animation(vfs_, "T_" + prefix + "RUNTURNL");
    agent.turn_right = asset.ensure_animation(vfs_, "T_" + prefix + "RUNTURNR");
    if (agent.turn_left < 0) agent.turn_left = asset.find_animation("T_RUNTURNL");
    if (agent.turn_right < 0) agent.turn_right = asset.find_animation("T_RUNTURNR");
    if (stand && run_stand >= 0) play_stand(agent);
}

bool NpcSimulation::start_attack(Agent& agent) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
    int32_t animation = asset.ensure_animation(vfs_, "S_" + prefix + "ATTACK");
    if (animation < 0) animation = asset.ensure_animation(vfs_, "S_FISTATTACK");
    if (animation < 0) return false;
    agent.attack = attack_timing(asset, animation);
    if (!agent.attack.valid()) return false;
    if (agent.attack.sets_multiplier) agent.damage_multiplier = agent.attack.multiplier;
    agent.attack_animation = animation;
    agent.attack_time = 0;
    agent.attack_swing = -1;
    play(agent, animation);
    return true;
}

void NpcSimulation::advance_attack(Agent& agent, float dt) {
    if (agent.attack_animation < 0) return;
    const float before = agent.attack_time;
    agent.attack_time += dt;
    auto finish = [&]() {
        Actor& actor = scene_.actors[agent.actor];
        const ActorAsset& asset = scene_.assets[actor.asset];
        if (static_cast<int32_t>(actor.animation) == agent.attack_animation) {
            const bool move = asset.animations[size_t(agent.attack_animation)].name.find("MOVE") != std::string::npos;
            if (move && agent.run >= 0) {
                play(agent, agent.run);
            } else {
                play_stand(agent);
            }
        }
        agent.attack_animation = -1;
        agent.attack = AttackTiming{};
    };
    if (!agent.attack.valid()) {
        if (agent.attack_time >= agent.attack_end) finish();
        return;
    }
    const AttackSwing& swing = agent.attack.swings.front();
    const bool window = swing.window_end > swing.window_begin && agent.attack_time >= swing.window_begin &&
                        agent.attack_time <= swing.window_end;
    if (agent.attack_cut && window) {
        finish();
        return;
    }
    const bool melee = agent.weapon == WeaponMode::Fist || agent.weapon == WeaponMode::Melee1H ||
                       agent.weapon == WeaponMode::Melee2H || agent.weapon == WeaponMode::None;
    const float prehit = swing.window_end > swing.window_begin ? swing.window_begin : swing.hit;
    if (melee && agent.level_armed && agent.attack_time < prehit) {
        int32_t material = 0;
        if (weapon_hits_level(agent.actor, agent.attack.limbs, material)) {
            agent.level_armed = false;
            level_hit_sound(agent.actor, material);
        }
    }
    if (swing.hit > before && swing.hit <= agent.attack_time) {
        agent.attack_swing = 0;
        if (agent.enemy != kNone && surface_distance(agent.actor, agent.enemy) <= w_range(agent.actor) &&
            fight_focus(agent.actor, agent.enemy) && same_height(agent.actor, agent.enemy)) {
            const Actor& actor = scene_.actors[agent.actor];
            const float yaw = yaw_of(actor.transform);
            const Fighter attacker = fighter_of(agent.self);
            const ItemDef* blade = agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H
                                       ? agent.weapon_item
                                       : nullptr;
            Attack attack = melee_attack(attacker, blade, agent.weapon);
            attack.multiplier = agent.damage_multiplier;
            apply_hit(agent.actor, agent.enemy, attack, yaw);
        }
    }
    if (agent.attack_animation >= 0 && agent.attack_time >= agent.attack_end) finish();
}

bool NpcSimulation::knock_out_rule(const Attack& attack, uint32_t attacker, int32_t hitpoints, bool wet) const {
    if (attacker >= scene_.actors.size() || wet) return false;
    const bool blunt = (attack.damage_type & (1 << DamageBlunt)) != 0;
    const bool edge = (attack.damage_type & (1 << DamageEdge)) != 0;
    const Fighter striker = fighter_of_actor(attacker);
    const bool knock = blunt || (striker.human && edge && !striker.monster) || attack.dont_kill;
    return (hitpoints <= 0 && knock) || hitpoints == 1;
}

bool NpcSimulation::drops_unconscious(DaedalusInstance* victim, uint32_t from) {
    DaedalusInstance* attacker = from == kNone ? nullptr : instance_of_actor(from);
    if (!victim || !attacker) return false;
    const int32_t function = script_->index_of("C_DROPUNCONSCIOUS");
    if (function < 0) {
        const Npc* npc = npc_of_instance(victim);
        return human_guild(npc ? npc->true_guild : vm_->get_int(*victim, "C_NPC.GUILD"));
    }
    const size_t depth = vm_->stack_size();
    DaedalusInstance* const saved_self = vm_->global_instance("SELF");
    DaedalusInstance* const saved_other = vm_->global_instance("OTHER");
    vm_->set_global_instance("SELF", victim);
    vm_->set_global_instance("OTHER", attacker);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(uint32_t(function)) && vm_->stack_size() > depth) result = vm_->pop_int();
    vm_->truncate_stack(depth);
    vm_->clear_error();
    vm_->set_global_instance("SELF", saved_self);
    vm_->set_global_instance("OTHER", saved_other);
    return result != 0;
}

bool NpcSimulation::dialogue_immune(uint32_t attacker, uint32_t victim) const {
    if (!dialogue_partner_ || hero_actor_ == kNoHero) return false;
    if (victim != hero_actor_ && attacker != hero_actor_) return false;
    DaedalusInstance* partner = dialogue_partner_();
    if (!partner) return false;
    const uint32_t talking = actor_of(partner);
    return victim == hero_actor_ || victim == talking;
}

bool NpcSimulation::condition_valid(uint32_t actor) const {
    static constexpr int32_t kHoldingGothic2[] = {33, 71, 82, 39, 37, 86};
    static constexpr int32_t kHoldingGothic1[] = {43, 44, 13};
    const auto held = [this, actor]() {
        if (gothic1_) {
            for (const int32_t id : kHoldingGothic1) {
                if (spell_active(actor, id)) return true;
            }
            return false;
        }
        for (const int32_t id : kHoldingGothic2) {
            if (spell_active(actor, id)) return true;
        }
        return false;
    };
    if (actor == hero_actor_) {
        if (!hero_ || hero_->status().dead || hero_->status().down) return false;
        DaedalusInstance* hero = hero_instance();
        if (hero && vm_->get_int(*hero, "C_NPC.ATTRIBUTE", AttrHitpoints) <= 0) return false;
        return !held();
    }
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        if (agent.dead || agent.unconscious || !agent.self) return false;
        if (vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints) <= 0) return false;
        return !held();
    }
    return false;
}

void NpcSimulation::apply_hit(uint32_t attacker, uint32_t victim, const Attack& attack, float from_yaw, bool melee) {
    if (!condition_valid(victim)) return;
    if (dialogue_immune(attacker, victim)) return;
    if (victim < scene_.actors.size() && attacker != victim) {
        sound_perception(perc_fight_sound_, attacker, scene_.actors[victim].transform.position, attacker, victim);
    }
    const bool has_attacker = attacker < scene_.actors.size();
    const Fighter striker = has_attacker ? fighter_of_actor(attacker) : Fighter{};
    if (melee && has_attacker && parries_hit(attacker, victim, attack, striker)) {
        parade_sound(attacker, victim);
        return;
    }
    if (attacker != victim) attack_sound(attacker, victim);
    if (god_mode_ && (victim == hero_actor_ || attacker == hero_actor_)) return;
    if (victim == hero_actor_) {
        DaedalusInstance* instance = instance_of_actor(victim);
        if (instance) hero_fighter_ = fighter_of(instance);
        Attack modified = attack;
        Fighter victim_fighter = hero_fighter_;
        if (attacker == hero_actor_) mod_player_damage(modified, victim_fighter);
        const Hit hit = resolve_hit(modified, victim_fighter, random_, damage_rules_, has_attacker ? &striker : nullptr);
        spill_blood(attacker, victim, modified, hit.damage, victim_fighter.immortal);
        reset_regeneration(instance);
        hero_fighter_.attribute[AttrHitpoints] = std::max(0, hero_fighter_.attribute[AttrHitpoints] - hit.damage);
        if (instance) vm_->set_int(*instance, "C_NPC.ATTRIBUTE", hero_fighter_.attribute[AttrHitpoints], AttrHitpoints);
        Actor& actor = scene_.actors[victim];
        const bool wet = hero_->status().state == HeroState::Swim || hero_->status().state == HeroState::Dive;
        const int32_t left = hero_fighter_.attribute[AttrHitpoints];
        if (knock_out_rule(modified, attacker, left, wet) && drops_unconscious(instance, attacker)) {
            close_player_screens();
            hero_fighter_.attribute[AttrHitpoints] = 1;
            if (instance) vm_->set_int(*instance, "C_NPC.ATTRIBUTE", 1, AttrHitpoints);
            if (mod_keeps_hand_items(instance)) {
                hero_->set_weapon(actor, WeaponMode::None);
            } else {
                hero_drop_in_hand(actor);
            }
            hero_->knock_out(actor, from_yaw);
            start_hero_state("ZS_UNCONSCIOUS", attacker);
            passive_perception(perc_assess_defeat_, victim, attacker, victim);
            others_damage(victim, attacker);
            return;
        }
        if (left <= 0) {
            hero_dies(attacker, from_yaw);
            return;
        }
        const int32_t fly = fly_amount(modified, hit);
        const bool hero_wet = wet || hero_->status().gait == HeroGait::Wade;
        if (fly > 0 && !hero_wet && !hero_->status().lying) {
            start_fly(victim, fly, modified, attacker);
        } else if (hero_->status().state != HeroState::Attack) {
            hero_->hurt(actor, from_yaw, hit.damage >= 2 && hero_->weapon() == WeaponMode::None);
        }
        others_damage(victim, attacker);
        return;
    }
    for (Agent& agent : agents_) {
        if (agent.actor != victim || agent.dead || agent.unconscious) continue;
        Fighter fighter = fighter_of(agent.self);
        Attack modified = attack;
        if (has_attacker && attacker == hero_actor_) mod_player_damage(modified, fighter);
        const Hit hit = resolve_hit(modified, fighter, random_, damage_rules_, has_attacker ? &striker : nullptr);
        spill_blood(attacker, victim, modified, hit.damage, fighter.immortal);
        if (hit.damage >= 1 && agent.weapon == WeaponMode::Magic) {
            if (MagicBook* book = book_of(agent.actor, false);
                book && book->selected >= 0 && book->selected < int(book->spells.size())) {
                book_stop(*book, book->selected);
            }
        }
        hurt_agent(agent, hit.damage, attacker, from_yaw, modified, fly_amount(modified, hit));
        return;
    }
}

bool NpcSimulation::parries_hit(uint32_t attacker, uint32_t victim, const Attack& attack, const Fighter& striker) const {
    if (attacker >= scene_.actors.size() || victim >= scene_.actors.size() || attacker == victim) return false;
    bool attacker_fist = true;
    if (attacker == hero_actor_) {
        attacker_fist = hero_ && (hero_->weapon() == WeaponMode::Fist || hero_->weapon() == WeaponMode::None);
    } else {
        for (const Agent& other : agents_) {
            if (other.actor != attacker) continue;
            attacker_fist = other.weapon == WeaponMode::Fist || other.weapon == WeaponMode::None;
            break;
        }
    }
    if (victim == hero_actor_) {
        return hero_ && hero_->parries(scene_.actors[victim], scene_.actors[attacker].transform.position, striker.human,
                                       attacker_fist, (attack.damage_type & (1 << DamageFly)) != 0);
    }
    for (const Agent& agent : agents_) {
        if (agent.actor != victim || agent.dead || agent.unconscious) continue;
        if (agent.parry_rest <= 0) return false;
        const Vec3& p = scene_.actors[agent.actor].transform.position;
        const Vec3& q = scene_.actors[attacker].transform.position;
        const float azimuth = std::remainder(std::atan2(q.x - p.x, q.z - p.z) - agent.yaw, 2.0f * kPi);
        const bool self_human = human_guild(population_.npcs[agent.npc].true_guild);
        bool parade = std::fabs(azimuth) <= kFaceAzimuth;
        if (parade && self_human && !striker.human && !agent.parry_jump && attacker_fist) parade = false;
        if (parade && agent.parry_jump && agent.weapon != WeaponMode::Melee1H && agent.weapon != WeaponMode::Melee2H) {
            parade = false;
        }
        if (parade && (attack.damage_type & (1 << DamageFly)) != 0) parade = false;
        return parade;
    }
    return false;
}

int32_t NpcSimulation::fly_amount(const Attack& attack, const Hit& hit) const {
    const int32_t flags = attack.damage_type;
    if ((flags & ((1 << DamageFly) | (1 << DamageBarrier))) == 0) return 0;
    const int32_t amount = hit.effective[DamageBarrier] + hit.effective[DamageFly];
    return amount > 0 ? amount : 0;
}

bool NpcSimulation::start_fly(uint32_t victim, int32_t amount, const Attack& attack, uint32_t attacker) {
    if (victim >= scene_.actors.size() || amount <= 0) return false;
    Actor& actor = scene_.actors[victim];
    const Vec3& p = actor.transform.position;
    const auto& r = actor.transform.rotation;
    const Vec3 at{r[2], r[5], r[8]};
    Vec3 direction = attack.direction;
    if (!attack.directed || (attack.damage_type & (1 << DamageBarrier)) == 0) {
        Vec3 source{p.x + at.x, p.y + at.y, p.z + at.z};
        if (attacker < scene_.actors.size() && attacker != victim) source = scene_.actors[attacker].transform.position;
        direction = Vec3{p.x - source.x, p.y - source.y, p.z - source.z};
    }
    const float l = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    direction = l > 0 ? Vec3{direction.x / l, direction.y / l, direction.z / l} : Vec3{-at.x, -at.y, -at.z};
    const float most = float(constant("DAMAGE_FLY_CM_MAX", 0));
    const float least = float(constant("DAMAGE_FLY_CM_MIN", 0));
    const float per_point = float(constant("DAMAGE_FLY_CM_PER_POINT", 0));
    float distance = per_point * float(amount);
    if (distance <= least) distance = least;
    if (most <= distance) distance = most;
    distance *= kFlyMeters;
    const Npc* npc = npc_of_actor(victim);
    const GuildMovement movement = npc ? population_.movement_of(*npc) : GuildMovement{};
    const float lift = kFlyLiftShare * std::sqrt(std::max(0.0f, movement.jump_up) * 2.0f * kFlyGravity);
    const Vec3 impulse{direction.x * distance, lift * kFlyMass, direction.z * distance};
    float azimuth = 0;
    float elevation = 0;
    angles_to_point(victim, Vec3{at.x + impulse.x, at.y + impulse.y, at.z + impulse.z}, azimuth, elevation);
    const bool backward = std::abs(int(azimuth)) >= kFlyForwardLimit;
    const Vec3 velocity{impulse.x / kFlyMass, impulse.y / kFlyMass, impulse.z / kFlyMass};
    if (victim == hero_actor_) {
        if (!hero_) return false;
        hero_->fly(actor, velocity, backward);
        return true;
    }
    for (Agent& agent : agents_) {
        if (agent.actor != victim) continue;
        HeroController* jumper = jumper_of(agent);
        if (!jumper) return false;
        stop_turn(agent);
        stop_overlay(actor, scene_.assets[actor.asset]);
        agent.attack_animation = -1;
        agent.attack = AttackTiming{};
        jumper->place(actor, jump_world(), agent.yaw);
        jumper->fly(actor, velocity, backward);
        agent.jumping = true;
        agent.jump_time = 0;
        agent.body_state = constant("BS_FALL", 10);
        return true;
    }
    return false;
}

void NpcSimulation::agent_fall_damage(Agent& agent, float damage) {
    if (!agent.self || agent.dead) return;
    Attack attack;
    attack.damage_type = 1 << DamageFall;
    attack.total = damage;
    const Hit hit = resolve_hit(attack, fighter_of(agent.self), random_, damage_rules_, nullptr);
    if (!hit.hit || hit.damage <= 0) return;
    hurt_agent(agent, hit.damage, kNone, agent.yaw, attack);
}

void NpcSimulation::hero_dies(uint32_t killer, float from_yaw) {
    if (!hero_ || hero_actor_ >= scene_.actors.size() || hero_->status().dead) return;
    Actor& actor = scene_.actors[hero_actor_];
    close_player_screens();
    hero_drop_in_hand(actor);
    if (DaedalusInstance* instance = player_instance()) vm_->set_int(*instance, "C_NPC.ATTRIBUTE", 0, AttrHitpoints);
    hero_fighter_.attribute[AttrHitpoints] = 0;
    hero_->kill(actor, from_yaw);
    start_hero_state("ZS_DEAD", killer);
    if (killer < scene_.actors.size()) passive_perception(perc_assess_murder_, uint32_t(hero_actor_), killer, uint32_t(hero_actor_));
}

void NpcSimulation::hurt_agent(Agent& agent, int32_t damage, uint32_t from, float from_yaw, const Attack& attack,
                               int32_t fly) {
    if (!agent.self) return;
    reset_regeneration(agent.self);
    const int32_t before = vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints);
    const int32_t left = std::max(0, before + mod_hitpoints_change(agent.self, -damage));
    if (damage > 0) vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", left, AttrHitpoints);
    if (knock_out_rule(attack, from, left, agent.water_level > 0) && drops_unconscious(agent.self, from)) {
        if (drop_unconscious(agent, from)) others_damage(agent.actor, from);
        return;
    }
    if (left <= 0) {
        kill_agent(agent, from, from_yaw);
        return;
    }
    bool casting = false;
    if (agent.weapon == WeaponMode::Magic) {
        if (MagicBook* book = book_of(agent.actor, false);
            book && book->selected >= 0 && book->selected < int(book->spells.size())) {
            casting = book->spells[size_t(book->selected)].status == kSpellSendCast;
        }
    }
    const float front = std::fabs(wrap_angle(from_yaw + kPi - agent.yaw));
    if (fly > 0 && agent.water_level == 0 && agent.body_state != bs_lie_ && !agent.jumping) {
        clear_queue(agent);
        start_fly(agent.actor, fly, attack, from);
    } else if (damage >= kStumbleDamage && !casting && fly <= 0) {
        Message reaction;
        reaction.kind = Ai::PlayAni;
        if (body_interruptable(agent) && !interruptable_override(agent) && agent.climb.stage == 0) {
            clear_queue(agent);
            interrupt(agent, false);
            agent.fight_ani = -1;
            agent.body_state = constant("BS_STUMBLE", 21);
            reaction.text = front < 90.0f * kDegrees ? "T_STUMBLEB" : "T_STUMBLE";
        } else {
            reaction.kind = Ai::PlayOverlay;
            reaction.text = "T_GOTHIT";
        }
        reaction.id = ++message_serial_;
        agent.queue.push_front(std::move(reaction));
    }
    if (agent.climb.stage == 0) interrupt(agent, true);
    send_perception(agent, perc_assess_damage_, from, agent.actor);
    others_damage(agent.actor, from);
}

bool NpcSimulation::drop_unconscious(Agent& agent, uint32_t from) {
    if (!agent.self) return false;
    agent.other_instance = from == kNone ? nullptr : instance_of_actor(from);
    agent.unconscious = true;
    agent.fighting = false;
    agent.enemy = kNone;
    agent.move = FightMove::None;
    agent.move_rest = 0;
    agent.attack_animation = -1;
    agent.attack = AttackTiming{};
    agent.queue.clear();
    agent.path.clear();
    agent.body_state = bs_unconscious_;
    agent.casting = false;
    agent.bow_stage = 0;
    vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", 1, AttrHitpoints);
    if (mod_keeps_hand_items(agent.self)) {
        set_fight_mode(agent, WeaponMode::None);
    } else {
        agent_drop_in_hand(agent);
    }
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    stop_overlay(actor, asset);
    bool back = false;
    if (from < scene_.actors.size()) {
        const Vec3& p = actor.transform.position;
        const Vec3& q = scene_.actors[from].transform.position;
        const float azimuth = std::remainder(std::atan2(q.x - p.x, q.z - p.z) - agent.yaw, 2.0f * kPi);
        back = std::fabs(azimuth) < kWoundedBackAngle;
    }
    const int32_t state = script_->index_of("ZS_UNCONSCIOUS");
    if (state >= 0) {
        DaedalusInstance* const other = vm_->global_instance("OTHER");
        DaedalusInstance* const victim = vm_->global_instance("VICTIM");
        vm_->set_global_instance("OTHER", agent.other_instance);
        start_ai_state(agent, state, false, false);
        vm_->set_global_instance("OTHER", other);
        vm_->set_global_instance("VICTIM", victim);
    }
    const int32_t down = asset.ensure_animation(vfs_, back ? "T_STAND_2_WOUNDEDB" : "T_STAND_2_WOUNDED");
    if (down >= 0) play(agent, down);
    passive_perception(perc_assess_defeat_, agent.actor, from, agent.actor);
    send_perception(agent, perc_assess_damage_, from, agent.actor);
    return true;
}

void NpcSimulation::reset_regeneration(DaedalusInstance* npc) {
    if (!npc) return;
    Regeneration& timers = regeneration_[npc];
    timers.hitpoints = float(vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrRegenerateHp)) * 1000.0f;
    timers.mana = float(vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrRegenerateMana)) * 1000.0f;
}

void NpcSimulation::regenerate(DaedalusInstance* npc, float dt) {
    if (!npc) return;
    const int32_t hitpoints = vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrHitpoints);
    if (hitpoints <= 0) return;
    Regeneration& timers = regeneration_[npc];
    timers.hitpoints -= dt * 1000.0f;
    timers.mana -= dt * 1000.0f;
    const int32_t every = vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrRegenerateHp);
    if (every <= 0) return;
    if (timers.hitpoints <= 0 && hitpoints < vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrHitpointsMax)) {
        if ((vm_->get_int(*npc, "C_NPC.FLAGS") & npc_flag_immortal_) == 0) {
            vm_->set_int(*npc, "C_NPC.ATTRIBUTE", hitpoints + 1, AttrHitpoints);
        }
        timers.hitpoints = float(every) * 1000.0f;
    }
    const int32_t mana = vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrMana);
    if (timers.mana <= 0 && mana < vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrManaMax)) {
        vm_->set_int(*npc, "C_NPC.ATTRIBUTE", mana + 1, AttrMana);
        timers.mana = float(vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrRegenerateMana)) * 1000.0f;
    }
}

void NpcSimulation::regeneration_step(float dt) {
    for (Agent& agent : agents_) {
        if (agent.dead || agent.controlled) continue;
        regenerate(agent.self, dt);
    }
    if (hero_ && !hero_->status().dead && !transform_.active) {
        regenerate(hero_instance(), dt);
        if (DaedalusInstance* hero = hero_instance()) {
            hero_fighter_.attribute[AttrHitpoints] = vm_->get_int(*hero, "C_NPC.ATTRIBUTE", AttrHitpoints);
        }
    }
}

void NpcSimulation::item_effects_step() {
    if (!item_actions_) return;
    for (Npc& npc : population_.npcs) {
        if (npc.inventory.effects_pending()) item_actions_->sync_effects(npc.script_instance, npc.inventory);
    }
    disguise_step();
}

void NpcSimulation::disguise_step() {
    if (population_.hero >= population_.npcs.size()) return;
    const uint32_t events = population_.npcs[population_.hero].inventory.disguise_events();
    if (events == hero_disguises_) return;
    hero_disguises_ = events;
    if (hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size()) return;
    const uint32_t hero = uint32_t(hero_actor_);
    passive_perception(constant("PERC_ASSESSFAKEGUILD", 21), hero, hero, kNone);
}

DaedalusInstance* NpcSimulation::hero_instance() const {
    return population_.hero < population_.npcs.size() ? population_.npcs[population_.hero].script_instance : nullptr;
}

void NpcSimulation::set_visual_fx(VisualFxSystem* fx) {
    fx_ = fx;
    if (!fx_) return;
    fx_->set_gothic1(gothic1_);
    VisualFxHost& host = fx_->host();
    host.player = [this]() { return hero_actor_ == kNoHero ? -1 : int32_t(hero_actor_); };
    host.target_type_valid = [this](int32_t actor, int32_t types) {
        return actor >= 0 && spell_target_type(uint32_t(actor), types);
    };
    host.actor_condition_valid = [this](int32_t actor) { return actor >= 0 && condition_valid(uint32_t(actor)); };
    host.can_npc_collide_with_spell = [this](int32_t self, int32_t other, int32_t spell_type) {
        const int32_t function = script_->index_of("C_CANNPCCOLLIDEWITHSPELL");
        DaedalusInstance* npc = self >= 0 ? instance_of_actor(uint32_t(self)) : nullptr;
        if (function < 0 || !npc) return int32_t(kCollDoEverything);
        DaedalusInstance* caster = other >= 0 ? instance_of_actor(uint32_t(other)) : nullptr;
        DaedalusInstance* const saved_self = vm_->global_instance("SELF");
        DaedalusInstance* const saved_other = vm_->global_instance("OTHER");
        const int32_t result = script_call(npc, caster, function, {spell_type});
        vm_->set_global_instance("SELF", saved_self);
        vm_->set_global_instance("OTHER", saved_other);
        return result;
    };
    host.actor_is_npc = [this](int32_t actor) {
        return actor >= 0 && (uint32_t(actor) == hero_actor_ || instance_of_actor(uint32_t(actor)) != nullptr);
    };
    host.actor_is_monster = [this](int32_t actor) {
        const Npc* npc = actor >= 0 ? npc_of_actor(uint32_t(actor)) : nullptr;
        return npc && monster_guild(npc->true_guild);
    };
    host.damage = [this](const VisualFxDamage& damage) {
        if (!damage.send || damage.victim < 0 || size_t(damage.victim) >= scene_.actors.size()) return;
        last_spell_hit_[uint32_t(damage.victim)] = SpellHit{damage.spell_type, damage.spell_cat};
        Attack attack;
        for (size_t i = 0; i < attack.damage.size() && i < damage.per_type.size(); ++i) attack.damage[i] = damage.per_type[i];
        attack.damage_type = damage.damage_type;
        attack.total = damage.total;
        attack.spell = true;
        attack.dont_kill = damage.dont_kill;
        attack.mode = damage.inflictor >= 0 ? actor_weapon(uint32_t(damage.inflictor)) : WeaponMode::None;
        const uint32_t from = damage.inflictor >= 0 ? uint32_t(damage.inflictor) : kNone;
        float yaw = 0;
        if (from < scene_.actors.size()) {
            const Vec3& a = scene_.actors[from].transform.position;
            const Vec3& b = scene_.actors[size_t(damage.victim)].transform.position;
            yaw = std::atan2(b.x - a.x, b.z - a.z);
        }
        apply_hit(from, uint32_t(damage.victim), attack, yaw, false);
    };
    host.assess_magic = [this](int32_t origin, int32_t inflictor, int32_t spell_type, int32_t spell_cat) {
        if (origin < 0) return;
        last_spell_hit_[uint32_t(origin)] = SpellHit{spell_type, spell_cat};
        const int32_t perception = constant("PERC_ASSESSMAGIC", 27);
        for (Agent& agent : agents_) {
            if (agent.actor != uint32_t(origin) || agent.dead) continue;
            send_perception(agent, perception, inflictor >= 0 ? uint32_t(inflictor) : kNone, agent.actor);
        }
    };
    host.assess_stop_magic = [this](int32_t origin, int32_t inflictor, int32_t) {
        if (origin < 0) return;
        const int32_t perception = constant("PERC_ASSESSSTOPMAGIC", 28);
        for (Agent& agent : agents_) {
            if (agent.actor != uint32_t(origin) || agent.dead) continue;
            send_perception(agent, perception, inflictor >= 0 ? uint32_t(inflictor) : kNone, agent.actor);
        }
    };
    host.burn_ticks_per_damage_point = [this]() { return constant("NPC_BURN_TICKS_PER_DAMAGE_POINT", 1000); };
    host.change_hitpoints = [this](int32_t actor, int32_t delta) {
        if (actor < 0 || delta == 0) return;
        DaedalusInstance* npc = instance_of_actor(uint32_t(actor));
        if (!npc) return;
        const bool player = uint32_t(actor) == hero_actor_;
        if (delta < 0 && player && god_mode_) return;
        if ((vm_->get_int(*npc, "C_NPC.FLAGS") & npc_flag_immortal_) != 0 && delta != kChangeForced) return;
        const int32_t most = vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrHitpointsMax);
        const int32_t value =
            std::min(std::max(vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrHitpoints) + mod_hitpoints_change(npc, delta), 0), most);
        vm_->set_int(*npc, "C_NPC.ATTRIBUTE", value, AttrHitpoints);
        if (player) hero_fighter_.attribute[AttrHitpoints] = value;
    };
}

bool NpcSimulation::target_down(uint32_t actor, float& state_time) {
    if (actor == hero_actor_) {
        const int32_t unconscious = script_->index_of("ZS_UNCONSCIOUS");
        if (!hero_ || hero_->status().dead || hero_state_ < 0 || hero_state_ != unconscious) return false;
        state_time = hero_state_time_;
        return true;
    }
    for (const Agent& other : agents_) {
        if (other.actor != actor) continue;
        if (!other.unconscious || other.dead) return false;
        state_time = other.state_time;
        return true;
    }
    return false;
}

void NpcSimulation::reset_down_time(uint32_t actor) {
    if (actor == hero_actor_) {
        hero_state_time_ = 0;
        return;
    }
    for (Agent& other : agents_) {
        if (other.actor == actor) other.state_time = 0;
    }
}

void NpcSimulation::call_trigger_script(const std::string& function, int32_t actor) {
    const int32_t symbol = script_->index_of(to_upper_ascii(function));
    if (symbol < 0) return;
    DaedalusInstance* self = actor >= 0 ? instance_of_actor(uint32_t(actor)) : nullptr;
    const size_t depth = vm_->stack_size();
    vm_->set_global_instance("SELF", self);
    vm_->set_global_instance("OTHER", nullptr);
    vm_->set_global_instance("ITEM", nullptr);
    ++script_calls_;
    vm_->call(uint32_t(symbol));
    vm_->truncate_stack(depth);
    vm_->clear_error();
}

void NpcSimulation::touch_damage(int32_t actor, float damage, uint32_t mask) {
    if (actor < 0 || size_t(actor) >= scene_.actors.size() || damage <= 0) return;
    Attack attack;
    for (size_t i = 0; i < attack.damage.size(); ++i) {
        if (mask & (1u << i)) attack.damage[i] = int32_t(damage);
    }
    attack.damage_type = int32_t(mask);
    apply_hit(kNone, uint32_t(actor), attack, 0, false);
}

bool NpcSimulation::actor_dead(uint32_t actor) const {
    for (const Agent& agent : agents_) {
        if (agent.actor == actor) return agent.dead;
    }
    return actor < scene_.actors.size() && scene_.actors[actor].dead;
}

void NpcSimulation::restore_dead(uint32_t actor) {
    for (Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        agent.dead = true;
        agent.queue.clear();
        agent.path.clear();
        agent.state = -1;
        agent.state_loop = -1;
        agent.state_end = -1;
        Actor& body = scene_.actors[actor];
        body.dead = true;
        ActorAsset& asset = scene_.assets[body.asset];
        int32_t animation = asset.ensure_animation(vfs_, "S_DEADB");
        if (animation < 0) animation = asset.ensure_animation(vfs_, "S_DEAD");
        if (animation >= 0) play(agent, animation);
        return;
    }
}

void NpcSimulation::restore_clock(int day, float minutes) {
    day_ = std::max(day, 0);
    minutes_ = std::clamp(minutes, 0.0f, 24.0f * 60.0f - 0.01f);
}

float NpcSimulation::hero_fight_range() const {
    if (!hero_) return hero_ranges_.base;
    return hero_ranges_.reach(hero_->weapon(), hero_weapon_);
}

bool NpcSimulation::hero_finish(uint32_t victim) {
    if (god_mode_) return false;
    if (!hero_ || hero_actor_ == kNoHero || victim >= scene_.actors.size() || victim == hero_actor_) return false;
    const WeaponMode mode = hero_->weapon();
    if (mode != WeaponMode::Melee1H && mode != WeaponMode::Melee2H) return false;
    if (hero_->busy() || hero_->script_busy() || !hero_queue_.empty()) return false;
    for (const Agent& other : agents_) {
        if (other.actor != victim) continue;
        if (!other.unconscious || other.dead) return false;
        const ActorAsset& asset = scene_.assets[scene_.actors[victim].asset];
        const int32_t current = other.base_loop;
        if (current < 0 || size_t(current) >= asset.animations.size()) return false;
        const std::string& name = asset.animations[size_t(current)].name;
        if (name != "S_WOUNDED" && name != "S_WOUNDEDB") return false;
        Message message;
        message.kind = Ai::FinishingMove;
        message.other = victim;
        hero_queue_.push_back(std::move(message));
        return true;
    }
    return false;
}

bool NpcSimulation::hero_finishing_move(Message& message) {
    if (message.other == kNone || message.other >= scene_.actors.size()) return true;
    Actor& actor = scene_.actors[hero_actor_];
    const Vec3 target = scene_.actors[message.other].transform.position;
    auto stand_point = [&]() {
        const Vec3& p = actor.transform.position;
        Vec3 d{target.x - p.x, target.y - p.y, target.z - p.z};
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const float reach = float(constant("NPC_ATTACK_FINISH_DISTANCE", kFinishDistance));
        if (length > 0.001f) d = Vec3{d.x / length * reach, d.y / length * reach, d.z / length * reach};
        return Vec3{target.x - d.x, target.y - d.y, target.z - d.z};
    };
    if (message.stage == 0) {
        float down_time = 0;
        if (!target_down(message.other, down_time)) return true;
        if (down_time > float(constant("HAI_TIME_UNCONSCIOUS", kUnconsciousTime) - 1)) return true;
        reset_down_time(message.other);
        mod_blocks_finish(message.other);
        message.at = stand_point();
        HeroWalk walk;
        walk.goal = message.at;
        walk.stop_distance = kFinishArrive;
        hero_->walk_to(walk);
        message.stage = 1;
        return false;
    }
    if (message.stage == 1) {
        if (hero_->walking()) return false;
        const Vec3 point = stand_point();
        const float yaw = std::atan2(target.x - point.x, target.z - point.z);
        hero_->teleport(actor, point, yaw);
        const std::string name = std::string("T_") + weapon_mode_prefix(hero_->weapon()) + "SFINISH";
        if (!hero_->script_animation(actor, name)) return true;
        message.b = actor.asset < scene_.assets.size() ? int32_t(scene_.assets[actor.asset].find_animation(name)) : -1;
        for (Agent& other : agents_) {
            if (other.actor != message.other || !other.unconscious) continue;
            if (mod_hitpoints_change(other.self, -kFinishBlow) != -kFinishBlow) continue;
            const int32_t current = other.base_loop;
            const ActorAsset& asset = scene_.assets[scene_.actors[other.actor].asset];
            const bool back = current >= 0 && asset.animations[current].name == "S_WOUNDEDB";
            const int32_t dying = animation(other, back ? "T_WOUNDEDB_2_DEADB" : "T_WOUNDED_2_DEAD");
            if (dying >= 0) play(other, dying);
        }
        message.a = 0;
        message.stage = 2;
    }
    float progress = 1.0f;
    if (message.b >= 0 && actor.animation == uint32_t(message.b)) {
        const Animation& a = scene_.assets[actor.asset].animations[size_t(message.b)];
        progress = a.duration() > 0 ? actor.animation_time / a.duration() : 1.0f;
    }
    if (message.a == 0 && progress >= 0.5f) {
        message.a = 1;
        float down_time = 0;
        if (target_down(message.other, down_time)) {
            for (Agent& other : agents_) {
                if (other.actor != message.other) continue;
                if (mod_hitpoints_change(other.self, -kFinishBlow) != -kFinishBlow) {
                    vm_->set_int(*other.self, "C_NPC.ATTRIBUTE", 1, AttrHitpoints);
                    continue;
                }
                kill_agent(other, uint32_t(hero_actor_), hero_->yaw());
            }
            finish_blood(uint32_t(hero_actor_), message.other);
        }
    }
    return !hero_->script_busy();
}

bool NpcSimulation::run_finishing_move(Agent& agent, Message& message) {
    if (message.other == kNone || message.other >= scene_.actors.size()) return true;
    Actor& actor = scene_.actors[agent.actor];
    const Vec3 target = scene_.actors[message.other].transform.position;
    auto stand_point = [&]() {
        const Vec3& p = actor.transform.position;
        Vec3 d{target.x - p.x, target.y - p.y, target.z - p.z};
        const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        const float reach = float(constant("NPC_ATTACK_FINISH_DISTANCE", kFinishDistance));
        if (length > 0.001f) d = Vec3{d.x / length * reach, d.y / length * reach, d.z / length * reach};
        return Vec3{target.x - d.x, target.y - d.y, target.z - d.z};
    };
    if (message.stage == 0) {
        float down_time = 0;
        if (!target_down(message.other, down_time)) return true;
        if (down_time > float(constant("HAI_TIME_UNCONSCIOUS", kUnconsciousTime) - 1)) return true;
        reset_down_time(message.other);
        message.stage = 1;
        message.at = stand_point();
        Message go;
        go.kind = Ai::GotoItem;
        go.at = message.at;
        agent.queue.push_front(std::move(go));
        return false;
    }
    if (message.stage == 1) {
        actor.transform.position = stand_point();
        message.stage = 2;
        message.b = animation(agent, std::string("T_") + weapon_mode_prefix(agent.weapon) + "SFINISH");
        if (message.b >= 0) play(agent, message.b);
        if (message.other == hero_actor_) {
            if (hero_) hero_->finished(scene_.actors[message.other]);
        } else {
            for (Agent& other : agents_) {
                if (other.actor != message.other || !other.unconscious) continue;
                if (mod_hitpoints_change(other.self, -kFinishBlow) != -kFinishBlow) continue;
                const int32_t current = other.base_loop;
                const ActorAsset& asset = scene_.assets[scene_.actors[other.actor].asset];
                const bool back = current >= 0 && asset.animations[current].name == "S_WOUNDEDB";
                const int32_t dying = animation(other, back ? "T_WOUNDEDB_2_DEADB" : "T_WOUNDED_2_DEAD");
                if (dying >= 0) play(other, dying);
            }
        }
        message.a = 0;
    }
    const Vec3& p = actor.transform.position;
    if (distance_xz(p, target) > 1.0f) {
        agent.yaw = std::atan2(target.x - p.x, target.z - p.z);
        actor.transform.rotation = {std::cos(agent.yaw), 0, std::sin(agent.yaw), 0, 1, 0, -std::sin(agent.yaw), 0, std::cos(agent.yaw)};
    }
    float progress = 1.0f;
    if (message.b >= 0 && playing(agent, message.b)) {
        const Animation& a = scene_.assets[actor.asset].animations[size_t(message.b)];
        progress = a.duration() > 0 ? actor.animation_time / a.duration() : 1.0f;
    }
    if (message.a == 0 && progress >= 0.5f) {
        float down_time = 0;
        if (target_down(message.other, down_time)) {
            message.a = 1;
            const float yaw = agent.yaw;
            if (message.other == hero_actor_) {
                hero_dies(agent.actor, yaw);
            } else {
                for (Agent& other : agents_) {
                    if (other.actor != message.other) continue;
                    if (mod_hitpoints_change(other.self, -kFinishBlow) != -kFinishBlow) {
                        vm_->set_int(*other.self, "C_NPC.ATTRIBUTE", 1, AttrHitpoints);
                        continue;
                    }
                    kill_agent(other, agent.actor, yaw);
                }
            }
            finish_blood(agent.actor, message.other);
        }
    }
    return message.b < 0 || !playing(agent, message.b);
}

void NpcSimulation::think_flee(Agent& agent) {
    if (agent.enemy == kNone || agent.enemy >= scene_.actors.size()) return;
    if (!can_see(agent.actor, agent.enemy, true)) return;
    const Vec3 p = vob_position(agent.actor);
    if (agent.flee_direct) {
        if (agent.flee_stuck) {
            agent.flee_direct = false;
            agent.flee_stuck = false;
            return;
        }
        if (p.x == agent.flee_goal.x && p.y == agent.flee_goal.y && p.z == agent.flee_goal.z) {
            agent.flee_stuck = true;
            return;
        }
        agent.rbt.stand = false;
        agent.rbt.stand_at = true;
        agent.rbt.reached = agent.flee_stuck;
        agent.rbt.reach2 = kFleeReach2;
        robust_trace(agent, frame_dt_);
        return;
    }
    const Vec3 e = vob_position(agent.enemy);
    const Vec3 away{(p.x - e.x) * 2.0f, (p.y - e.y) * 2.0f, (p.z - e.z) * 2.0f};
    Vec3 direction = away;
    auto go = [&](int32_t waypoint) {
        agent.flee_waypoint = waypoint;
        Message message;
        message.kind = Ai::GotoWp;
        message.text = navigator_.name(waypoint);
        agent.queue.push_back(std::move(message));
    };
    for (int attempt = 1; attempt <= kFleeAttempts; ++attempt) {
        const Vec3 point{p.x + direction.x, p.y + direction.y, p.z + direction.z};
        const int32_t nearest = navigator_.nearest_waynet(point);
        if (nearest >= 0 && nearest != agent.flee_waypoint) {
            go(nearest);
            return;
        }
        const int32_t second = navigator_.second_nearest_waynet(point);
        if (second == agent.flee_waypoint) {
            if (second >= 0) return;
            continue;
        }
        if (second >= 0) {
            go(second);
            return;
        }
        const float shrink = 1.0f / float(attempt + 1);
        direction = Vec3{-direction.x * shrink, -direction.y * shrink, -direction.z * shrink};
    }
    agent.flee_waypoint = -1;
    agent.flee_stuck = false;
    agent.flee_direct = true;
    agent.flee_goal = Vec3{p.x + away.x, p.y + away.y, p.z + away.z};
    rbt_update(agent, agent.flee_goal, kNone);
    Message message;
    message.kind = Ai::GotoItem;
    message.at = agent.flee_goal;
    agent.queue.push_back(std::move(message));
}

DaedalusInstance* NpcSimulation::item_instance(int32_t item) {
    if (item < 0) return nullptr;
    DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(item));
    return instance ? instance : vm_->init_instance(static_cast<uint32_t>(item));
}

bool NpcSimulation::npc_can_use(DaedalusInstance* npc, const ItemDef& def) const {
    if (!npc) return false;
    for (size_t i = 0; i < kItemConditions; ++i) {
        const int32_t index = def.condition_attribute[i];
        if (index <= 0) continue;
        if (vm_->get_int(*npc, "C_NPC.ATTRIBUTE", uint32_t(index)) < def.condition_value[i]) return false;
    }
    return true;
}

void NpcSimulation::equip_best(DaedalusInstance* instance, int32_t flag) {
    Npc* npc = npc_of_instance(instance);
    if (!npc || !catalog_ || flag == 0) return;
    const ItemConstants& constants = catalog_->constants();
    const bool armor = flag == constants.kat_armor;
    const bool ranged = flag == constants.kat_ranged;
    const ItemDef* best = nullptr;
    int32_t best_score = 0;
    for (const InventoryStack& stack : npc->inventory.stacks()) {
        const ItemDef* def = catalog_->def(stack.item);
        if (!def || ((def->flags | def->main_flag) & flag) == 0 || !npc_can_use(instance, *def)) continue;
        if (ranged && (def->flags & constants.create_ammo) == 0 &&
            (def->munition < 0 || npc->inventory.count(def->munition) <= 0)) {
            continue;
        }
        int32_t score = 0;
        for (size_t i = 0; i < kDamageTypes; ++i) score += armor ? def->protection[i] : def->damage[i];
        if (best && score <= best_score) continue;
        best = def;
        best_score = score;
    }
    if (!best) return;
    if (!npc->inventory.is_equipped(best->symbol)) npc->inventory.equip(*catalog_, best->symbol);
    if (flag != constants.kat_melee) return;
    if (Agent* agent = agent_of(instance); agent && best->weapon()) {
        agent->weapon_item = best;
        agent->melee = weapon_mode_of_item(*best);
        agent->belt_emptied = -1;
        hand_weapon(*agent);
    }
}

void NpcSimulation::agent_drop_in_hand(Agent& agent) {
    const bool melee = agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H;
    const bool ranged = agent.weapon == WeaponMode::Bow || agent.weapon == WeaponMode::Crossbow;
    if ((melee || ranged) && agent.npc < population_.npcs.size()) {
        Inventory& bag = population_.npcs[agent.npc].inventory;
        const int32_t item = bag.equipped(melee ? EquipSlot::Melee : EquipSlot::Ranged);
        const char* hand = agent.weapon == WeaponMode::Bow ? "ZS_LEFTHAND" : "ZS_RIGHTHAND";
        if (item >= 0 && interaction_ && interaction_->drop_from(item, 1, agent.actor, hand)) {
            bag.unequip_item(item);
            bag.remove(item, 1);
            equipment_rest_ = 0;
            const ActorAsset& asset = scene_.assets[scene_.actors[agent.actor].asset];
            agent.belt_emptied = asset.hierarchy.find(melee ? (agent.weapon == WeaponMode::Melee2H ? "ZS_LONGSWORD" : "ZS_SWORD")
                                                            : agent.weapon == WeaponMode::Bow ? "ZS_BOW" : "ZS_CROSSBOW");
            if (melee) {
                agent.weapon_item = nullptr;
                agent.melee = WeaponMode::Fist;
            }
        }
    }
    set_fight_mode(agent, WeaponMode::None);
}

void NpcSimulation::hero_drop_in_hand(Actor& actor) {
    if (!hero_ || population_.hero >= population_.npcs.size()) return;
    const WeaponMode mode = hero_->weapon();
    const bool melee = mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H;
    const bool ranged = mode == WeaponMode::Bow || mode == WeaponMode::Crossbow;
    if (melee || ranged) {
        Inventory& bag = population_.npcs[population_.hero].inventory;
        const int32_t item = bag.equipped(melee ? EquipSlot::Melee : EquipSlot::Ranged);
        const char* hand = mode == WeaponMode::Bow ? "ZS_LEFTHAND" : "ZS_RIGHTHAND";
        if (item >= 0 && interaction_ && interaction_->drop_from(item, 1, static_cast<uint32_t>(hero_actor_), hand)) {
            bag.unequip_item(item);
            bag.remove(item, 1);
            equipment_rest_ = 0;
        }
    }
    hero_->set_weapon(actor, WeaponMode::None);
}

void NpcSimulation::kill_agent(Agent& agent, uint32_t from, float from_yaw) {
    const bool dying = !agent.dead;
    agent.dead = true;
    if (agent.actor < scene_.actors.size()) scene_.actors[agent.actor].dead = true;
    agent.fighting = false;
    agent.enemy = kNone;
    agent.queue.clear();
    agent.path.clear();
    agent.state = -1;
    agent.state_loop = -1;
    agent.state_end = -1;
    agent.attack_animation = -1;
    agent.attack = AttackTiming{};
    agent.casting = false;
    agent.bow_stage = 0;
    if (dying && !agent.unconscious && agent.weapon != WeaponMode::None) agent_drop_in_hand(agent);
    agent.body_state = constant("BS_DEAD", 23);
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    if (!agent.unconscious) {
        stop_overlay(actor, asset);
        const float front = std::fabs(wrap_angle(from_yaw + kPi - agent.yaw));
        int32_t animation = asset.ensure_animation(vfs_, front < 90.0f * kDegrees ? "T_DEADB" : "T_DEAD");
        if (animation < 0) animation = asset.ensure_animation(vfs_, "T_DEAD");
        if (animation >= 0) play(agent, animation);
    }
    if (agent.self) vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", 0, AttrHitpoints);
    for (Agent& other : agents_) {
        if (other.actor == agent.actor || other.dead) continue;
        if (other.enemy == agent.actor) {
            other.enemy = kNone;
            other.fighting = false;
            other.move = FightMove::None;
        }
    }
    drop_items(agent, "");
    if (!dying) return;
    release_slot(agent);
    dead_state(agent, from);
    if (from != kNone) passive_perception(perc_assess_murder_, agent.actor, from, agent.actor);
    respawn_npc(agent);
}

void NpcSimulation::close_player_screens() {
    if (mob_scene_ && hero_actor_ != kNoHero) mob_scene_->close_container(uint32_t(hero_actor_));
    hero_inventory_open_ = false;
    if (close_screens_) close_screens_();
}

void NpcSimulation::dead_state(Agent& agent, uint32_t killer) {
    const int32_t function = script_->index_of("ZS_DEAD");
    if (function < 0 || !agent.self) return;
    agent.queue.clear();
    agent.other_instance = killer == kNone ? nullptr : instance_of_actor(killer);
    agent.victim_instance = agent.self;
    agent.last_state = agent.left_state;
    agent.state = function;
    agent.left_state = function;
    agent.next_state = -1;
    agent.state_routine = false;
    agent.state_loop = script_->index_of("ZS_DEAD_LOOP");
    agent.state_end = script_->index_of("ZS_DEAD_END");
    agent.state_started = true;
    agent.state_time = 0;
    DaedalusInstance* const saved_other = vm_->global_instance("OTHER");
    const auto run_state = [&](int32_t state) {
        if (state < 0) return;
        const size_t depth = vm_->stack_size();
        vm_->set_global_instance("SELF", agent.self);
        vm_->set_global_instance("OTHER", agent.other_instance);
        vm_->set_global_instance("VICTIM", agent.self);
        ++script_calls_;
        vm_->call(uint32_t(state));
        vm_->truncate_stack(depth);
        vm_->clear_error();
    };
    run_state(function);
    run_state(agent.state_loop);
    vm_->set_global_instance("OTHER", saved_other);
    for (const Message& message : agent.queue) {
        if (message.kind == Ai::DrawWeapon && message.text == "UNEQUIP") unequip_weapons(agent);
    }
    agent.queue.clear();
}

void NpcSimulation::unequip_weapons(Agent& agent) {
    if (agent.npc >= population_.npcs.size()) return;
    Inventory& inventory = population_.npcs[agent.npc].inventory;
    inventory.unequip(EquipSlot::Melee);
    inventory.unequip(EquipSlot::Ranged);
}

float NpcSimulation::w_range(uint32_t actor) const {
    if (actor == hero_actor_) {
        const bool melee = hero_ && (hero_->weapon() == WeaponMode::Melee1H || hero_->weapon() == WeaponMode::Melee2H);
        return hero_ranges_.base + (melee && hero_weapon_ ? float(hero_weapon_->range) : hero_ranges_.fist);
    }
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        const GuildMovement movement = population_.movement_of(population_.npcs[agent.npc]);
        const bool melee = agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H;
        return movement.fight_range_base + (melee && agent.weapon_item ? float(agent.weapon_item->range) : movement.fight_range_fist);
    }
    return hero_ranges_.base + hero_ranges_.fist;
}

float NpcSimulation::g_range(uint32_t actor) const {
    if (gothic1_) {
        float base = hero_ranges_.base;
        for (const Agent& agent : agents_) {
            if (agent.actor == actor) base = population_.movement_of(population_.npcs[agent.npc]).fight_range_base;
        }
        return base + (w_range(actor) - base) * kGothic1RangeG;
    }
    float away = hero_ranges_.away;
    for (const Agent& agent : agents_) {
        if (agent.actor == actor) away = population_.movement_of(population_.npcs[agent.npc]).fight_range_away;
    }
    return w_range(actor) + away;
}

float NpcSimulation::surface_distance(uint32_t from, uint32_t to) const {
    const float d = distance_xz(scene_.actors[from].transform.position, scene_.actors[to].transform.position);
    float radius = hero_ && to == hero_actor_ ? hero_->radius() : 0.0f;
    for (const Agent& agent : agents_) {
        if (agent.actor == to) radius = agent.radius;
    }
    return std::max(0.0f, d - radius);
}

bool NpcSimulation::fight_focus(uint32_t actor, uint32_t target) const {
    const Vec3& p = scene_.actors[actor].transform.position;
    const Vec3& q = scene_.actors[target].transform.position;
    const float d = distance_xz(p, q);
    if (d >= kFightFocusRange) return false;
    const float azimuth = std::remainder(std::atan2(q.x - p.x, q.z - p.z) - yaw_of(scene_.actors[actor].transform), 2.0f * kPi);
    const float elevation = std::atan2(q.y - p.y, std::max(d, 1.0f));
    return std::fabs(azimuth) < kFightFocusAzimuth && std::fabs(elevation) < kFightFocusElevation;
}

bool NpcSimulation::same_height(uint32_t actor, uint32_t target) const {
    return std::fabs(scene_.actors[actor].transform.position.y - scene_.actors[target].transform.position.y) <= kHitHeight;
}

bool NpcSimulation::enemy_prehit(const Agent& agent, bool& storm) const {
    storm = false;
    const uint32_t enemy = agent.enemy;
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const Vec3& q = scene_.actors[enemy].transform.position;
    const float azimuth = std::remainder(std::atan2(q.x - p.x, q.z - p.z) - yaw_of(scene_.actors[agent.actor].transform), 2.0f * kPi);
    const float elevation = std::atan2(q.y - p.y, std::max(distance_xz(p, q), 1.0f));
    if (std::fabs(azimuth) >= kFaceAzimuth || std::fabs(elevation) >= kFightFocusElevation) return false;
    if (surface_distance(enemy, agent.actor) > w_range(enemy) || !same_height(enemy, agent.actor) ||
        !fight_focus(enemy, agent.actor)) {
        return false;
    }
    for (const Agent& other : agents_) {
        if (other.actor != enemy || other.attack_animation < 0) continue;
        if (other.run_attack && fight_walking(other)) {
            storm = true;
            return true;
        }
        if (!other.attack.valid()) return false;
        const AttackSwing& swing = other.attack.swings.front();
        const float prehit = swing.window_end > swing.window_begin ? swing.window_begin : swing.hit;
        return other.attack_time < prehit;
    }
    if (enemy == hero_actor_ && hero_) {
        const HeroStatus& status = hero_->status();
        return status.state == HeroState::Attack && status.attack_swing < 0;
    }
    return false;
}

bool NpcSimulation::fight_strafing(const Agent& agent) const {
    const Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    if (actor.animation >= asset.animations.size()) return false;
    const std::string& name = asset.animations[actor.animation].name;
    return name.find("RUNSTRAFE") != std::string::npos;
}

FightSituation NpcSimulation::situation_of(Agent& agent) const {
    const uint32_t enemy = agent.enemy;
    const bool focus = fight_focus(agent.actor, enemy);
    if (agent.weapon == WeaponMode::Bow || agent.weapon == WeaponMode::Crossbow || (gothic1_ && agent.weapon == WeaponMode::Magic)) {
        return focus ? FightSituation::RangedFocusFar : FightSituation::RangedNoFocusFar;
    }
    if (agent.weapon == WeaponMode::Magic) return focus ? FightSituation::MagicFocus : FightSituation::MagicNoFocus;
    bool storm = false;
    if (enemy_prehit(agent, storm)) return storm ? FightSituation::EnemyStormPrehit : FightSituation::EnemyPrehit;
    const float distance = surface_distance(agent.actor, enemy);
    const bool combo = agent.attack_animation >= 0 && agent.attack.in_window(agent.attack_time);
    const bool running = fight_walking(agent);
    const bool strafing = fight_strafing(agent);
    if (distance <= w_range(agent.actor) && same_height(agent.actor, enemy)) {
        if (focus && combo) return FightSituation::MeleeCombo;
        if (focus && running) return FightSituation::MeleeRunTo;
        if (focus && strafing) return FightSituation::MeleeStrafe;
        return focus ? FightSituation::MeleeFocus : FightSituation::MeleeNoFocus;
    }
    if (distance < g_range(agent.actor)) {
        if (focus && combo) return FightSituation::AwayCombo;
        if (focus && running) return FightSituation::AwayRunTo;
        if (focus && strafing) return FightSituation::AwayStrafe;
        return focus ? FightSituation::AwayFocus : FightSituation::AwayNoFocus;
    }
    if (distance < kFightFocusRange) return focus ? FightSituation::FarFocus : FightSituation::AwayNoFocus;
    return FightSituation::Count;
}

bool NpcSimulation::start_swing(Agent& agent, int kind, bool cut) {
    agent.attack_cut = cut;
    agent.level_armed = true;
    if (kind == 0) {
        if (!start_attack(agent)) return false;
        agent.attack_end = agent.attack.swings.front().hit_end;
        return true;
    }
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
    const char* suffix = kind == 1 ? "ATTACKL" : kind == 2 ? "ATTACKR" : "ATTACKMOVE";
    const int32_t animation = asset.ensure_animation(vfs_, "T_" + prefix + suffix);
    if (animation < 0) {
        if (kind == 3 || !start_attack(agent)) return false;
        agent.attack_end = agent.attack.swings.front().hit_end;
        return true;
    }
    agent.attack = attack_timing(asset, animation);
    if (agent.attack.sets_multiplier) agent.damage_multiplier = agent.attack.multiplier;
    agent.attack_animation = animation;
    agent.attack_time = 0;
    agent.attack_swing = -1;
    agent.attack_end = agent.attack.valid() ? agent.attack.swings.front().hit_end : asset.animations[animation].duration();
    agent.run_attack = kind == 3;
    play(agent, animation);
    return true;
}

char NpcSimulation::parade_direction(uint32_t self, uint32_t enemy) const {
    if (self >= scene_.actors.size() || enemy >= scene_.actors.size()) return 'O';
    const Vec3& p = scene_.actors[self].transform.position;
    const Vec3& q = scene_.actors[enemy].transform.position;
    const float dx = p.x - q.x;
    const float dy = p.y - q.y;
    const float dz = p.z - q.z;
    if (dx * dx + dy * dy + dz * dz >= kParadeSight * kParadeSight) return 'O';
    if (std::hypot(dx, dz) > reach_of(enemy)) return 'O';
    float azimuth = 0;
    float elevation = 0;
    angles_to(enemy, self, azimuth, elevation);
    if (std::abs(int(azimuth)) >= kParadeAzimuth || std::abs(int(elevation)) >= kParadeElevation) return 'O';
    if (enemy == hero_actor_) return hero_ ? hero_->hit_direction() : 'O';
    for (const Agent& other : agents_) {
        if (other.actor != enemy) continue;
        if (other.attack_animation < 0 || other.attack.directions.empty()) return 'O';
        const int swing = std::max(0, other.attack.swing_at(other.attack_time));
        return size_t(swing) < other.attack.directions.size() ? other.attack.directions[size_t(swing)] : 'O';
    }
    return 'O';
}

void NpcSimulation::start_fight_move(Agent& agent, FightMove move) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
    const bool running_before = fight_walking(agent);
    agent.move = move;
    agent.move_rest = 0;
    if (move != FightMove::Run) agent.body_state = bs_stand_;
    switch (move) {
        case FightMove::Attack:
        case FightMove::SideAttack:
        case FightMove::FrontAttack:
        case FightMove::TripleAttack:
        case FightMove::WhirlAttack:
        case FightMove::MasterAttack: {
            const bool left = random01() < 0.5f;
            agent.combo.clear();
            switch (move) {
                case FightMove::Attack: agent.combo = {int8_t(left ? 1 : 0)}; break;
                case FightMove::SideAttack: agent.combo = {1, 2}; break;
                case FightMove::FrontAttack: agent.combo = left ? std::vector<int8_t>{1, 0} : std::vector<int8_t>{0, 2}; break;
                case FightMove::TripleAttack: agent.combo = left ? std::vector<int8_t>{1, 2, 0} : std::vector<int8_t>{0, 2, 1}; break;
                case FightMove::WhirlAttack: agent.combo = {1, 2, 1, 2}; break;
                default: agent.combo = {1, 2, 0}; break;
            }
            if (move == FightMove::Attack && running_before) agent.combo = {3};
            agent.body_state = constant("BS_HIT", 18);
            agent.run_attack = false;
            const int kind = agent.combo.front();
            agent.combo.erase(agent.combo.begin());
            if (!start_swing(agent, kind, !agent.combo.empty() && move != FightMove::SideAttack)) agent.combo.clear();
            break;
        }
        case FightMove::Parade: {
            agent.parry_jump = false;
            int32_t parade = -1;
            if (gothic1_) {
                parade = asset.ensure_animation(vfs_, "T_" + prefix + "PARADE_" + parade_direction(agent.actor, agent.enemy));
            } else {
                const int variant = std::min(int(random01() * float(kParadeAnimations)), kParadeAnimations - 1) + 1;
                if (variant > 1) parade = asset.ensure_animation(vfs_, "T_" + prefix + "PARADE_0_A" + std::to_string(variant));
                if (parade < 0) parade = asset.ensure_animation(vfs_, "T_" + prefix + "PARADE_0");
            }
            if (parade >= 0) {
                agent.body_state = constant("BS_PARADE", 19);
                play(agent, parade);
                agent.move_rest = asset.animations[parade].duration();
                agent.parry_rest = agent.move_rest;
            }
            break;
        }
        case FightMove::Run:
            agent.move_rest = kWaitShort;
            break;
        default:
            break;
    }
}

void NpcSimulation::apply_fight_motion(Agent& agent, float dt, bool loops) {
    Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    if (actor.animation >= asset.animations.size() || dt <= 0) return;
    const Animation& animation = asset.animations[actor.animation];
    const bool run_attack = agent.run_attack && static_cast<int32_t>(actor.animation) == agent.run;
    if (animation.next == animation.name && !run_attack && !loops) return;
    const Vec3 local = root_travel(animation, std::max(0.0f, actor.animation_time - dt), actor.animation_time);
    const auto& r = actor.transform.rotation;
    const Vec3 v{local.x * actor.scale.x, 0, local.z * actor.scale.z};
    body_move(agent, Vec3{r[0] * v.x + r[2] * v.z, 0, r[6] * v.x + r[8] * v.z}, dt, true);
}

bool NpcSimulation::run_move(Agent& agent, float dt) {
    if (agent.enemy == kNone || agent.enemy >= scene_.actors.size()) return true;
    Actor& actor = scene_.actors[agent.actor];
    const Vec3& target = scene_.actors[agent.enemy].transform.position;
    const float yaw = std::atan2(target.x - actor.transform.position.x, target.z - actor.transform.position.z);
    agent.move_rest -= dt;
    switch (agent.move) {
        case FightMove::Run:
            if (agent.run < 0) return turn_to(agent, yaw, dt) || agent.move_rest <= 0;
            return goto_fight_position(agent, agent.enemy, reach_of(agent.actor), false, dt) || agent.move_rest <= 0;
        case FightMove::Turn:
            return turn_to(agent, yaw, dt);
        case FightMove::Attack:
        case FightMove::FrontAttack:
        case FightMove::SideAttack:
        case FightMove::TripleAttack:
        case FightMove::WhirlAttack:
        case FightMove::MasterAttack:
            apply_fight_motion(agent, dt);
            if (agent.attack_animation >= 0) return false;
            agent.run_attack = false;
            if (agent.combo.empty()) return true;
            {
                const int kind = agent.combo.front();
                agent.combo.erase(agent.combo.begin());
                if (!start_swing(agent, kind, !agent.combo.empty())) agent.combo.clear();
            }
            return agent.attack_animation < 0;
        case FightMove::Parade:
            return agent.move_rest <= 0;
        default:
            break;
    }
    return true;
}

bool NpcSimulation::fight_walking(const Agent& agent) const {
    const int32_t current = static_cast<int32_t>(scene_.actors[agent.actor].animation);
    if (current < 0) return false;
    return current == agent.run || current == agent.walk || current == agent.run_gait.start.animation ||
           current == agent.walk_gait.start.animation;
}

bool NpcSimulation::fight_chasm(const Agent& agent, const Vec3& at) const {
    const Actor& actor = scene_.actors[agent.actor];
    const Vec3& p = actor.transform.position;
    const GuildMovement& movement = population_.movement_of(population_.npcs[agent.npc]);
    const float limit = movement.fall_down_height + kFightChasmProbe;
    float ground = 0;
    uint32_t color = 0;
    Vec3 normal{0, 1, 0};
    if (!light_->floor(Vec3{at.x, p.y + kRbtStepUp, at.z}, kRbtStepUp + limit, ground, color, nullptr, &normal)) return true;
    const float slope = std::acos(std::clamp(normal.y, -1.0f, 1.0f));
    const float slide = (movement.slide_angle > 0 ? movement.slide_angle : kSlideAngleDefault) * kDegrees;
    if (slope < kPi && slope > slide) return true;
    return p.y - ground > kFightChasmDrop;
}

bool NpcSimulation::fight_space(const Agent& agent, float yaw, float length) const {
    const Actor& actor = scene_.actors[agent.actor];
    const Aabb& box = scene_.assets[actor.asset].hierarchy.bbox;
    const float root = box.max.y > box.min.y ? (box.min.y + box.max.y) * 0.5f * actor.scale.y : 90.0f;
    const Vec3& p = actor.transform.position;
    const Vec3 from{p.x, p.y + root, p.z};
    const Vec3 to{p.x + std::sin(yaw) * length, p.y + root, p.z + std::cos(yaw) * length};
    if (light_->segment_hits(from, to) || (collision_ && collision_->segment_hits(from, to))) return false;
    return !fight_chasm(agent, to);
}

float NpcSimulation::fight_ani_length(const Agent& agent, int32_t animation) const {
    const ActorAsset& asset = scene_.assets[scene_.actors[agent.actor].asset];
    if (animation < 0 || size_t(animation) >= asset.animations.size()) return kFightMoveLength;
    const Animation& a = asset.animations[size_t(animation)];
    const Vec3 travel = root_travel(a, 0.0f, a.duration());
    return std::sqrt(travel.x * travel.x + travel.y * travel.y + travel.z * travel.z) + kFightMoveMargin;
}

bool NpcSimulation::npc_between(const Agent& agent, uint32_t target) const {
    const Vec3 p = actor_center(agent.actor);
    const Vec3 q = actor_center(target);
    const float dx = q.x - p.x;
    const float dy = q.y - p.y;
    const float dz = q.z - p.z;
    const float length2 = dx * dx + dz * dz;
    if (length2 < 1.0f) return false;
    auto extents = [this](uint32_t actor, float& half_height) {
        const Actor& a = scene_.actors[actor];
        const Aabb& box = scene_.assets[a.asset].hierarchy.bbox;
        if (box.max.y <= box.min.y) {
            half_height = kRbtDefaultHeight * 0.5f;
            return kRbtDefaultHeight * 0.25f;
        }
        const float x = (box.max.x - box.min.x) * a.scale.x;
        const float y = (box.max.y - box.min.y) * a.scale.y;
        const float z = (box.max.z - box.min.z) * a.scale.z;
        half_height = y * 0.5f;
        return std::min({x, y, z}) * 0.5f;
    };
    float best = 1.0f;
    uint32_t hit = kNone;
    auto consider = [&](uint32_t actor, float radius) {
        if (actor == agent.actor || actor == target || actor >= scene_.actors.size()) return;
        const Vec3 c = actor_center(actor);
        const float t = ((c.x - p.x) * dx + (c.z - p.z) * dz) / length2;
        if (t <= 0.0f || t >= best) return;
        const float ex = p.x + dx * t - c.x;
        const float ez = p.z + dz * t - c.z;
        if (ex * ex + ez * ez > radius * radius) return;
        float half = 0;
        extents(actor, half);
        if (std::fabs(p.y + dy * t - c.y) > half) return;
        best = t;
        hit = actor;
    };
    for (const Agent& other : agents_) {
        if (other.removed || other.dead) continue;
        consider(other.actor, other.radius);
    }
    if (hero_ && hero_actor_ != kNoHero && !hero_->status().dead) consider(uint32_t(hero_actor_), hero_->radius());
    if (hit == kNone) return false;
    const Vec3 c = actor_center(hit);
    if (light_->segment_hits(p, c)) return false;
    float half = 0;
    const float mine = extents(agent.actor, half);
    const float theirs = extents(hit, half);
    float d[3] = {std::fabs(c.x - p.x), std::fabs(c.y - p.y), std::fabs(c.z - p.z)};
    std::sort(d, d + 3);
    const float approx = (d[2] - d[2] * 0.0625f) + (d[0] + d[1]) * 0.25f + (d[0] + d[1]) * 0.125f;
    return approx <= mine + theirs;
}

void NpcSimulation::fight_stand(Agent& agent) {
    stop_turn(agent);
    agent.body_state = bs_stand_;
    if (fight_walking(agent)) {
        stop_walking(agent);
        return;
    }
    const Actor& actor = scene_.actors[agent.actor];
    const int32_t stand = agent.walk_mode == 0 ? agent.stand_run : agent.stand_walk;
    if (agent.water_level == 0 && stand >= 0 && static_cast<int32_t>(actor.animation) != stand) play_stand(agent);
}

void NpcSimulation::fight_backward(Agent& agent, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    ActorAsset& asset = scene_.assets[actor.asset];
    const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
    const int32_t loop = asset.ensure_animation(vfs_, "S_" + prefix + "RUNBL");
    const int32_t start = asset.ensure_animation(vfs_, "T_" + prefix + "RUN_2_" + prefix + "RUNBL");
    const int32_t jump = asset.ensure_animation(vfs_, "T_" + prefix + "JUMPB");
    const int32_t current = static_cast<int32_t>(actor.animation);
    const int32_t stand = agent.walk_mode == 0 ? agent.stand_run : agent.stand_walk;
    const bool moving = current >= 0 && (current == loop || current == start || current == jump);
    if (!moving) {
        if (current != stand && !fight_walking(agent)) return;
        if (loop < 0) {
            if (jump >= 0) play(agent, jump);
        } else {
            play(agent, start >= 0 ? start : loop);
        }
        agent.body_state = agent.walk_mode == 0 ? bs_run_ : bs_walk_;
    }
    apply_fight_motion(agent, dt, true);
}

void NpcSimulation::check_running_fight_anis(Agent& agent, float dt) {
    if (agent.fight_ani < 0) return;
    Actor& actor = scene_.actors[agent.actor];
    const ActorAsset& asset = scene_.assets[actor.asset];
    const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
    const bool strafe = agent.fight_ani == asset.find_animation("T_" + prefix + "RUNSTRAFEL") ||
                        agent.fight_ani == asset.find_animation("T_" + prefix + "RUNSTRAFER");
    if (strafe && static_cast<int32_t>(actor.animation) == agent.fight_ani) {
        if (agent.enemy != kNone && agent.enemy < scene_.actors.size()) {
            const Vec3& p = actor.transform.position;
            const Vec3& q = scene_.actors[agent.enemy].transform.position;
            const float difference = wrap_angle(std::atan2(q.x - p.x, q.z - p.z) - agent.yaw);
            agent.yaw = wrap_angle(agent.yaw + std::clamp(difference, -agent.turn_speed * dt, agent.turn_speed * dt));
            actor.transform.rotation = {std::cos(agent.yaw), 0, std::sin(agent.yaw), 0, 1, 0, -std::sin(agent.yaw), 0, std::cos(agent.yaw)};
        }
        const Animation& strafe_ani = asset.animations[size_t(agent.fight_ani)];
        const float duration = strafe_ani.duration();
        const bool loop = strafe_ani.next == strafe_ani.name;
        const float time = loop && duration > 0 ? std::fmod(actor.animation_time, duration) : actor.animation_time;
        const float progress = duration > 0 ? time / duration : 1.0f;
        if (agent.fight_ani_time <= progress) {
            agent.fight_ani_time = progress;
        } else {
            play_stand(agent);
        }
    }
    if (!playing(agent, agent.fight_ani)) {
        agent.fight_ani = -1;
        return;
    }
    apply_fight_motion(agent, dt, true);
}

FightMove NpcSimulation::next_fight_action(Agent& agent) {
    const uint32_t enemy = agent.enemy;
    if (!can_see(agent.actor, enemy, true)) {
        return !gothic1_ && agent.fight_tactic == kTacticTurnWithoutSight ? FightMove::Turn : FightMove::Run;
    }
    const bool ranged = agent.weapon == WeaponMode::Bow || agent.weapon == WeaponMode::Crossbow;
    const bool magic = agent.weapon == WeaponMode::Magic;
    if (ranged || magic) {
        if (!gothic1_ && agent.last_action == FightMove::WaitExt && agent.wait_timer > 0) return FightMove::WaitExt;
        const bool focus = fight_focus(agent.actor, enemy);
        FightSituation situation = focus ? FightSituation::RangedFocusFar : FightSituation::RangedNoFocusFar;
        if (magic && !gothic1_) situation = focus ? FightSituation::MagicFocus : FightSituation::MagicNoFocus;
        return fight_.pick(agent.fight_tactic, situation, random_);
    }
    const float distance = surface_distance(agent.actor, enemy);
    const bool w = distance <= w_range(agent.actor) && same_height(agent.actor, enemy);
    const bool g = distance < g_range(agent.actor);
    const bool near = distance < kFightFocusRange;
    const bool focus = fight_focus(agent.actor, enemy);
    if (g && !w && npc_between(agent, enemy)) return FightMove::Strafe;
    bool matched = false;
    FightMove found = kNoFightAction;
    auto take = [&](FightSituation situation) {
        matched = true;
        found = fight_.pick(agent.fight_tactic, situation, random_);
    };
    bool storm = false;
    if (enemy_prehit(agent, storm)) take(storm ? FightSituation::EnemyStormPrehit : FightSituation::EnemyPrehit);
    if (agent.fight_ani >= 0) {
        if (matched) agent.fight_ani = -1;
        return found;
    }
    if (matched) return found;
    if (agent.wait_timer > 0) return FightMove::Wait;
    const bool combo = agent.attack_animation >= 0 && agent.attack.in_window(agent.attack_time);
    const bool walking = fight_walking(agent);
    const bool strafing = fight_strafing(agent);
    if (w && focus && combo) return fight_.pick(agent.fight_tactic, FightSituation::MeleeCombo, random_);
    if (w && focus && walking) return fight_.pick(agent.fight_tactic, FightSituation::MeleeRunTo, random_);
    if (w && focus && strafing) return fight_.pick(agent.fight_tactic, FightSituation::MeleeStrafe, random_);
    if (w && focus) return fight_.pick(agent.fight_tactic, FightSituation::MeleeFocus, random_);
    if (w) return fight_.pick(agent.fight_tactic, FightSituation::MeleeNoFocus, random_);
    if (g && focus && combo) return fight_.pick(agent.fight_tactic, FightSituation::AwayCombo, random_);
    if (g && focus && walking) return fight_.pick(agent.fight_tactic, FightSituation::AwayRunTo, random_);
    if (g && focus && strafing) return fight_.pick(agent.fight_tactic, FightSituation::AwayStrafe, random_);
    if (g && focus) return fight_.pick(agent.fight_tactic, FightSituation::AwayFocus, random_);
    if (g) return fight_.pick(agent.fight_tactic, FightSituation::AwayNoFocus, random_);
    if (near && focus) return fight_.pick(agent.fight_tactic, FightSituation::FarFocus, random_);
    if (near) return fight_.pick(agent.fight_tactic, FightSituation::AwayNoFocus, random_);
    return !gothic1_ && agent.fight_tactic == kTacticTurnWithoutSight ? FightMove::Turn : FightMove::Run;
}

bool NpcSimulation::fight_turn(Agent& agent, float dt) {
    const Actor& actor = scene_.actors[agent.actor];
    const Vec3& p = actor.transform.position;
    const Vec3& q = scene_.actors[agent.enemy].transform.position;
    bool running = fight_walking(agent);
    const bool melee = agent.weapon != WeaponMode::Bow && agent.weapon != WeaponMode::Crossbow && agent.weapon != WeaponMode::Magic;
    if (melee) {
        const float distance = surface_distance(agent.actor, agent.enemy);
        const float range = w_range(agent.actor);
        if (distance <= range && same_height(agent.actor, agent.enemy)) {
            running = false;
            if (distance >= std::floor(range / 4.0f)) {
                fight_stand(agent);
            } else if (!fight_chasm(agent, Vec3{p.x - std::sin(agent.yaw) * kFightBackProbe, p.y,
                                                p.z - std::cos(agent.yaw) * kFightBackProbe})) {
                fight_backward(agent, dt);
            }
        }
    }
    if (running) {
        agent.move = FightMove::Run;
        if (goto_fight_position(agent, agent.enemy, w_range(agent.actor), false, dt)) agent.body_state = bs_stand_;
        return true;
    }
    const float yaw = std::atan2(q.x - p.x, q.z - p.z);
    if (std::fabs(wrap_angle(yaw - agent.yaw)) <= kFaceTolerance) return true;
    agent.body_state = bs_stand_;
    agent.move = FightMove::Turn;
    if (!turn_to(agent, yaw, dt)) return false;
    agent.move = FightMove::None;
    return true;
}

bool NpcSimulation::fight_action(Agent& agent, float dt) {
    if (agent.dead) return true;
    if (agent.enemy == kNone || agent.enemy >= scene_.actors.size()) {
        agent.enemy = nearest_enemy(agent);
        if (agent.enemy == kNone) return true;
    }
    if (agent.water_level >= 2) {
        goto_swimming(agent, agent.enemy, dt);
        return false;
    }
    if (agent.weapon == WeaponMode::None) {
        Message draw;
        draw.kind = Ai::DrawWeapon;
        draw.a = 1;
        agent.queue.push_front(std::move(draw));
        return false;
    }
    agent.fighting = true;
    const bool ranged = agent.weapon == WeaponMode::Bow || agent.weapon == WeaponMode::Crossbow;
    const bool magic = agent.weapon == WeaponMode::Magic;
    if (ranged && (agent.bow_stage == 1 || agent.bow_stage >= 3)) {
        if (!bow_attack(agent, dt)) return false;
        agent.move = FightMove::None;
        return true;
    }
    if (magic && agent.casting) {
        if (!cast_spell_step(agent, dt)) return false;
        agent.casting = false;
        agent.move = FightMove::None;
        return true;
    }
    const bool message = (agent.move >= FightMove::Attack && agent.move <= FightMove::MasterAttack) ||
                         agent.move == FightMove::Parade;
    if (message) {
        if (!run_move(agent, dt)) return false;
        agent.move = FightMove::None;
        agent.body_state = bs_stand_;
        return true;
    }
    if (agent.move == FightMove::Turn) {
        const Vec3& p = scene_.actors[agent.actor].transform.position;
        const Vec3& q = scene_.actors[agent.enemy].transform.position;
        if (!turn_to(agent, std::atan2(q.x - p.x, q.z - p.z), dt)) return false;
        agent.move = FightMove::None;
        return true;
    }
    if (agent.self) agent.fight_tactic = vm_->get_int(*agent.self, "C_NPC.FIGHT_TACTIC");
    if (agent.wait_timer > 0) agent.wait_timer = std::max(0.0f, agent.wait_timer - dt);
    check_running_fight_anis(agent, dt);
    const FightMove move = next_fight_action(agent);
    agent.last_action = move;
    if (agent.fight_ani >= 0) return true;
    if (move != FightMove::Run) agent.move = FightMove::None;
    const Vec3& p = scene_.actors[agent.actor].transform.position;
    const Vec3 behind{p.x - std::sin(agent.yaw) * kFightBackProbe, p.y, p.z - std::cos(agent.yaw) * kFightBackProbe};
    switch (move) {
        case FightMove::Wait:
        case FightMove::WaitLonger:
        case FightMove::WaitExt: {
            const float distance = surface_distance(agent.actor, agent.enemy);
            const float range = w_range(agent.actor);
            if (distance <= range && same_height(agent.actor, agent.enemy) && distance < std::floor(range / 4.0f)) {
                if (!fight_chasm(agent, behind)) fight_backward(agent, dt);
            } else {
                fight_stand(agent);
            }
            stop_turn(agent);
            if (agent.wait_timer <= 0) agent.wait_timer = move == FightMove::Wait ? kWaitShort : kWaitLong;
            return true;
        }
        case FightMove::Run: {
            agent.move = FightMove::Run;
            if (agent.run < 0) {
                const Vec3& q = scene_.actors[agent.enemy].transform.position;
                turn_to(agent, std::atan2(q.x - p.x, q.z - p.z), dt);
                return true;
            }
            const float stop = ranged || magic ? kFightFarStop : w_range(agent.actor);
            if (goto_fight_position(agent, agent.enemy, stop, ranged || magic, dt)) agent.body_state = bs_stand_;
            return true;
        }
        case FightMove::RunBack:
            if (!fight_chasm(agent, behind)) fight_backward(agent, dt);
            return true;
        case FightMove::Turn:
            return fight_turn(agent, dt);
        case FightMove::JumpBack: {
            Actor& actor = scene_.actors[agent.actor];
            ActorAsset& asset = scene_.assets[actor.asset];
            const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
            int32_t jump = asset.ensure_animation(vfs_, "T_" + prefix + "PARADEJUMPB");
            if (jump < 0) jump = asset.ensure_animation(vfs_, "T_" + prefix + "JUMPB");
            if (jump < 0) jump = asset.ensure_animation(vfs_, "T_FISTPARADEJUMPB");
            if (jump < 0 || !fight_space(agent, agent.yaw + kPi, fight_ani_length(agent, jump))) return true;
            agent.body_state = bs_stand_;
            agent.fight_ani = jump;
            agent.fight_ani_time = 0;
            play(agent, jump);
            if (asset.animations[jump].name.find("PARADE") != std::string::npos) {
                agent.parry_rest = asset.animations[jump].duration();
                agent.parry_jump = true;
            }
            return true;
        }
        case FightMove::Strafe: {
            Actor& actor = scene_.actors[agent.actor];
            ActorAsset& asset = scene_.assets[actor.asset];
            const std::string prefix = weapon_mode_prefix(agent.weapon == WeaponMode::None ? WeaponMode::Fist : agent.weapon);
            const int32_t left = asset.ensure_animation(vfs_, "T_" + prefix + "RUNSTRAFEL");
            const int32_t right = asset.ensure_animation(vfs_, "T_" + prefix + "RUNSTRAFER");
            const bool can_left = left >= 0 && fight_space(agent, agent.yaw - kPi * 0.5f, fight_ani_length(agent, left));
            const bool can_right = right >= 0 && fight_space(agent, agent.yaw + kPi * 0.5f, fight_ani_length(agent, right));
            int32_t strafe = -1;
            if (can_left && (!can_right || random01() < 0.5f)) {
                strafe = left;
            } else if (can_right) {
                strafe = right;
            }
            if (strafe < 0) return true;
            agent.fight_ani = strafe;
            agent.fight_ani_time = 0;
            play(agent, strafe);
            return true;
        }
        case FightMove::Parade:
            start_fight_move(agent, move);
            return false;
        case FightMove::Attack:
        case FightMove::SideAttack:
        case FightMove::FrontAttack:
        case FightMove::TripleAttack:
        case FightMove::WhirlAttack:
        case FightMove::MasterAttack: {
            if (ranged) return ranged_fight(agent, dt);
            if (magic) {
                const MagicBook* book = book_of(agent.actor, false);
                if (!book || book->spells.empty() || mana_of(agent.actor) < 1) return true;
                agent.casting = true;
                if (!cast_spell_step(agent, dt)) return false;
                agent.casting = false;
                return true;
            }
            start_fight_move(agent, move);
            return false;
        }
        default:
            fight_stand(agent);
            return true;
    }
}

int32_t NpcSimulation::hero_body_state() const {
    if (control_.active) return bs_stand_ | hero_body_modifiers_;
    return hero_body_state_of_controller() | hero_body_modifiers_;
}

int32_t NpcSimulation::hero_body_state_of_controller() const {
    if (mob_scene_ && hero_actor_ != kNoHero) {
        if (const MobUse* use = mob_scene_->use_of(static_cast<uint32_t>(hero_actor_));
            use && use->mob >= 0 && size_t(use->mob) < mob_scene_->mobs().size()) {
            return body_state_for(mob_scene_->mobs()[size_t(use->mob)].scheme);
        }
    }
    if (hero_inventory_open_) return constant("BS_INVENTORY", 13);
    if (!hero_) return bs_stand_;
    const HeroStatus& status = hero_->status();
    if (status.lying && !status.dead) return constant("BS_LIE", 12);
    switch (status.state) {
        case HeroState::Dead: return constant("BS_DEAD", 23);
        case HeroState::Unconscious: return bs_unconscious_;
        case HeroState::Swim: return constant("BS_SWIM", 5);
        case HeroState::Dive: return constant("BS_DIVE", 7);
        case HeroState::Fall: return constant("BS_FALL", 10);
        case HeroState::Jump:
        case HeroState::Climb:
        case HeroState::JumpUp:
        case HeroState::Hang:
        case HeroState::PullUp: return constant("BS_JUMP", 8);
        case HeroState::Attack: return constant("BS_HIT", 32794);
        case HeroState::Parry: return constant("BS_PARADE", 27);
        case HeroState::Stumble: return constant("BS_STUMBLE", 21);
        case HeroState::Strafe: return bs_walk_;
        case HeroState::Move:
        case HeroState::Backward: {
            const HeroGait gait = status.gait == HeroGait::Wade ? status.land_gait : status.gait;
            if (gait == HeroGait::Sneak) return bs_sneak_;
            return gait == HeroGait::Walk ? bs_walk_ : bs_run_;
        }
        default: break;
    }
    return bs_stand_;
}

void NpcSimulation::hero_fight_step(float dt) {
    ++frame_;
    hero_attack_rest_ = std::max(0.0f, hero_attack_rest_ - dt);
    if (!hero_ || hero_actor_ == kNoHero) return;
    hero_level_step();
    const HeroStatus& status = hero_->status();
    if (!status.attack_hit) return;
    const Actor& actor = scene_.actors[hero_actor_];
    const Vec3& origin = actor.transform.position;
    const float yaw = hero_->yaw();
    if (DaedalusInstance* instance = instance_of_actor(hero_actor_)) hero_fighter_ = fighter_of(instance);
    if (population_.hero < population_.npcs.size() && catalog_) {
        const int32_t equipped = population_.npcs[population_.hero].inventory.equipped(EquipSlot::Melee);
        if (equipped >= 0) hero_weapon_ = catalog_->def(equipped);
    }
    const ItemDef* blade = status.weapon == WeaponMode::Melee1H || status.weapon == WeaponMode::Melee2H
                               ? hero_weapon_
                               : nullptr;
    const float reach = hero_ranges_.reach(status.weapon, blade);
    if (hero_->attack().sets_multiplier) hero_damage_multiplier_ = hero_->attack().multiplier;
    Attack attack = melee_attack(hero_fighter_, blade, status.weapon);
    attack.multiplier = hero_damage_multiplier_;
    auto in_cone = [&](const Agent& agent) {
        if (agent.dead || agent.unconscious) return false;
        const Vec3& target = scene_.actors[agent.actor].transform.position;
        return in_hit_cone(origin, yaw, reach, kHitAzimuth, kHitHeight, target, agent.radius, 180.0f);
    };
    if (hero_focus_ != kNone && hero_focus_ != hero_actor_) {
        for (Agent& agent : agents_) {
            if (agent.actor != hero_focus_) continue;
            if (in_cone(agent)) apply_hit(static_cast<uint32_t>(hero_actor_), agent.actor, attack, yaw);
            return;
        }
    }
    for (Agent& agent : agents_) {
        if (agent.actor == hero_actor_ || !in_cone(agent)) continue;
        apply_hit(static_cast<uint32_t>(hero_actor_), agent.actor, attack, yaw);
        break;
    }
}

int32_t NpcSimulation::hitpoints_of(size_t agent) const {
    if (agent >= agents_.size() || !agents_[agent].self) return 0;
    return vm_->get_int(*agents_[agent].self, "C_NPC.ATTRIBUTE", AttrHitpoints);
}

int32_t NpcSimulation::hitpoints_max_of(size_t agent) const {
    if (agent >= agents_.size() || !agents_[agent].self) return 0;
    return vm_->get_int(*agents_[agent].self, "C_NPC.ATTRIBUTE", AttrHitpointsMax);
}

std::string NpcSimulation::agent_instance(size_t agent) const {
    if (agent >= agents_.size()) return {};
    const uint32_t symbol = population_.npcs[agents_[agent].npc].instance;
    return symbol < script_->symbols.size() ? script_->symbols[symbol].name : std::string();
}

uint32_t NpcSimulation::agent_actor(size_t agent) const {
    return agent < agents_.size() ? agents_[agent].actor : kNone;
}

void NpcSimulation::set_agent_weapon(size_t agent, WeaponMode mode) {
    if (agent >= agents_.size()) return;
    agents_[agent].melee = mode;
    set_fight_mode(agents_[agent], mode);
}

bool NpcSimulation::dead(size_t agent) const { return agent < agents_.size() && agents_[agent].dead; }

bool NpcSimulation::downed(size_t agent) const {
    return agent < agents_.size() && (agents_[agent].dead || agents_[agent].unconscious);
}

bool NpcSimulation::empty_body(uint32_t actor) const {
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        if (agent.removed) return true;
        if (!(agent.dead || agent.unconscious) || agent.npc >= population_.npcs.size()) return false;
        const Inventory& inventory = population_.npcs[agent.npc].inventory;
        for (const InventoryStack& stack : inventory.stacks()) {
            if (stack.count > 0 && (!catalog_ || inventory.free_count(*catalog_, stack.item) > 0)) return false;
        }
        return true;
    }
    return false;
}

void NpcSimulation::attack_hero(size_t index) {
    if (index >= agents_.size() || hero_actor_ == kNoHero) return;
    Agent& agent = agents_[index];
    agent.enemy = static_cast<uint32_t>(hero_actor_);
    agent.fighting = true;
    const int32_t guild = agent.self ? vm_->get_int(*agent.self, "C_NPC.GUILD") : 0;
    const int32_t state = script_->index_of(guild > gil_human_last_ ? "ZS_MM_ATTACK" : "ZS_ATTACK");
    vm_->set_global_instance("OTHER", instance_of_actor(static_cast<uint32_t>(hero_actor_)));
    vm_->set_global_instance("VICTIM", agent.self);
    start_ai_state(agent, state, false, false);
}

std::string NpcSimulation::fight_line(size_t index) const {
    if (index >= agents_.size()) return {};
    const Agent& agent = agents_[index];
    std::string line = agent_name(index);
    const uint32_t symbol = population_.npcs[agent.npc].instance;
    if (symbol < script_->symbols.size()) line += " [" + script_->symbols[symbol].name + "]";
    if (agent.self) {
        line += " level " + std::to_string(vm_->get_int(*agent.self, "C_NPC.LEVEL"));
        line += " aivar62 " + std::to_string(vm_->get_int(*agent.self, "C_NPC.AIVAR", 62));
    }
    line += agent.dead ? " dead" : agent.unconscious ? " down" : " hp " + std::to_string(hitpoints_of(index));
    line += " ";
    line += agent.state >= 0 ? script_->symbols[size_t(agent.state)].name : std::string("-");
    if (!agent.queue.empty()) line += " q" + std::to_string(agent.queue.size());
    line += " weapon ";
    line += weapon_mode_name(agent.weapon);
    if (agent.enemy != kNone) line += " enemy " + std::to_string(agent.enemy);
    if (agent.move != FightMove::None) {
        line += " move ";
        line += fight_move_name(agent.move);
    }
    line += " tactic " + std::to_string(agent.fight_tactic);
    if (agent.enemy != kNone) {
        line += " ";
        line += fight_situation_name(const_cast<NpcSimulation*>(this)->situation_of(const_cast<Agent&>(agent)));
    }
    if (agent.attack_animation >= 0) {
        line += " attacking";
    }
    return line;
}

int32_t NpcSimulation::hero_threat() const {
    if (!hero_ || hero_actor_ >= scene_.actors.size()) return 0;
    const Vec3& hero = scene_.actors[hero_actor_].transform.position;
    const int32_t attack = script_->index_of("ZS_ATTACK");
    const int32_t monster_attack = script_->index_of("ZS_MM_ATTACK");
    for (const Agent& agent : agents_) {
        if (agent.dead || agent.actor == hero_actor_) continue;
        const Vec3& p = scene_.actors[agent.actor].transform.position;
        float axes[3] = {std::fabs(p.x - hero.x), std::fabs(p.y - hero.y), std::fabs(p.z - hero.z)};
        std::sort(axes, axes + 3);
        const float distance = axes[2] - axes[2] / 16.0f + (axes[0] + axes[1]) * 0.375f;
        if (distance >= kThreatRange || agent.weapon == WeaponMode::None) continue;
        if (agent.enemy == hero_actor_ && agent.state >= 0 && (agent.state == attack || agent.state == monster_attack)) {
            return hero_->weapon() == WeaponMode::None ? 1 : 2;
        }
    }
    if (hero_hitpoints() < kThreatHitpoints) return 1;
    if (sector_name(hero_sector_).find("WALD") != std::string::npos) return 1;
    return 0;
}


void NpcSimulation::attack_sound(uint32_t attacker, uint32_t victim) {
    if (attacker >= scene_.actors.size() || victim >= scene_.actors.size() || !catalog_) return;
    AttackSound sound;
    const Vec3& target = scene_.actors[victim].transform.position;
    sound.position = Vec3{target.x, target.y + center_height(victim), target.z};
    const ItemDef* weapon = nullptr;
    int32_t animation = -1;
    if (attacker == hero_actor_) {
        if (hero_) {
            const WeaponMode mode = hero_->weapon();
            if (mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H) weapon = hero_weapon_;
        }
        animation = int32_t(scene_.actors[attacker].animation);
    } else {
        for (const Agent& agent : agents_) {
            if (agent.actor != attacker) continue;
            if (agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H) weapon = agent.weapon_item;
            animation = agent.attack_animation >= 0 ? agent.attack_animation : int32_t(scene_.actors[attacker].animation);
            break;
        }
    }
    if (weapon) {
        sound.attacker_medium = 1;
        sound.attacker_material = weapon->material;
    } else {
        const ActorAsset& asset = scene_.assets[scene_.actors[attacker].asset];
        const bool human = asset.name.rfind("HUMANS", 0) == 0;
        sound.attacker_medium = 0;
        sound.attacker_material = 1;
        if (human) {
            const std::string name =
                animation >= 0 && size_t(animation) < asset.animations.size() ? asset.animations[size_t(animation)].name : "";
            sound.attacker_material = name.find("FIST") != std::string::npos   ? 0
                                      : name.find("JAW") != std::string::npos  ? 1
                                      : name.find("TAIL") != std::string::npos ? 2
                                                                                : 0;
        }
    }
    sound.target_medium = 0;
    sound.target_material = kNoArmourSound;
    const Npc* npc = nullptr;
    if (victim == hero_actor_ && population_.hero < population_.npcs.size()) {
        npc = &population_.npcs[population_.hero];
    } else {
        for (const Agent& agent : agents_) {
            if (agent.actor == victim && agent.npc < population_.npcs.size()) npc = &population_.npcs[agent.npc];
        }
    }
    if (npc) {
        const int32_t armour = npc->inventory.equipped(EquipSlot::Armor);
        if (const ItemDef* def = armour >= 0 ? catalog_->def(armour) : nullptr) sound.target_material = def->material;
    }
    attack_sounds_.push_back(sound);
}

void NpcSimulation::sound_material_ma(uint32_t actor, const std::string& name, int32_t& medium, int32_t& material) const {
    const ItemDef* item = nullptr;
    if (actor == hero_actor_) {
        const WeaponMode mode = hero_ ? hero_->weapon() : WeaponMode::None;
        if (mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H) item = hero_weapon_;
        if (mode == WeaponMode::Bow || mode == WeaponMode::Crossbow) item = ranged_weapon(actor);
    } else {
        for (const Agent& agent : agents_) {
            if (agent.actor != actor) continue;
            if (agent.weapon == WeaponMode::Melee1H || agent.weapon == WeaponMode::Melee2H) item = agent.weapon_item;
            if (agent.weapon == WeaponMode::Bow || agent.weapon == WeaponMode::Crossbow) item = ranged_weapon(actor);
            break;
        }
    }
    if (item) {
        medium = 1;
        material = item->material;
        return;
    }
    medium = 0;
    const ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
    if (asset.name.rfind("HUMANS", 0) != 0) {
        material = 1;
        return;
    }
    material = name.find("FIST") != std::string::npos   ? 0
               : name.find("JAW") != std::string::npos  ? 1
               : name.find("TAIL") != std::string::npos ? 2
                                                         : 0;
}

void NpcSimulation::parade_sound(uint32_t attacker, uint32_t defender) {
    if (attacker >= scene_.actors.size() || defender >= scene_.actors.size()) return;
    AttackSound sound;
    sound.position = actor_center(attacker);
    sound_material_ma(attacker, "FIST", sound.attacker_medium, sound.attacker_material);
    sound_material_ma(defender, "FIST", sound.target_medium, sound.target_material);
    attack_sounds_.push_back(sound);
    if (actor_weapon(attacker) == WeaponMode::Fist || actor_weapon(defender) == WeaponMode::Fist) return;
    const int32_t count = int32_t(std::size(kSndMaterialNames));
    if (sound.attacker_material < 0 || sound.attacker_material >= count || sound.target_material < 0 ||
        sound.target_material >= count) {
        return;
    }
    const std::string own = kSndMaterialNames[sound.attacker_material];
    const std::string other = kSndMaterialNames[sound.target_material];
    start_sparks(attacker, own == other ? own : own < other ? own + "_" + other : other + "_" + own);
}

bool NpcSimulation::node_world(uint32_t actor, const char* node, Vec3& position) const {
    if (actor >= scene_.actors.size()) return false;
    const Actor& a = scene_.actors[actor];
    const ActorAsset& asset = scene_.assets[a.asset];
    const int index = asset.hierarchy.find(node);
    if (index < 0) return false;
    const auto pose = actor_pose(asset, a);
    if (size_t(index) >= pose.size()) return false;
    const Vec3 local = pose[size_t(index)].translation();
    const auto& r = a.transform.rotation;
    const Vec3& k = a.scale;
    const Vec3& o = a.transform.position;
    position = Vec3{o.x + r[0] * local.x * k.x + r[1] * local.y * k.y + r[2] * local.z * k.z,
                    o.y + r[3] * local.x * k.x + r[4] * local.y * k.y + r[5] * local.z * k.z,
                    o.z + r[6] * local.x * k.x + r[7] * local.y * k.y + r[8] * local.z * k.z};
    return true;
}

std::vector<std::string> NpcSimulation::spark_names() {
    std::vector<std::string> names;
    const size_t count = std::size(kSndMaterialNames);
    for (size_t i = 0; i < count; ++i) {
        names.push_back(std::string("CPFX_IAI_") + kSndMaterialNames[i]);
        for (size_t j = 0; j < count; ++j) {
            const std::string a = kSndMaterialNames[i];
            const std::string b = kSndMaterialNames[j];
            if (a < b) names.push_back("CPFX_IAI_" + a + "_" + b);
        }
    }
    return names;
}

void NpcSimulation::start_sparks(uint32_t actor, const std::string& materials) {
    Spark spark;
    if (!node_world(actor, "ZS_RIGHTHAND", spark.position)) return;
    spark.name = "CPFX_IAI_" + materials;
    sparks_.push_back(std::move(spark));
}

bool NpcSimulation::limb_box(uint32_t actor, int node, LimbBox& box) const {
    const Actor& a = scene_.actors[actor];
    const ActorAsset& asset = scene_.assets[a.asset];
    const auto pose = actor_pose(asset, a);
    if (node < 0 || size_t(node) >= pose.size()) return false;
    const Matrix4& m = pose[size_t(node)];
    const auto& r = a.transform.rotation;
    const Vec3& k = a.scale;
    const Vec3& o = a.transform.position;
    auto to_world = [&](const Vec3& model) {
        return Vec3{o.x + r[0] * model.x * k.x + r[1] * model.y * k.y + r[2] * model.z * k.z,
                    o.y + r[3] * model.x * k.x + r[4] * model.y * k.y + r[5] * model.z * k.z,
                    o.z + r[6] * model.x * k.x + r[7] * model.y * k.y + r[8] * model.z * k.z};
    };
    const HeldMesh* visual = nullptr;
    for (const HeldItem& held : a.held) {
        if (held.mesh < 0 || size_t(held.mesh) >= scene_.held_meshes.size()) continue;
        const HeldMesh& candidate = scene_.held_meshes[size_t(held.mesh)];
        if (candidate.mesh.vertices.empty() || candidate.mesh.vertices.front().nodes[0] != uint8_t(node)) continue;
        visual = &candidate;
        break;
    }
    Aabb local;
    if (visual) {
        for (const SkinnedVertex& v : visual->mesh.vertices) {
            local.extend(Vec3{v.weighted_positions[0][0], v.weighted_positions[0][1], v.weighted_positions[0][2]});
        }
    }
    if (local.empty()) {
        const Vec3 at = to_world(m.translation());
        box.oriented = false;
        box.bounds = Aabb{};
        box.bounds.extend(Vec3{at.x - kLimbPoint, at.y - kLimbPoint, at.z - kLimbPoint});
        box.bounds.extend(Vec3{at.x + kLimbPoint, at.y + kLimbPoint, at.z + kLimbPoint});
        return true;
    }
    const Vec3 origin = to_world(m.translation());
    Vec3 axis[3];
    float length[3];
    for (int i = 0; i < 3; ++i) {
        const Vec3 tip = to_world(m.transform_point(Vec3{i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f}));
        const Vec3 d{tip.x - origin.x, tip.y - origin.y, tip.z - origin.z};
        length[i] = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
        axis[i] = length[i] > 0 ? Vec3{d.x / length[i], d.y / length[i], d.z / length[i]} : Vec3{};
    }
    const Vec3 c = local.center();
    const Vec3 e = local.extent();
    box.oriented = true;
    box.center = to_world(m.transform_point(c));
    for (int i = 0; i < 3; ++i) box.axes[i] = axis[i];
    box.half = Vec3{e.x * 0.5f * length[0], e.y * 0.5f * length[1], e.z * 0.5f * length[2]};
    Aabb world;
    for (int corner = 0; corner < 8; ++corner) {
        const Vec3 p{corner & 1 ? local.max.x : local.min.x, corner & 2 ? local.max.y : local.min.y,
                     corner & 4 ? local.max.z : local.min.z};
        world.extend(to_world(m.transform_point(p)));
    }
    const Vec3 middle = world.center();
    const Vec3 size = world.extent();
    box.bounds = Aabb{};
    box.bounds.extend(Vec3{middle.x - size.x * 0.5f * kLimbBoxScale, middle.y - size.y * 0.5f * kLimbBoxScale,
                           middle.z - size.z * 0.5f * kLimbBoxScale});
    box.bounds.extend(Vec3{middle.x + size.x * 0.5f * kLimbBoxScale, middle.y + size.y * 0.5f * kLimbBoxScale,
                           middle.z + size.z * 0.5f * kLimbBoxScale});
    return true;
}

bool NpcSimulation::weapon_hits_level(uint32_t actor, const std::vector<std::string>& limbs, int32_t& material) const {
    if (gothic1_ || actor >= scene_.actors.size() || !light_) return false;
    if ((frame_ & kLevelCheckFrames) != 0) return false;
    const Actor& a = scene_.actors[actor];
    const ActorAsset& asset = scene_.assets[a.asset];
    for (const std::string& limb : limbs) {
        const int node = asset.hierarchy.find(limb);
        LimbBox box;
        if (node < 0 || !limb_box(actor, node, box)) continue;
        MaterialGroup group = MaterialGroup::Undefined;
        if (light_->limb_hit(box, &a.transform.position, group) || (collision_ && collision_->limb_hit(box, group))) {
            material = sound_material(group);
            return true;
        }
    }
    return false;
}

void NpcSimulation::level_hit_sound(uint32_t actor, int32_t material) {
    if (material >= 0 && material < int32_t(std::size(kSndMaterialNames))) start_sparks(actor, kSndMaterialNames[material]);
    HitSound sound;
    sound.position = actor_center(actor);
    sound.velocity = Vec3{0, 0, 0};
    sound_material_ma(actor, "FIST", sound.medium, sound.material);
    sound.other_medium = 3;
    sound.other_material = material;
    sound.level = true;
    hit_sounds_.push_back(sound);
}

void NpcSimulation::hero_level_step() {
    const HeroStatus& status = hero_->status();
    const Actor& actor = scene_.actors[hero_actor_];
    if (status.state != HeroState::Attack) {
        hero_level_animation_ = -1;
        hero_level_step_ = -1;
        return;
    }
    if (status.weapon != WeaponMode::Fist && status.weapon != WeaponMode::Melee1H && status.weapon != WeaponMode::Melee2H) return;
    const AttackTiming& timing = hero_->attack();
    if (!timing.valid()) return;
    const float time = actor.animation_time + actor.phase;
    const int step = timing.swing_at(time);
    if (step < 0) return;
    const int32_t animation = static_cast<int32_t>(actor.animation);
    if (animation != hero_level_animation_ || step != hero_level_step_) {
        hero_level_animation_ = animation;
        hero_level_step_ = step;
        hero_level_armed_ = true;
    }
    if (!hero_level_armed_) return;
    const AttackSwing& swing = timing.swings[size_t(step)];
    const float prehit = swing.window_end > swing.window_begin ? swing.window_begin : swing.hit;
    if (time >= prehit) return;
    int32_t material = 0;
    if (!weapon_hits_level(uint32_t(hero_actor_), timing.limbs, material)) return;
    hero_level_armed_ = false;
    level_hit_sound(uint32_t(hero_actor_), material);
}

}
