#include "test.h"

#include "gp/collision.h"
#include "gp/daedalus.h"
#include "gp/hero_world.h"
#include "gp/interaction.h"
#include "gp/light.h"
#include "gp/mapped_file.h"
#include "gp/mob.h"
#include "gp/population.h"
#include "gp/scene.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <unordered_map>

namespace {

gp::Vob plain_mob(const std::string& class_name, const std::string& visual, const gp::Vec3& position) {
    gp::Vob vob;
    vob.class_name = class_name;
    vob.visual = visual;
    vob.transform.position = position;
    vob.mob.edit().present = true;
    vob.mob.edit().interactive = class_name != "oCMOB";
    vob.mob.edit().container = class_name.starts_with("oCMobContainer");
    vob.bbox.min = gp::Vec3{position.x - 50, position.y, position.z - 50};
    vob.bbox.max = gp::Vec3{position.x + 50, position.y + 100, position.z + 50};
    return vob;
}

void put32(std::string& out, uint32_t value) { out.append(reinterpret_cast<const char*>(&value), 4); }

std::string build_string_dat(const std::vector<std::pair<std::string, std::string>>& constants) {
    std::string out(1, char(50));
    put32(out, static_cast<uint32_t>(constants.size()));
    for (uint32_t i = 0; i < constants.size(); ++i) put32(out, i);
    for (const auto& [name, value] : constants) {
        put32(out, 1);
        out += name + "\n";
        put32(out, 0);
        put32(out, 1u | (uint32_t(gp::DaedalusType::String) << 12) | (uint32_t(gp::kDaedalusConst) << 16));
        out.append(20, '\0');
        out += value + "\n";
        put32(out, static_cast<uint32_t>(-1));
    }
    put32(out, 0);
    return out;
}

struct Loaded {
    gp::Vfs vfs;
    gp::World world;
    std::shared_ptr<gp::MappedFile> file;
    std::shared_ptr<gp::DaedalusScript> script;
    std::unique_ptr<gp::DaedalusVm> vm;
    gp::Population population;
    std::unique_ptr<gp::ItemCatalog> catalog;
    gp::ActorScene scene;
    size_t user = gp::kNoHero;
};

bool load_game(const std::string& dir, const std::string& world_file, Loaded& out) {
    if (out.vfs.mount_game(dir) == 0) return false;
    std::string error;
    if (!gp::load_world(out.vfs.read(world_file), out.world, &error)) return false;
    out.file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"), &error);
    if (!out.file) return false;
    out.script = std::make_shared<gp::DaedalusScript>();
    if (!out.script->load(out.file->bytes(), &error)) return false;
    out.vm = std::make_unique<gp::DaedalusVm>(*out.script);
    gp::populate_world(*out.vm, world_file, out.population);
    out.catalog = std::make_unique<gp::ItemCatalog>(*out.vm);
    out.user = out.population.hero;
    for (size_t i = 0; i < out.population.npcs.size() && out.user == gp::kNoHero; ++i) {
        if (gp::to_upper_ascii(out.population.npcs[i].visual.model) == "HUMANS") out.user = i;
    }
    if (out.user == gp::kNoHero) return false;
    const gp::NpcVisual& visual = out.population.npcs[out.user].visual;
    const std::string body = visual.armor.empty() ? visual.body : visual.armor;
    gp::ActorAsset asset;
    if (!gp::load_actor_asset(out.vfs, visual.model, body, visual.head, "", asset, &error, visual.attachments,
                              visual.overlays)) {
        return false;
    }
    out.scene.assets.push_back(std::move(asset));
    gp::Actor actor;
    actor.asset = 0;
    actor.scale = visual.scale;
    out.scene.actors.push_back(actor);
    return true;
}

int32_t pick_mob(const gp::MobScene& mobs, const std::string& scheme, bool locked, bool with_key, bool with_pick,
                 bool with_items) {
    for (size_t index = 0; index < mobs.mobs().size(); ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (mob.scheme != scheme || mob.locked != locked || mob.states <= 0) continue;
        if (with_key != !mob.key_instance.empty()) continue;
        if (with_pick != !mob.pick_lock_str.empty()) continue;
        if (with_items && mob.contains.empty()) continue;
        return static_cast<int32_t>(index);
    }
    return -1;
}

void run_until_idle(gp::MobScene& mobs, uint32_t actor, float limit = 60.0f) {
    const float dt = 1.0f / 60.0f;
    for (float time = 0; time < limit && mobs.busy(actor); time += dt) mobs.update(dt);
}

}

GP_TEST(mob_contains_string_is_split_into_instances_and_counts) {
    const auto list = gp::parse_mob_contains("ITMW_1H_SWORD:2, ITFO_APPLE");
    GP_REQUIRE(list.size() == 2);
    GP_CHECK(list[0].first == "ITMW_1H_SWORD");
    GP_CHECK(list[0].second == 2);
    GP_CHECK(list[1].first == "ITFO_APPLE");
    GP_CHECK(list[1].second == 1);

    const auto messy = gp::parse_mob_contains("  itmi_gold : 35 ,, ItLsTorch:0 ,ItPo_Health_01:3 ");
    GP_REQUIRE(messy.size() == 3);
    GP_CHECK(messy[0].first == "ITMI_GOLD");
    GP_CHECK(messy[0].second == 35);
    GP_CHECK(messy[1].first == "ITLSTORCH");
    GP_CHECK(messy[1].second == 1);
    GP_CHECK(messy[2].first == "ITPO_HEALTH_01");
    GP_CHECK(messy[2].second == 3);
    GP_CHECK(gp::parse_mob_contains("").empty());
}

GP_TEST(mob_scheme_comes_from_the_visual_name) {
    GP_CHECK(gp::mob_scheme_of("CHESTSMALL_NW_POOR_OPEN.MDS") == "CHESTSMALL");
    GP_CHECK(gp::mob_scheme_of("door_nw_normal_01.mds") == "DOOR");
    GP_CHECK(gp::mob_scheme_of("BEDHIGH_PSI.ASC") == "BEDHIGH");
    GP_CHECK(gp::mob_scheme_of("LEVER_1_OC.MDS") == "LEVER");
    GP_CHECK(gp::mob_scheme_of("LAB_PSI.ASC") == "LAB");
    GP_CHECK(gp::mob_base_scheme("DOOR_FRONT") == "DOOR");
    GP_CHECK(gp::mob_base_scheme("BEDHIGH_BACK") == "BEDHIGH");
    GP_CHECK(gp::mob_base_scheme("CHESTBIG") == "CHESTBIG");
    GP_CHECK(gp::mob_state_name(-1) == "STAND");
    GP_CHECK(gp::mob_state_name(0) == "S0");
    GP_CHECK(gp::mob_state_name(7) == "S7");
}

GP_TEST(mob_result_codes_map_to_the_script_messages) {
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::MissingKey)) == "PLAYER_MOB_MISSING_KEY");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::MissingKeyOrLockpick)) ==
             "PLAYER_MOB_MISSING_KEY_OR_LOCKPICK");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::MissingLockpick)) == "PLAYER_MOB_MISSING_LOCKPICK");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::NeverOpen)) == "PLAYER_MOB_NEVER_OPEN");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::MissingItem)) == "PLAYER_MOB_MISSING_ITEM");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::AnotherIsUsing)) == "PLAYER_MOB_ANOTHER_IS_USING");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::TooFarAway)) == "PLAYER_MOB_TOO_FAR_AWAY");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::WrongSide)) == "PLAYER_MOB_WRONG_SIDE");
    GP_CHECK(std::string(gp::mob_result_script(gp::MobUseResult::Ok)).empty());
}

GP_TEST(mob_scene_builds_from_vobs_without_game_data) {
    gp::World world;
    gp::Vob chest = plain_mob("oCMobContainer:oCMobInter:oCMOB:zCVob", "CHESTSMALL_TEST.MDS", gp::Vec3{100, 0, 200});
    chest.name = "chest_one";
    chest.mob.edit().focus_name = "MOBNAME_CHEST";
    chest.mob.edit().contains = "ITMI_GOLD:5, ITFO_APPLE";
    chest.mob.edit().locked = true;
    chest.mob.edit().key_instance = "ITKE_TEST";
    chest.mob.edit().pick_lock_str = "LRL";
    chest.mob.edit().state_num = 1;
    chest.mob.edit().on_state_func = "USE_CHEST";
    chest.mob.edit().trigger_target = "EVT_TEST";
    chest.mob.edit().rewind = true;
    world.vobs.push_back(chest);
    gp::Vob grave = plain_mob("oCMOB:zCVob", "NW_MISC_GRAVESTONE_01.3DS", gp::Vec3{0, 0, 0});
    grave.mob.edit().interactive = false;
    grave.mob.edit().focus_name = "MOBNAME_GRAVE";
    world.vobs.push_back(grave);
    gp::Vob other;
    other.class_name = "zCVob";
    world.vobs.push_back(other);

    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));
    GP_REQUIRE(mobs.mobs().size() == 2);
    const gp::Mob& mob = mobs.mobs()[0];
    GP_CHECK(mob.kind == gp::MobKind::Container);
    GP_CHECK(mob.name == "CHEST_ONE");
    GP_CHECK(mob.scheme == "CHESTSMALL");
    GP_CHECK(mob.locked);
    GP_CHECK(mob.key_instance == "ITKE_TEST");
    GP_CHECK(mob.pick_lock_str == "LRL");
    GP_CHECK(mob.state_num == 1);
    GP_CHECK(mob.rewind);
    GP_CHECK(mob.contains.size() == 2);
    GP_CHECK(mob.slots.size() == 1);
    GP_CHECK(mobs.mobs()[1].kind == gp::MobKind::Plain);
    GP_CHECK(!mobs.mobs()[1].interactive);
    GP_CHECK(mobs.mobs()[1].slots.empty());

    GP_CHECK(mobs.find_by_name("chest_one") == 0);
    GP_CHECK(mobs.find_by_name("MOBNAME_CHEST") == 0);
    GP_CHECK(mobs.find_by_name("nothing") < 0);
    GP_CHECK(mobs.find_by_name("") < 0);
    GP_CHECK(mobs.find_by_name("", gp::Vec3{}) < 0);
    GP_CHECK(mobs.find_all_by_name("").empty());
    GP_CHECK(mobs.find_by_vob(0) == 0);
    GP_CHECK(mobs.find_by_vob(1) == 1);
    GP_CHECK(mobs.find_by_vob(2) < 0);
    GP_CHECK(mobs.find_near(gp::Vec3{120, 0, 210}) == 0);
    GP_CHECK(mobs.find_near(gp::Vec3{9000, 0, 9000}) < 0);
    std::vector<gp::FocusCandidate> candidates;
    mobs.focus_candidates(candidates);
    GP_CHECK(candidates.size() == 2);
    GP_CHECK(candidates[0].kind == gp::FocusKind::Mob);

    GP_CHECK(mobs.can_use(1, 0) == gp::MobUseResult::NotInteractive);
    GP_CHECK(mobs.can_use(99, 0) == gp::MobUseResult::NotInteractive);
    GP_CHECK(mobs.begin_use(0, 0) == gp::MobUseResult::NoAnimation);
    GP_CHECK(mobs.leave(0) == gp::MobUseResult::NotUsing);
    GP_CHECK(mobs.pick_lock(0, true) == gp::MobUseResult::NotUsing);
}

GP_TEST(mob_use_results_without_animations) {
    gp::World world;
    gp::Vob lever = plain_mob("oCMobSwitch:oCMobInter:oCMOB:zCVob", "LEVER_TEST.MDS", gp::Vec3{1000, 0, 0});
    lever.use_with_item = "ITMI_TESTKEY";
    world.vobs.push_back(lever);
    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));

    gp::ActorScene scene;
    scene.assets.emplace_back();
    gp::Actor user;
    user.asset = 0;
    user.transform.position = gp::Vec3{1000, 0, 0};
    scene.actors.push_back(user);
    gp::Actor other = user;
    scene.actors.push_back(other);
    mobs.set_actors(scene, vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory);

    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::MissingItem);
    mobs.mobs()[0].use_with_item.clear();
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::Ok);
    scene.actors[0].transform.position = gp::Vec3{9000, 0, 0};
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::TooFarAway);
    scene.actors[0].transform.position = gp::Vec3{1000, 0, 0};
    mobs.mobs()[0].user = 1;
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::AnotherIsUsing);
    mobs.mobs()[0].user = -1;
    mobs.mobs()[0].destroyed = true;
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::Destroyed);
    mobs.mobs()[0].destroyed = false;
    mobs.mobs()[0].locked = true;
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::NeverOpen);
    mobs.mobs()[0].key_instance = "ITKE_TEST";
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::MissingKey);
    mobs.mobs()[0].pick_lock_str = "LR";
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::MissingKeyOrLockpick);
    mobs.mobs()[0].key_instance.clear();
    GP_CHECK(mobs.can_use(0, 0) == gp::MobUseResult::MissingLockpick);
}

GP_TEST(mob_focus_label_comes_only_from_the_script_constant) {
    const std::string dat = build_string_dat({{"MOBNAME_CHEST", "Chest"},
                                              {"MOBNAME_LAB", "Alchemist's Bench"},
                                              {"MOBNAME_BENCH", ""},
                                              {"MOB_SIT", "BENCH,CHAIR"},
                                              {"MOB_LIE", "BED"},
                                              {"MOB_CLIMB", "LADDER"},
                                              {"MOB_NOTINTERRUPTABLE", "DOOR"}});
    gp::DaedalusScript script;
    std::string error;
    GP_REQUIRE(script.load({reinterpret_cast<const std::byte*>(dat.data()), dat.size()}, &error));
    gp::DaedalusVm vm(script);

    gp::World world;
    const char* focus_names[] = {"MOBNAME_CHEST", "CHEST", "MOBNAME_LAB ", "MOBNAME_BENCH", "MOBNAME_NOPE", ""};
    for (const char* focus : focus_names) {
        gp::Vob vob = plain_mob("oCMobInter:oCMOB:zCVob", "CHESTSMALL_TEST.MDS", gp::Vec3{0, 0, 0});
        vob.mob.edit().focus_name = focus;
        world.vobs.push_back(vob);
    }
    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));
    mobs.set_script(vm);
    GP_REQUIRE(mobs.mobs().size() == 6);

    GP_CHECK(mobs.mobs()[0].display_name == "Chest");
    GP_CHECK(mobs.mobs()[0].label == gp::MobLabel::Named);
    GP_CHECK(mobs.mobs()[0].label_symbol == "MOBNAME_CHEST");
    GP_CHECK(mobs.mobs()[1].display_name == "Chest");
    GP_CHECK(mobs.mobs()[1].label == gp::MobLabel::Named);
    GP_CHECK(mobs.mobs()[1].label_symbol == "MOBNAME_CHEST");
    GP_CHECK(mobs.mobs()[2].display_name == "Alchemist's Bench");
    GP_CHECK(mobs.mobs()[2].label == gp::MobLabel::Named);
    GP_CHECK(mobs.mobs()[3].display_name.empty());
    GP_CHECK(mobs.mobs()[3].label == gp::MobLabel::Silent);
    GP_CHECK(mobs.mobs()[4].display_name.empty());
    GP_CHECK(mobs.mobs()[4].label == gp::MobLabel::Unresolved);
    GP_CHECK(mobs.mobs()[5].display_name.empty());
    GP_CHECK(mobs.mobs()[5].label == gp::MobLabel::None);
    GP_CHECK(std::string(gp::mob_label_name(gp::MobLabel::Silent)) == "silent");

    std::vector<gp::FocusCandidate> candidates;
    mobs.focus_candidates(candidates);
    GP_CHECK(candidates.size() == 6);
    gp::ActorAsset bare;
    mobs.resolve_states(bare, vfs);
    mobs.focus_candidates(candidates);
    GP_CHECK(candidates.size() == 3);
    GP_CHECK(candidates[0].index == 0);
    GP_CHECK(candidates[1].index == 1);
    GP_CHECK(candidates[2].index == 2);
}

GP_TEST(mob_scene_applies_mob_routines) {
    gp::World world;
    gp::Vob lamp = plain_mob("oCMobFire:oCMobInter:oCMOB:zCVob", "LAMP_TEST.ASC", gp::Vec3{0, 0, 0});
    lamp.name = "LAMP";
    world.vobs.push_back(lamp);
    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));
    std::vector<gp::MobRoutine> routines;
    routines.push_back(gp::MobRoutine{21 * 60, "LAMP", 1});
    routines.push_back(gp::MobRoutine{8 * 60, "LAMP", 0});
    mobs.set_routines(routines);
    GP_CHECK(mobs.update_routines(0, 22 * 60) == 1);
    GP_CHECK(mobs.state_of(0) == 1);
    GP_CHECK(mobs.update_routines(0, 23 * 60) == 0);
    GP_CHECK(mobs.update_routines(1, 12 * 60) == 1);
    GP_CHECK(mobs.state_of(0) == 0);
}

GP_TEST(mob_contents_move_into_an_inventory) {
    gp::World world;
    gp::Vob chest = plain_mob("oCMobContainer:oCMobInter:oCMOB:zCVob", "CHESTSMALL_TEST.MDS", gp::Vec3{0, 0, 0});
    chest.mob.edit().contains = "A:2, B";
    world.vobs.push_back(chest);
    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));
    gp::Inventory loot;
    GP_CHECK(mobs.take_contents(0, loot) == 0);
    GP_CHECK(mobs.mobs()[0].contains.empty());
}

GP_TEST(integration_gothic2_mobs_of_khorinis) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));

    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    mobs.set_talent([](uint32_t, int32_t) { return 1; });
    std::vector<std::pair<std::string, bool>> triggers;
    mobs.set_trigger([&](size_t, const std::string& target, bool on, int32_t) { triggers.emplace_back(target, on); });
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);

    GP_CHECK(mobs.mobs().size() > 900);
    size_t doors = 0, chests = 0, beds = 0, locked = 0, with_key = 0, with_pick = 0, with_items = 0, funcs = 0;
    size_t named = 0, sit = 0, lie = 0, hard = 0;
    for (const gp::Mob& mob : mobs.mobs()) {
        doors += mob.kind == gp::MobKind::Door;
        chests += mob.kind == gp::MobKind::Container;
        beds += mob.scheme == "BEDHIGH";
        locked += mob.locked;
        with_key += !mob.key_instance.empty();
        with_pick += !mob.pick_lock_str.empty();
        with_items += !mob.contains.empty();
        funcs += !mob.on_state_func.empty();
        named += !mob.display_name.empty();
        sit += mob.body == gp::MobBody::Sit;
        lie += mob.body == gp::MobBody::Lie;
        hard += !mob.interruptable;
    }
    GP_CHECK(doors > 100);
    GP_CHECK(chests > 100);
    GP_CHECK(beds > 100);
    GP_CHECK(locked > 100);
    GP_CHECK(with_key > 20);
    GP_CHECK(with_pick > 80);
    GP_CHECK(with_items > 100);
    GP_CHECK(funcs > 200);
    GP_CHECK(named > 600);
    GP_CHECK(sit > 100);
    GP_CHECK(lie > 100);
    GP_CHECK(hard > 100);

    size_t silent = 0, unresolved = 0, without_focus = 0, focusable = 0;
    int32_t fire = -1;
    for (size_t index = 0; index < mobs.mobs().size(); ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        silent += mob.label == gp::MobLabel::Silent;
        unresolved += mob.label == gp::MobLabel::Unresolved;
        without_focus += mob.label == gp::MobLabel::None;
        focusable += mobs.takes_focus(mob);
        if (fire < 0 && mob.kind == gp::MobKind::Fire) fire = static_cast<int32_t>(index);
    }
    GP_CHECK(silent > 200);
    GP_CHECK(unresolved < 20);
    GP_CHECK(without_focus < 150);
    GP_CHECK(focusable > 900);
    GP_CHECK(focusable < mobs.mobs().size());
    GP_REQUIRE(fire >= 0);
    GP_CHECK(mobs.mobs()[fire].label == gp::MobLabel::None);
    GP_CHECK(mobs.mobs()[fire].display_name.empty());
    GP_CHECK(mobs.mobs()[fire].states == 0);
    GP_CHECK(!mobs.takes_focus(mobs.mobs()[fire]));
    GP_CHECK(mobs.begin_use(static_cast<uint32_t>(fire), 0) == gp::MobUseResult::NoAnimation ||
             mobs.begin_use(static_cast<uint32_t>(fire), 0) == gp::MobUseResult::TooFarAway);

    const int32_t bench = pick_mob(mobs, "BENCH", false, false, false, false);
    if (bench >= 0) {
        GP_CHECK(mobs.mobs()[bench].label != gp::MobLabel::Named);
        GP_CHECK(mobs.mobs()[bench].display_name.empty());
        GP_CHECK(mobs.takes_focus(mobs.mobs()[bench]));
    }

    const int32_t bed = pick_mob(mobs, "BEDHIGH", false, false, false, false);
    GP_REQUIRE(bed >= 0);
    GP_CHECK(mobs.mobs()[bed].body == gp::MobBody::Lie);
    GP_CHECK(mobs.mobs()[bed].states == 2);
    GP_CHECK(gp::to_upper_ascii(mobs.mobs()[bed].on_state_func) == "SLEEPABIT");

    const int32_t chest = pick_mob(mobs, "CHESTSMALL", false, false, false, true);
    GP_REQUIRE(chest >= 0);
    GP_CHECK(mobs.mobs()[chest].contents.size() > 0);
    GP_CHECK(mobs.mobs()[chest].slots.size() == 1);
    loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[chest].slots.front()].position;
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(chest), 0) == gp::MobUseResult::Ok);
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(chest), 0) == gp::MobUseResult::Ok);
    GP_CHECK(mobs.busy(0));
    GP_CHECK(mobs.use_of(0)->animation_name == "T_CHESTSMALL_STAND_2_S0");
    const float dt = 1.0f / 60.0f;
    for (float time = 0; time < 10.0f && mobs.state_of(static_cast<uint32_t>(chest)) != 1; time += dt) {
        mobs.update(dt);
    }
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(chest)) == 1);
    gp::Inventory loot;
    GP_CHECK(mobs.take_contents(static_cast<uint32_t>(chest), loot) > 0);
    GP_CHECK(loot.size() > 0);
    GP_CHECK(mobs.leave(0) == gp::MobUseResult::Ok);
    run_until_idle(mobs, 0);
    GP_CHECK(!mobs.busy(0));
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(chest)) == 0);

    const int32_t far_chest = pick_mob(mobs, "CHESTBIG", false, false, false, false);
    GP_REQUIRE(far_chest >= 0);
    loaded.scene.actors[0].transform.position = gp::Vec3{0, 0, 0};
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(far_chest), 0) == gp::MobUseResult::TooFarAway);
    GP_CHECK(mobs.begin_use(static_cast<uint32_t>(far_chest), 0) == gp::MobUseResult::TooFarAway);

    const int32_t keyed = pick_mob(mobs, "CHESTSMALL", true, true, false, false);
    GP_REQUIRE(keyed >= 0);
    loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[keyed].slots.front()].position;
    inventory.clear();
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(keyed), 0) == gp::MobUseResult::MissingKey);
    const gp::ItemDef* key = loaded.catalog->def(mobs.mobs()[keyed].key_instance);
    GP_REQUIRE(key != nullptr);
    inventory.add(key->symbol, 1);
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(keyed), 0) == gp::MobUseResult::Ok);
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(keyed), 0) == gp::MobUseResult::Ok);
    for (float time = 0; time < 10.0f && mobs.mobs()[keyed].locked; time += dt) mobs.update(dt);
    GP_CHECK(!mobs.mobs()[keyed].locked);
    mobs.leave(0);
    run_until_idle(mobs, 0);

    int32_t pickable = -1;
    for (size_t index = 0; index < mobs.mobs().size() && pickable < 0; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (mob.locked && mob.key_instance.empty() && mob.pick_lock_str.size() >= 4) {
            pickable = static_cast<int32_t>(index);
        }
    }
    GP_REQUIRE(pickable >= 0);
    gp::Mob& lock = mobs.mobs()[pickable];
    loaded.scene.actors[0].transform.position = mobs.slots()[lock.slots.front()].position;
    inventory.clear();
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::MissingLockpick);
    const gp::ItemDef* pick = loaded.catalog->def("ITKE_LOCKPICK");
    GP_REQUIRE(pick != nullptr);
    inventory.add(pick->symbol, 10);
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::Ok);
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::Ok);
    const std::string combination = lock.pick_lock_str;
    size_t attempts = 0;
    for (float time = 0; time < 40.0f && lock.locked && attempts <= combination.size() + 2; time += dt) {
        if (mobs.use_of(0) && mobs.use_of(0)->stage == gp::MobStage::Loop) {
            const bool right = combination[lock.pick_progress] == 'R';
            GP_CHECK(mobs.pick_lock(0, right) == gp::MobUseResult::Ok);
            ++attempts;
        }
        mobs.update(dt);
    }
    GP_CHECK(!lock.locked);
    GP_CHECK(attempts == combination.size());
    GP_CHECK(inventory.count(pick->symbol) == 10);
    mobs.leave(0);
    run_until_idle(mobs, 0);

    inventory.clear();
    lock.locked = true;
    lock.pick_progress = 0;
    inventory.add(pick->symbol, 2);
    GP_CHECK(mobs.lock_rule() == gp::MobLockRule::Gothic2);
    const int32_t dexterity = loaded.vm->get_int(*loaded.population.npcs[loaded.user].script_instance,
                                                 "C_NPC.ATTRIBUTE", gp::kAttributeDexterity);
    GP_CHECK(mobs.pick_break_chance(0) == std::clamp(100 - dexterity, 0, 100));
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::Ok);
    auto until_loop = [&] {
        for (float time = 0; time < 5.0f; time += dt) {
            if (mobs.use_of(0) && mobs.use_of(0)->stage == gp::MobStage::Loop) return;
            mobs.update(dt);
        }
    };
    until_loop();
    const bool wrong = combination[0] != 'R';
    mobs.set_attribute([](uint32_t, int32_t attribute) { return attribute == gp::kAttributeDexterity ? 100 : 0; });
    GP_CHECK(mobs.pick_break_chance(0) == 0);
    GP_CHECK(mobs.pick_lock(0, wrong) == gp::MobUseResult::Ok);
    GP_CHECK(mobs.use_of(0)->animation_name == std::string("T_") + mobs.slots()[lock.slots.front()].scheme +
                                                   (wrong ? "_S0_PICKRIGHT" : "_S0_PICKLEFT"));
    GP_CHECK(lock.locked);
    GP_CHECK(lock.pick_progress == 0);
    GP_CHECK(inventory.count(pick->symbol) == 2);
    GP_CHECK(mobs.busy(0));
    until_loop();
    mobs.set_attribute([](uint32_t, int32_t) { return 0; });
    GP_CHECK(mobs.pick_break_chance(0) == 100);
    GP_CHECK(mobs.pick_lock(0, wrong) == gp::MobUseResult::Ok);
    GP_CHECK(inventory.count(pick->symbol) == 1);
    for (float time = 0; time < 2.0f; time += dt) mobs.update(dt);
    GP_CHECK(mobs.busy(0));
    until_loop();
    GP_CHECK(mobs.pick_lock(0, wrong) == gp::MobUseResult::Ok);
    GP_CHECK(inventory.count(pick->symbol) == 0);
    run_until_idle(mobs, 0);
    GP_CHECK(!mobs.busy(0));
    GP_CHECK(lock.locked);
    mobs.set_attribute(nullptr);

    triggers.clear();
    int32_t lever = -1;
    for (size_t index = 0; index < mobs.mobs().size() && lever < 0; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (mob.scheme == "LEVER" && !mob.trigger_target.empty() && !mob.rewind) lever = static_cast<int32_t>(index);
    }
    GP_REQUIRE(lever >= 0);
    loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[lever].slots.front()].position;
    inventory.clear();
    GP_REQUIRE(!mobs.busy(0));
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(lever), 0) == gp::MobUseResult::Ok);
    for (float time = 0; time < 10.0f && mobs.state_of(static_cast<uint32_t>(lever)) != 1; time += dt) {
        mobs.update(dt);
    }
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(lever)) == 1);
    GP_REQUIRE(triggers.size() == 1);
    GP_CHECK(triggers[0].first == mobs.mobs()[lever].trigger_target);
    GP_CHECK(triggers[0].second);
    mobs.leave(0);
    run_until_idle(mobs, 0);
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(lever)) == 1);
    GP_CHECK(mobs.script_calls() > 0);
}

GP_TEST(mob_container_moves_single_items_both_ways) {
    gp::World world;
    world.vobs.push_back(plain_mob("oCMobContainer:oCMobInter:oCMOB:zCVob", "CHESTSMALL_TEST.MDS", gp::Vec3{}));
    gp::Vfs vfs;
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(world, vfs));
    mobs.mobs()[0].contents.add(7, 5);
    mobs.mobs()[0].contents.add(9, 1);
    gp::Inventory bag;
    GP_CHECK(mobs.take_item(0, 7, 2, bag) == 2);
    GP_CHECK(bag.count(7) == 2);
    GP_CHECK(mobs.mobs()[0].contents.count(7) == 3);
    GP_CHECK(mobs.take_item(0, 7, 10, bag) == 3);
    GP_CHECK(mobs.mobs()[0].contents.count(7) == 0);
    GP_CHECK(mobs.take_item(0, 42, 1, bag) == 0);
    GP_CHECK(mobs.put_item(0, 7, 4, bag) == 4);
    GP_CHECK(bag.count(7) == 1);
    GP_CHECK(mobs.put_item(0, 7, 4, bag) == 1);
    GP_CHECK(mobs.mobs()[0].contents.count(7) == 5);
    GP_CHECK(mobs.mobs()[0].contains.size() == mobs.mobs()[0].contents.size());
    GP_CHECK(mobs.take_contents(0, bag) == 6);
    GP_CHECK(mobs.mobs()[0].contents.empty());
    GP_CHECK(mobs.open_container(0) < 0);
    GP_CHECK(mobs.production_of(0) == 0);
    GP_CHECK(mobs.interact_item_of(0) < 0);
}

GP_TEST(integration_gothic2_mob_items_containers_production_sleep) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    std::vector<std::pair<uint32_t, uint32_t>> perceived;
    mobs.set_use_perception([&](uint32_t actor, uint32_t mob) { perceived.emplace_back(actor, mob); });
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);
    const float dt = 1.0f / 60.0f;
    auto item = [&](const char* name) {
        const gp::ItemDef* def = loaded.catalog->def(name);
        return def ? def->symbol : -1;
    };
    auto first = [&](const std::string& scheme, const std::string& with) {
        for (size_t index = 0; index < mobs.mobs().size(); ++index) {
            const gp::Mob& mob = mobs.mobs()[index];
            if (mob.scheme == scheme && mob.use_with_item == with && !mob.locked && !mob.slots.empty()) {
                return static_cast<int32_t>(index);
            }
        }
        return -1;
    };
    auto go = [&](int32_t mob) {
        loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[mob].slots.front()].position;
        return mobs.begin_use(static_cast<uint32_t>(mob), 0);
    };
    auto until_loop_at = [&](int32_t mob, int state) {
        for (float time = 0; time < 15.0f; time += dt) {
            const gp::MobUse* use = mobs.use_of(0);
            if (use && use->stage == gp::MobStage::Loop && mobs.state_of(static_cast<uint32_t>(mob)) == state) return true;
            mobs.update(dt);
        }
        return false;
    };

    const int32_t raw = item("ITFOMUTTONRAW");
    const int32_t cooked = item("ITFOMUTTON");
    GP_REQUIRE(raw >= 0 && cooked >= 0);
    const int32_t stove = first("STOVE", "ITFOMUTTONRAW");
    GP_REQUIRE(stove >= 0);
    inventory.clear();
    GP_CHECK(go(stove) == gp::MobUseResult::MissingItem);
    inventory.add(raw, 2);
    GP_REQUIRE(go(stove) == gp::MobUseResult::Ok);
    GP_CHECK(inventory.count(raw) == 1);
    GP_CHECK(mobs.interact_item_of(0) == raw);
    GP_CHECK(perceived.size() == 1 && perceived.back().second == static_cast<uint32_t>(stove));
    GP_REQUIRE(until_loop_at(stove, 1));
    mobs.leave(0);
    run_until_idle(mobs, 0);
    GP_CHECK(inventory.count(raw) == 1);
    GP_CHECK(inventory.count(cooked) == 1);
    GP_CHECK(mobs.interact_item_of(0) < 0);

    const int32_t steel = item("ITMISWORDRAW");
    const int32_t hot = item("ITMISWORDRAWHOT");
    const int32_t forge = first("BSFIRE", "ITMISWORDRAW");
    GP_REQUIRE(forge >= 0 && steel >= 0 && hot >= 0);
    inventory.clear();
    inventory.add(steel, 1);
    GP_REQUIRE(go(forge) == gp::MobUseResult::Ok);
    GP_REQUIRE(until_loop_at(forge, 1));
    GP_CHECK(mobs.interact_item_of(0) == hot);
    mobs.leave(0);
    run_until_idle(mobs, 0);
    GP_CHECK(inventory.count(steel) == 0);
    GP_CHECK(inventory.count(hot) == 1);

    const int32_t flask = item("ITMI_FLASK");
    const int32_t lab = first("LAB", "ITMI_FLASK");
    GP_REQUIRE(lab >= 0 && flask >= 0);
    inventory.clear();
    inventory.add(flask, 1);
    GP_REQUIRE(go(lab) == gp::MobUseResult::Ok);
    GP_CHECK(inventory.count(flask) == 0);
    GP_REQUIRE(until_loop_at(lab, 1));
    const int32_t alchemy = loaded.vm->global_int("MOBSI_POTIONALCHEMY");
    GP_CHECK(mobs.production_of(0) != 0);
    GP_CHECK(mobs.production_of(0) == loaded.script->symbols[size_t(loaded.script->index_of("MOBSI_POTIONALCHEMY"))].words[0] ||
             alchemy == mobs.production_of(0));
    for (float time = 0; time < 2.0f; time += dt) mobs.update(dt);
    GP_CHECK(mobs.busy(0));
    loaded.vm->call("B_ENDPRODUCTIONDIALOG");
    run_until_idle(mobs, 0);
    GP_CHECK(!mobs.busy(0));
    GP_CHECK(inventory.count(flask) == 0);

    int32_t bed = -1;
    for (size_t index = 0; index < mobs.mobs().size() && bed < 0; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (gp::to_upper_ascii(mob.on_state_func) == "SLEEPABIT" && mob.states == 2) bed = static_cast<int32_t>(index);
    }
    GP_REQUIRE(bed >= 0);
    GP_REQUIRE(go(bed) == gp::MobUseResult::Ok);
    GP_REQUIRE(until_loop_at(bed, 1));
    GP_CHECK(mobs.production_of(0) == loaded.vm->global_int("PLAYER_MOBSI_PRODUCTION"));
    GP_CHECK(mobs.production_of(0) != 0);
    loaded.vm->push_int(8);
    loaded.vm->call("PC_SLEEP");
    GP_CHECK(loaded.vm->global_int("PLAYER_MOBSI_PRODUCTION") == 0);
    run_until_idle(mobs, 0);
    GP_CHECK(!mobs.busy(0));
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(bed)) == 0);

    int32_t chest = -1;
    for (size_t index = 0; index < mobs.mobs().size() && chest < 0; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (mob.kind == gp::MobKind::Container && !mob.locked && mob.contents.size() >= 2) chest = static_cast<int32_t>(index);
    }
    GP_REQUIRE(chest >= 0);
    inventory.clear();
    GP_REQUIRE(go(chest) == gp::MobUseResult::Ok);
    GP_CHECK(mobs.open_container(0) < 0);
    GP_REQUIRE(until_loop_at(chest, 1));
    GP_CHECK(mobs.open_container(0) == chest);
    const int32_t first_item = mobs.mobs()[chest].contents.stacks().front().item;
    GP_CHECK(mobs.take_item(static_cast<uint32_t>(chest), first_item, 1, inventory) == 1);
    GP_CHECK(mobs.put_item(static_cast<uint32_t>(chest), first_item, 1, inventory) == 1);
    const int32_t total = [&] {
        int32_t sum = 0;
        for (const gp::InventoryStack& stack : mobs.mobs()[chest].contents.stacks()) sum += stack.count;
        return sum;
    }();
    GP_CHECK(mobs.take_contents(static_cast<uint32_t>(chest), inventory) == total);
    GP_CHECK(mobs.open_container(0) == chest);
    mobs.leave(0);
    GP_CHECK(mobs.open_container(0) < 0);
    for (float time = 0; time < 0.5f; time += dt) {
        mobs.update(dt);
        GP_CHECK(mobs.open_container(0) < 0);
    }
    run_until_idle(mobs, 0);
    GP_CHECK(mobs.open_container(0) < 0);
    GP_CHECK(mobs.state_of(static_cast<uint32_t>(chest)) == 0);

    std::unordered_map<const gp::DaedalusInstance*, int32_t> actors{
        {loaded.population.npcs[loaded.user].script_instance, 0}};
    mobs.register_externals(*loaded.vm, [&](const gp::DaedalusInstance* instance) {
        const auto it = actors.find(instance);
        return it == actors.end() ? -1 : it->second;
    });
    gp::DaedalusInstance* hero = loaded.population.npcs[loaded.user].script_instance;
    GP_REQUIRE(go(chest) == gp::MobUseResult::Ok);
    auto detected = loaded.vm->external("NPC_GETDETECTEDMOB");
    GP_REQUIRE(detected != nullptr);
    loaded.vm->push_instance(hero);
    detected(*loaded.vm);
    GP_CHECK(loaded.vm->pop_string() == mobs.mobs()[chest].scheme);
    auto has = loaded.vm->external("MOB_HASITEMS");
    auto create = loaded.vm->external("MOB_CREATEITEMS");
    GP_REQUIRE(has != nullptr && create != nullptr);
    int32_t named_chest = -1;
    for (size_t index = 0; index < mobs.mobs().size() && named_chest < 0; ++index) {
        if (mobs.mobs()[index].kind == gp::MobKind::Container && !mobs.mobs()[index].name.empty()) {
            named_chest = static_cast<int32_t>(index);
        }
    }
    if (named_chest >= 0) {
        const std::string name = mobs.mobs()[named_chest].name;
        const int32_t gold = item("ITMI_GOLD");
        loaded.vm->push_string(name);
        loaded.vm->push_int(gold);
        loaded.vm->push_int(7);
        create(*loaded.vm);
        loaded.vm->push_string(name);
        loaded.vm->push_int(gold);
        has(*loaded.vm);
        GP_CHECK(loaded.vm->pop_int() >= 7);
    }
    mobs.leave(0);
    run_until_idle(mobs, 0);
}

GP_TEST(integration_gothic2_use_on_an_open_chest_opens_the_screen) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);
    const float dt = 1.0f / 60.0f;

    for (const char* scheme : {"CHESTSMALL", "CHESTBIG"}) {
        int32_t chest = -1;
        for (size_t index = 0; index < mobs.mobs().size() && chest < 0; ++index) {
            const gp::Mob& mob = mobs.mobs()[index];
            if (mob.scheme == scheme && mob.kind == gp::MobKind::Container && !mob.locked && !mob.contents.empty()) {
                chest = static_cast<int32_t>(index);
            }
        }
        GP_REQUIRE(chest >= 0);
        const auto index = static_cast<uint32_t>(chest);
        GP_REQUIRE(mobs.set_state(index, 1));
        GP_CHECK(mobs.state_of(index) == 1);
        loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[index].slots.front()].position;
        GP_CHECK(mobs.can_use(index, 0) == gp::MobUseResult::Ok);
        GP_REQUIRE(mobs.begin_use(index, 0) == gp::MobUseResult::Ok);
        GP_CHECK(mobs.use_of(0)->target == 1);
        bool opened = false;
        for (float time = 0; time < 10.0f && !opened; time += dt) {
            mobs.update(dt);
            opened = mobs.open_container(0) == chest;
        }
        GP_CHECK(opened);
        GP_CHECK(mobs.state_of(index) == 1);
        GP_CHECK(mobs.busy(0));
        for (float time = 0; time < 3.0f; time += dt) mobs.update(dt);
        GP_CHECK(mobs.open_container(0) == chest);
        GP_CHECK(mobs.state_of(index) == 1);
        GP_CHECK(mobs.take_contents(index, inventory) > 0);
        mobs.leave(0);
        GP_CHECK(mobs.open_container(0) < 0);
        run_until_idle(mobs, 0);
        GP_CHECK(!mobs.busy(0));
        GP_CHECK(mobs.open_container(0) < 0);
        GP_CHECK(mobs.state_of(index) == 0);

        GP_REQUIRE(mobs.begin_use(index, 0) == gp::MobUseResult::Ok);
        GP_CHECK(mobs.use_of(0)->target == 1);
        mobs.leave(0);
        run_until_idle(mobs, 0);
    }
}

GP_TEST(integration_gothic1_lockpick_instance) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "WORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    GP_CHECK(mobs.lockpick_item() >= 0);
    GP_CHECK(loaded.script->symbols[size_t(mobs.lockpick_item())].name == "ITKELOCKPICK");
    GP_CHECK(mobs.lock_rule() == gp::MobLockRule::Gothic1);
    GP_CHECK(mobs.pick_break_chance(0) == 0);
    mobs.set_talent_value([](uint32_t, int32_t talent) { return talent == gp::kTalentPickLock ? 90 : 0; });
    GP_CHECK(mobs.pick_break_chance(0) == 90);
    mobs.set_attribute([](uint32_t, int32_t) { return 100; });
    GP_CHECK(mobs.pick_break_chance(0) == 90);
    mobs.set_talent([](uint32_t, int32_t) { return 0; });
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    inventory.add(mobs.lockpick_item(), 1);
    int32_t pickable = -1;
    for (size_t index = 0; index < mobs.mobs().size() && pickable < 0; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (mob.locked && mob.key_instance.empty() && mob.pick_lock_str.size() >= 2 && !mob.slots.empty()) {
            pickable = static_cast<int32_t>(index);
        }
    }
    GP_REQUIRE(pickable >= 0);
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);
    loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[pickable].slots.front()].position;
    GP_CHECK(mobs.can_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::Ok);
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(pickable), 0) == gp::MobUseResult::Ok);
    const float dt = 1.0f / 60.0f;
    for (float time = 0; time < 5.0f; time += dt) {
        if (mobs.use_of(0) && mobs.use_of(0)->stage == gp::MobStage::Loop) break;
        mobs.update(dt);
    }
    mobs.set_pick_breaks([](uint32_t) { return true; });
    inventory.add(mobs.lockpick_item(), 2);
    const bool wrong = mobs.mobs()[pickable].pick_lock_str[0] != 'R';
    GP_CHECK(mobs.pick_lock(0, wrong) == gp::MobUseResult::Ok);
    GP_CHECK(inventory.count(mobs.lockpick_item()) == 2);
    for (float time = 0; time < 10.0f && mobs.busy(0); time += dt) mobs.update(dt);
    GP_CHECK(!mobs.busy(0));
}

GP_TEST(integration_gothic2_ladder_climbs_every_state) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "ADDONWORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);

    int32_t ladder = -1;
    for (size_t index = 0; index < mobs.mobs().size() && ladder < 0; ++index) {
        if (mobs.mobs()[index].kind == gp::MobKind::Ladder) ladder = static_cast<int32_t>(index);
    }
    GP_REQUIRE(ladder >= 0);
    const gp::Mob& mob = mobs.mobs()[ladder];
    GP_CHECK(mob.body == gp::MobBody::Climb);
    GP_CHECK(mob.states == 9);
    GP_CHECK(mob.slots.size() == 2);
    loaded.scene.actors[0].transform.position = mobs.slots()[mob.slots.front()].position;
    GP_REQUIRE(mobs.begin_use(static_cast<uint32_t>(ladder), 0) == gp::MobUseResult::Ok);
    const float dt = 1.0f / 60.0f;
    for (float time = 0; time < 60.0f && mobs.busy(0); time += dt) {
        if (mobs.use_of(0)->stage == gp::MobStage::Loop) {
            if (mob.state + 1 < mob.states) {
                GP_CHECK(mobs.step(0, 1) == gp::MobUseResult::Ok);
            } else {
                mobs.leave(0);
            }
        }
        mobs.update(dt);
    }
    GP_CHECK(mob.state == mob.states - 1);
    GP_CHECK(!mobs.busy(0));
}

GP_TEST(integration_gothic1_mobs_and_condition_functions) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "WORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    mobs.resolve_states(loaded.scene.assets[0], loaded.vfs);

    GP_CHECK(mobs.mobs().size() > 1000);
    size_t ladders = 0, conditions = 0, wheels = 0;
    int32_t blocked = -1;
    for (size_t index = 0; index < mobs.mobs().size(); ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        ladders += mob.kind == gp::MobKind::Ladder;
        wheels += mob.kind == gp::MobKind::Wheel;
        if (!mob.condition_func.empty()) {
            ++conditions;
            if (blocked < 0 && mob.states > 0 && !mob.slots.empty()) blocked = static_cast<int32_t>(index);
        }
    }
    GP_CHECK(ladders > 50);
    GP_CHECK(wheels > 0);
    GP_CHECK(conditions > 0);

    size_t named = 0, prefixed = 0;
    for (const gp::Mob& mob : mobs.mobs()) {
        if (mob.label != gp::MobLabel::Named) continue;
        ++named;
        if (!mob.focus_name.starts_with("MOBNAME_") && mob.label_symbol == "MOBNAME_" + mob.focus_name) ++prefixed;
    }
    GP_CHECK(named > 600);
    GP_CHECK(prefixed > 600);
    const int32_t chest = pick_mob(mobs, "CHESTBIG", false, false, false, false);
    if (chest >= 0 && mobs.mobs()[chest].focus_name == "CHEST") {
        GP_CHECK(mobs.mobs()[chest].display_name == "Chest");
        GP_CHECK(mobs.mobs()[chest].label_symbol == "MOBNAME_CHEST");
    }
    GP_REQUIRE(blocked >= 0);
    loaded.scene.actors[0].transform.position = mobs.slots()[mobs.mobs()[blocked].slots.front()].position;
    const gp::MobUseResult result = mobs.can_use(static_cast<uint32_t>(blocked), 0);
    GP_CHECK(result == gp::MobUseResult::ConditionFailed || result == gp::MobUseResult::Ok);
}

GP_TEST(integration_gothic2_hero_approaches_mobs_like_the_original) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Loaded loaded;
    GP_REQUIRE(load_game(dir, "NEWWORLD.ZEN", loaded));
    gp::MobScene mobs;
    GP_REQUIRE(mobs.build(loaded.world, loaded.vfs));
    mobs.set_script(*loaded.vm);
    mobs.set_catalog(*loaded.catalog);
    mobs.set_actors(loaded.scene, loaded.vfs);
    gp::Inventory inventory;
    mobs.set_user(0, &inventory, loaded.population.npcs[loaded.user].script_instance);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(loaded.world, loaded.vfs));
    auto light = std::make_shared<const gp::StaticLight>(loaded.world.mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    gp::Interaction interaction;
    interaction.set_world(std::shared_ptr<const gp::World>(&loaded.world, [](const gp::World*) {}));
    interaction.set_mobs(&mobs);
    interaction.set_hero(0);
    interaction.set_actors(&loaded.scene, &loaded.vfs);
    interaction.set_surface(std::make_shared<const gp::StaticHeroWorld>(light, objects));
    gp::Actor& hero = loaded.scene.actors[0];
    auto mob_near = [&](const std::string& scheme, const gp::Vec3& at) {
        int32_t found = -1;
        for (size_t i = 0; i < mobs.mobs().size(); ++i) {
            const gp::Mob& mob = mobs.mobs()[i];
            if (mob.scheme == scheme && std::hypot(mob.position.x - at.x, mob.position.z - at.z) < 50.0f) {
                found = static_cast<int32_t>(i);
            }
        }
        return found;
    };
    auto stand = [&](const gp::Vec3& at) {
        hero.transform.position = at;
        interaction.set_user_position(at);
    };
    auto forward = [&](const gp::Mob& mob) { return loaded.world.vobs[mob.vob].transform.forward(); };

    const int32_t rune_table = mob_near("RMAKER", gp::Vec3{30540, 5149, -15813});
    GP_REQUIRE(rune_table >= 0);
    const gp::Mob& table = mobs.mobs()[size_t(rune_table)];
    GP_REQUIRE(table.slots.size() == 1);
    const gp::MobSlot& table_slot = mobs.slots()[table.slots.front()];
    GP_CHECK(table_slot.distance);
    const float radius = std::hypot(table_slot.position.x - table.position.x, table_slot.position.z - table.position.z);
    GP_CHECK(radius > 100.0f && radius < 130.0f);
    const gp::Vec3 ahead = forward(table);
    GP_CHECK(ahead.x * (table_slot.position.x - table.position.x) + ahead.z * (table_slot.position.z - table.position.z) <
             0.0f);
    stand(gp::Vec3{table.position.x + ahead.x * 250.0f, table.position.y, table.position.z + ahead.z * 250.0f});
    gp::ActionTarget use_table;
    use_table.kind = gp::ActionKind::Use;
    use_table.mob = rune_table;
    const gp::Approach to_table = interaction.approach(use_table);
    GP_CHECK(to_table.needed);
    GP_CHECK(!to_table.sight_needed);
    GP_CHECK(std::fabs(std::hypot(to_table.goal.x - table.position.x, to_table.goal.z - table.position.z) - radius) < 1.0f);
    GP_CHECK(ahead.x * (to_table.goal.x - table.position.x) + ahead.z * (to_table.goal.z - table.position.z) > 0.0f);
    stand(gp::Vec3{table.position.x + ahead.x * 190.0f, table.position.y, table.position.z + ahead.z * 190.0f});
    GP_CHECK(!interaction.approach(use_table).needed);
    inventory.add(loaded.catalog->def("ITMI_RUNEBLANK")->symbol, 1);
    GP_REQUIRE(interaction.use(use_table) == gp::MobUseResult::Ok);
    const gp::MobUse* use = mobs.use_of(0);
    GP_REQUIRE(use != nullptr);
    GP_CHECK(std::fabs(std::hypot(use->place.x - table.position.x, use->place.z - table.position.z) - radius) < 1.0f);
    GP_CHECK(ahead.x * (use->place.x - table.position.x) + ahead.z * (use->place.z - table.position.z) > 0.0f);
    const float facing = std::atan2(table.position.x - use->place.x, table.position.z - use->place.z);
    GP_CHECK(std::fabs(std::remainder(use->place_yaw - facing, 2.0f * 3.14159265f)) < 0.01f);
    mobs.leave(0);
    for (float time = 0; time < 20.0f && mobs.busy(0); time += 1.0f / 60.0f) mobs.update(1.0f / 60.0f);
    GP_CHECK(!mobs.busy(0));

    const int32_t armchair = mob_near("THRONE", gp::Vec3{14714, 1593, -13806});
    GP_REQUIRE(armchair >= 0);
    const gp::Mob& chair = mobs.mobs()[size_t(armchair)];
    GP_REQUIRE(chair.slots.size() == 1);
    const gp::MobSlot& seat = mobs.slots()[chair.slots.front()];
    GP_CHECK(!seat.distance);
    const gp::Vec3 back = forward(chair);
    stand(gp::Vec3{chair.position.x + back.x * 110.0f, chair.position.y, chair.position.z + back.z * 110.0f});
    GP_CHECK(interaction.choose_slot(uint32_t(armchair), true).result == gp::MobUseResult::WrongSide);
    gp::ActionTarget use_chair;
    use_chair.kind = gp::ActionKind::Use;
    use_chair.mob = armchair;
    const gp::Approach around = interaction.approach(use_chair);
    GP_CHECK(around.needed);
    GP_CHECK(around.sight_needed);
    GP_CHECK(around.stop == 100.0f);
    GP_CHECK(std::hypot(around.goal.x - seat.position.x, around.goal.z - seat.position.z) < 1.0f);
    GP_CHECK(interaction.use(use_chair) == gp::MobUseResult::WrongSide);
    stand(gp::Vec3{seat.position.x - back.x * 60.0f, chair.position.y, seat.position.z - back.z * 60.0f});
    GP_CHECK(interaction.choose_slot(uint32_t(armchair), true).result == gp::MobUseResult::Ok);
    GP_CHECK(!interaction.approach(use_chair).needed);
    stand(gp::Vec3{chair.position.x, chair.position.y, chair.position.z + 220.0f});
    GP_CHECK(interaction.choose_slot(uint32_t(armchair), true).result == gp::MobUseResult::TooFarAway);
    GP_CHECK(interaction.approach(use_chair).needed);
}
