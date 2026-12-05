#include "test.h"

#include "gp/daedalus.h"
#include "gp/dialogue.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/journal.h"
#include "gp/mapped_file.h"
#include "gp/output_units.h"
#include "gp/population.h"
#include "gp/progression.h"
#include "gp/steal.h"
#include "gp/trade.h"
#include "gp/ui_dialogue.h"

#include <cstdlib>
#include <memory>
#include <string>

GP_TEST(journal_topics_entries_and_status) {
    gp::Journal journal;
    journal.set_time(3, 14, 25);
    journal.create("Raven", true);
    GP_REQUIRE(journal.size() == 1);
    GP_CHECK(journal.topic("Raven")->status == gp::JournalStatus::Free);
    GP_CHECK(journal.create("Raven", false).mission);
    GP_CHECK(journal.size() == 1);
    GP_CHECK(journal.add_entry("Raven", "He has a gold mine."));
    GP_CHECK(!journal.add_entry("Raven", "He has a gold mine."));
    journal.set_time(4, 8, 5);
    GP_CHECK(journal.add_entry("Raven", "The mine is in the valley."));
    const gp::JournalTopic* topic = journal.topic("Raven");
    GP_REQUIRE(topic && topic->entries.size() == 2);
    GP_CHECK(topic->entries[0].text == "He has a gold mine.");
    GP_CHECK(topic->entries[0].day == 3 && topic->entries[0].hour == 14 && topic->entries[0].minute == 25);
    GP_CHECK(topic->entries[1].day == 4 && topic->entries[1].hour == 8);
    GP_CHECK(journal.entry_count() == 2);
    GP_CHECK(journal.by_status(gp::JournalStatus::Running, true).empty());

    GP_CHECK(!journal.add_entry("A topic nobody created", "Is dropped, as in the original."));
    GP_CHECK(journal.topic("A topic nobody created") == nullptr);
    GP_CHECK(journal.size() == 1);

    journal.create("Trading with the pirates", false);
    GP_CHECK(!journal.set_status("Not a topic", gp::JournalStatus::Success));
    GP_CHECK(journal.set_status("Raven", gp::JournalStatus::Running));
    GP_CHECK(journal.by_status(gp::JournalStatus::Running, true).size() == 1);
    GP_CHECK(journal.set_status("Raven", gp::JournalStatus::Success));
    GP_CHECK(journal.topic("Raven")->status == gp::JournalStatus::Success);
    GP_CHECK(journal.by_status(gp::JournalStatus::Success, true).size() == 1);
    GP_CHECK(journal.by_status(gp::JournalStatus::Running, true).empty());
    GP_CHECK(journal.by_status(gp::JournalStatus::Free, false).size() == 1);
    GP_CHECK(journal.status_of(0) == gp::JournalStatus::Free);
    GP_CHECK(journal.status_of(4) == gp::JournalStatus::Obsolete);
    GP_CHECK(!journal.add_entry("Raven", ""));
    journal.clear();
    GP_CHECK(journal.size() == 0 && journal.entry_count() == 0);
}

namespace {

struct Game {
    std::unique_ptr<gp::MappedFile> file;
    gp::DaedalusScript script;
    std::unique_ptr<gp::DaedalusVm> vm;
    std::unique_ptr<gp::ItemCatalog> catalog;
    gp::OutputUnits units;
    std::unique_ptr<gp::Dialogue> dialogue;
    std::unique_ptr<gp::Progression> progression;
    std::unique_ptr<gp::ItemActions> actions;
    gp::Journal journal;
    gp::DaedalusInstance* hero = nullptr;

    bool load(const char* dir, int chapter = 1) {
        file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
        if (!file || !script.load(file->bytes())) return false;
        vm = std::make_unique<gp::DaedalusVm>(script);
        catalog = std::make_unique<gp::ItemCatalog>(*vm);
        gp::load_output_units(dir, units);
        dialogue = std::make_unique<gp::Dialogue>(*vm, *catalog, &units);
        actions = std::make_unique<gp::ItemActions>(*vm, *catalog);
        progression = std::make_unique<gp::Progression>(*vm, nullptr);
        progression->install();
        journal.install(*vm);
        for (const char* startup : {"STARTUP_GLOBAL", "INIT_GLOBAL"}) {
            if (script.index_of(startup) >= 0) vm->call(startup);
        }
        hero = instance("PC_HERO");
        if (!hero) return false;
        dialogue->set_hero(hero);
        progression->set_hero(hero);
        if (chapter > 0 && script.index_of("B_KAPITELWECHSEL") >= 0) {
            vm->push_int(chapter);
            vm->push_string("NEWWORLD.ZEN");
            vm->call("B_KAPITELWECHSEL");
            vm->truncate_stack(0);
        }
        return true;
    }

    gp::DaedalusInstance* instance(const char* name) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0) return nullptr;
        gp::DaedalusInstance* found = vm->instance_of(static_cast<uint32_t>(symbol));
        return found ? found : vm->init_instance(static_cast<uint32_t>(symbol));
    }

    bool has_message(const std::string& text) const {
        for (const std::string& message : progression->messages()) {
            if (message.find(text) != std::string::npos) return true;
        }
        return false;
    }

    size_t run_infos(size_t limit) {
        size_t ran = 0;
        for (const gp::InfoDef& info : dialogue->infos()) {
            if (info.information < 0 || info.npc < 0) continue;
            gp::DaedalusInstance* npc = instance(script.symbols[info.npc].name.c_str());
            if (!npc) continue;
            journal.set_time(1 + static_cast<int>(ran / 48), static_cast<int>((ran / 2) % 24), 0);
            if (!dialogue->run(npc, info.symbol)) continue;
            if (++ran >= limit) break;
        }
        return ran;
    }

    bool run_info(const char* npc_name, const char* info_name) {
        gp::DaedalusInstance* npc = instance(npc_name);
        const int32_t info = script.index_of(info_name);
        return npc && info >= 0 && dialogue->run(npc, info);
    }
};

}

GP_TEST(integration_gothic2_progression) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::Progression& hero = *game.progression;
    const gp::ProgressionConstants& c = hero.constants();
    GP_CHECK(c.atr_strength == 4 && c.atr_dexterity == 5 && c.atr_hitpoints == 0);
    GP_CHECK(c.hp_per_level == 12 && c.lp_per_level == 10 && c.talent_count == 22);
    GP_CHECK(hero.attribute_name(size_t(c.atr_strength)) == "STRENGTH");
    GP_CHECK(hero.talent_name(size_t(c.talent_1h)) == "1H");

    GP_CHECK(hero.level() == 0);
    GP_CHECK(hero.learn_points() == 0);
    const int hitpoints = hero.attribute(size_t(c.atr_hitpoints_max));
    GP_CHECK(hitpoints > 0);
    GP_REQUIRE(hero.give_experience(600));
    GP_CHECK(hero.experience() == 600);
    GP_CHECK(hero.level() == 1);
    GP_CHECK(hero.experience_next() == 1500);
    GP_CHECK(hero.learn_points() == c.lp_per_level);
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints_max)) == hitpoints + c.hp_per_level);
    GP_CHECK(game.has_message("Level Up"));
    GP_CHECK(hero.leveled_up());
    GP_CHECK(!hero.leveled_up());
    GP_REQUIRE(hero.give_experience(1000));
    GP_CHECK(hero.level() == 2);
    GP_CHECK(hero.learn_points() == 2 * c.lp_per_level);

    const int strength = hero.attribute(size_t(c.atr_strength));
    GP_REQUIRE(hero.raise_attribute(c.atr_strength, 3));
    GP_CHECK(hero.attribute(size_t(c.atr_strength)) == strength + 3);
    GP_CHECK(hero.learn_points() == 2 * c.lp_per_level);

    GP_CHECK(hero.learn_cost_attribute(c.atr_strength) >= 1);
    GP_CHECK(hero.learn_cost_talent(c.talent_1h, 1) >= 1);

    gp::DaedalusInstance* teacher = game.instance("VLK_416_MATTEO");
    GP_REQUIRE(teacher);
    const int cost = hero.learn_cost_attribute(c.atr_dexterity);
    const int points = hero.learn_points();
    const int dexterity = hero.attribute(size_t(c.atr_dexterity));
    GP_REQUIRE(hero.teach_attribute(teacher, c.atr_dexterity, 1, 30));
    GP_CHECK(hero.attribute(size_t(c.atr_dexterity)) == dexterity + 1);
    GP_CHECK(hero.learn_points() == points - cost);
    GP_CHECK(!hero.teach_attribute(teacher, c.atr_dexterity, 1, dexterity));

    const int talent_cost = hero.learn_cost_talent(c.talent_1h, 1) * 5;
    const int before = hero.learn_points();
    GP_REQUIRE(hero.teach_fight_talent(teacher, c.talent_1h, 5, 30));
    GP_CHECK(hero.hit_chance(size_t(c.talent_1h)) == 15);
    GP_CHECK(hero.learn_points() == before - talent_cost);
    GP_CHECK(hero.talent(size_t(c.talent_1h)) == 0);
    GP_CHECK(!hero.teach_fight_talent(teacher, c.talent_1h, 5, 15));

    GP_REQUIRE(hero.give_experience(100000));
    GP_REQUIRE(hero.teach_magic_circle(teacher, 1));
    GP_CHECK(hero.talent(size_t(c.talent_mage)) == 1);
    GP_CHECK(hero.magic_circle() == 1);
    GP_REQUIRE(game.journal.topic("The Circles of Magic"));
    GP_CHECK(!game.journal.topic("The Circles of Magic")->mission);
    GP_CHECK(game.journal.topic("The Circles of Magic")->entries.size() >= 2);
    GP_CHECK(hero.talent_of(teacher, size_t(c.talent_mage)) == 6);
    GP_CHECK(hero.talent_of(teacher, size_t(c.talent_1h)) == 1);
    GP_CHECK(hero.attribute_of(teacher, size_t(c.atr_strength)) > 0);
}

GP_TEST(integration_gothic2_journal_from_dialogues) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    GP_CHECK(game.run_infos(400) == 400);
    GP_CHECK(game.journal.size() >= 5);
    GP_CHECK(game.journal.entry_count() >= game.journal.size());
    size_t missions = 0;
    size_t notes = 0;
    size_t stamped = 0;
    for (const gp::JournalTopic& topic : game.journal.topics()) {
        GP_REQUIRE(!topic.name.empty());
        missions += topic.mission;
        notes += !topic.mission;
        for (const gp::JournalEntry& entry : topic.entries) {
            GP_REQUIRE(!entry.text.empty());
            stamped += entry.day >= 1 && entry.hour >= 0 && entry.hour < 24;
        }
    }
    GP_CHECK(missions > 0 && notes > 0);
    GP_CHECK(stamped == game.journal.entry_count());
    GP_CHECK(!game.journal.by_status(gp::JournalStatus::Success, true).empty());
    GP_CHECK(game.progression->level() >= 1);
}

GP_TEST(integration_gothic2_trade) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::Trade trade(*game.catalog);
    GP_REQUIRE(trade.uses_currency());
    GP_CHECK(game.script.symbols[trade.currency()].name == "ITMI_GOLD");
    GP_CHECK(trade.multiplier() > 0.14f && trade.multiplier() < 0.16f);

    GP_REQUIRE(game.run_info("VLK_416_MATTEO", "DIA_MATTEO_TRADE"));
    gp::DaedalusInstance* matteo = game.instance("VLK_416_MATTEO");
    gp::Inventory* stock = game.dialogue->inventory_of(matteo);
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    GP_REQUIRE(stock && bag);
    GP_CHECK(stock->size() >= 5);
    const int32_t sword = game.script.index_of("ITMW_1H_VLK_SWORD");
    const int32_t torch = game.script.index_of("ITLSTORCH");
    const int32_t potion = game.script.index_of("ITPO_HEALTH_01");
    const gp::ItemDef* def = game.catalog->def(sword);
    GP_REQUIRE(def && def->value == 500 && stock->count(sword) >= 1);
    GP_CHECK(gp::item_trade_value(*def) == 500);
    GP_CHECK(trade.buy_price(sword) == 500);
    GP_CHECK(trade.sell_price(sword) == 75);
    GP_CHECK(trade.buy_price(sword, 2) == 1000);
    GP_CHECK(trade.sell_price(potion) == 4);
    GP_CHECK(trade.sell_price(torch) == 1);
    GP_CHECK(trade.sell_price(trade.currency()) == 0);

    bag->add(trade.currency(), 1000);
    trade.begin(bag, stock);
    GP_CHECK(trade.active());
    const int32_t trader_gold = trade.gold(*stock);
    GP_CHECK(trade.buy(sword) == 1);
    GP_CHECK(bag->count(sword) == 1);
    GP_CHECK(trade.gold(*bag) == 500);
    GP_CHECK(trade.gold(*stock) == trader_gold);
    GP_CHECK(trade.sell(sword) == 1);
    GP_CHECK(bag->count(sword) == 0);
    GP_CHECK(stock->count(sword) >= 1);
    GP_CHECK(trade.gold(*bag) == 575);
    GP_CHECK(trade.gold(*stock) == trader_gold);
    GP_CHECK(trade.sell(trade.currency(), 10) == 0);
    GP_CHECK(trade.gold(*bag) == 575);

    stock->add(sword, 1);
    GP_CHECK(trade.buy(sword, 2) == 1);
    GP_CHECK(trade.gold(*bag) == 75);
    GP_CHECK(game.has_message("enough gold"));
    GP_CHECK(stock->count(sword) >= 1);

    const int32_t gold = trade.gold(*bag);
    GP_CHECK(trade.offer(true, trade.currency(), 50) == 50);
    GP_CHECK(trade.player_offer().value == 50);
    GP_CHECK(trade.gold(*bag) == gold - 50);
    GP_CHECK(trade.offer(false, sword, 1) == 1);
    GP_CHECK(trade.trader_offer().value == 500);
    GP_CHECK(!trade.balanced());
    GP_CHECK(!trade.accept());
    GP_CHECK(trade.withdraw(false, sword, 1) == 1);
    GP_CHECK(trade.balanced());
    GP_CHECK(trade.set_offer(true, trade.currency(), 20) == 20);
    GP_CHECK(trade.offered(true, trade.currency()) == 20);
    GP_CHECK(trade.gold(*bag) == gold - 20);
    GP_CHECK(trade.offer_limit(true, trade.currency()) == gold);
    GP_CHECK(trade.set_offer(true, trade.currency(), 1000000) == gold);
    GP_CHECK(trade.gold(*bag) == 0);
    GP_CHECK(trade.set_offer(true, trade.currency(), -5) == 0);
    GP_CHECK(trade.gold(*bag) == gold);
    GP_CHECK(trade.set_offer(true, trade.currency(), 7) == 7);
    trade.reset();
    GP_CHECK(trade.gold(*bag) == gold);
    GP_CHECK(trade.player_offer().stacks.empty() && trade.trader_offer().stacks.empty());
    trade.end();
    GP_CHECK(!trade.active());
    GP_CHECK(trade.buy(sword) == 0);
}

GP_TEST(integration_gothic2_item_use_and_equipment) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::Progression& hero = *game.progression;
    gp::ItemActions& actions = *game.actions;
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    GP_REQUIRE(bag);
    const gp::ProgressionConstants& c = hero.constants();

    const int32_t apple = game.script.index_of("ITFO_APPLE");
    const gp::ItemDef* apple_def = game.catalog->def(apple);
    GP_REQUIRE(apple_def && apple_def->on_state[0] >= 0);
    GP_CHECK(!actions.consumed_on_use(*apple_def));
    std::string error;
    GP_REQUIRE(actions.load_consuming_schemes(dir, &error));
    for (const char* scheme : {"FOOD", "FOODHUGE", "MEAT", "RICE", "JOINT", "POTION", "POTIONFAST", "MAPSEALED"}) {
        GP_CHECK(actions.consuming_schemes().count(scheme) == 1);
    }
    for (const char* scheme : {"MAP", "HERB", "LUTE", "REPAIR"}) GP_CHECK(actions.consuming_schemes().count(scheme) == 0);
    GP_CHECK(actions.usable(*apple_def) && actions.consumed_on_use(*apple_def));
    hero.change_attribute(game.hero, c.atr_hitpoints, -20);
    const int hurt = hero.attribute(size_t(c.atr_hitpoints));
    bag->add(apple, 2);
    GP_REQUIRE(actions.use(game.hero, *bag, apple));
    GP_CHECK(bag->count(apple) == 1);
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints)) > hurt);
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints)) <= hero.attribute(size_t(c.atr_hitpoints_max)));

    const int32_t potion = game.script.index_of("ITPO_HEALTH_01");
    bag->add(potion, 1);
    GP_REQUIRE(actions.use(game.hero, *bag, potion));
    GP_CHECK(bag->count(potion) == 0);
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints)) == hero.attribute(size_t(c.atr_hitpoints_max)));
    GP_CHECK(!actions.use(game.hero, *bag, potion));

    const int32_t map = game.script.index_of("ITWR_MAP_NEWWORLD");
    const gp::ItemDef* map_def = game.catalog->def(map);
    GP_REQUIRE(map_def && map_def->scheme == "MAP");
    GP_CHECK(!actions.consumed_on_use(*map_def));

    const int32_t book = game.script.index_of("ITWR_ADDON_BOOKXP250");
    const gp::ItemDef* book_def = game.catalog->def(book);
    GP_REQUIRE(book_def && book_def->scheme == "MAPSEALED");
    GP_CHECK(actions.consumed_on_use(*book_def));
    bag->add(book, 1);
    const int experience = hero.experience();
    GP_REQUIRE(actions.use(game.hero, *bag, book));
    GP_CHECK(bag->count(book) == 0);
    GP_CHECK(hero.experience() == experience + 250);

    const int32_t rune = game.script.index_of("ITRU_FIREBOLT");
    const gp::ItemDef* rune_def = game.catalog->def(rune);
    GP_REQUIRE(rune_def && rune_def->magic_circle == 1);
    bag->add(rune, 1);
    game.progression->clear_messages();
    GP_CHECK(!actions.equip(game.hero, *bag, rune));
    GP_CHECK(game.has_message("Magic Circle too low"));
    hero.set_talent(game.hero, c.talent_mage, 1);
    GP_CHECK(actions.equip(game.hero, *bag, rune));
    GP_CHECK(bag->is_equipped(rune));

    const int32_t blessed = game.script.index_of("ITMW_1H_BLESSED_01");
    const gp::ItemDef* blessed_def = game.catalog->def(blessed);
    GP_REQUIRE(blessed_def && blessed_def->requirement(c.atr_strength) == 100);
    bag->add(blessed, 1);
    int32_t attribute = -1;
    int32_t needed = 0;
    GP_CHECK(!actions.requirements_met(game.hero, *blessed_def, &attribute, &needed));
    GP_CHECK(attribute == c.atr_strength && needed == 100);
    game.progression->clear_messages();
    GP_CHECK(!actions.equip(game.hero, *bag, blessed));
    GP_CHECK(!bag->is_equipped(blessed));
    GP_CHECK(game.has_message("Not enough Strength points"));
    GP_REQUIRE(hero.raise_attribute(c.atr_strength, 100));
    GP_CHECK(actions.requirements_met(game.hero, *blessed_def, nullptr, nullptr));
    GP_REQUIRE(actions.equip(game.hero, *bag, blessed));
    GP_CHECK(bag->equipped(gp::EquipSlot::Melee) == blessed);

    const int32_t amulet = game.script.index_of("ITAM_ADDON_HEALTH");
    const gp::ItemDef* amulet_def = game.catalog->def(amulet);
    GP_REQUIRE(amulet_def && amulet_def->on_equip >= 0);
    bag->add(amulet, 1);
    const int maximum = hero.attribute(size_t(c.atr_hitpoints_max));
    GP_REQUIRE(actions.equip(game.hero, *bag, amulet));
    GP_CHECK(bag->equipped(gp::EquipSlot::Amulet) == amulet);
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints_max)) == maximum + amulet_def->count[2]);
    GP_REQUIRE(actions.unequip(game.hero, *bag, amulet));
    GP_CHECK(hero.attribute(size_t(c.atr_hitpoints_max)) == maximum);
    GP_CHECK(!bag->is_equipped(amulet));

    const int32_t armor = game.script.index_of("ITAR_PAL_M");
    bag->add(armor, 1);
    GP_REQUIRE(actions.equip(game.hero, *bag, armor));
    GP_CHECK(bag->equipped(gp::EquipSlot::Armor) == armor);
    GP_CHECK(bag->protection(*game.catalog, 2) >= 100);
    GP_CHECK(!actions.equip(game.hero, *bag, apple));
    GP_CHECK(!actions.use(game.hero, *bag, armor));
}

GP_TEST(integration_gothic1_progression_and_journal) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Game game;
    GP_REQUIRE(game.load(dir, 0));
    gp::Progression& hero = *game.progression;
    const gp::ProgressionConstants& c = hero.constants();
    GP_CHECK(c.talent_count == 12);
    GP_CHECK(hero.level() == 0);
    GP_REQUIRE(hero.give_experience(600));
    GP_CHECK(hero.level() == 1);
    GP_CHECK(hero.learn_points() == c.lp_per_level);
    const int strength = hero.attribute(size_t(c.atr_strength));
    GP_REQUIRE(hero.raise_attribute(c.atr_strength, 2));
    GP_CHECK(hero.attribute(size_t(c.atr_strength)) == strength + 2);
    GP_CHECK(!hero.teach_fight_talent(nullptr, c.talent_1h, 5, 30));
    GP_CHECK(!hero.last_error().empty());

    gp::Trade trade(*game.catalog);
    GP_CHECK(!trade.uses_currency());
    GP_CHECK(trade.multiplier() == 1.0f);
    gp::Inventory player;
    gp::Inventory trader;
    const int32_t apple = game.script.index_of("ITFOAPPLE");
    const int32_t beer = game.script.index_of("ITFOBEER");
    const gp::ItemDef* apple_def = game.catalog->def(apple);
    const gp::ItemDef* beer_def = game.catalog->def(beer);
    GP_REQUIRE(apple_def && beer_def && apple_def->value > 0 && beer_def->value > apple_def->value);
    player.add(apple, 1);
    trader.add(beer, 1);
    trade.begin(&player, &trader);
    GP_CHECK(trade.buy(beer) == 0);
    GP_CHECK(trade.offer(true, apple, 1) == 1);
    GP_CHECK(trade.offer(false, beer, 1) == 1);
    GP_CHECK(trade.player_offer().value == apple_def->value);
    GP_CHECK(!trade.accept());
    trade.reset();
    GP_CHECK(player.count(apple) == 1 && trader.count(beer) == 1);
    trade.end();

    gp::ItemActions actions(*game.vm, *game.catalog);
    GP_REQUIRE(actions.load_consuming_schemes(dir));
    for (const char* scheme : {"FOOD", "POTION", "POTIONFAST", "MAPSEALED", "RICE"}) {
        GP_CHECK(actions.consuming_schemes().count(scheme) == 1);
    }
    GP_CHECK(actions.consuming_schemes().count("MAP") == 0);

    GP_CHECK(game.run_infos(300) >= 100);
    GP_CHECK(game.journal.size() >= 1);
    GP_CHECK(game.journal.entry_count() >= 1);
}

GP_TEST(integration_gothic2_hero_loadout_and_reinit) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::Inventory loadout;
    std::string error;
    GP_CHECK(gp::give_items(*game.catalog, loadout, "ITMW_1H_SWORD_L_03, ITRW_BOW_L_01:1, itfo_apple:5, ITNOPE",
                            &error) == 3);
    GP_CHECK(loadout.size() == 3);
    GP_CHECK(loadout.count(game.script.index_of("ITFO_APPLE")) == 5);
    GP_CHECK(loadout.count(game.script.index_of("ITMW_1H_SWORD_L_03")) == 1);
    GP_CHECK(error.find("ITNOPE") != std::string::npos);
    GP_CHECK(gp::give_items(*game.catalog, loadout, "", nullptr) == 0);

    const int32_t apple = game.script.index_of("ITFO_APPLE");
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    GP_REQUIRE(bag);
    bag->add(apple, 3);
    const int32_t hero_symbol = game.script.index_of("PC_HERO");
    gp::DaedalusInstance* again = game.vm->init_instance(static_cast<uint32_t>(hero_symbol));
    GP_REQUIRE(again && again != game.hero);
    GP_REQUIRE(game.dialogue->inventory_of(again));
    GP_CHECK(game.dialogue->inventory_of(again)->count(apple) == 3);
}

GP_TEST(integration_hero_start_items_come_from_the_scripts) {
    const char* g2 = std::getenv("GP_GAME_DIR_G2");
    const char* g1 = std::getenv("GP_GAME_DIR_G1");
    if (!g2 && !g1) GP_SKIP("set GP_GAME_DIR_G2 or GP_GAME_DIR_G1");
    if (g2) {
        gp::DaedalusScript script;
        std::unique_ptr<gp::MappedFile> file = gp::MappedFile::open(gp::find_compiled_script(g2, "GOTHIC.DAT"));
        GP_REQUIRE(file && script.load(file->bytes()));
        gp::Population population;
        GP_REQUIRE(gp::populate_world(script, "NEWWORLD.ZEN", population));
        GP_REQUIRE(population.hero != gp::kNoHero);
        GP_CHECK(population.npcs[population.hero].inventory.empty());
        size_t carried = 0;
        for (const gp::Npc& npc : population.npcs) carried += !npc.inventory.empty();
        GP_CHECK(carried > 300);
    }
    if (g1) {
        gp::DaedalusScript script;
        std::unique_ptr<gp::MappedFile> file = gp::MappedFile::open(gp::find_compiled_script(g1, "GOTHIC.DAT"));
        GP_REQUIRE(file && script.load(file->bytes()));
        gp::Population population;
        GP_REQUIRE(gp::populate_world(script, "WORLD.ZEN", population));
        GP_REQUIRE(population.hero != gp::kNoHero);
        const gp::Inventory& bag = population.npcs[population.hero].inventory;
        GP_REQUIRE(bag.size() == 1);
        GP_CHECK(script.symbols[bag.stacks()[0].item].name == "ITWR_FIRE_LETTER_01");
        GP_CHECK(bag.stacks()[0].count == 1);
    }
}

GP_TEST(trade_transfer_steps_follow_the_original) {
    GP_CHECK(gp::trade_transfer_step(0) == 1);
    GP_CHECK(gp::trade_transfer_step(9) == 1);
    GP_CHECK(gp::trade_transfer_step(10) == 10);
    GP_CHECK(gp::trade_transfer_step(99) == 10);
    GP_CHECK(gp::trade_transfer_step(100) == 100);
    GP_CHECK(gp::trade_transfer_step(1000) == 1000);
    GP_CHECK(gp::trade_transfer_step(9999) == 1000);
    GP_CHECK(gp::trade_transfer_step(10000) == 10000);
    GP_CHECK(gp::trade_transfer_step(50000) == 10000);
}

GP_TEST(steal_awareness_and_items_follow_gothic_classic) {
    gp::StealVictimState state;
    GP_CHECK(!gp::steal_victim_aware(100, state));
    state.detects_thief = true;
    GP_CHECK(gp::steal_victim_aware(100, state));
    state.detects_thief = false;
    for (int32_t still : {0, 11, 12, 14, 15, 16, 0x8000 | 14, 0x18000}) {
        state.body_state = still;
        GP_CHECK(!gp::steal_victim_aware(100, state));
    }
    for (int32_t moving : {1, 2, 3, 13, 20, 0x8000 | 1}) {
        state.body_state = moving;
        GP_CHECK(gp::steal_victim_aware(100, state));
    }
    state.body_state = 3;
    state.unconscious = true;
    GP_CHECK(!gp::steal_victim_aware(100, state));
    state.unconscious = false;
    state.detects_thief = true;
    GP_CHECK(gp::steal_victim_aware(0, gp::StealVictimState{false, 0, true, 0}) == false);

    gp::ItemDef apple;
    apple.main_flag = 1 << 5;
    GP_CHECK(gp::stealable_item(apple, false));
    GP_CHECK(!gp::stealable_item(apple, true));
    gp::ItemDef armor;
    armor.main_flag = 1 << 4;
    GP_CHECK(!gp::stealable_item(armor, false));
    gp::ItemDef flagged;
    flagged.flags = 1 << 4;
    GP_CHECK(!gp::stealable_item(flagged, false));
}

GP_TEST(integration_gothic1_pickpocket) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Game game;
    GP_REQUIRE(game.load(dir, 0));
    gp::DaedalusInstance* digger = game.instance("VLK_5001_BUDDLER");
    gp::DaedalusInstance* fisk = game.instance("STT_311_FISK");
    GP_REQUIRE(digger && fisk);
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    gp::Inventory* pockets = game.dialogue->inventory_of(digger);
    gp::Inventory* stock = game.dialogue->inventory_of(fisk);
    GP_REQUIRE(bag && pockets && stock);
    const int32_t apple = game.script.index_of("ITFOAPPLE");
    const int32_t club = game.script.index_of("ITMW_1H_CLUB_01");
    GP_REQUIRE(pockets->count(apple) == 1 && pockets->is_equipped(club));
    const std::vector<gp::InventoryStack> list = gp::stealable_items(*game.catalog, *pockets);
    GP_REQUIRE(list.size() == 1);
    GP_CHECK(list.front().item == apple);

    gp::Pickpocket pickpocket(*game.catalog, *game.progression);
    const gp::StealVictimState unaware{false, 0, false, 100.0f * 100.0f};
    gp::StealAttempt attempt = pickpocket.open(game.hero, fisk, bag, stock, unaware, 300.0f);
    GP_CHECK(!attempt.opened);
    GP_CHECK(attempt.refusal == gp::StealRefusal::NoTalent);
    GP_CHECK(attempt.can_steal == 0);
    GP_CHECK(attempt.animation == "T_DONTKNOW");
    GP_CHECK(attempt.reaction.empty());

    attempt = pickpocket.open(game.hero, digger, bag, pockets, gp::StealVictimState{false, 1, false, 1.0f}, 300.0f);
    GP_CHECK(attempt.refusal == gp::StealRefusal::Aware);
    attempt = pickpocket.open(game.hero, digger, bag, pockets, gp::StealVictimState{false, 0, false, 400.0f * 400.0f},
                              300.0f);
    GP_CHECK(attempt.refusal == gp::StealRefusal::OutOfRange);

    attempt = pickpocket.open(game.hero, digger, bag, pockets, unaware, 300.0f);
    GP_REQUIRE(attempt.opened);
    GP_CHECK(attempt.animation == "T_SNEAK_2_STEAL");
    GP_REQUIRE(pickpocket.items().size() == 1);
    const int32_t talent = game.script.symbols[game.script.index_of("NPC_TALENT_PICKPOCKET")].words[0];
    game.vm->push_instance(game.hero);
    game.vm->push_int(talent);
    game.vm->push_int(60);
    game.vm->call("NPC_SETTALENTVALUE");
    game.vm->truncate_stack(0);
    pickpocket.set_random([] { return 160; });
    GP_CHECK(pickpocket.take(apple) == gp::StealResult::Caught);
    GP_CHECK(pickpocket.caught_by() == digger);
    GP_CHECK(!pickpocket.active());
    GP_CHECK(pockets->count(apple) == 1);

    GP_REQUIRE(pickpocket.open(game.hero, digger, bag, pockets, unaware, 300.0f).opened);
    pickpocket.set_random([] { return 161; });
    const int32_t before = bag->count(apple);
    GP_CHECK(pickpocket.take(apple) == gp::StealResult::Taken);
    GP_CHECK(pickpocket.caught_by() == nullptr);
    GP_CHECK(pockets->count(apple) == 0);
    GP_CHECK(bag->count(apple) == before + 1);
    GP_CHECK(pickpocket.items().empty());
    GP_CHECK(pickpocket.take(apple) == gp::StealResult::None);
    GP_CHECK(pickpocket.active());
    GP_CHECK(pickpocket.take(club) == gp::StealResult::Caught);
    GP_CHECK(pickpocket.caught_by() == digger);
    GP_CHECK(pockets->count(club) == 1);

    pickpocket.close();
    attempt = pickpocket.open(game.hero, digger, bag, pockets, unaware, 300.0f);
    GP_CHECK(attempt.refusal == gp::StealRefusal::Empty);
    GP_CHECK(attempt.animation == "T_DONTKNOW");
}

GP_TEST(integration_gothic2_dialogue_flow_like_gothic_classic) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    auto finish_lines = [&] {
        size_t guard = 0;
        while (session.speaking() && guard++ < 64) session.advance();
    };
    auto topic_index = [&](const std::string& text) -> int {
        for (size_t i = 0; i < session.state().topics.size(); ++i) {
            if (session.state().topics[i].text.find(text) != std::string::npos) return int(i);
        }
        return -1;
    };

    gp::DaedalusInstance* sheep = game.instance("SHEEP");
    GP_REQUIRE(sheep && session.start(sheep, ""));
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Topics);
    GP_REQUIRE(session.state().topics.size() == 1);
    GP_CHECK(session.state().topics[0].end);
    const int32_t ende = game.script.index_of("DIALOG_ENDE");
    GP_REQUIRE(ende >= 0);
    GP_CHECK(session.state().topics[0].text == game.script.symbols[ende].strings[0]);
    GP_CHECK(session.choose(0));
    GP_CHECK(!session.active());

    gp::DaedalusInstance* xardas = game.instance("NONE_100_XARDAS");
    GP_REQUIRE(xardas && session.start(xardas, ""));
    GP_REQUIRE(session.speaking());
    finish_lines();
    GP_REQUIRE(session.state().topics.size() == 2);
    GP_CHECK(session.state().topics[0].choice && session.state().topics[1].choice);
    const int threat = topic_index("NEW threat");
    GP_REQUIRE(threat >= 0);
    GP_CHECK(session.choose(size_t(threat)));
    finish_lines();
    GP_REQUIRE(session.state().topics.size() == 1);
    GP_CHECK(session.state().topics[0].choice);
    GP_CHECK(topic_index("NEW threat") < 0);
    GP_CHECK(session.choose(0));
    finish_lines();
    GP_REQUIRE(!session.state().topics.empty());
    GP_CHECK(!session.state().topics[0].choice);
    session.stop();

    gp::DaedalusInstance* hakon = game.instance("VLK_407_HAKON");
    GP_REQUIRE(hakon && session.start(hakon, ""));
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Topics);
    const size_t topics = session.state().topics.size();
    const int wares = topic_index("wares");
    GP_REQUIRE(wares >= 0);
    GP_CHECK(session.choose(size_t(wares)));
    GP_CHECK(session.speaking());
    GP_CHECK(!session.trading());
    finish_lines();
    GP_REQUIRE(session.trading());
    GP_CHECK(!session.trade().merchant.items.empty());
    const size_t ware = 0;
    GP_CHECK(session.buy_limit(ware) == game.dialogue->inventory_of(hakon)->count(session.trade().merchant.items[ware].item));
    session.close_trade();
    GP_CHECK(!session.trading());
    GP_CHECK(session.state().mode == gp::UiDialogueMode::Topics);
    GP_CHECK(session.state().topics.size() == topics);

    const int32_t talent = game.script.symbols[game.script.index_of("NPC_TALENT_PICKPOCKET")].words[0];
    game.vm->push_instance(game.hero);
    game.vm->push_int(talent);
    game.vm->push_int(1);
    game.vm->call("NPC_SETTALENTSKILL");
    game.vm->truncate_stack(0);
    game.vm->set_int(*game.hero, "C_NPC.ATTRIBUTE", 100, 5);
    const int32_t zs_talk = game.script.index_of("ZS_TALK");
    GP_REQUIRE(zs_talk >= 0);
    game.vm->register_external("NPC_ISINSTATE", [zs_talk](gp::DaedalusVm& v) {
        const int32_t state = v.pop_int();
        v.pop_instance();
        v.push_int(state == zs_talk ? 1 : 0);
    });
    session.stop();
    GP_REQUIRE(session.start(hakon, ""));
    finish_lines();
    const int pickpocket = topic_index("purse");
    GP_REQUIRE(pickpocket >= 0);
    GP_CHECK(session.choose(size_t(pickpocket)));
    finish_lines();
    const int doit = topic_index(game.script.symbols[game.script.index_of("DIALOG_PICKPOCKET")].strings[0]);
    GP_REQUIRE(doit >= 0);
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    const int32_t gold = game.script.index_of("ITMI_GOLD");
    const int32_t before = bag->count(gold);
    GP_CHECK(session.choose(size_t(doit)));
    finish_lines();
    GP_CHECK(bag->count(gold) == before + 65);
    GP_CHECK(topic_index("purse") < 0);
}

GP_TEST(integration_gothic2_npc_started_talk_and_production_menus) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::DaedalusVm& vm = *game.vm;
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    std::vector<gp::DaedalusInstance*> closed;
    session.set_close_handler([&](gp::DaedalusInstance* npc) { closed.push_back(npc); });
    auto has_finished = [&] {
        vm.call("INFOMANAGER_HASFINISHED");
        const int32_t value = vm.pop_int();
        vm.truncate_stack(0);
        return value;
    };
    auto check_info = [&](gp::DaedalusInstance* npc, int32_t important) {
        vm.push_instance(npc);
        vm.push_int(important);
        vm.call("NPC_CHECKINFO");
        const int32_t value = vm.pop_int();
        vm.truncate_stack(0);
        return value;
    };
    auto run_as_hero = [&](const char* function) {
        gp::DaedalusInstance* previous = vm.global_instance("SELF");
        vm.set_global_instance("SELF", game.hero);
        vm.call(function);
        vm.truncate_stack(0);
        vm.set_global_instance("SELF", previous);
    };
    auto topic_index = [&](const std::string& text) -> int {
        for (size_t i = 0; i < session.state().topics.size(); ++i) {
            if (session.state().topics[i].text.find(text) != std::string::npos) return int(i);
        }
        return -1;
    };

    gp::DaedalusInstance* hakon = game.instance("VLK_407_HAKON");
    gp::DaedalusInstance* sheep = game.instance("SHEEP");
    GP_REQUIRE(hakon && sheep);
    GP_CHECK(has_finished() == 1);
    GP_CHECK(check_info(hakon, 0) == 1);
    GP_CHECK(check_info(sheep, 0) == 0);
    GP_CHECK(check_info(sheep, 1) == 0);
    GP_CHECK(!session.poll());

    vm.push_instance(hakon);
    vm.call("AI_PROCESSINFOS");
    vm.truncate_stack(0);
    GP_CHECK(game.dialogue->talk_request() == hakon);
    GP_CHECK(has_finished() == 0);
    GP_REQUIRE(session.poll());
    GP_CHECK(session.active());
    GP_CHECK(session.partner_instance() == hakon);
    GP_CHECK(has_finished() == 0);
    vm.push_instance(sheep);
    vm.call("AI_PROCESSINFOS");
    vm.truncate_stack(0);
    GP_CHECK(game.dialogue->talk_request() == nullptr);
    session.stop();
    GP_CHECK(has_finished() == 1);
    GP_REQUIRE(closed.size() == 1);
    GP_CHECK(closed.back() == hakon);

    vm.set_int(*game.hero, "C_NPC.ATTRIBUTE", 1, 0);
    vm.set_int(*game.hero, "C_NPC.ATTRIBUTE", 0, 2);
    run_as_hero("SLEEPABIT_S1");
    GP_CHECK(vm.global_int("PLAYER_MOBSI_PRODUCTION") == 2);
    GP_CHECK(game.dialogue->talk_request() == game.hero);
    GP_REQUIRE(session.poll());
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Topics);
    const int morning = topic_index(game.vm->get_string(*game.instance("PC_SLEEPTIME_MORNING"), "C_INFO.DESCRIPTION"));
    GP_REQUIRE(morning >= 0);
    GP_CHECK(topic_index(game.vm->get_string(*game.instance("PC_NOSLEEP"), "C_INFO.DESCRIPTION")) >= 0);
    game.progression->clear_messages();
    GP_CHECK(session.choose(size_t(morning)));
    size_t guard = 0;
    while (session.speaking() && guard++ < 16) session.advance();
    GP_CHECK(!session.active());
    GP_CHECK(closed.size() == 2 && closed.back() == game.hero);
    GP_CHECK(vm.global_int("PLAYER_MOBSI_PRODUCTION") == 0);
    GP_CHECK(game.progression->attribute(0) == game.progression->attribute(1));
    GP_CHECK(game.progression->attribute(2) == game.progression->attribute(3));
    GP_CHECK(vm.get_int(*game.hero, "C_NPC.ATTRIBUTE", 0) == vm.get_int(*game.hero, "C_NPC.ATTRIBUTE", 1));
    const std::vector<gp::ScreenMessage>& screen = game.progression->screen_messages();
    GP_REQUIRE(!screen.empty());
    GP_CHECK(screen.back().font == "FONT_OLD_20_WHITE.TGA");
    GP_CHECK(screen.back().x == -1 && screen.back().y == -1);
    GP_CHECK(screen.back().seconds == 2.0f);
    const size_t shown = screen.size();
    game.progression->update_screen_messages(1.0f);
    GP_CHECK(game.progression->screen_messages().size() == shown);
    game.progression->update_screen_messages(1.5f);
    GP_CHECK(game.progression->screen_messages().empty());

    GP_REQUIRE(vm.set_global_int("PLAYER_TALENT_SMITH", 1, 1));
    GP_REQUIRE(vm.set_global_int("ERZWAFFEN", 1));
    run_as_hero("SMITHWEAPON_S1");
    GP_REQUIRE(session.poll());
    GP_REQUIRE(session.state().mode == gp::UiDialogueMode::Topics);
    GP_CHECK(topic_index("Ore Longsword (1 ore)") >= 0);
    const std::string end_text = game.vm->get_string(*game.instance("PC_SMITHWEAPON_END"), "C_INFO.DESCRIPTION");
    const int end = topic_index(end_text);
    GP_REQUIRE(end >= 0);
    GP_CHECK(session.choose(size_t(end)));
    guard = 0;
    while (session.speaking() && guard++ < 16) session.advance();
    GP_CHECK(!session.active());
    GP_CHECK(vm.global_int("PLAYER_MOBSI_PRODUCTION") == 0);
    GP_CHECK(has_finished() == 1);
}

GP_TEST(integration_gothic2_externals_survive_a_later_dialogue) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(file);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::DaedalusVm vm(script);
    gp::ItemCatalog catalog(vm);
    gp::Journal journal;
    journal.install(vm);
    journal.install(vm);
    vm.register_external("HLP_ISVALIDNPC", [](gp::DaedalusVm& v) {
        v.pop_instance();
        v.push_int(7);
    });
    gp::Dialogue dialogue(vm, catalog, nullptr);
    dialogue.install();

    vm.push_string("TOPIC_CHAINED");
    vm.push_int(0);
    GP_REQUIRE(vm.call("LOG_CREATETOPIC"));
    vm.push_string("TOPIC_CHAINED");
    vm.push_string("one entry");
    GP_REQUIRE(vm.call("LOG_ADDENTRY"));
    vm.truncate_stack(0);
    const gp::JournalTopic* topic = journal.topic("TOPIC_CHAINED");
    GP_REQUIRE(topic);
    GP_CHECK(topic->mission);
    GP_REQUIRE(topic->entries.size() == 1);
    GP_CHECK(topic->entries[0].text == "one entry");
    size_t events = 0;
    for (const gp::DialogueEvent& event : dialogue.events()) {
        if (event.kind == gp::DialogueEventKind::JournalTopic || event.kind == gp::DialogueEventKind::JournalEntry) {
            ++events;
        }
    }
    GP_CHECK(events == 2);

    vm.push_instance(nullptr);
    GP_REQUIRE(vm.call("HLP_ISVALIDNPC"));
    GP_CHECK(vm.pop_int() == 7);
    vm.truncate_stack(0);
}
