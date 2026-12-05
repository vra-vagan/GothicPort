#include "gp/interaction.h"
#include "gp/visual_fx.h"
#include "gp/npc_ai.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace gp {
namespace {

constexpr float kQuickLookSeconds = 2.0f;
constexpr float kQuickLookAzimuth = 91.0f;
constexpr float kQuickLookSpan = 120.0f;
constexpr float kWhirlSurpriseAzimuth = 91.0f;
constexpr float kWhirlSurpriseSeconds = 0.5f;
constexpr int kMinutesPerDay = 24 * 60;
constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;

float yaw_to(const Vec3& from, const Vec3& to) { return std::atan2(to.x - from.x, to.z - from.z); }

float wrap_degrees(float angle) { return std::remainder(angle, 360.0f); }

std::array<float, 9> rotation_of_yaw(float yaw) {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {c, 0, s, 0, 1, 0, -s, 0, c};
}

}

const ItemDef* NpcSimulation::readied_weapon(DaedalusInstance* instance) const {
    if (!instance || !catalog_) return nullptr;
    WeaponMode mode = WeaponMode::None;
    if (const auto found = agent_index_.find(instance); found != agent_index_.end()) {
        mode = agents_[found->second].weapon;
    } else if (hero_ && population_.hero < population_.npcs.size() &&
               population_.npcs[population_.hero].script_instance == instance) {
        mode = hero_->weapon();
    }
    const Npc* npc = npc_of_instance(instance);
    if (!npc) return nullptr;
    int32_t item = -1;
    if (mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H) item = npc->inventory.equipped(EquipSlot::Melee);
    if (mode == WeaponMode::Bow || mode == WeaponMode::Crossbow) item = npc->inventory.equipped(EquipSlot::Ranged);
    if (mode == WeaponMode::Magic) {
        const uint32_t actor = actor_of(instance);
        const auto book = books_.find(actor);
        if (book != books_.end() && book->second.hand && book->second.selected >= 0 &&
            size_t(book->second.selected) < book->second.spells.size()) {
            item = book->second.spells[size_t(book->second.selected)].item;
        }
    }
    return item >= 0 ? catalog_->def(item) : nullptr;
}

void NpcSimulation::play_player_effect(const std::string& name) {
    if (!fx_ || hero_actor_ == kNoHero) return;
    fx_->create_and_play(to_upper_ascii(name), VisualFxVob::of_actor(int32_t(hero_actor_)), VisualFxVob{}, 1, 0, 0, false);
}

void NpcSimulation::set_object_routines(const std::vector<ObjectRoutine>& routines) {
    object_routines_ = routines;
    std::stable_sort(object_routines_.begin(), object_routines_.end(),
                     [](const ObjectRoutine& a, const ObjectRoutine& b) { return a.minutes < b.minutes; });
    object_routine_next_ = 0;
    object_routine_day_ = -1;
}

void NpcSimulation::insert_object_routine(const ObjectRoutine& routine) {
    const auto at = std::upper_bound(object_routines_.begin(), object_routines_.end(), routine,
                                     [](const ObjectRoutine& a, const ObjectRoutine& b) { return a.minutes < b.minutes; });
    const size_t index = size_t(at - object_routines_.begin());
    object_routines_.insert(at, routine);
    if (index < object_routine_next_) ++object_routine_next_;
}

void NpcSimulation::object_routine_step() {
    if (object_routines_.empty()) return;
    if (day_ != object_routine_day_) {
        object_routine_day_ = day_;
        object_routine_next_ = 0;
    }
    while (object_routine_next_ < object_routines_.size() &&
           float(object_routines_[object_routine_next_].minutes) <= minutes_) {
        const ObjectRoutine routine = object_routines_[object_routine_next_++];
        if (!object_routine_hook_) continue;
        if (routine.state == 0) object_routine_hook_(routine.vob, false);
        if (routine.state == 1) object_routine_hook_(routine.vob, true);
    }
}

void NpcSimulation::overlay_step() {
    if (overlays_.empty()) return;
    const double now = double(day_) * kMinutesPerDay + double(minutes_);
    for (auto it = overlays_.begin(); it != overlays_.end();) {
        RoutineOverlay& overlay = it->second;
        if (overlay.inserting || overlay.end < 0 || now < overlay.end) {
            ++it;
            continue;
        }
        DaedalusInstance* instance = const_cast<DaedalusInstance*>(it->first);
        if (Npc* npc = npc_of_instance(instance)) npc->routine = std::move(overlay.saved);
        it = overlays_.erase(it);
        if (Agent* agent = agent_of(instance)) update_single_routine(*agent);
    }
}

void NpcSimulation::end_overlay_insert(DaedalusInstance* instance) {
    const auto found = overlays_.find(instance);
    if (found == overlays_.end() || !found->second.inserting) return;
    RoutineOverlay& overlay = found->second;
    overlay.inserting = false;
    Npc* npc = npc_of_instance(instance);
    Agent* agent = agent_of(instance);
    if (!npc || !agent) return;
    update_single_routine(*agent);
}

bool NpcSimulation::run_quick_look(Agent& agent, Message& message, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    if (message.stage == 0) {
        if (!prepare_combine(scene_.assets[actor.asset], vfs_, "T_LOOK", actor.look)) return true;
        message.seconds = kQuickLookSeconds;
        message.stage = 1;
    }
    if (message.other != kNone && message.other < scene_.actors.size()) {
        float azimuth = 0, elevation = 0;
        angles_to(agent.actor, message.other, azimuth, elevation);
        float x = 0.5f, y = 0.5f;
        if (std::fabs(azimuth) < kQuickLookAzimuth) x = azimuth / kQuickLookSpan + 0.5f;
        if (std::fabs(elevation) < kQuickLookAzimuth) y = 1.0f - (elevation / kQuickLookSpan + 0.5f);
        aim_combine(actor.look, x, y);
    }
    message.seconds -= dt;
    if (message.seconds > 0) return false;
    if (agent.look_order == kNone) aim_combine(actor.look, 0.5f, 0.5f);
    return true;
}

bool NpcSimulation::run_turn_away(Agent& agent, Message& message, float dt) {
    if (message.other == kNone || message.other >= scene_.actors.size()) return true;
    Actor& actor = scene_.actors[agent.actor];
    if (message.stage == 0) {
        if (agent.body_state != bs_stand_) return true;
        const Vec3& p = actor.transform.position;
        const Vec3& q = scene_.actors[message.other].transform.position;
        message.at = Vec3{p.x + (p.x - q.x), p.y + (p.y - q.y), p.z + (p.z - q.z)};
        message.stage = 1;
    }
    const Vec3& p = actor.transform.position;
    if (std::fabs(message.at.x - p.x) < 1.0f && std::fabs(message.at.z - p.z) < 1.0f) return true;
    return turn_to(agent, yaw_to(p, message.at), dt);
}

bool NpcSimulation::run_whirl_around(Agent& agent, Message& message, float dt) {
    if (message.other == kNone || message.other >= scene_.actors.size()) return true;
    Actor& actor = scene_.actors[agent.actor];
    const Vec3& p = actor.transform.position;
    const Vec3& q = scene_.actors[message.other].transform.position;
    if (message.stage == 0) {
        if (!agent.interaction.empty() || agent.mob_state >= 0) return true;
        float azimuth = 0, elevation = 0;
        angles_to(agent.actor, message.other, azimuth, elevation);
        stop_turn(agent);
        const char* name = std::fabs(azimuth) < kWhirlSurpriseAzimuth ? "S_SURPRISE"
                           : azimuth >= -90.0f                         ? "T_SURPRISE_CW"
                                                                        : "T_SURPRISE_CCW";
        const int32_t index = animation(agent, name);
        if (index < 0) return true;
        play(agent, index);
        message.a = animation(agent, "S_SURPRISE");
        message.b = index;
        message.seconds = kWhirlSurpriseSeconds;
        message.stage = 1;
    }
    const float wanted = yaw_to(p, q);
    const float difference = wrap_degrees((wanted - agent.yaw) / kDegrees) * kDegrees;
    const float step = agent.turn_speed * dt;
    agent.yaw += std::clamp(difference, -step, step);
    actor.transform.rotation = rotation_of_yaw(agent.yaw);
    if (message.a >= 0 && playing(agent, message.a)) {
        message.seconds -= dt;
        if (message.seconds > 0) return false;
        play_stand(agent);
        return true;
    }
    return !playing(agent, message.b);
}

bool NpcSimulation::run_drop_item(Agent& agent, Message& message) {
    if (message.stage == 0) {
        message.b = animation(agent, "T_STAND_2_IDROP");
        message.stage = 1;
        if (message.b >= 0) {
            play(agent, message.b);
            return false;
        }
    }
    if (message.stage == 1) {
        if (message.b >= 0 && playing(agent, message.b)) return false;
        if (interaction_) interaction_->drop_at(message.a, 1, scene_.actors[agent.actor].transform.position,
                                                int32_t(agent.actor));
        message.stage = 2;
        message.b = animation(agent, "T_IDROP_2_STAND");
        if (message.b < 0) return true;
        play(agent, message.b);
        return false;
    }
    return !playing(agent, message.b);
}

void NpcSimulation::register_gothic1_externals() {
    DaedalusVm& vm = *vm_;
    auto readied = [this](int32_t ItemConstants::*flag) {
        return [this, flag](DaedalusVm& v) {
            const ItemDef* def = readied_weapon(v.pop_instance());
            if (!def) {
                v.push_int(0);
                return;
            }
            v.push_int(!flag || ((def->flags | def->main_flag) & catalog_->constants().*flag) != 0 ? 1 : 0);
        };
    };
    vm.register_external("NPC_HASREADIEDWEAPON", readied(nullptr));
    vm.register_external("NPC_HASREADIEDMELEEWEAPON", readied(&ItemConstants::kat_melee));
    vm.register_external("NPC_HASREADIEDRANGEDWEAPON", readied(&ItemConstants::kat_ranged));
    vm.register_external("NPC_HASRANGEDWEAPONWITHAMMO", [this](DaedalusVm& v) {
        const uint32_t actor = actor_of(v.pop_instance());
        v.push_int(actor != kNone && has_munition(actor) ? 1 : 0);
    });
    vm.register_external("NPC_GETINVITEMBYSLOT", [this](DaedalusVm& v) {
        const int32_t slot = v.pop_int();
        const int32_t category = v.pop_int();
        const Npc* npc = npc_of_instance(v.pop_instance());
        DaedalusInstance* item = nullptr;
        int32_t count = 0;
        if (npc && catalog_ && slot >= 0) {
            int32_t index = 0;
            for (const InventoryEntry& entry : npc->inventory.entries(*catalog_)) {
                const ItemDef* def = catalog_->def(entry.item);
                if (!def || int32_t(def->category) != category) continue;
                if (index++ != slot) continue;
                item = vm_->instance_of(uint32_t(entry.item));
                count = entry.count;
                break;
            }
        }
        v.set_global_instance("ITEM", item);
        v.push_int(item ? count : 0);
    });
    auto movement = [this](Ai kind) {
        return [this, kind](DaedalusVm& v) {
            DaedalusInstance* other = v.pop_instance();
            DaedalusInstance* self = v.pop_instance();
            if (!other || !self) return;
            Message message;
            message.kind = kind;
            message.other = actor_of(other);
            enqueue(self, std::move(message));
        };
    };
    vm.register_external("AI_QUICKLOOK", movement(Ai::QuickLook));
    vm.register_external("AI_TURNAWAY", movement(Ai::TurnAway));
    vm.register_external("AI_WHIRLAROUND", movement(Ai::WhirlAround));
    vm.register_external("AI_STOPAIM", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::StopAim;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_WAITTILLEND", [this](DaedalusVm& v) {
        DaedalusInstance* other = v.pop_instance();
        DaedalusInstance* self = v.pop_instance();
        const uint32_t target = actor_of(other);
        if (!self || target == kNone) return;
        const std::deque<Message>* queue = queue_of_actor(target);
        if (!queue || queue->empty()) return;
        Message message;
        message.kind = Ai::WaitTillEnd;
        message.other = target;
        message.wait = queue->back().id;
        enqueue(self, std::move(message));
    });
    vm.register_external("AI_DROPITEM", [this](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        DaedalusInstance* self = v.pop_instance();
        Npc* npc = npc_of_instance(self);
        if (!npc || !catalog_ || npc->inventory.count(item) <= 0) return;
        const bool equipped = npc->inventory.is_equipped(item);
        npc->inventory.remove(item, 1);
        if (const ItemDef* def = catalog_->def(item); def && equipped) {
            const ItemConstants& c = catalog_->constants();
            if (((def->flags | def->main_flag) & (c.kat_melee | c.kat_ranged | c.kat_ammo | c.kat_rune)) != 0) {
                Message remove;
                remove.kind = Ai::DrawWeapon;
                remove.a = 0;
                enqueue(self, std::move(remove));
            }
        }
        Message message;
        message.kind = Ai::DropItem;
        message.a = item;
        enqueue(self, std::move(message));
    });
    vm.register_external("AI_LOOKAT", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::LookAt;
        message.text = to_upper_ascii(v.pop_string());
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("WLD_REMOVEITEM", [this](DaedalusVm& v) {
        DaedalusInstance* item = v.pop_instance();
        bool removed = false;
        if (item && interaction_) {
            const int32_t symbol = int32_t(item->symbol);
            bool found = false;
            Vec3 at;
            interaction_->visit_items([&](int32_t candidate, const Vec3& position) {
                if (found || candidate != symbol) return;
                found = true;
                at = position;
            });
            removed = found && interaction_->claim_item(symbol, at);
        }
        v.push_int(removed ? 1 : 0);
    });
    vm.register_external("PRINTDEBUG", [](DaedalusVm& v) { v.pop_string(); });
    vm.register_external("PRINTDEBUGCH", [](DaedalusVm& v) {
        v.pop_string();
        v.pop_int();
    });
    vm.register_external("PRINTDEBUGINST", [](DaedalusVm& v) { v.pop_string(); });
    vm.register_external("PRINTDEBUGINSTCH", [](DaedalusVm& v) {
        v.pop_string();
        v.pop_int();
    });
    vm.register_external("NPC_ISWAYBLOCKED", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        if (!agent) {
            v.push_int(0);
            return;
        }
        v.push_int(way_blocked(*agent) ? 1 : 0);
    });
    vm.register_external("TA_BEGINOVERLAY", [this](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        Npc* npc = npc_of_instance(instance);
        if (!npc) return;
        auto found = overlays_.find(instance);
        if (found != overlays_.end()) {
            npc->routine = std::move(found->second.saved);
            overlays_.erase(found);
        }
        RoutineOverlay& overlay = overlays_[instance];
        overlay.saved = std::move(npc->routine);
        npc->routine.clear();
        overlay.inserting = true;
        overlay.end = -1;
    });
    vm.register_external("TA_ENDOVERLAY", [this](DaedalusVm& v) { end_overlay_insert(v.pop_instance()); });
    if (DaedalusVm::External previous = vm.external("TA_MIN")) {
        vm.register_external("TA_MIN", [this, previous](DaedalusVm& v) {
            const std::string waypoint = v.pop_string();
            const int32_t state = v.pop_int();
            int32_t stop_minute = v.pop_int();
            int32_t stop_hour = v.pop_int();
            int32_t start_minute = v.pop_int();
            int32_t start_hour = v.pop_int();
            DaedalusInstance* npc = v.pop_instance();
            const auto found = overlays_.find(npc);
            if (found != overlays_.end() && found->second.inserting) {
                const int now = static_cast<int>(minutes_);
                const int offset = stop_hour * 60 + stop_minute;
                const int start = (now + start_hour * 60 + start_minute) % kMinutesPerDay;
                const int stop = (now + offset) % kMinutesPerDay;
                start_hour = start / 60;
                start_minute = start % 60;
                stop_hour = stop / 60;
                stop_minute = stop % 60;
                found->second.end = double(day_) * kMinutesPerDay + double(now + offset);
            }
            v.push_instance(npc);
            v.push_int(start_hour);
            v.push_int(start_minute);
            v.push_int(stop_hour);
            v.push_int(stop_minute);
            v.push_int(state);
            v.push_string(waypoint);
            previous(v);
        });
    }
    vm.register_external("NPC_ISINCUTSCENE", [](DaedalusVm& v) {
        v.pop_instance();
        v.push_int(0);
    });
    vm.register_external("WLD_EXCHANGEGUILDATTITUDES", [this](DaedalusVm& v) {
        const int32_t table = script_->index_of(to_upper_ascii(v.pop_string()));
        if (table < 0) return;
        attitudes_.seed(script_->symbols[size_t(table)].words);
        const uint32_t player = hero_actor_ == kNoHero ? kNone : uint32_t(hero_actor_);
        if (player == kNone) return;
        const int32_t player_guild = true_guild_of(player);
        for (Agent& agent : agents_) {
            if (!agent.self || !agent.active || agent.removed || agent.actor == player) continue;
            const int32_t attitude = attitudes_.get(true_guild_of(agent.actor), player_guild);
            agent.temp_attitude = attitude;
            agent.attitude = attitude;
        }
    });
    vm.register_external("NPC_CANSEEITEM", [this](DaedalusVm& v) {
        DaedalusInstance* item = v.pop_instance();
        DaedalusInstance* npc = v.pop_instance();
        const uint32_t actor = actor_of(npc);
        Vec3 position;
        v.push_int(actor != kNone && item && detected_position(npc, int32_t(item->symbol), position) &&
                           can_see_point(actor, position, false)
                       ? 1
                       : 0);
    });
    vm.register_external("NPC_GIVEITEM", [this](DaedalusVm& v) {
        DaedalusInstance* to = v.pop_instance();
        int32_t item = v.pop_int();
        DaedalusInstance* from = v.pop_instance();
        Npc* giver = npc_of_instance(from);
        Npc* taker = npc_of_instance(to);
        if (!giver || !taker) return;
        if (item >= 0 && size_t(item) < script_->symbols.size() && script_->symbols[size_t(item)].name == "ITEM") {
            DaedalusInstance* global = vm_->global_instance("ITEM");
            item = global ? int32_t(global->symbol) : -1;
        }
        if (item < 0 || giver->inventory.count(item) <= 0) return;
        giver->inventory.remove(item, 1);
        taker->inventory.add(item, 1);
    });
    vm.register_external("NPC_ISNEXTTARGETAVAILABLE", [this](DaedalusVm& v) {
        Agent* agent = agent_of(v.pop_instance());
        if (!agent) {
            v.push_int(0);
            return;
        }
        const uint32_t enemy = nearest_enemy(*agent);
        v.push_int(enemy != kNone && hostile(agent->actor, enemy) ? 1 : 0);
    });
    vm.register_external("SND_ISSOURCENPC", [this](DaedalusVm& v) {
        const uint32_t self = actor_of(v.pop_instance());
        const auto found = sound_sources_.find(self);
        DaedalusInstance* source = found == sound_sources_.end() ? nullptr : instance_of_actor(found->second);
        v.set_global_instance("OTHER", source);
        v.push_int(source ? 1 : 0);
    });
    vm.register_external("NPC_ISINROUTINE", [this](DaedalusVm& v) {
        const int32_t state = v.pop_int();
        Agent* agent = agent_of(v.pop_instance());
        if (!agent || agent->npc >= population_.npcs.size()) {
            v.push_int(0);
            return;
        }
        const Npc& npc = population_.npcs[agent->npc];
        const bool in = agent->routine >= 0 && size_t(agent->routine) < npc.routine.size() &&
                        npc.routine[size_t(agent->routine)].state_symbol == state;
        v.push_int(in ? 1 : 0);
    });
    vm.register_external("NPC_SETKNOWSPLAYER", [this](DaedalusVm& v) {
        DaedalusInstance* player = v.pop_instance();
        const uint32_t actor = actor_of(v.pop_instance());
        if (actor != kNone && player) knows_player_.insert(actor);
    });
    vm.register_external("NPC_KNOWSPLAYER", [this](DaedalusVm& v) {
        DaedalusInstance* player = v.pop_instance();
        const uint32_t actor = actor_of(v.pop_instance());
        v.push_int(actor != kNone && player && knows_player_.count(actor) ? 1 : 0);
    });
    vm.register_external("WLD_ASSIGNROOMTONPC", [this](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        const std::string name = to_upper_ascii(v.pop_string());
        if (!npc || npc->symbol >= script_->symbols.size()) return;
        room_owners_[name] = script_->symbols[npc->symbol].name;
    });
    vm.register_external("WLD_GETPLAYERPORTALOWNER", [this](DaedalusVm& v) {
        DaedalusInstance* owner = nullptr;
        if (hero_sector_ >= 0 && size_t(hero_sector_) < sectors_.size()) {
            const auto room = room_owners_.find(sectors_[size_t(hero_sector_)]);
            if (room != room_owners_.end()) {
                for (const Agent& agent : agents_) {
                    if (!agent.self || !agent.active || agent.removed || agent.self->symbol >= script_->symbols.size()) continue;
                    if (script_->symbols[agent.self->symbol].name != room->second) continue;
                    owner = agent.self;
                    break;
                }
            }
        }
        v.push_instance(owner);
    });
    vm.register_external("WLD_SETOBJECTROUTINE", [this](DaedalusVm& v) {
        ObjectRoutine routine;
        routine.state = v.pop_int();
        routine.vob = to_upper_ascii(v.pop_string());
        const int32_t minute = v.pop_int();
        const int32_t hour = v.pop_int();
        routine.minutes = hour * 60 + minute;
        insert_object_routine(routine);
    });
}

}
