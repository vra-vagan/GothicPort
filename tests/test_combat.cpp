#include "test.h"

#include "gp/actor.h"
#include "gp/combat.h"
#include "gp/fight.h"
#include "gp/population.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdlib>
#include <string>

namespace {

gp::Fighter human_fighter() {
    gp::Fighter fighter;
    fighter.attribute[gp::AttrHitpoints] = 40;
    fighter.attribute[gp::AttrHitpointsMax] = 40;
    fighter.attribute[gp::AttrStrength] = 10;
    fighter.attribute[gp::AttrDexterity] = 10;
    fighter.hitchance[1] = 100;
    fighter.hitchance[2] = 100;
    fighter.damage_type = 1 << gp::DamageBlunt;
    return fighter;
}

gp::Fighter wolf_fighter() {
    gp::Fighter fighter;
    fighter.attribute[gp::AttrHitpoints] = 60;
    fighter.attribute[gp::AttrHitpointsMax] = 60;
    fighter.attribute[gp::AttrStrength] = 30;
    fighter.damage_type = 1 << gp::DamageEdge;
    fighter.human = false;
    fighter.semi_human = false;
    fighter.monster = true;
    for (const size_t index : {gp::DamageBlunt, gp::DamageEdge, gp::DamageFire, gp::DamageFly}) {
        fighter.protection[index] = 30;
    }
    return fighter;
}

gp::ItemDef sword(int32_t damage) {
    gp::ItemDef item;
    item.instance = "ITMW_TEST_SWORD";
    item.kind = gp::ItemKind::MeleeOneHanded;
    item.category = gp::ItemCategory::Weapon;
    item.damage_type = 1 << gp::DamageEdge;
    item.damage_total = damage;
    item.damage[gp::DamageEdge] = damage;
    return item;
}

gp::DamageRules gothic2_rules() {
    gp::DamageRules rules;
    rules.minimal_damage = 5;
    rules.minimal_percent = 10;
    return rules;
}

}

GP_TEST(combat_weapon_modes_and_tags) {
    GP_CHECK(gp::weapon_mode_of_tag("1H") == gp::WeaponMode::Melee1H);
    GP_CHECK(gp::weapon_mode_of_tag("2H") == gp::WeaponMode::Melee2H);
    GP_CHECK(gp::weapon_mode_of_tag("FIST") == gp::WeaponMode::Fist);
    GP_CHECK(gp::weapon_mode_of_tag("") == gp::WeaponMode::None);
    GP_CHECK(gp::weapon_mode_of_tag("BOW") == gp::WeaponMode::Bow);
    GP_CHECK(std::string(gp::weapon_mode_prefix(gp::WeaponMode::Melee2H)) == "2H");
    GP_CHECK(std::string(gp::weapon_mode_prefix(gp::WeaponMode::None)).empty());
    GP_CHECK(gp::fight_mode_value(gp::WeaponMode::Melee1H) == 2);
    GP_CHECK(gp::fight_mode_value(gp::WeaponMode::Fist) == 1);
    GP_CHECK(gp::melee_mode(gp::WeaponMode::Melee2H) && !gp::melee_mode(gp::WeaponMode::Bow));
}

GP_TEST(combat_damage_is_weapon_plus_strength_minus_protection) {
    const gp::Fighter hero = human_fighter();
    const gp::Fighter wolf = wolf_fighter();
    const gp::DamageRules rules = gothic2_rules();
    uint32_t random = 7;

    const gp::ItemDef blade = sword(40);
    const gp::Attack armed = gp::melee_attack(hero, &blade, gp::WeaponMode::Melee1H);
    GP_CHECK(armed.damage_type == 1 << gp::DamageEdge);
    GP_CHECK(armed.damage[gp::DamageEdge] == 40);
    const gp::Hit cut = gp::resolve_hit(armed, wolf, random, rules, &hero);
    GP_CHECK(cut.hit);
    GP_CHECK(cut.damage == 20);

    const gp::Attack fists = gp::melee_attack(hero, nullptr, gp::WeaponMode::Fist);
    GP_CHECK(fists.damage_type == 1 << gp::DamageBlunt);
    const gp::Hit punch = gp::resolve_hit(fists, wolf, random, rules, &hero);
    GP_CHECK(punch.hit);
    GP_CHECK(!punch.full);
    GP_CHECK(punch.damage == 5);

    const gp::Attack bite = gp::melee_attack(wolf, nullptr, gp::WeaponMode::Fist);
    const gp::Hit bitten = gp::resolve_hit(bite, hero, random, rules, &wolf);
    GP_CHECK(bitten.damage == 30);
}

GP_TEST(combat_protection_minus_one_is_immunity_and_immortals_take_nothing) {
    gp::Fighter target = human_fighter();
    target.protection[gp::DamageEdge] = -1;
    const gp::Fighter attacker = wolf_fighter();
    uint32_t random = 11;
    const gp::Attack attack = gp::melee_attack(attacker, nullptr, gp::WeaponMode::Fist);
    const gp::Hit immune = gp::resolve_hit(attack, target, random, gothic2_rules(), &attacker);
    GP_CHECK(immune.hit);
    GP_CHECK(immune.immune);
    GP_CHECK(immune.damage == 0);

    gp::Fighter immortal = human_fighter();
    immortal.immortal = true;
    GP_CHECK(gp::resolve_hit(attack, immortal, random, gothic2_rules(), &attacker).damage == 0);
}

GP_TEST(combat_damage_multiplier_and_split_strength) {
    gp::Fighter attacker = human_fighter();
    attacker.attribute[gp::AttrStrength] = 20;
    gp::Fighter target = human_fighter();
    target.protection[gp::DamageEdge] = 5;
    target.protection[gp::DamageBlunt] = 5;
    uint32_t random = 3;

    gp::ItemDef club = sword(10);
    club.damage_type = (1 << gp::DamageEdge) | (1 << gp::DamageBlunt);
    club.damage[gp::DamageEdge] = 10;
    club.damage[gp::DamageBlunt] = 10;
    const gp::Attack attack = gp::melee_attack(attacker, &club, gp::WeaponMode::Melee1H);
    GP_CHECK(attack.damage[gp::DamageEdge] == 10);
    GP_CHECK(attack.damage[gp::DamageBlunt] == 10);
    const gp::Hit hit = gp::resolve_hit(attack, target, random, gothic2_rules(), &attacker);
    GP_CHECK(hit.damage == 30);

    gp::Attack doubled = attack;
    doubled.multiplier = 2.0f;
    GP_CHECK(gp::resolve_hit(doubled, target, random, gothic2_rules(), &attacker).damage == 50);
}

GP_TEST(combat_ranged_rolls_the_hit_chance) {
    gp::ItemDef bow = sword(20);
    bow.kind = gp::ItemKind::Bow;
    bow.damage = {};
    bow.damage[gp::DamagePoint] = 25;
    const gp::Attack shot = gp::ranged_attack(&bow, nullptr, gp::WeaponMode::Bow, false);
    GP_CHECK(shot.damage_type == 1 << gp::DamagePoint);
    GP_CHECK(shot.total == 25.0f);
    GP_CHECK(gp::ranged_hit_chance(40, 0.0f, 1500.0f, 4500.0f) == 100);
    GP_CHECK(gp::ranged_hit_chance(40, 1500.0f, 1500.0f, 4500.0f) == 40);
    GP_CHECK(gp::ranged_hit_chance(40, 3000.0f, 1500.0f, 4500.0f) == 13);
}

GP_TEST(combat_hit_cone_covers_the_reach_in_front) {
    const gp::Vec3 origin{0, 0, 0};
    const float reach = 160.0f;
    const float azimuth = 60.0f * 3.14159265f / 180.0f;
    GP_CHECK(gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{0, 0, 140}, 35, 180));
    GP_CHECK(!gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{0, 0, 260}, 35, 180));
    GP_CHECK(!gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{0, 0, -140}, 35, 180));
    GP_CHECK(gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{100, 0, 100}, 35, 180));
    GP_CHECK(!gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{140, 0, 20}, 35, 180));
    GP_CHECK(gp::in_hit_cone(origin, 1.5707963f, reach, azimuth, 200, gp::Vec3{140, 0, 20}, 35, 180));
    GP_CHECK(!gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{0, 400, 140}, 35, 180));
    GP_CHECK(gp::in_hit_cone(origin, 0, reach, azimuth, 200, gp::Vec3{0, -170, 140}, 35, 180));
}

GP_TEST(combat_attitudes_come_from_the_guild_table) {
    gp::AttitudeTable table;
    table.reset(6, 3);
    std::vector<int32_t> guilds = {gp::kAttitudeNeutral,  gp::kAttitudeFriendly, gp::kAttitudeHostile,
                                   gp::kAttitudeFriendly, gp::kAttitudeNeutral,  gp::kAttitudeNeutral,
                                   gp::kAttitudeHostile,  gp::kAttitudeNeutral,  gp::kAttitudeFriendly};
    table.seed(guilds);
    GP_CHECK(table.get(0, 1) == gp::kAttitudeFriendly);
    GP_CHECK(table.get(0, 2) == gp::kAttitudeHostile);
    GP_CHECK(table.get(2, 2) == gp::kAttitudeFriendly);
    GP_CHECK(table.get(4, 5) == gp::kAttitudeNeutral);
    table.set(4, 1, gp::kAttitudeHostile);
    GP_CHECK(table.get(4, 1) == gp::kAttitudeHostile);
    GP_CHECK(table.get(1, 4) == gp::kAttitudeNeutral);
    GP_CHECK(table.get(9, 1) == gp::kAttitudeNeutral);
}

GP_TEST(integration_gothic2_fight_table) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::FightTable table;
    std::string error;
    GP_REQUIRE(gp::load_fight_table(dir, table, &error));
    size_t tactics = 0;
    for (const gp::FightTactic& tactic : table.tactics()) {
        if (tactic.id != 0) ++tactics;
    }
    GP_CHECK(tactics >= 20);

    const gp::FightMoves* focus = table.moves(42, gp::FightSituation::MeleeFocus);
    GP_REQUIRE(focus != nullptr);
    GP_CHECK(focus->count == 1);
    GP_CHECK(focus->moves[0] == gp::FightMove::Attack);

    const gp::FightMoves* prehit = table.moves(42, gp::FightSituation::EnemyPrehit);
    GP_REQUIRE(prehit != nullptr);
    GP_CHECK(prehit->count == 2);
    GP_CHECK(prehit->moves[0] == gp::FightMove::Parade);
    GP_CHECK(prehit->moves[1] == gp::FightMove::JumpBack);

    const gp::FightMoves* away = table.moves(42, gp::FightSituation::AwayFocus);
    GP_REQUIRE(away != nullptr);
    GP_CHECK(away->count == 6);
    int runs = 0;
    uint32_t random = 99;
    for (int i = 0; i < 600; ++i) {
        if (table.pick(42, gp::FightSituation::AwayFocus, random) == gp::FightMove::Run) ++runs;
    }
    GP_CHECK(runs > 50 && runs < 150);
    GP_CHECK(table.moves(0, gp::FightSituation::MeleeFocus) == nullptr);
    GP_CHECK(table.pick(999, gp::FightSituation::MeleeFocus, random) == gp::FightMove::None);
}

GP_TEST(integration_gothic2_attack_windows_from_the_model_script) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    if (vfs.mount_game(dir) == 0) GP_SKIP("no archives");
    gp::ActorAsset asset;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "", "S_RUN", asset));

    const int32_t combo = asset.ensure_animation(vfs, "S_1HATTACK");
    GP_REQUIRE(combo >= 0);
    const gp::AttackTiming timing = gp::attack_timing(asset, combo);
    GP_REQUIRE(timing.swings.size() == 2);
    GP_CHECK(timing.limb == "ZS_RIGHTHAND");
    GP_CHECK(std::fabs(timing.swings[0].hit - 0.205f) < 0.02f);
    GP_CHECK(std::fabs(timing.swings[0].hit_end - 0.82f) < 0.03f);
    GP_CHECK(std::fabs(timing.swings[1].hit - 1.19f) < 0.03f);
    GP_CHECK(timing.swings[0].window_begin > timing.swings[0].hit);
    GP_CHECK(timing.in_window((timing.swings[0].window_begin + timing.swings[0].window_end) * 0.5f));
    GP_CHECK(!timing.in_window(0.05f));
    GP_CHECK(timing.swing_at(0.1f) == 0);
    GP_CHECK(timing.swing_at(1.0f) == 1);
    GP_CHECK(timing.swing_at(9.0f) < 0);

    const int32_t side = asset.ensure_animation(vfs, "T_1HATTACKL");
    GP_REQUIRE(side >= 0);
    const gp::AttackTiming left = gp::attack_timing(asset, side);
    GP_REQUIRE(left.swings.size() == 1);
    GP_CHECK(std::fabs(left.swings[0].hit - 0.166f) < 0.02f);
    const int32_t side_right = asset.ensure_animation(vfs, "T_1HATTACKR");
    const gp::AttackTiming right = gp::attack_timing(asset, side_right);
    GP_REQUIRE(right.swings.size() == 1);
    GP_CHECK(std::fabs(right.swings[0].hit - left.swings[0].hit) < 0.001f);

    const int32_t fist = asset.ensure_animation(vfs, "S_FISTATTACK");
    GP_REQUIRE(fist >= 0);
    const gp::AttackTiming punch = gp::attack_timing(asset, fist);
    GP_REQUIRE(punch.swings.size() == 2);
    GP_CHECK(punch.limb == "BIP01 R HAND");
    GP_CHECK(punch.swings[0].window_end > punch.swings[0].window_begin);

    const int32_t parade = asset.ensure_animation(vfs, "T_1HPARADE_0");
    GP_REQUIRE(parade >= 0);
    const gp::AttackTiming block = gp::attack_timing(asset, parade);
    GP_REQUIRE(block.swings.size() == 1);
    GP_CHECK(block.swings[0].hit < 0);
    GP_CHECK(block.in_window(0.2f));
    GP_CHECK(!block.in_window(0.58f));

    const int32_t walk = asset.ensure_animation(vfs, "S_RUNL");
    GP_CHECK(!gp::attack_timing(asset, walk).valid());
}

GP_TEST(integration_gothic2_guild_fight_ranges) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(file != nullptr);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::DaedalusVm vm(script);
    gp::Population population;
    GP_REQUIRE(gp::populate_world(vm, "NEWWORLD.ZEN", population));
    GP_REQUIRE(population.hero != gp::kNoHero);
    const gp::GuildMovement human = population.movement_of(population.npcs[population.hero]);
    GP_CHECK(std::fabs(human.fight_range_base - 60.0f) < 0.5f);
    GP_CHECK(std::fabs(human.fight_range_fist - 50.0f) < 0.5f);
    GP_CHECK(std::fabs(human.fight_range_away - 100.0f) < 0.5f);

    gp::FightRanges ranges;
    ranges.base = human.fight_range_base;
    ranges.fist = human.fight_range_fist;
    ranges.away = human.fight_range_away;
    ranges.sword_1h = human.fight_range_1hs;
    ranges.axe_1h = human.fight_range_1ha;
    GP_CHECK(std::fabs(ranges.reach(gp::WeaponMode::Fist, nullptr) - 110.0f) < 0.5f);
    GP_CHECK(std::fabs(ranges.reach(gp::WeaponMode::Melee1H, nullptr) - 110.0f) < 0.5f);
    GP_CHECK(std::fabs(ranges.approach() - 160.0f) < 0.5f);
}
