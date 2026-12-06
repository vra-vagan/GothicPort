#include "gp/population.h"
#include "gp/script_libraries.h"

#include "gp/game_state.h"
#include "gp/item.h"
#include "gp/light.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace gp {

namespace {

constexpr int kMinutesPerDay = 24 * 60;
constexpr int32_t kNpcDefaultDamageType = 2;

std::string strip_extension(const std::string& name) {
    std::string out = to_upper_ascii(name);
    const auto dot = out.rfind('.');
    if (dot != std::string::npos) {
        out.resize(dot);
    }
    return out;
}

bool in_range(int minutes, int start, int stop) {
    if (start == stop) return true;
    if (start < stop) return minutes >= start && minutes < stop;
    return minutes >= start || minutes < stop;
}

Npc* npc_of(DaedalusInstance* instance) { return instance ? static_cast<Npc*>(instance->user) : nullptr; }

struct Point {
    Vec3 position;
    Vec3 direction{0, 0, 1};
};

}

bool populate_world(const DaedalusScript& script, const std::string& world_file, Population& population) {
    DaedalusVm vm(script);
    const bool ok = populate_world(vm, world_file, population);
    for (Npc& npc : population.npcs) npc.script_instance = nullptr;
    return ok;
}

std::vector<OverlayChange> talent_skill_overlays(const std::string& model, int32_t talent, int32_t old_skill,
                                                 int32_t new_skill) {
    std::vector<OverlayChange> changes;
    if (new_skill == old_skill) return changes;
    if (talent == kTalentAcrobatic) {
        changes.push_back(OverlayChange{"HUMANS_ACROBATIC", new_skill > old_skill});
        return changes;
    }
    if (new_skill < old_skill) return changes;
    const char* weapon = talent == 1 ? "1HS" : talent == 2 ? "2HS" : talent == 3 ? "BOW" : talent == 4 ? "CBOW" : nullptr;
    if (!weapon) return changes;
    std::string base = to_upper_ascii(model);
    if (const size_t dot = base.rfind('.'); dot != std::string::npos) base.resize(dot);
    if (base.empty()) base = "HUMANS";
    if (new_skill > 1) changes.push_back(OverlayChange{base + "_" + weapon + "T" + std::to_string(new_skill - 1), false});
    if (new_skill > 0) changes.push_back(OverlayChange{base + "_" + weapon + "T" + std::to_string(new_skill), true});
    return changes;
}

void apply_overlay_changes(NpcVisual& visual, const std::vector<OverlayChange>& changes) {
    for (const OverlayChange& change : changes) {
        auto& list = visual.overlays;
        const auto found = std::find(list.begin(), list.end(), change.name);
        if (change.add && found == list.end()) list.push_back(change.name);
        if (!change.add && found != list.end()) list.erase(found);
    }
}

bool populate_world(DaedalusVm& vm, const std::string& world_file, Population& population) {
    return populate_world(vm, world_file, population, PopulateOptions{});
}

bool populate_world(DaedalusVm& vm, const std::string& world_file, Population& population, const PopulateOptions& options) {
    const DaedalusScript& script = vm.script();
    if (options.vfs) vm.libraries().set_vfs(options.vfs);
    if (!options.game_dir.empty()) vm.libraries().set_game_dir(options.game_dir);
    if (options.globals) restore_int_globals(vm, *options.globals);
    population.hero_start = to_upper_ascii(options.hero_start);
    const size_t world_slash = world_file.find_last_of("/\\");
    population.world =
        to_upper_ascii(strip_extension(world_slash == std::string::npos ? world_file : world_file.substr(world_slash + 1)));
    uint32_t random_state = 12345;
    const int minutes = 10 * 60;

    auto constant = [&](const char* name) {
        const int32_t symbol = script.index_of(name);
        return symbol >= 0 && !script.symbols[symbol].words.empty() ? script.symbols[symbol].words[0] : 0;
    };
    auto catalog = std::make_shared<ItemCatalog>(vm);

    auto equip = [&](DaedalusVm& v, bool create) {
        const int32_t item = v.pop_int();
        Npc* npc = npc_of(v.pop_instance());
        if (!npc) return;
        const ItemDef* def = catalog->def(item);
        if (!def) return;
        if (create) npc->inventory.add(item, 1);
        npc->inventory.equip(*catalog, item);
        apply_equip_visual(*def, npc->visual);
    };
    vm.register_external("AI_EQUIPARMOR", [equip](DaedalusVm& v) { equip(v, false); });
    vm.register_external("EQUIPITEM", [equip](DaedalusVm& v) { equip(v, true); });
    auto create_items = [&](DaedalusVm& v, bool with_amount) {
        const int32_t amount = with_amount ? v.pop_int() : 1;
        const int32_t item = v.pop_int();
        Npc* npc = npc_of(v.pop_instance());
        if (npc && catalog->def(item)) {
            npc->inventory.add(item, amount);
            if (!with_amount) v.set_global_instance("ITEM", v.instance_of(uint32_t(item)));
        }
    };
    vm.register_external("CREATEINVITEM", [&](DaedalusVm& v) { create_items(v, false); });
    vm.register_external("CREATEINVITEMS", [&](DaedalusVm& v) { create_items(v, true); });
    auto remove_items = [&](DaedalusVm& v, bool with_amount) {
        const int32_t amount = with_amount ? v.pop_int() : 1;
        const int32_t item = v.pop_int();
        Npc* npc = npc_of(v.pop_instance());
        v.push_int(npc && npc->inventory.remove(item, amount) > 0);
    };
    vm.register_external("NPC_REMOVEINVITEM", [&](DaedalusVm& v) { remove_items(v, false); });
    vm.register_external("NPC_REMOVEINVITEMS", [&](DaedalusVm& v) { remove_items(v, true); });
    vm.register_external("NPC_HASITEMS", [&](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        const Npc* npc = npc_of(v.pop_instance());
        v.push_int(npc ? npc->inventory.count(item) : 0);
    });
    vm.register_external("WLD_INSERTITEM", [&](DaedalusVm& v) {
        std::string spawn = v.pop_string();
        const int32_t item = v.pop_int();
        const ItemDef* def = catalog->def(item);
        if (!def || def->visual.empty()) return;
        WorldItem world_item;
        world_item.visual = def->visual;
        world_item.spawnpoint = to_upper_ascii(spawn);
        world_item.name = def->name;
        world_item.instance = item;
        population.items.push_back(std::move(world_item));
    });
    auto insert_npc = [&](int32_t instance, std::string spawn) {
        if (instance < 0 || static_cast<size_t>(instance) >= script.symbols.size()) {
            return;
        }
        population.npcs.emplace_back();
        construct_npc(vm, static_cast<uint32_t>(instance), spawn, population.npcs.back());
    };
    vm.register_external("WLD_INSERTNPC", [&](DaedalusVm& v) {
        std::string spawn = v.pop_string();
        insert_npc(v.pop_int(), std::move(spawn));
    });
    register_npc_visual_externals(vm, catalog);
    vm.register_external("HLP_RANDOM", [&](DaedalusVm& v) {
        const int32_t bound = v.pop_int();
        random_state = random_state * 1103515245u + 12345u;
        v.push_int(bound > 0 ? static_cast<int32_t>((random_state >> 8) % static_cast<uint32_t>(bound)) : 0);
    });
    vm.register_external("HLP_GETNPC", [](DaedalusVm& v) {
        const int32_t symbol = v.pop_int();
        v.push_instance(symbol >= 0 ? v.instance_of(static_cast<uint32_t>(symbol)) : nullptr);
    });
    vm.register_external("HLP_ISVALIDNPC", [](DaedalusVm& v) { v.push_int(v.pop_instance() != nullptr); });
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
    vm.register_external("WLD_ISTIME", [&](DaedalusVm& v) {
        const int32_t stop_minute = v.pop_int();
        const int32_t stop_hour = v.pop_int();
        const int32_t start_minute = v.pop_int();
        const int32_t start_hour = v.pop_int();
        v.push_int(world_time_between(float(minutes), start_hour * 60 + start_minute, stop_hour * 60 + stop_minute));
    });
    vm.register_external("NPC_SETTOFISTMODE", [](DaedalusVm& v) {
        if (Npc* npc = npc_of(v.pop_instance())) npc->fist_mode = true;
    });
    vm.register_external("NPC_SETTOFIGHTMODE", [](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        if (Npc* npc = npc_of(v.pop_instance())) npc->fight_item = item;
    });

    if (options.startup && script.index_of("STARTUP_GLOBAL") >= 0) vm.call("STARTUP_GLOBAL");
    auto load_talent = [&](DaedalusVm& v, bool skill) {
        const int32_t value = v.pop_int();
        const int32_t talent = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        if (npc) population.talents.push_back(LoadTalent{npc, talent, value, skill});
    };
    vm.register_external("NPC_SETTALENTSKILL", [load_talent](DaedalusVm& v) { load_talent(v, true); });
    vm.register_external("NPC_SETTALENTVALUE", [load_talent](DaedalusVm& v) { load_talent(v, false); });
    vm.register_external("PLAYVIDEO", [&](DaedalusVm& v) {
        population.videos.push_back(LoadVideo{v.pop_string(), false, false});
        v.push_int(1);
    });
    vm.register_external("PLAYVIDEOEX", [&](DaedalusVm& v) {
        const bool exit_session = v.pop_int() != 0;
        const bool screen_blend = v.pop_int() != 0;
        population.videos.push_back(LoadVideo{v.pop_string(), screen_blend, exit_session});
        v.push_int(1);
    });
    vm.register_external("INTRODUCECHAPTER", [&](DaedalusVm& v) {
        LoadChapter chapter;
        chapter.wait_ms = v.pop_int();
        chapter.sound = v.pop_string();
        chapter.texture = v.pop_string();
        chapter.subtitle = v.pop_string();
        chapter.title = v.pop_string();
        population.chapters.push_back(std::move(chapter));
    });
    vm.register_external("WLD_SETMOBROUTINE", [&](DaedalusVm& v) {
        MobRoutine routine;
        routine.state = v.pop_int();
        routine.scheme = to_upper_ascii(v.pop_string());
        const int32_t minute = v.pop_int();
        const int32_t hour = v.pop_int();
        routine.minutes = hour * 60 + minute;
        population.mob_routines.push_back(std::move(routine));
    });
    vm.register_external("WLD_SETOBJECTROUTINE", [&](DaedalusVm& v) {
        ObjectRoutine routine;
        routine.state = v.pop_int();
        routine.vob = to_upper_ascii(v.pop_string());
        const int32_t minute = v.pop_int();
        const int32_t hour = v.pop_int();
        routine.minutes = hour * 60 + minute;
        population.object_routines.push_back(std::move(routine));
    });
    vm.register_external("WLD_ASSIGNROOMTONPC", [&](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        const std::string name = to_upper_ascii(v.pop_string());
        if (!npc || npc->symbol >= script.symbols.size()) return;
        population.room_owners.push_back(RoomOwner{name, script.symbols[npc->symbol].name});
    });
    vm.register_external("WLD_ASSIGNROOMTOGUILD", [&](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        const std::string name = to_upper_ascii(v.pop_string());
        for (RoomAssignment& room : population.rooms) {
            if (room.name != name) continue;
            room.guild = guild;
            return;
        }
        population.rooms.push_back(RoomAssignment{name, guild});
    });
    const std::string startup = "STARTUP_" + strip_extension(world_file);
    const bool ok = !options.startup || vm.call(startup);
    auto restore_talents = [&](const NpcRecord& record, const Npc& npc) {
        for (size_t t = 0; t < kSavedTalents; ++t) {
            if (record.skills[t] != 0) population.talents.push_back(LoadTalent{npc.script_instance, int32_t(t), record.skills[t], true});
            if (record.values[t] != 0) population.talents.push_back(LoadTalent{npc.script_instance, int32_t(t), record.values[t], false});
        }
    };
    if (options.world) {
        for (const NpcRecord& record : options.world->npcs) {
            if (record.symbol < 0 || size_t(record.symbol) >= script.symbols.size()) continue;
            population.npcs.emplace_back();
            Npc& npc = population.npcs.back();
            construct_npc(vm, uint32_t(record.symbol), "", npc);
            const int32_t built_routine = npc.script_instance ? vm.get_int(*npc.script_instance, "C_NPC.DAILY_ROUTINE") : 0;
            apply_npc(record, npc);
            restore_npc_state(vm, record, npc, built_routine);
            restore_talents(record, npc);
            const float forward = record.forward.x * record.forward.x + record.forward.z * record.forward.z;
            const bool state_driven = npc.routine.empty() && npc.start_state > 0;
            const bool reentry = !options.hero_placed && !record.dead && !state_driven;
            if (forward > 0.0f && !reentry) {
                npc.placed = true;
                npc.placed_position = record.position;
                npc.placed_forward = record.forward;
            }
        }
    }
    const std::string init = "INIT_" + strip_extension(world_file);
    if (ok && script.index_of("INIT_GLOBAL") >= 0) vm.call("INIT_GLOBAL");
    if (ok && script.index_of(init) >= 0) vm.call(init);

    const int32_t hero = script.index_of("PC_HERO");
    if (hero >= 0) {
        population.hero = population.npcs.size();
        insert_npc(hero, "START");
        if (population.npcs.size() != population.hero + 1) population.hero = kNoHero;
        if (population.hero != kNoHero && options.hero) {
            Npc& npc = population.npcs[population.hero];
            const int32_t built_routine = npc.script_instance ? vm.get_int(*npc.script_instance, "C_NPC.DAILY_ROUTINE") : 0;
            apply_npc(*options.hero, npc);
            restore_npc_state(vm, *options.hero, npc, built_routine);
            restore_talents(*options.hero, npc);
            if (options.hero_placed) {
                npc.placed = true;
                npc.placed_position = options.hero->position;
                npc.placed_forward = options.hero->forward;
            }
        }
    }
    population.blood_damage_max = constant("BLOOD_DAMAGE_MAX");
    population.blood_size_divisor = script.index_of("BLOOD_SIZE_DIVISOR") >= 0 ? constant("BLOOD_SIZE_DIVISOR") : 1;
    population.guild_human = constant("GIL_HUMAN");
    population.guild_human_last = constant("GIL_SEPERATOR_HUM");
    const int32_t turn_member = script.index_of("C_GILVALUES.TURN_SPEED");
    const int32_t gil_values = script.index_of("GIL_VALUES");
    if (turn_member >= 0 && gil_values >= 0) {
        if (DaedalusInstance* values = vm.init_instance(static_cast<uint32_t>(gil_values))) {
            const uint32_t count = script.symbols[turn_member].count;
            for (uint32_t i = 0; i < count; ++i) {
                population.turn_speed.push_back(vm.get_int(*values, "C_GILVALUES.TURN_SPEED", i));
                auto value = [&](const char* member) {
                    return script.index_of(member) >= 0 ? float(vm.get_int(*values, member, i)) : 0.0f;
                };
                GuildMovement movement;
                movement.step_height = value("C_GILVALUES.STEP_HEIGHT");
                movement.jump_low = value("C_GILVALUES.JUMPLOW_HEIGHT");
                movement.jump_mid = value("C_GILVALUES.JUMPMID_HEIGHT");
                movement.jump_up = value("C_GILVALUES.JUMPUP_HEIGHT");
                movement.slide_angle = value("C_GILVALUES.SLIDE_ANGLE");
                movement.slide_angle2 = value("C_GILVALUES.SLIDE_ANGLE2");
                movement.fall_down_height = value("C_GILVALUES.FALLDOWN_HEIGHT");
                movement.fall_down_damage = value("C_GILVALUES.FALLDOWN_DAMAGE");
                movement.water_knee = value("C_GILVALUES.WATER_DEPTH_KNEE");
                movement.water_chest = value("C_GILVALUES.WATER_DEPTH_CHEST");
                movement.swim_time = value("C_GILVALUES.SWIM_TIME");
                movement.dive_time = value("C_GILVALUES.DIVE_TIME");
                movement.dive_damage_interval = float(constant("NPC_DAM_DIVE_TIME"));
                movement.turn_speed = value("C_GILVALUES.TURN_SPEED");
                movement.fight_range_base = value("C_GILVALUES.FIGHT_RANGE_BASE");
                movement.fight_range_fist = value("C_GILVALUES.FIGHT_RANGE_FIST");
                movement.fight_range_away = value("C_GILVALUES.FIGHT_RANGE_G");
                movement.fight_range_1hs = value("C_GILVALUES.FIGHT_RANGE_1HS");
                movement.fight_range_1ha = value("C_GILVALUES.FIGHT_RANGE_1HA");
                movement.fight_range_2hs = value("C_GILVALUES.FIGHT_RANGE_2HS");
                movement.fight_range_2ha = value("C_GILVALUES.FIGHT_RANGE_2HA");
                movement.disable_autoroll = value("C_GILVALUES.DISABLE_AUTOROLL");
                movement.climb_heading = value("C_GILVALUES.CLIMB_HEADING_ANGLE");
                movement.climb_horizontal = value("C_GILVALUES.CLIMB_HORIZ_ANGLE");
                movement.climb_ground = value("C_GILVALUES.CLIMB_GROUND_ANGLE");
                movement.gothic1 = script.index_of("C_NPC.HITCHANCE") < 0;
                population.movement.push_back(movement);
                auto text = [&](const char* member) {
                    return script.index_of(member) >= 0 ? to_upper_ascii(vm.get_string(*values, member, i)) : std::string();
                };
                GuildBloodRow blood;
                blood.disabled = int32_t(value("C_GILVALUES.BLOOD_DISABLED"));
                blood.distance = int32_t(value("C_GILVALUES.BLOOD_MAX_DISTANCE"));
                blood.amount = int32_t(value("C_GILVALUES.BLOOD_AMOUNT"));
                blood.flow = int32_t(value("C_GILVALUES.BLOOD_FLOW"));
                blood.emitter = text("C_GILVALUES.BLOOD_EMITTER");
                blood.texture = text("C_GILVALUES.BLOOD_TEXTURE");
                population.blood.push_back(std::move(blood));
            }
        }
    }
    std::unordered_map<const DaedalusInstance*, Npc*> npc_of;
    for (Npc& npc : population.npcs) {
        if (npc.script_instance) npc_of[npc.script_instance] = &npc;
    }
    std::unordered_map<const DaedalusInstance*, std::array<int32_t, 32>> skills;
    for (const LoadTalent& entry : population.talents) {
        if (!entry.skill || entry.talent < 0 || entry.talent >= 32) continue;
        auto [it, inserted] = skills.try_emplace(entry.npc);
        if (inserted) it->second.fill(0);
        const int32_t old_skill = it->second[size_t(entry.talent)];
        it->second[size_t(entry.talent)] = entry.value;
        const auto found = npc_of.find(entry.npc);
        if (found == npc_of.end()) continue;
        Npc& npc = *found->second;
        apply_overlay_changes(npc.visual, talent_skill_overlays(npc.visual.model, entry.talent, old_skill, entry.value));
    }
    population.instructions = vm.instructions_executed();
    population.error = vm.last_error();
    population.stubbed.assign(vm.stubbed_calls().begin(), vm.stubbed_calls().end());
    std::sort(population.stubbed.begin(), population.stubbed.end(),
              [](const auto& a, const auto& b) { return a.second > b.second; });
    vm.clear_externals();
    register_npc_visual_externals(vm, catalog);
    return ok && population.error.empty();
}

void restore_npc_state(DaedalusVm& vm, const NpcRecord& record, Npc& npc, int32_t built_routine) {
    if (!npc.script_instance) return;
    npc.guild = vm.get_int(*npc.script_instance, "C_NPC.GUILD");
    if (record.extended) {
        if (record.has_routine) apply_npc_routine(vm.script(), record, npc);
        return;
    }
    npc.true_guild = npc.guild;
    const int32_t routine = vm.get_int(*npc.script_instance, "C_NPC.DAILY_ROUTINE");
    if (routine == built_routine || routine <= 0 || static_cast<size_t>(routine) >= vm.script().symbols.size()) return;
    npc.routine.clear();
    DaedalusInstance* previous = vm.global_instance("SELF");
    vm.set_global_instance("SELF", npc.script_instance);
    vm.call(static_cast<uint32_t>(routine));
    vm.set_global_instance("SELF", previous);
}

bool world_time_between(float minutes, int start, int stop) {
    float end = float(stop);
    if (stop != start) end -= 1.0f;
    const float begin = float(start);
    return begin <= end ? begin <= minutes && minutes <= end : begin <= minutes || minutes <= end;
}

bool construct_npc(DaedalusVm& vm, uint32_t instance, const std::string& spawn, Npc& npc) {
    const DaedalusScript& script = vm.script();
    if (instance >= script.symbols.size()) return false;
    npc.instance = instance;
    npc.spawnpoint = to_upper_ascii(spawn);
    DaedalusInstance* self = vm.init_instance(npc.instance, &npc, [&vm](DaedalusInstance& fresh) {
        vm.set_int(fresh, "C_NPC.DAMAGETYPE", kNpcDefaultDamageType);
    });
    if (!self) return false;
    npc.name = vm.get_string(*self, "C_NPC.NAME");
    npc.guild = vm.get_int(*self, "C_NPC.GUILD");
    npc.true_guild = npc.guild;
    npc.start_state = vm.get_int(*self, "C_NPC.START_AISTATE");
    npc.script_instance = self;
    vm.set_string(*self, "C_NPC.WP", npc.spawnpoint);
    const int32_t routine = vm.get_int(*self, "C_NPC.DAILY_ROUTINE");
    if (routine > 0 && static_cast<size_t>(routine) < script.symbols.size()) {
        DaedalusInstance* previous = vm.global_instance("SELF");
        vm.set_global_instance("SELF", self);
        vm.call(static_cast<uint32_t>(routine));
        vm.set_global_instance("SELF", previous);
    }
    return true;
}

void register_npc_visual_externals(DaedalusVm& vm, std::shared_ptr<ItemCatalog> catalog) {
    const DaedalusScript& script = vm.script();
    vm.register_external("MDL_SETVISUAL", [](DaedalusVm& v) {
        std::string model = v.pop_string();
        if (Npc* npc = npc_of(v.pop_instance())) npc->visual.model = strip_extension(model);
    });
    vm.register_external("MDL_SETVISUALBODY", [catalog](DaedalusVm& v) {
        const int32_t armor = v.pop_int();
        const int32_t teeth = v.pop_int();
        const int32_t head_texture = v.pop_int();
        std::string head = v.pop_string();
        const int32_t skin = v.pop_int();
        const int32_t body_texture = v.pop_int();
        std::string body = v.pop_string();
        Npc* npc = npc_of(v.pop_instance());
        if (!npc) return;
        npc->visual.body = strip_extension(body);
        npc->visual.head = strip_extension(head);
        npc->visual.body_texture = body_texture;
        npc->visual.head_texture = head_texture;
        npc->visual.skin = skin;
        npc->visual.teeth = teeth;
        ++npc->body_revision;
        const ItemDef* armor_def = catalog->def(armor);
        if (armor_def && !armor_def->visual_change.empty()) {
            npc->visual.armor = strip_extension(armor_def->visual_change);
            npc->inventory.equip(*catalog, armor);
        }
    });
    vm.register_external("MDL_APPLYOVERLAYMDS", [](DaedalusVm& v) {
        const std::string overlay = strip_extension(to_upper_ascii(v.pop_string()));
        if (Npc* npc = npc_of(v.pop_instance())) {
            if (std::find(npc->visual.overlays.begin(), npc->visual.overlays.end(), overlay) ==
                npc->visual.overlays.end()) {
                npc->visual.overlays.push_back(overlay);
            }
        }
    });
    vm.register_external("MDL_SETMODELSCALE", [](DaedalusVm& v) {
        const float z = v.pop_float();
        const float y = v.pop_float();
        const float x = v.pop_float();
        if (Npc* npc = npc_of(v.pop_instance())) npc->visual.scale = Vec3{x, y, z};
    });
    vm.register_external("MDL_APPLYRANDOMFACEANI", [](DaedalusVm& v) {
        NpcVisual::FaceRandom random;
        random.probability = v.pop_float();
        random.max_variation = v.pop_float();
        random.max = v.pop_float();
        random.min_variation = v.pop_float();
        random.min = v.pop_float();
        random.name = to_upper_ascii(v.pop_string());
        if (Npc* npc = npc_of(v.pop_instance())) npc->visual.face_randoms.push_back(std::move(random));
    });
    vm.register_external("MDL_SETMODELFATNESS", [](DaedalusVm& v) {
        const float fatness = v.pop_float();
        if (Npc* npc = npc_of(v.pop_instance())) npc->visual.fatness = fatness;
    });
    vm.register_external("TA_MIN", [&script](DaedalusVm& v) {
        std::string waypoint = v.pop_string();
        const int32_t state = v.pop_int();
        const int32_t stop_minute = v.pop_int();
        const int32_t stop_hour = v.pop_int();
        const int32_t start_minute = v.pop_int();
        const int32_t start_hour = v.pop_int();
        if (Npc* npc = npc_of(v.pop_instance())) {
            const std::string state_name = state >= 0 && static_cast<size_t>(state) < script.symbols.size()
                                               ? script.symbols[state].name
                                               : std::string();
            npc->routine.push_back(RoutineEntry{(start_hour * 60 + start_minute) % kMinutesPerDay,
                                                (stop_hour * 60 + stop_minute) % kMinutesPerDay,
                                                to_upper_ascii(waypoint), state_name, state});
        }
    });
}

void apply_equip_visual(const ItemDef& def, NpcVisual& visual) {
    if (!def.visual_change.empty()) {
        visual.armor = strip_extension(def.visual_change);
        return;
    }
    const char* node = nullptr;
    switch (def.kind) {
        case ItemKind::MeleeTwoHanded: node = "ZS_LONGSWORD"; break;
        case ItemKind::MeleeOneHanded: node = "ZS_SWORD"; break;
        case ItemKind::Crossbow: node = "ZS_CROSSBOW"; break;
        case ItemKind::Bow: node = "ZS_BOW"; break;
        default: break;
    }
    if (!node || def.visual.empty()) return;
    for (const auto& [attachment, at] : visual.attachments) {
        if (at == node) return;
    }
    visual.attachments.emplace_back(def.visual, node);
}

void refresh_equipment_visual(ItemCatalog& catalog, Npc& npc) {
    auto& attachments = npc.visual.attachments;
    attachments.erase(std::remove_if(attachments.begin(), attachments.end(),
                                     [](const auto& entry) {
                                         return entry.second == "ZS_SWORD" || entry.second == "ZS_LONGSWORD" ||
                                                entry.second == "ZS_BOW" || entry.second == "ZS_CROSSBOW";
                                     }),
                      attachments.end());
    npc.visual.armor.clear();
    equipment_visuals(catalog, npc);
}

void equipment_visuals(ItemCatalog& catalog, Npc& npc) {
    for (const int32_t item : npc.inventory.equipment()) {
        if (const ItemDef* def = catalog.def(item)) apply_equip_visual(*def, npc.visual);
    }
}

int64_t npc_asset(ActorScene& scene, const Vfs& vfs, const NpcVisual& visual) {
    const std::string body = visual.armor.empty() ? visual.body : visual.armor;
    if (visual.model.empty() || body.empty()) return -1;
    std::string key = visual.model + "|" + body + "|" + visual.head;
    for (const auto& [attachment, node] : visual.attachments) key += "|" + attachment + "@" + node;
    for (const std::string& overlay : visual.overlays) key += "|+" + overlay;
    auto [it, inserted] = scene.npc_assets.try_emplace(key, -1);
    if (inserted) {
        ActorAsset asset;
        std::string family = to_upper_ascii(visual.model);
        for (const std::string& overlay : visual.overlays) family += "|+" + to_upper_ascii(overlay);
        asset.animations = scene.animation_sets[family];
        std::vector<std::shared_ptr<const ModelScript>>& scripts = scene.script_sets[family];
        asset.scripts = scripts;
        if (load_actor_asset(vfs, visual.model, body, visual.head, "", asset, nullptr, visual.attachments,
                             visual.overlays, scene.smooth_meshes)) {
            if (scripts.empty()) scripts = asset.scripts;
            it->second = static_cast<int64_t>(scene.assets.size());
            scene.assets.push_back(std::move(asset));
        }
    }
    return it->second;
}

void dress_npc(ActorScene& scene, const Vfs& vfs, const NpcVisual& visual, Actor& actor) {
    const ActorAsset& asset = scene.assets[actor.asset];
    for (size_t r = 0; r < asset.mesh.ranges.size(); ++r) {
        Material material = asset.mesh.materials[asset.mesh.ranges[r].material];
        std::string varied = to_upper_ascii(material.texture);
        if (asset.mesh.parts[r] == MeshPart::Attachment) {
            varied = to_upper_ascii(material.texture);
        } else if (varied.find("TEETH") != std::string::npos) {
            varied = vary_texture(varied, visual.teeth, -1);
        } else if (asset.mesh.parts[r] == MeshPart::Head) {
            varied = vary_texture(varied, visual.head_texture, visual.skin);
        } else {
            varied = vary_texture(varied, visual.body_texture, visual.skin);
        }
        if (varied != to_upper_ascii(material.texture) && vfs.find(compiled_texture_name(varied))) {
            material.texture = varied;
        }
        actor.materials.push_back(scene.add_material(material));
    }
}

int mob_routine_state(const std::vector<MobRoutine>& routines, const std::string& scheme, float minutes_of_day) {
    const MobRoutine* current = nullptr;
    const MobRoutine* last = nullptr;
    for (const MobRoutine& routine : routines) {
        if (routine.scheme != scheme) continue;
        if (!last || routine.minutes >= last->minutes) last = &routine;
        if (routine.minutes <= minutes_of_day && (!current || routine.minutes >= current->minutes)) current = &routine;
    }
    if (!current) current = last;
    return current ? current->state : -1;
}

namespace {

constexpr float kTimeInfinite = -1000.0f;

bool water_time_allows(float seconds) { return seconds > 0 || seconds == kTimeInfinite; }

}

bool guild_can_swim(const GuildMovement& movement) { return water_time_allows(movement.swim_time); }

bool guild_can_dive(const GuildMovement& movement) { return water_time_allows(movement.dive_time); }

GuildMovement Population::movement_of(const Npc& npc) const {
    int32_t guild = npc.guild;
    if (guild > 0 && guild < guild_human_last) guild = guild_human;
    auto row = [&](int32_t index) {
        return index >= 0 && static_cast<size_t>(index) < movement.size() ? movement[index] : GuildMovement{};
    };
    const GuildMovement own = row(guild);
    return own.step_height > 0 ? own : row(guild_human);
}

GuildBlood Population::blood_of(const Npc& npc) const {
    const int32_t guild = npc.true_guild;
    auto row = [&](int32_t index) -> const GuildBloodRow* {
        return index >= 0 && static_cast<size_t>(index) < blood.size() ? &blood[static_cast<size_t>(index)] : nullptr;
    };
    const GuildBloodRow* own = row(guild);
    const GuildBloodRow* human = guild < guild_human_last ? row(guild_human) : nullptr;
    auto pick = [&](int32_t GuildBloodRow::*field) {
        int32_t value = own ? own->*field : 0;
        if (value == 0 && human) value = human->*field;
        return value;
    };
    auto pick_text = [&](std::string GuildBloodRow::*field) {
        std::string value = own ? own->*field : std::string();
        if (value.empty() && human) value = human->*field;
        return value;
    };
    GuildBlood result;
    result.enabled = pick(&GuildBloodRow::disabled) == 0;
    if (const int32_t distance = pick(&GuildBloodRow::distance)) result.distance = float(distance);
    if (const int32_t amount = pick(&GuildBloodRow::amount)) result.amount = float(amount);
    result.flow = pick(&GuildBloodRow::flow) != 0;
    if (std::string emitter = pick_text(&GuildBloodRow::emitter); !emitter.empty()) result.emitter = std::move(emitter);
    if (std::string texture = pick_text(&GuildBloodRow::texture); !texture.empty()) result.texture = std::move(texture);
    return result;
}

std::vector<std::string> Population::blood_visuals() const {
    const GuildBlood defaults;
    std::vector<std::string> names{defaults.emitter, defaults.texture};
    for (const GuildBloodRow& row : blood) {
        if (!row.emitter.empty()) names.push_back(row.emitter);
        if (!row.texture.empty()) names.push_back(row.texture);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

float Population::turn_speed_of(const Npc& npc) const {
    int32_t guild = npc.guild;
    if (guild > 0 && guild < guild_human_last) guild = guild_human;
    auto value = [&](int32_t index) {
        return index >= 0 && static_cast<size_t>(index) < turn_speed.size() ? turn_speed[index] : 0;
    };
    const int32_t speed = value(guild) > 0 ? value(guild) : value(guild_human);
    return static_cast<float>(speed);
}

namespace {

bool packed_script_current(const std::filesystem::path& file, const VdfArchive& archive, const VdfEntry& entry) {
    std::error_code error;
    if (std::filesystem::file_size(file, error) != entry.size || error) return false;
    const auto cached = std::filesystem::last_write_time(file, error);
    if (error) return false;
    const auto source = std::filesystem::last_write_time(archive.path(), error);
    return !error && cached >= source;
}

std::map<std::string, std::string> unpack_compiled_scripts(const std::string& game_dir) {
    std::map<std::string, std::string> unpacked;
    Vfs vfs;
    if (vfs.mount_game(game_dir) == 0) return unpacked;
    const std::filesystem::path folder = std::filesystem::path(game_dir) / ".gothicport" / "Scripts";
    for (const auto& [name, file] : vfs.index()) {
        const std::string path = to_upper_ascii(file.entry->path);
        if (path.find("SCRIPTS/_COMPILED/") == std::string::npos &&
            path.find("SCRIPTS/CONTENT/CUTSCENE/") == std::string::npos) {
            continue;
        }
        const std::filesystem::path target = folder / name;
        if (!packed_script_current(target, *file.archive, *file.entry)) {
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            const auto bytes = file.archive->data(*file.entry);
            const std::filesystem::path partial = target.string() + ".part";
            {
                std::ofstream out(partial, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                if (!out) continue;
            }
            std::filesystem::rename(partial, target, error);
            if (error) continue;
        }
        unpacked.emplace(name, target.string());
    }
    return unpacked;
}

}

std::string find_packed_script(const std::string& game_dir, const std::string& file_name) {
    static std::mutex mutex;
    static std::map<std::string, std::map<std::string, std::string>> games;
    std::lock_guard<std::mutex> lock(mutex);
    auto game = games.find(game_dir);
    if (game == games.end()) game = games.emplace(game_dir, unpack_compiled_scripts(game_dir)).first;
    const auto script = game->second.find(to_upper_ascii(file_name));
    return script == game->second.end() ? std::string{} : script->second;
}

std::string find_compiled_script(const std::string& game_dir, const std::string& file_name) {
    if (std::string packed = find_packed_script(game_dir, file_name); !packed.empty()) return packed;
    std::string path = game_dir;
    for (const std::string& part : {std::string("_work"), std::string("Data"), std::string("Scripts"),
                                    std::string("_compiled"), file_name}) {
        const auto next = find_child_ci(path, part);
        if (!next) return {};
        path = *next;
    }
    return path;
}

std::vector<Vob> item_vobs(const Population& population, const World& world, size_t* unresolved,
                           std::vector<size_t>* item_indices) {
    std::unordered_map<std::string, Point> points;
    for (const Vob& vob : world.vobs) {
        if (!vob.name.empty()) {
            points.try_emplace(to_upper_ascii(vob.name), Point{vob.transform.position, vob.transform.forward()});
        }
    }
    for (const Waypoint& waypoint : world.waypoints) {
        points.insert_or_assign(waypoint.name, Point{waypoint.position, waypoint.direction});
    }
    std::vector<Vob> vobs;
    size_t missing = 0;
    for (size_t index = 0; index < population.items.size(); ++index) {
        const WorldItem& item = population.items[index];
        const auto point = points.find(item.spawnpoint);
        if (point == points.end()) {
            ++missing;
            continue;
        }
        Vob vob;
        vob.class_name = "oCItem";
        vob.visual = item.visual;
        vob.transform.position = point->second.position;
        vobs.push_back(std::move(vob));
        if (item_indices) item_indices->push_back(index);
    }
    if (unresolved) *unresolved = missing;
    return vobs;
}

const RoutineEntry* active_routine(const Npc& npc, int minutes_of_day) {
    for (const RoutineEntry& entry : npc.routine) {
        if (in_range(minutes_of_day, entry.start, entry.stop)) {
            return &entry;
        }
    }
    return nullptr;
}

void place_npcs(const Population& population, const World& world, const Vfs& vfs, int minutes_of_day,
                ActorScene& scene, PlacementStats* stats, std::vector<size_t>* actor_npcs, const StaticLight* ground) {
    PlacementStats local;
    std::unordered_map<std::string, Point> points;
    for (const Vob& vob : world.vobs) {
        if (!vob.name.empty()) {
            points.try_emplace(to_upper_ascii(vob.name), Point{vob.transform.position, vob.transform.forward()});
        }
    }
    for (const Waypoint& waypoint : world.waypoints) {
        points.insert_or_assign(waypoint.name, Point{waypoint.position, waypoint.direction});
    }

    std::optional<StaticLight> own;
    const StaticLight& light = ground ? *ground : own.emplace(world.mesh);
    uint32_t phase_seed = 7;

    for (size_t npc_index = 0; npc_index < population.npcs.size(); ++npc_index) {
        const Npc& npc = population.npcs[npc_index];
        const NpcVisual& visual = npc.visual;
        const std::string body = visual.armor.empty() ? visual.body : visual.armor;
        if (visual.model.empty() || body.empty()) {
            ++local.missing_visual;
            continue;
        }

        const RoutineEntry* routine = active_routine(npc, minutes_of_day);
        const std::string& target = routine ? routine->waypoint : npc.spawnpoint;
        auto point = points.find(target);
        bool on_routine = routine != nullptr;
        if (point == points.end() && routine) {
            point = points.find(npc.spawnpoint);
            on_routine = false;
        }
        if (point == points.end() && (npc.placed || npc_index == population.hero)) point = points.begin();
        if (point == points.end()) {
            ++local.unresolved;
            continue;
        }

        const int64_t asset_index = npc_asset(scene, vfs, visual);
        if (asset_index < 0) {
            ++local.missing_visual;
            continue;
        }

        Actor actor;
        actor.asset = static_cast<uint32_t>(asset_index);
        actor.scale = visual.scale;
        actor.fatness = visual.fatness;
        phase_seed = phase_seed * 1664525u + 1013904223u;
        actor.phase = float(phase_seed >> 8) / float(1 << 24) * 4.0f;

        Point p = point->second;
        if (npc_index == population.hero && world.start.found) {
            p = Point{world.start.position, world.start.forward};
        }
        if (npc_index == population.hero && !population.hero_start.empty()) {
            const auto start = points.find(population.hero_start);
            if (start != points.end()) p = start->second;
        }
        if (npc.placed) p = Point{npc.placed_position, npc.placed_forward};
        actor.transform.position = p.position;
        const float yaw = std::atan2(p.direction.x, p.direction.z);
        const float c = std::cos(yaw);
        const float s = std::sin(yaw);
        actor.transform.rotation = {c, 0, s, 0, 1, 0, -s, 0, c};
        float ground = 0;
        uint32_t color = kNeutralLight;
        if (light.floor(Vec3{p.position.x, p.position.y + 50.0f, p.position.z}, 400.0f, ground, color)) {
            actor.transform.position.y = ground;
        }
        actor.light = color;

        dress_npc(scene, vfs, visual, actor);

        scene.actors.push_back(std::move(actor));
        if (actor_npcs) actor_npcs->push_back(npc_index);
        ++local.placed;
        on_routine ? ++local.on_routine : ++local.at_spawn;
    }
    if (stats) *stats = local;
}

}
