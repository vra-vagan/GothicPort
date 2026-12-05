#include "gp/npc_ai.h"

#include "gp/daedalus.h"
#include "gp/mob.h"

#include <algorithm>
#include <cmath>

namespace gp {

void NpcSimulation::mod_rules_setup() {
    auto has = [&](const char* name) { return script_->index_of(name) >= 0; };
    mod_ = ModRules{};
    mod_.damage = has("ONDAMAGE_HOOK") && has("ONDAMAGESCRIPT_HOOK");
    mod_.keep_important = has("OCNPC__CHANGEATTRIBUTE_HOOK");
    mod_.finish_important = has("EV_FINISHINGMOVE_HOOK");
    mod_.keep_hand_items = has("OCNPC__DROPUNCONSCIOUS_HOOK");
    mod_.refuse_important_drop = has("OCNPC__EVDROPVOB_HOOK");
    mod_.refuse_important_sale = has("ITEMIMPORTANTFLAG_CHECKSELLINGITEMS");
    mod_.item_taken = has("OCNPCINVENTORY__INSERT_HOOK") && has("B_ONITEMTAKEN");
    mod_.lock_inventory = has("LOCKINVENTORY");
    mod_.next_enemy = has("OCNPC__GETNEXTENEMY_REPLACEHOOK");
    mod_.dive_take = has("OCAIHUMAN__PC_DIVING_HOOK");
    mod_.music_zone = has("ONZONEMUSICCHANGEDHOOK");
    mod_.camera_flags = has("ZCCSCAMERA__ONTRIGGER_HOOK") && has("OCAIHUMAN__MOVING_REPLACECHECKINGGLOBALCUTSCENE");
    if (has("ENABLESAVEGAME") && has("ENABLELOADGAME")) {
        vm_->override_function("ENABLESAVEGAME", [this](DaedalusVm& v) { mod_.save_disabled = v.pop_int() == 0; });
        vm_->override_function("ENABLELOADGAME", [this](DaedalusVm& v) { mod_.load_disabled = v.pop_int() == 0; });
    }
    mod_.best_weapons_skip_immortal = has("_FIXEQUIPBESTWEAPONS");
    mod_.npc_flag_immortal = constant("NPC_FLAG_IMMORTAL", 2);
    mod_.hide_party_focus = has("HIDEFOCUSFORPARTYMEMBERS_UPDATESTATUSREPLACEHOOK4");
    mod_.picklock_focus = has("SPELL_PICKLOCK_FOCUS");
    mod_.picklock_prio = has("SPELL_PICKLOCK_PRIO");
    mod_.picklock_spell = constant("SPL_PICKLOCK", 103);
    if (mod_.picklock_focus && has("SPELL_LOGIC_PICKLOCK")) {
        vm_->override_function("SPELL_LOGIC_PICKLOCK", [this](DaedalusVm& v) {
            const int32_t invested = v.pop_int();
            v.push_int(mod_picklock_logic(invested));
        });
    }
    mod_.npc_flag_important = constant("NPC_FLAG_IMPORTANT", 8);
    mod_.item_important = constant("ITEM_IMPORTANT", 134217728);
    if (mod_.item_taken && population_.hero < population_.npcs.size()) {
        population_.npcs[population_.hero].inventory.set_insert_hook(
            [this](int32_t item, int32_t) { mod_item_inserted(item); });
    }
}

void NpcSimulation::mod_lock_setup() {
    auto has = [&](const char* name) { return script_->index_of(name) >= 0; };
    const std::shared_ptr<NpcSimulation*> self = self_;
    auto length = [self](const std::string& text) -> int32_t {
        if (!*self) return int32_t(text.size());
        return std::max(0, (*self)->call_with_string("GETPICKLOCKSTRLEN", text));
    };
    const bool counts = has("GETPICKLOCKSTRLEN");
    if (counts && has("HANDLE_SETPROPERPICKLOCKSTRLEN")) {
        mob_scene_->set_pick_length([length](const std::string& text) { return size_t(length(text)); });
    }
    if (counts && has("HANDLE_CANOPEN")) {
        std::string message;
        const int32_t symbol = script_->index_of("PRINT_PICKLOCK_AUTOMATIC");
        if (symbol >= 0 && !script_->symbols[size_t(symbol)].strings.empty()) {
            message = script_->symbols[size_t(symbol)].strings[0];
        }
        mob_scene_->set_auto_open([self, length, message](const std::string& text) {
            if (!*self || length(text) != 0) return false;
            DaedalusVm& vm = *(*self)->vm_;
            const size_t depth = vm.stack_size();
            vm.push_string(message);
            vm.call("PRINT");
            vm.truncate_stack(depth);
            vm.clear_error();
            return true;
        });
    }
    if (has("HANDLE_RANDOMIZEPICKLOCKS") && has("RANDOMIZEPICKLOCKS_SUB")) {
        mob_scene_->randomize_pick_locks([this](int32_t range) {
            const size_t depth = vm_->stack_size();
            vm_->push_int(range);
            int32_t value = 0;
            if (vm_->call("HLP_RANDOM") && vm_->stack_size() > depth) value = vm_->pop_int();
            vm_->truncate_stack(depth);
            return value;
        });
    }
}

bool NpcSimulation::hero_focus_hidden(uint32_t actor) const {
    if (!mod_.hide_party_focus || !hero_ || hero_->weapon() == WeaponMode::None) return false;
    DaedalusInstance* npc = actor < scene_.actors.size() ? instance_of_actor(actor) : nullptr;
    return npc && vm_->get_int(*npc, "C_NPC.AIVAR", 15) != 0;
}

bool NpcSimulation::mod_skips_enemy(const Agent& agent, uint32_t other) const {
    if (!mod_.next_enemy) return false;
    DaedalusInstance* npc = instance_of_actor(other);
    if (agent.self && npc && vm_->get_int(*agent.self, "C_NPC.AIVAR", 15) == 1 && vm_->get_int(*npc, "C_NPC.AIVAR", 15) == 1) {
        return true;
    }
    return !can_see(agent.actor, other, false);
}

bool NpcSimulation::mod_lockable_locked(uint32_t vob) const {
    if (!mob_scene_ || vob == kNoItem) return false;
    const int32_t index = mob_scene_->find_by_vob(vob);
    if (index < 0) return false;
    const gp::Mob& mob = mob_scene_->mobs()[size_t(index)];
    return (mob.kind == MobKind::Door || mob.kind == MobKind::Container) && mob.locked;
}

int32_t NpcSimulation::mod_picklock_logic(int32_t mana_invested) {
    const int32_t receive_invest = constant("SPL_RECEIVEINVEST", 1);
    const int32_t send_cast = constant("SPL_SENDCAST", 2);
    const int32_t send_stop = constant("SPL_SENDSTOP", 3);
    const int32_t next_level = constant("SPL_NEXTLEVEL", 4);
    const int32_t cost = constant("SPL_COST_PICKLOCK", 1);
    DaedalusInstance* self = vm_->global_instance("SELF");
    const uint32_t caster = self ? actor_of(self) : kNone;
    auto text = [&](const char* name) {
        const int32_t symbol = script_->index_of(name);
        return symbol >= 0 && !script_->symbols[size_t(symbol)].strings.empty() ? script_->symbols[size_t(symbol)].strings[0]
                                                                                : std::string();
    };
    auto run = [&](const char* function, std::initializer_list<std::string> strings, bool with_self) {
        const size_t depth = vm_->stack_size();
        if (with_self) vm_->push_instance(self);
        for (const std::string& value : strings) vm_->push_string(value);
        int32_t result = 0;
        if (vm_->call(function) && vm_->stack_size() > depth) result = vm_->pop_int();
        vm_->truncate_stack(depth);
        vm_->clear_error();
        return result;
    };
    const int32_t level = self ? run("NPC_GETACTIVESPELLLEVEL", {}, true) : 0;
    const uint32_t focus = caster == hero_actor_ && caster != kNone ? hero_focus_mob_ : kNoItem;
    const int32_t index = focus != kNoItem && mob_scene_ ? mob_scene_->find_by_vob(focus) : -1;
    gp::Mob* mob = nullptr;
    if (index >= 0) {
        gp::Mob& candidate = mob_scene_->mobs()[size_t(index)];
        if (candidate.kind == MobKind::Door || candidate.kind == MobKind::Container) mob = &candidate;
    }
    const int32_t mana = self ? vm_->get_int(*self, "C_NPC.ATTRIBUTE", AttrMana) : 0;
    if (level <= (gothic1_ ? 2 : 1)) {
        if (!mob || !mob->locked) return send_stop;
        if (mob->pick_lock_str.empty()) {
            run("PRINT", {text("PRINT_NEVEROPEN")}, false);
            return send_stop;
        }
        if (mana < cost) return send_stop;
        mod_.picklock_mob = int32_t(focus);
        mod_.picklock_part = mob->pick_progress > 0;
        return next_level;
    }
    if (cost != 0 && mana_invested % cost != 0) return receive_invest;
    if (!mob || int32_t(focus) != mod_.picklock_mob) return send_stop;
    mob_used(caster, uint32_t(index));
    const size_t total = mob->pick_lock_str.size();
    mob->pick_progress += 1;
    if (mob->pick_progress >= total) {
        mob->locked = false;
        run("PRINT", {text("PRINT_PICKLOCK_UNLOCK")}, false);
        run("SND_PLAY3D", {"PICKLOCK_SUCCESS"}, true);
        run("SND_PLAY", {"MFX_PICKLOCK_CAST"}, false);
        if (!gothic1_) vm_->set_int(*self, "C_NPC.ATTRIBUTE", mana - 1, AttrMana);
        if (mod_.picklock_part) run("GAMESERVICES_UNLOCKACHIEVEMENT", {text("ACH_34")}, false);
        return send_cast;
    }
    run("SND_PLAY3D", {"PICKLOCK_SUCCESS"}, true);
    const int32_t span = int32_t(std::lround(float(constant("SPL_TIME_PICKLOCK", 1000)) / float(std::max(cost, 1))));
    const size_t depth = vm_->stack_size();
    vm_->push_int(span);
    int32_t step = 0;
    if (vm_->call("HLP_RANDOM") && vm_->stack_size() > depth) step = vm_->pop_int();
    vm_->truncate_stack(depth);
    step += 80;
    const auto book = books_.find(caster);
    if (book != books_.end()) {
        for (Spell& spell : book->second.spells) {
            if (spell.id == mod_.picklock_spell) spell.time_per_mana = float(step);
        }
    }
    return receive_invest;
}

int32_t NpcSimulation::call_with_string(const char* function, const std::string& argument) {
    const int32_t symbol = script_->index_of(function);
    if (symbol < 0) return 0;
    const size_t depth = vm_->stack_size();
    vm_->push_string(argument);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(uint32_t(symbol)) && vm_->stack_size() > depth) result = vm_->pop_int();
    vm_->truncate_stack(depth);
    vm_->clear_error();
    return result;
}

int32_t NpcSimulation::call_with_instance(const char* function, DaedalusInstance* argument) {
    const int32_t symbol = script_->index_of(function);
    if (symbol < 0) return 0;
    const size_t depth = vm_->stack_size();
    vm_->push_instance(argument);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(uint32_t(symbol)) && vm_->stack_size() > depth) result = vm_->pop_int();
    vm_->truncate_stack(depth);
    vm_->clear_error();
    return result;
}

void NpcSimulation::mod_player_damage(Attack& attack, Fighter& victim) {
    if (!mod_.damage) return;
    DaedalusInstance* player = player_instance();
    const ItemDef* weapon = player ? readied_weapon(player) : nullptr;
    const int32_t dam_magic = 1 << DamageMagic;
    const bool ranged = attack.mode == WeaponMode::Bow || attack.mode == WeaponMode::Crossbow;
    const bool melee = attack.mode == WeaponMode::Melee1H || attack.mode == WeaponMode::Melee2H;
    if (ranged || (melee && weapon && weapon->damage_type == dam_magic)) attack.dont_kill = true;
    if (attack.spell) {
        const int32_t rings = vm_->global_int("RESERVED_VAR_INT_05");
        if (rings >= 1) {
            attack.total += float(5 * rings);
            attack.damage[DamageMagic] += 5 * rings;
        }
    }
    if (!weapon || weapon->weight <= 0) return;
    int32_t index = -1;
    if (weapon->damage_type == (1 << DamageBlunt)) index = DamageBlunt;
    if (weapon->damage_type == (1 << DamageEdge)) index = DamageEdge;
    if (weapon->damage_type == (1 << DamagePoint)) index = DamagePoint;
    if (weapon->damage_type == dam_magic) index = DamageMagic;
    if (index < 0) return;
    int32_t& protection = victim.protection[size_t(index)];
    protection = weapon->weight > protection ? 0 : protection - weapon->weight;
}

int32_t NpcSimulation::mod_hitpoints_change(DaedalusInstance* npc, int32_t change) const {
    if (!mod_.keep_important || !npc) return change;
    if ((vm_->get_int(*npc, "C_NPC.FLAGS") & mod_.npc_flag_important) == 0) return change;
    const int32_t hitpoints = vm_->get_int(*npc, "C_NPC.ATTRIBUTE", AttrHitpoints);
    return hitpoints + change <= 0 ? 1 - hitpoints : change;
}

bool NpcSimulation::mod_keeps_hand_items(DaedalusInstance* npc) {
    if (!mod_.keep_hand_items || !npc) return false;
    const bool arena = vm_->get_int(*npc, "C_NPC.AIVAR", 45) == constant("AF_RUNNING", 1);
    const bool q205 = call_with_instance("Q205_ONDROPUNCONSCIOUS", npc) != 0;
    const bool q306 = call_with_instance("Q306_ONDROPUNCONSCIOUS", npc) != 0;
    return arena || q205 || q306;
}

bool NpcSimulation::mod_blocks_finish(uint32_t target) {
    if (!mod_.finish_important) return false;
    for (Agent& other : agents_) {
        if (other.actor != target) continue;
        if (other.dead || !other.unconscious || !other.self) return false;
        if ((vm_->get_int(*other.self, "C_NPC.FLAGS") & mod_.npc_flag_important) == 0) return false;
        Message no;
        no.kind = Ai::PlayAni;
        no.text = "T_NO";
        no.id = ++message_serial_;
        hero_queue_.push_back(std::move(no));
        other.state_time += 2137.0f;
        return true;
    }
    return false;
}

void NpcSimulation::mod_item_inserted(int32_t item) {
    if (!mod_.item_taken) return;
    DaedalusInstance* instance = item_instance(item);
    if (!instance) return;
    call_with_instance("B_ONITEMTAKEN", instance);
}

bool NpcSimulation::mod_refuses_drop(int32_t item) {
    if (!mod_.refuse_important_drop) return false;
    const ItemDef* def = catalog_ ? catalog_->def(item) : nullptr;
    if (!def || (def->flags & mod_.item_important) != mod_.item_important) return false;
    if (hero_ && hero_actor_ != kNoHero) hero_->script_animation(scene_.actors[hero_actor_], "T_NO");
    return true;
}

bool NpcSimulation::mod_refuses_sale(int32_t item) {
    if (!mod_.refuse_important_sale) return false;
    const ItemDef* def = catalog_ ? catalog_->def(item) : nullptr;
    if (!def || (def->flags & mod_.item_important) != mod_.item_important) return false;
    if (hero_ && hero_actor_ != kNoHero) hero_->script_animation(scene_.actors[hero_actor_], "T_CANNOTTAKE");
    return true;
}

void NpcSimulation::mod_music_zone_changed(const std::string& theme) {
    if (!mod_.music_zone) return;
    vm_->set_global_string("CURRENTMUSICZONE", theme);
    if (vm_->global_int("SQ504_JOINEDWATERCIRCLE") != 0) call_with_string("B_WATERCIRCLECHECK", theme);
    if (vm_->global_int("NOLOCATIONENTRYCHECK") == 0) call_with_string("B_LOCATIONENTRYCHECK", theme);
    call_with_string("UPDATESCALINGFACTOR", theme);
}

void NpcSimulation::mod_camera_trigger(int32_t vob, bool on) {
    if (!mod_.camera_flags) return;
    auto call_hero = [&](const char* function, bool with_int, int32_t value) {
        DaedalusInstance* hero = vm_->global_instance("HERO");
        const size_t depth = vm_->stack_size();
        vm_->push_instance(hero);
        if (with_int) vm_->push_int(value);
        int32_t result = 0;
        if (vm_->call(function) && vm_->stack_size() > depth) result = vm_->pop_int();
        vm_->truncate_stack(depth);
        vm_->clear_error();
        return result;
    };
    auto enable = [&](int32_t value) {
        const size_t depth = vm_->stack_size();
        vm_->push_int(value);
        vm_->call("ENABLELOADSAVEGAME");
        vm_->truncate_stack(depth);
        vm_->clear_error();
    };
    if (!on) {
        if (vob != mod_.camera_vob) return;
        vm_->set_global_int("ISINCAMERA", 0);
        enable(1);
        mod_.camera_vob = -1;
        return;
    }
    const int32_t level = vm_->global_int("CURRENTLEVEL");
    if (level != constant("ARCHOLOS_VOLFZACKE_ZEN", 11) && level != constant("ARCHOLOS_ENDGAME_ZEN", 9) &&
        vm_->global_int("RESERVED_VAR_INT_13") != 1) {
        for (Agent& agent : agents_) {
            if (agent.summoned && agent.self) vm_->set_int(*agent.self, "C_NPC.ATTRIBUTE", 0, AttrHitpoints);
        }
        if (call_hero("NPC_HASREADIEDWEAPON", false, 0) != 0) call_hero("AI_REMOVEWEAPON", false, 0);
        if (call_hero("NPC_GETACTIVESPELL", false, 0) != -1) call_hero("AI_UNREADYSPELL", false, 0);
    }
    vm_->set_global_int("ISINCAMERA", 1);
    enable(0);
    mod_.camera_vob = vob;
}

bool NpcSimulation::mod_camera_lock() const {
    if (!mod_.camera_flags) return false;
    return vm_->global_int("ISINCAMERA") != 0 || vm_->global_int("ISINFINALBOARDS") != 0;
}

void NpcSimulation::mod_dive_taken(const std::string& name) {
    const int32_t symbol = script_->index_of("PRINT_ADDON_ERHALTEN");
    const std::string suffix =
        symbol >= 0 && !script_->symbols[size_t(symbol)].strings.empty() ? script_->symbols[size_t(symbol)].strings[0] : "";
    const size_t depth = vm_->stack_size();
    vm_->push_string(name + suffix);
    vm_->call("PRINTS");
    vm_->truncate_stack(depth);
    vm_->clear_error();
}

bool NpcSimulation::mod_inventory_locked() const {
    if (!mod_.lock_inventory) return false;
    return vm_->global_int("PLAYERFISTFIGHT") == 1 || vm_->global_int("PLAYERLOCKINVENTORY") == 1;
}

}
