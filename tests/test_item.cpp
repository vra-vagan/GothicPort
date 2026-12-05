#include "test.h"

#include "gp/daedalus.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/mapped_file.h"
#include "gp/population.h"

#include <cstdlib>
#include <string>

GP_TEST(inventory_revision_changes_with_the_bag) {
    gp::Inventory bag;
    uint64_t seen = bag.revision();
    auto changed = [&]() {
        const bool moved = bag.revision() != seen;
        seen = bag.revision();
        return moved;
    };
    bag.add(7, 2);
    GP_CHECK(changed());
    GP_CHECK(bag.equip(gp::EquipSlot::Melee, 7));
    GP_CHECK(changed());
    bag.remove(7, 1);
    GP_CHECK(changed());
    GP_CHECK(bag.remove(8, 1) == 0);
    GP_CHECK(!changed());
    bag.remove(7, 1);
    GP_CHECK(changed());
    GP_CHECK(!bag.is_equipped(7));
    bag.unequip(gp::EquipSlot::Melee);
    GP_CHECK(!changed());
    bag.set(9, 3);
    GP_CHECK(changed());
    bag.clear();
    GP_CHECK(changed());
}

GP_TEST(inventory_stacks_and_equipment) {
    gp::Inventory inventory;
    GP_CHECK(inventory.empty());
    GP_CHECK(inventory.add(10, 3) == 3);
    GP_CHECK(inventory.add(10, 2) == 5);
    GP_CHECK(inventory.add(11, 1) == 1);
    GP_CHECK(inventory.size() == 2);
    GP_CHECK(inventory.count(10) == 5);
    GP_CHECK(inventory.count(12) == 0);
    GP_CHECK(inventory.remove(10, 2) == 2);
    GP_CHECK(inventory.count(10) == 3);
    GP_CHECK(inventory.remove(12, 1) == 0);
    GP_CHECK(inventory.add(-1, 1) == 0);
    GP_CHECK(inventory.add(13, 0) == 0);

    GP_CHECK(inventory.equip(gp::EquipSlot::Melee, 10));
    GP_CHECK(inventory.equipped(gp::EquipSlot::Melee) == 10);
    GP_CHECK(inventory.is_equipped(10));
    GP_CHECK(!inventory.equip(gp::EquipSlot::Armor, 99));
    GP_CHECK(inventory.equip(gp::EquipSlot::Armor, 11));
    GP_CHECK(inventory.equipment().size() == 2);
    GP_CHECK(inventory.equip(gp::EquipSlot::Ranged, 10));
    GP_CHECK(inventory.equipped(gp::EquipSlot::Melee) == -1);
    GP_CHECK(inventory.equipped(gp::EquipSlot::Ranged) == 10);
    inventory.remove(10, 3);
    GP_CHECK(inventory.equipped(gp::EquipSlot::Ranged) == -1);
    GP_CHECK(inventory.count(10) == 0);
    inventory.set(14, 7);
    GP_CHECK(inventory.count(14) == 7);
    inventory.set(14, 0);
    GP_CHECK(inventory.count(14) == 0);
}

namespace {

bool load_script(const char* dir, gp::DaedalusScript& script, std::unique_ptr<gp::MappedFile>& file) {
    file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    return file && script.load(file->bytes());
}

}

GP_TEST(integration_gothic2_items) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::DaedalusScript script;
    std::unique_ptr<gp::MappedFile> file;
    GP_REQUIRE(load_script(dir, script, file));
    gp::DaedalusVm vm(script);
    gp::ItemCatalog catalog(vm);
    const gp::ItemConstants& constants = catalog.constants();

    const std::vector<int32_t> all = catalog.symbols();
    GP_CHECK(all.size() > 800);

    const gp::ItemDef* sword = catalog.def("ITMW_1H_BLESSED_01");
    GP_REQUIRE(sword);
    GP_CHECK(sword->category == gp::ItemCategory::Weapon);
    GP_CHECK(sword->kind == gp::ItemKind::MeleeOneHanded);
    GP_CHECK(sword->name == "Rough Ore Blade");
    GP_CHECK(sword->value == 2000);
    GP_CHECK(sword->damage_total == 100);
    GP_CHECK(sword->requirement(constants.atr_strength) == 100);
    GP_CHECK(sword->visual == "ITMW_030_1H_PAL_SWORD_BASTARD_RAW_01.3DS");
    GP_CHECK(sword->has_flag(constants.mission));
    GP_CHECK(sword->equippable());

    const gp::ItemDef* armor = catalog.def("ITAR_PAL_M");
    GP_REQUIRE(armor);
    GP_CHECK(armor->kind == gp::ItemKind::Armor);
    GP_CHECK(armor->visual_change == "ARMOR_PAL_M.ASC");
    GP_CHECK(armor->protection[2] == 100);
    GP_CHECK(armor->protection[3] == 50);

    const gp::ItemDef* bow = catalog.def("ITRW_BOW_L_01");
    GP_REQUIRE(bow);
    GP_CHECK(bow->kind == gp::ItemKind::Bow);
    GP_CHECK(bow->requirement(constants.atr_dexterity) == 10);
    GP_REQUIRE(bow->munition >= 0);
    GP_CHECK(script.symbols[bow->munition].name == "ITRW_ARROW");

    const gp::ItemDef* arrow = catalog.def("ITRW_ARROW");
    GP_REQUIRE(arrow);
    GP_CHECK(arrow->kind == gp::ItemKind::Ammo);

    const gp::ItemDef* apple = catalog.def("ITFO_APPLE");
    GP_REQUIRE(apple);
    GP_CHECK(apple->category == gp::ItemCategory::Food);
    GP_CHECK(apple->text[1] == "Hitpoint bonus:" && apple->count[1] == 3);
    GP_CHECK(apple->scheme == "FOOD");
    GP_CHECK(!apple->equippable());

    const gp::ItemDef* rune = catalog.def("ITRU_FIREBOLT");
    const gp::ItemDef* scroll = catalog.def("ITSC_FIREBOLT");
    GP_REQUIRE(rune && scroll);
    GP_CHECK(rune->kind == gp::ItemKind::Rune && rune->magic_circle > 0);
    GP_CHECK(scroll->kind == gp::ItemKind::Scroll);
    GP_CHECK(rune->category == gp::ItemCategory::Rune && scroll->category == gp::ItemCategory::Rune);

    gp::Inventory inventory;
    inventory.add(sword->symbol, 2);
    inventory.add(apple->symbol, 5);
    GP_CHECK(inventory.value(catalog) == 2 * 2000 + 5 * 8);
    GP_CHECK(inventory.weight(catalog) == 2 * sword->weight + 5 * apple->weight);
    GP_REQUIRE(inventory.equip(catalog, armor->symbol));
    GP_CHECK(inventory.equipped(gp::EquipSlot::Armor) == armor->symbol);
    GP_CHECK(inventory.count(armor->symbol) == 1);
    GP_CHECK(inventory.protection(catalog, 2) == 100);
    GP_REQUIRE(inventory.equip(catalog, sword->symbol));
    GP_CHECK(inventory.equipped(gp::EquipSlot::Melee) == sword->symbol);
    GP_REQUIRE(inventory.equip(catalog, bow->symbol));
    GP_CHECK(inventory.equipped(gp::EquipSlot::Ranged) == bow->symbol);
    GP_CHECK(!inventory.equip(catalog, apple->symbol));
    const auto food = inventory.category(catalog, gp::ItemCategory::Food);
    GP_REQUIRE(food.size() == 1);
    GP_CHECK(food[0].item == apple->symbol && food[0].count == 5);
    GP_CHECK(inventory.category(catalog, gp::ItemCategory::Weapon).size() == 2);
    inventory.remove(sword->symbol, 2);
    GP_CHECK(inventory.equipped(gp::EquipSlot::Melee) == -1);
}

GP_TEST(integration_gothic2_world_items_and_npc_inventories) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::DaedalusScript script;
    std::unique_ptr<gp::MappedFile> file;
    GP_REQUIRE(load_script(dir, script, file));
    gp::Population population;
    GP_REQUIRE(gp::populate_world(script, "NEWWORLD.ZEN", population));
    GP_CHECK(population.items.size() > 50);
    size_t named = 0;
    for (const gp::WorldItem& item : population.items) {
        GP_REQUIRE(item.instance >= 0 && static_cast<size_t>(item.instance) < script.symbols.size());
        GP_REQUIRE(item.count >= 1);
        named += !item.name.empty();
    }
    GP_CHECK(named == population.items.size());

    gp::DaedalusVm vm(script);
    gp::ItemCatalog catalog(vm);
    const gp::ItemDef* gold = catalog.def("ITMI_GOLD");
    GP_REQUIRE(gold);
    size_t with_items = 0;
    size_t with_gold = 0;
    size_t equipped = 0;
    for (const gp::Npc& npc : population.npcs) {
        with_items += !npc.inventory.empty();
        with_gold += npc.inventory.count(gold->symbol) > 0;
        equipped += npc.inventory.equipment().size();
    }
    GP_CHECK(with_items > 300);
    GP_CHECK(with_gold > 100);
    GP_CHECK(equipped > 300);
}
