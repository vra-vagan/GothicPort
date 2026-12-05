#include "test.h"

#include "gp/daedalus.h"
#include "gp/dialogue.h"
#include "gp/document.h"
#include "gp/mapped_file.h"
#include "gp/menu_def.h"
#include "gp/population.h"
#include "gp/ui_dialogue.h"
#include "gp/ui_state.h"

#include <cstdlib>
#include <memory>
#include <string>

namespace {

struct Game {
    gp::DaedalusScript script;
    std::unique_ptr<gp::MappedFile> file;
    std::unique_ptr<gp::DaedalusVm> vm;
    gp::Population population;
    gp::MenuScript menus;
    std::string directory;

    gp::DaedalusInstance* hero() {
        if (population.hero != gp::kNoHero && population.npcs[population.hero].script_instance) {
            return population.npcs[population.hero].script_instance;
        }
        const int32_t symbol = script.index_of("PC_HERO");
        return symbol >= 0 ? vm->init_instance(uint32_t(symbol)) : nullptr;
    }

    gp::Inventory& hero_items() {
        static gp::Inventory empty;
        if (population.hero == gp::kNoHero) return empty;
        return population.npcs[population.hero].inventory;
    }
};

bool open_game(const char* variable, const char* world, Game& game) {
    const char* dir = std::getenv(variable);
    if (!dir) return false;
    game.directory = dir;
    std::string error;
    game.file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"), &error);
    if (!game.file || !game.script.load(game.file->bytes(), &error)) return false;
    game.vm = std::make_unique<gp::DaedalusVm>(game.script);
    gp::populate_world(*game.vm, world, game.population);
    game.menus.load(dir);
    return true;
}

gp::UiLinks links_of(Game& game, const std::vector<gp::JournalTopic>* journal = nullptr) {
    gp::UiLinks links;
    links.vm = game.vm.get();
    links.hero = game.hero();
    links.menus = game.menus.loaded() ? &game.menus : nullptr;
    links.journal = journal;
    links.day = 2;
    links.minutes_of_day = 13 * 60 + 45;
    return links;
}

size_t count_rows(const std::vector<gp::UiSection>& sections) {
    size_t rows = 0;
    for (const gp::UiSection& section : sections) rows += section.rows.size();
    return rows;
}

}

GP_TEST(journal_tabs_split_by_status_and_kind) {
    std::vector<gp::JournalTopic> topics;
    topics.push_back({"Running mission", true, gp::JournalStatus::Running, {{"first", 1, 8, 0}}});
    topics.push_back({"Done mission", true, gp::JournalStatus::Success, {}});
    topics.push_back({"Lost mission", true, gp::JournalStatus::Failed, {}});
    topics.push_back({"Hearsay", false, gp::JournalStatus::Running, {{"a", 1, 9, 0}, {"b", 1, 9, 30}}});
    topics.push_back({"Gone", true, gp::JournalStatus::Obsolete, {}});

    gp::UiLinks links;
    links.journal = &topics;
    links.day = 3;
    links.minutes_of_day = 20 * 60 + 5;
    const gp::UiJournal journal = gp::build_ui_journal(links);
    GP_CHECK(journal.day == 3);
    GP_CHECK(journal.hour == 20);
    GP_CHECK(journal.minute == 5);
    GP_REQUIRE(journal.tabs[size_t(gp::UiLogTab::Running)].size() == 1);
    GP_CHECK(journal.tabs[size_t(gp::UiLogTab::Running)][0].title == "Running mission");
    GP_CHECK(journal.tabs[size_t(gp::UiLogTab::Running)][0].notes.size() == 1);
    GP_CHECK(journal.tabs[size_t(gp::UiLogTab::Success)].size() == 1);
    GP_CHECK(journal.tabs[size_t(gp::UiLogTab::Failed)].size() == 1);
    GP_REQUIRE(journal.tabs[size_t(gp::UiLogTab::Notes)].size() == 1);
    GP_CHECK(journal.tabs[size_t(gp::UiLogTab::Notes)][0].notes.size() == 2);
    for (size_t i = 0; i < size_t(gp::UiLogTab::Count); ++i) GP_CHECK(!journal.tab_titles[i].empty());
}

GP_TEST(loading_images_prefer_the_world) {
    const std::vector<std::string> images = gp::ui_loading_images("NewWorld.zen");
    GP_REQUIRE(images.size() == 2);
    GP_CHECK(images[0] == "LOADING_NEWWORLD.TGA");
    GP_CHECK(images[1] == "LOADING.TGA");
    GP_CHECK(gp::ui_loading_images("").size() == 1);
}

GP_TEST(status_mobile_layout_follows_the_port) {
    gp::UiStatus status;
    gp::UiSection character;
    character.x = 500;
    character.width = 2788;
    character.y = 1000;
    for (int i = 0; i < 5; ++i) {
        gp::UiRow row;
        row.y = 1450 + i * 300;
        character.rows.push_back(row);
    }
    character.rows[0].extra_x = 2300;
    gp::UiSection attributes;
    attributes.x = 500;
    attributes.width = 2788;
    attributes.y = 3250;
    for (int i = 0; i < 4; ++i) {
        gp::UiRow row;
        row.y = 3700 + i * 300;
        attributes.rows.push_back(row);
    }
    gp::UiSection skills;
    skills.x = 3800;
    skills.width = 3892;
    skills.y = 1000;
    for (int y : {1450, 1750, 2050, 2350, 2950}) {
        gp::UiRow row;
        row.y = y;
        row.extra_x = 6000;
        skills.rows.push_back(row);
    }
    status.left = {character, attributes};
    status.right = {skills};
    gp::layout_ui_status_mobile(status);
    GP_CHECK(status.left[0].y == 914);
    GP_CHECK(status.left[1].y == 3371);
    GP_CHECK(status.left[0].x == 654);
    GP_CHECK(status.left[0].width == 2860 - 654);
    GP_CHECK(status.left[0].title_width == 2370);
    GP_CHECK(status.left[0].rows[0].y == 914 + 457);
    GP_CHECK(status.left[0].rows[4].y == 914 + 457 + 4 * 286);
    GP_CHECK(status.left[1].rows[0].y == 3371 + 457);
    GP_CHECK(status.left[0].rows[0].extra_x == 654 + (2300 - 500) * (2860 - 654) / 2788);
    GP_CHECK(status.right[0].x == 3391);
    GP_CHECK(status.right[0].rows[3].y == 914 + 457 + 3 * 286);
    GP_CHECK(status.right[0].rows[4].y == 914 + 457 + 5 * 286);
    GP_CHECK(status.right[0].rows[0].extra_x == 5556);
}

GP_TEST(state_without_links_stays_empty) {
    const gp::UiLinks links;
    gp::UiState state;
    GP_CHECK(!gp::build_ui_state(links, state));
    GP_CHECK(state.hud.bars.health_max == 0);
    GP_CHECK(state.status.left.empty());
    GP_CHECK(state.status.right.empty());
    GP_CHECK(state.inventory.items.empty());
    GP_CHECK(state.inventory.gold == 0);
    for (size_t i = 0; i < size_t(gp::UiLogTab::Count); ++i) GP_CHECK(state.journal.tabs[i].empty());
}

GP_TEST(integration_gothic2_menu_script) {
    Game game;
    if (!open_game("GP_GAME_DIR_G2", "NEWWORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    }
    GP_REQUIRE(game.menus.loaded());
    const gp::MenuDef* status = game.menus.menu("MENU_STATUS");
    GP_REQUIRE(status != nullptr);
    GP_CHECK(status->back_pic == "status_back.tga");
    GP_CHECK(status->items.size() > 30);
    const gp::MenuItemDef* heading = status->item("MENU_ITEM_ATTRIBUTE_HEADING");
    GP_REQUIRE(heading != nullptr);
    GP_CHECK(heading->centered());
    GP_CHECK(heading->type == gp::MenuItemType::Text);

    const gp::MenuDef* log = game.menus.menu("MENU_LOG");
    GP_REQUIRE(log != nullptr);
    const gp::MenuItemDef* tab = log->item("MENU_ITEM_SEL_MISSIONS_ACT");
    GP_REQUIRE(tab != nullptr);
    GP_CHECK(tab->selectable());
    GP_CHECK(tab->multiline());
    GP_CHECK(tab->text[0].find('\n') != std::string::npos);
    GP_CHECK(tab->text[0].find('\\') == std::string::npos);

    const gp::UiMenu menu = gp::build_ui_menu(game.menus, "MENU_MAIN", true);
    GP_CHECK(!menu.back_pic.empty());
    GP_CHECK(!menu.title_pic.empty());
    GP_REQUIRE(menu.entries.size() >= 5);
    bool resume = false;
    int32_t previous = -1;
    for (const gp::UiMenuEntry& entry : menu.entries) {
        GP_CHECK(!entry.label.empty());
        GP_CHECK(entry.y > previous);
        previous = entry.y;
        if (entry.action == gp::kMenuActionBack) resume = true;
    }
    GP_CHECK(resume);
    const gp::UiMenu outside = gp::build_ui_menu(game.menus, "MENU_MAIN", false);
    GP_CHECK(outside.entries.size() != menu.entries.size());
    GP_CHECK(gp::build_ui_save_slots(game.menus, true).size() >= 10);
}

GP_TEST(integration_gothic2_status_from_the_hero) {
    Game game;
    if (!open_game("GP_GAME_DIR_G2", "NEWWORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    }
    GP_REQUIRE(game.hero() != nullptr);
    gp::UiLinks links = links_of(game);
    links.talent = [](size_t talent) { return talent == 1 ? 2 : 0; };
    const gp::UiStatus status = gp::build_ui_status(links);
    GP_REQUIRE(status.left.size() >= 3);
    GP_REQUIRE(!status.right.empty());
    GP_CHECK(count_rows(status.left) >= 12);
    GP_CHECK(count_rows(status.right) >= 4);
    for (const gp::UiSection& section : status.left) {
        GP_CHECK(section.width > 0);
        for (const gp::UiRow& row : section.rows) GP_CHECK(row.y > 0);
    }

    const int32_t strength = game.vm->get_int(*game.hero(), "C_NPC.ATTRIBUTE", 4);
    bool found = false;
    for (const gp::UiSection& section : status.left) {
        for (const gp::UiRow& row : section.rows) {
            if (row.value == std::to_string(strength)) found = true;
        }
    }
    GP_CHECK(found);

    bool master = false;
    for (const gp::UiSection& section : status.right) {
        for (const gp::UiRow& row : section.rows) {
            if (!row.extra.empty() && row.extra != "-") master = true;
        }
    }
    GP_CHECK(master);
}

GP_TEST(integration_gothic2_inventory_and_trade) {
    Game game;
    if (!open_game("GP_GAME_DIR_G2", "NEWWORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    }
    gp::ItemCatalog catalog(*game.vm);
    const gp::ItemDef* sword = catalog.def("ITMW_1H_BAU_AXE");
    const gp::ItemDef* apple = catalog.def("ITFO_APPLE");
    const int32_t gold = gp::ui_currency_item(catalog);
    GP_REQUIRE(sword != nullptr && apple != nullptr && gold >= 0);

    gp::Inventory bag;
    bag.add(sword->symbol, 1);
    bag.add(apple->symbol, 3);
    bag.add(gold, 240);
    bag.equip(catalog, sword->symbol);

    const gp::UiInventory inventory = gp::build_ui_inventory(catalog, bag);
    GP_CHECK(inventory.gold == 240);
    GP_CHECK(!inventory.currency.empty());
    GP_REQUIRE(inventory.items.size() == 2);
    GP_CHECK(inventory.items[0].category == gp::UiItemCategory::Weapons);
    GP_CHECK(inventory.items[0].equipped);
    GP_CHECK(!inventory.items[0].info.empty());
    GP_CHECK(inventory.items[1].category == gp::UiItemCategory::Food);
    GP_CHECK(inventory.items[1].amount == 3);
    GP_REQUIRE(inventory.equipment.size() == 7);
    GP_CHECK(inventory.equipment[0].item == sword->symbol);
    GP_REQUIRE(inventory.spells.size() == gp::kSpellSlots);
    for (const gp::UiItem& spell : inventory.spells) GP_CHECK(spell.item < 0);

    GP_CHECK(gp::ui_item_price(catalog, apple->symbol, false) == apple->value);
    const int selling = gp::ui_item_price(catalog, apple->symbol, true);
    GP_CHECK(selling <= apple->value);

    gp::Inventory merchant;
    merchant.add(apple->symbol, 5);
    merchant.add(gold, 1000);
    gp::Dialogue dialogue(*game.vm, catalog);
    gp::UiDialogueSession session(dialogue, catalog);
    GP_REQUIRE(session.open_trade(bag, merchant, "Merchant"));
    GP_REQUIRE(session.trading());
    const gp::UiTrade& trade = session.trade();
    GP_CHECK(trade.partner == "Merchant");
    GP_CHECK(trade.merchant.gold == 1000);
    GP_REQUIRE(trade.merchant.items.size() == 1);
    GP_CHECK(trade.merchant.items[0].price == apple->value);

    GP_REQUIRE(session.buy(0));
    GP_CHECK(bag.count(apple->symbol) == 4);
    GP_CHECK(bag.count(gold) == 240 - apple->value);
    GP_CHECK(merchant.count(apple->symbol) == 4);

    const int before = bag.count(gold);
    GP_REQUIRE(session.sell(session.trade().player.items.size() - 1));
    GP_CHECK(bag.count(gold) == before + selling);
}

GP_TEST(integration_gothic1_barter_session) {
    Game game;
    if (!open_game("GP_GAME_DIR_G1", "WORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    }
    gp::ItemCatalog catalog(*game.vm);
    const gp::ItemDef* apple = catalog.def("ITFOAPPLE");
    const gp::ItemDef* ore = catalog.def("ITMINUGGET");
    const gp::ItemDef* sword = catalog.def("ITMW_1H_SWORD_SHORT_01");
    GP_REQUIRE(apple != nullptr && ore != nullptr && sword != nullptr);

    gp::Inventory bag;
    bag.add(ore->symbol, 10);
    bag.add(sword->symbol, 1);
    bag.equip(catalog, sword->symbol);
    gp::Inventory merchant;
    merchant.add(apple->symbol, 5);

    gp::Dialogue dialogue(*game.vm, catalog);
    gp::UiDialogueSession session(dialogue, catalog);
    GP_REQUIRE(session.open_trade(bag, merchant, "Merchant"));
    GP_REQUIRE(session.bartering());
    GP_CHECK(session.trade().barter);
    GP_CHECK(!session.buy(0));

    GP_CHECK(session.trade().player.gold == 10);
    GP_REQUIRE(session.trade().player.items.size() == 2);
    GP_CHECK(session.trade().player.items[0].item == ore->symbol);
    GP_CHECK(session.trade().player.items[1].item == sword->symbol);
    GP_CHECK(!session.offer(true, 1, 1));

    GP_REQUIRE(session.offer(false, 0, 2));
    GP_CHECK(merchant.count(apple->symbol) == 3);
    GP_CHECK(session.trade().merchant_value == apple->value * 2);
    GP_CHECK(!session.accept_barter());

    GP_REQUIRE(session.offer(true, 0, 3));
    GP_CHECK(session.trade().player_value == ore->value * 3);
    GP_REQUIRE(session.trade().player_offer.items.size() == 1);
    GP_CHECK(session.trade().player_offer.items[0].item == ore->symbol);
    GP_CHECK(session.trade().player_offer.items[0].amount == 3);
    GP_REQUIRE(session.withdraw(false, 0, 1));
    GP_CHECK(session.trade().merchant_value == apple->value);
    GP_CHECK(!session.accept_barter());
    GP_REQUIRE(session.offer_currency(true, apple->value));
    GP_CHECK(session.accept_barter());
    GP_CHECK(bag.count(apple->symbol) == 1);
    GP_CHECK(bag.count(ore->symbol) == 10 - 3 - apple->value);
    GP_CHECK(merchant.count(ore->symbol) == 3 + apple->value);
    GP_CHECK(merchant.count(apple->symbol) == 4);
    GP_CHECK(session.trade().player_offer.items.empty());

    GP_CHECK(session.offer_limit(false, apple->symbol) == 4);
    GP_CHECK(session.offer_limit(true, sword->symbol) == 0);
    GP_REQUIRE(session.set_offer(false, apple->symbol, 3));
    GP_CHECK(session.offered(false, apple->symbol) == 3);
    GP_CHECK(merchant.count(apple->symbol) == 1);
    GP_REQUIRE(session.set_offer(false, apple->symbol, 1));
    GP_CHECK(merchant.count(apple->symbol) == 3);
    session.close_trade();
    GP_CHECK(merchant.count(apple->symbol) == 4);
}

GP_TEST(integration_gothic2_dialogue_session) {
    Game game;
    if (!open_game("GP_GAME_DIR_G2", "NEWWORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    }
    gp::ItemCatalog catalog(*game.vm);
    gp::Dialogue dialogue(*game.vm, catalog);
    dialogue.install();
    dialogue.set_hero(game.hero());
    const int32_t symbol = game.script.index_of("NONE_100_XARDAS");
    GP_REQUIRE(symbol >= 0);
    gp::DaedalusInstance* xardas = game.vm->instance_of(uint32_t(symbol));
    if (!xardas) xardas = game.vm->init_instance(uint32_t(symbol));
    GP_REQUIRE(xardas != nullptr);

    gp::UiDialogueSession session(dialogue, catalog);
    GP_REQUIRE(session.start(xardas, {}));
    GP_CHECK(session.active());
    GP_CHECK(!session.state().partner.empty());
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Line);
    GP_CHECK(!session.state().line.speaker.empty());
    GP_CHECK(!session.state().line.sound.empty());

    int lines = 0;
    while (session.state().mode == gp::UiDialogueMode::Line && lines < 32) {
        ++lines;
        session.advance();
    }
    GP_CHECK(lines > 1);
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Topics);
    GP_REQUIRE(!session.state().topics.empty());
    for (const gp::UiDialogueChoice& topic : session.state().topics) GP_CHECK(!topic.text.empty());
    GP_CHECK(session.choose(0));
    session.stop();
    GP_CHECK(!session.active());
}

GP_TEST(integration_gothic1_status_and_inventory) {
    Game game;
    if (!open_game("GP_GAME_DIR_G1", "WORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    }
    GP_REQUIRE(game.menus.loaded());
    GP_REQUIRE(game.hero() != nullptr);
    const gp::UiStatus status = gp::build_ui_status(links_of(game));
    GP_CHECK(!status.left.empty());
    GP_CHECK(!status.right.empty());
    GP_CHECK(count_rows(status.left) >= 10);

    gp::ItemCatalog catalog(*game.vm);
    const int32_t ore = gp::ui_currency_item(catalog);
    GP_REQUIRE(ore >= 0);
    const gp::ItemDef* currency = catalog.def(ore);
    GP_REQUIRE(currency != nullptr);
    GP_CHECK(currency->instance == "ITMINUGGET");

    const gp::UiMenu menu = gp::build_ui_menu(game.menus, "MENU_MAIN", true);
    GP_CHECK(!menu.entries.empty());
}

GP_TEST(integration_gothic1_letter_document) {
    Game game;
    if (!open_game("GP_GAME_DIR_G1", "WORLD.ZEN", game)) {
        GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    }
    gp::Documents documents(*game.vm);
    documents.install();
    game.vm->set_global_instance("SELF", game.hero());
    game.vm->set_global_instance("HERO", game.hero());
    GP_REQUIRE(documents.shown() == nullptr);
    GP_REQUIRE(game.vm->call("USEFIRELETTER"));
    const gp::Document* letter = documents.shown();
    GP_REQUIRE(letter != nullptr);
    GP_CHECK(!letter->map);
    GP_REQUIRE(letter->pages.size() == 1);
    const gp::DocumentPage& page = letter->pages[0];
    GP_CHECK(page.texture == "LETTERS.TGA");
    GP_CHECK(page.font == "FONT_10_BOOK.TGA");
    GP_REQUIRE(!page.lines.empty());
    const gp::DocumentLine& first = page.lines.front();
    GP_CHECK(first.margins[0] == 50 && first.margins[1] == 50 && first.margins[2] == 50 && first.margins[3] == 50);
    GP_CHECK(first.pixels);
    bool greeting = false;
    bool wrapped = false;
    for (const gp::DocumentLine& line : page.lines) {
        if (line.text == "Venerable Master,") greeting = !line.wrap;
        if (line.wrap && line.text.size() > 200) wrapped = true;
    }
    GP_CHECK(greeting);
    GP_CHECK(wrapped);
    documents.close();
    GP_CHECK(documents.shown() == nullptr);
}
