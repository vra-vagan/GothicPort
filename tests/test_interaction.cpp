#include "test.h"

#include "gp/daedalus.h"
#include "gp/interaction.h"
#include "gp/mapped_file.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

namespace {

gp::Vob item_vob(const std::string& instance, const gp::Vec3& position) {
    gp::Vob vob;
    vob.class_name = "oCItem:zCVob";
    vob.name = instance;
    vob.show_visual = false;
    vob.cd_static = true;
    vob.cd_dyn = true;
    vob.transform.position = position;
    return vob;
}

}

GP_TEST(interaction_resolves_focus_into_an_action) {
    gp::Interaction interaction;
    gp::FocusPick focus;
    focus.kind = gp::FocusKind::Npc;
    focus.index = 3;
    GP_CHECK(interaction.resolve(focus).kind == gp::ActionKind::Talk);

    focus.kind = gp::FocusKind::Item;
    GP_CHECK(interaction.resolve(focus).kind == gp::ActionKind::None);
    GP_CHECK(std::string(gp::action_kind_name(gp::ActionKind::Take)) == "take");
}

GP_TEST(integration_interaction_takes_a_world_item) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("GP_GAME_DIR_G2 not set");

    gp::Vfs vfs;
    if (vfs.mount_game(dir) == 0) GP_SKIP("no archives");
    auto world = std::make_shared<gp::World>();
    std::string error;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), *world, &error));

    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"), &error);
    GP_REQUIRE(file != nullptr);
    auto script = std::make_shared<gp::DaedalusScript>();
    GP_REQUIRE(script->load(file->bytes(), &error));
    gp::DaedalusVm vm(*script);
    gp::Population population;
    gp::populate_world(vm, "NEWWORLD.ZEN", population);
    gp::ItemCatalog catalog(vm);

    const size_t before = world->vobs.size();
    const size_t ready = gp::prepare_world_items(*world, population, catalog);
    GP_CHECK(ready > 100);
    GP_CHECK(world->vobs.size() > before);

    size_t visible = 0;
    size_t collides = 0;
    uint32_t sample = 0;
    bool found = false;
    for (uint32_t i = 0; i < world->vobs.size(); ++i) {
        const gp::Vob& vob = world->vobs[i];
        if (!vob.class_name.starts_with("oCItem")) continue;
        if (vob.show_visual && !vob.visual.empty()) ++visible;
        if (vob.cd_dyn || vob.cd_static) ++collides;
        if (!found && catalog.def(vob.name)) {
            sample = i;
            found = true;
        }
    }
    GP_CHECK(visible == ready);
    GP_CHECK(collides == 0);
    GP_REQUIRE(found);

    gp::Inventory inventory;
    gp::Interaction interaction;
    interaction.set_world(world);
    interaction.set_catalog(&catalog);
    interaction.set_inventory(&inventory);

    gp::FocusPick focus;
    focus.kind = gp::FocusKind::Item;
    focus.index = sample;
    const gp::ActionTarget target = interaction.resolve(focus);
    GP_REQUIRE(target.kind == gp::ActionKind::Take);
    GP_CHECK(target.item >= 0);
    GP_CHECK(!target.name.empty());

    const gp::Vec3 item = world->vobs[sample].transform.position;
    interaction.set_user_position(gp::Vec3{item.x + 250.0f, item.y, item.z});
    GP_CHECK(!interaction.approach(target).needed);

    gp::TakenItem taken;
    GP_REQUIRE(interaction.take(target, &taken));
    GP_CHECK(inventory.count(target.item) == 1);
    GP_CHECK(taken.amount == 1);
    GP_CHECK(interaction.taken(sample));
    GP_CHECK(interaction.resolve(focus).kind == gp::ActionKind::None);
}

GP_TEST(interaction_keeps_items_out_of_the_way) {
    auto world = std::make_shared<gp::World>();
    world->vobs.push_back(item_vob("ITFO_APPLE", gp::Vec3{0, 0, 0}));
    gp::Interaction interaction;
    interaction.set_world(world);
    gp::FocusPick focus;
    focus.kind = gp::FocusKind::Item;
    focus.index = 0;
    const gp::ActionTarget target = interaction.resolve(focus);
    GP_CHECK(target.kind == gp::ActionKind::None);
    GP_CHECK(target.name.empty());
    GP_CHECK(!interaction.busy());
}

namespace {

struct DropCase {
    int32_t weapon = -1;
    int32_t armor = -1;
    int32_t ammo = -1;
};

DropCase find_drop_items(gp::ItemCatalog& catalog) {
    DropCase found;
    for (int32_t symbol : catalog.symbols()) {
        const gp::ItemDef* def = catalog.def(symbol);
        if (!def || def->visual.empty()) continue;
        const int32_t flags = def->main_flag | def->flags;
        const bool no_split = catalog.constants().no_split != 0 && (flags & catalog.constants().no_split) != 0;
        if (found.weapon < 0 && def->kind == gp::ItemKind::MeleeOneHanded && !no_split) found.weapon = symbol;
        if (found.armor < 0 && def->kind == gp::ItemKind::Armor) found.armor = symbol;
        if (found.ammo < 0 && def->kind == gp::ItemKind::Ammo) found.ammo = symbol;
    }
    return found;
}

void check_inventory_drop(const char* dir, bool gothic1) {
    std::string error;
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"), &error);
    GP_REQUIRE(file != nullptr);
    auto script = std::make_shared<gp::DaedalusScript>();
    GP_REQUIRE(script->load(file->bytes(), &error));
    gp::DaedalusVm vm(*script);
    gp::ItemCatalog catalog(vm);
    const DropCase items = find_drop_items(catalog);
    GP_REQUIRE(items.weapon >= 0 && items.armor >= 0 && items.ammo >= 0);

    auto world = std::make_shared<gp::World>();
    world->bsp_version = gothic1 ? gp::kBspVersionGothic1 : 0;
    gp::Inventory inventory;
    gp::Interaction interaction;
    interaction.set_world(world);
    interaction.set_catalog(&catalog);
    interaction.set_inventory(&inventory);

    GP_REQUIRE(inventory.equip(catalog, items.weapon));
    const gp::InventoryDrop weapon = interaction.drop_from_inventory(items.weapon);
    if (gothic1) {
        GP_CHECK(weapon == gp::InventoryDrop::Dropping);
        GP_CHECK(inventory.count(items.weapon) == 0);
    } else {
        GP_CHECK(weapon == gp::InventoryDrop::Unequipped);
        GP_CHECK(inventory.count(items.weapon) == 1);
        GP_CHECK(interaction.dropped().empty());
    }
    GP_CHECK(!inventory.is_equipped(items.weapon));

    GP_REQUIRE(inventory.equip(catalog, items.armor));
    GP_CHECK(interaction.drop_from_inventory(items.armor) == gp::InventoryDrop::Dropping);
    GP_CHECK(inventory.count(items.armor) == 0);
    GP_CHECK(!inventory.is_equipped(items.armor));

    inventory.add(items.ammo, 37);
    GP_CHECK(interaction.drop_from_inventory(items.ammo) == gp::InventoryDrop::Dropping);
    GP_CHECK(inventory.count(items.ammo) == 0);
    GP_REQUIRE(!interaction.dropped().empty());
    GP_CHECK(interaction.dropped().back().item == items.ammo);
    GP_CHECK(interaction.dropped().back().amount == 37);
}

}

GP_TEST(integration_inventory_drop_follows_the_original_gothic2) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("GP_GAME_DIR_G2 not set");
    check_inventory_drop(dir, false);
}

GP_TEST(integration_inventory_drop_follows_the_original_gothic1) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("GP_GAME_DIR_G1 not set");
    check_inventory_drop(dir, true);
}

GP_TEST(interaction_offers_plunder_on_a_downed_npc) {
    gp::Interaction interaction;
    gp::FocusPick focus;
    focus.kind = gp::FocusKind::Npc;
    focus.index = 3;
    GP_CHECK(interaction.resolve(focus).kind == gp::ActionKind::Talk);
    interaction.set_downed([](uint32_t actor) { return actor == 3; });
    const gp::ActionTarget target = interaction.resolve(focus);
    GP_CHECK(target.kind == gp::ActionKind::Plunder);
    GP_CHECK(std::string(interaction.icon_of(target.kind)) == interaction.icon_of(gp::ActionKind::Take));
    GP_CHECK(std::string(gp::action_kind_name(gp::ActionKind::Plunder)) == "plunder");
    focus.index = 4;
    GP_CHECK(interaction.resolve(focus).kind == gp::ActionKind::Talk);
}
