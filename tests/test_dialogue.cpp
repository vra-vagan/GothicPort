#include "test.h"

#include "gp/daedalus.h"
#include "gp/dialogue.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/mapped_file.h"
#include "gp/output_units.h"
#include "gp/population.h"
#include "gp/ui_dialogue.h"

#include <cstdlib>
#include <utility>
#include <memory>
#include <string>

namespace {

std::vector<std::byte> bytes_of(const std::string& text) {
    std::vector<std::byte> out;
    out.reserve(text.size());
    for (char c : text) out.push_back(static_cast<std::byte>(c));
    return out;
}

}

GP_TEST(output_units_ascii_archive) {
    const std::string archive =
        "ZenGin Archive\n"
        "ver 1\n"
        "zCArchiverGeneric\n"
        "ASCII\n"
        "saveGame 0\n"
        "END\n"
        "objects 6\n"
        "END\n"
        "\n"
        "[% zCCSLib 0 0]\n"
        "\tNumOfItems=int:2\n"
        "\t[% zCCSBlock 0 1]\n"
        "\t\tblockName=string:DIA_TEST_HELLO_15_00\n"
        "\t\tnumOfBlocks=int:1\n"
        "\t\tsubBlock0=float:0\n"
        "\t\t[% zCCSAtomicBlock 0 2]\n"
        "\t\t\t[% oCMsgConversation:oCNpcMessage:zCEventMessage 0 3]\n"
        "\t\t\t\tsubType=enum:0\n"
        "\t\t\t\ttext=string:Hello there, stranger.\n"
        "\t\t\t\tname=string:DIA_TEST_HELLO_15_00.WAV\n"
        "\t\t\t[]\n"
        "\t\t[]\n"
        "\t[]\n"
        "\t[% zCCSBlock 0 4]\n"
        "\t\tblockName=string:DIA_TEST_BYE_14_01\n"
        "\t\tnumOfBlocks=int:1\n"
        "\t\tsubBlock0=float:0\n"
        "\t\t[% zCCSAtomicBlock 0 5]\n"
        "\t\t\t[% oCMsgConversation:oCNpcMessage:zCEventMessage 0 6]\n"
        "\t\t\t\tsubType=enum:0\n"
        "\t\t\t\ttext=string:Farewell.\n"
        "\t\t\t\tname=string:DIA_TEST_BYE_14_01.WAV\n"
        "\t\t\t[]\n"
        "\t\t[]\n"
        "\t[]\n"
        "[]\n";
    const auto data = bytes_of(archive);
    gp::OutputUnits units;
    std::string error;
    GP_REQUIRE(units.load(data, &error));
    GP_REQUIRE(units.size() == 2);
    const gp::OutputUnit* hello = units.find("dia_test_hello_15_00");
    GP_REQUIRE(hello);
    GP_CHECK(hello->text == "Hello there, stranger.");
    GP_CHECK(hello->sound == "DIA_TEST_HELLO_15_00.WAV");
    const gp::OutputUnit* bye = units.find("DIA_TEST_BYE_14_01");
    GP_REQUIRE(bye);
    GP_CHECK(bye->text == "Farewell.");
    GP_CHECK(units.find("DIA_TEST_MISSING") == nullptr);
}

namespace {

struct Game {
    std::unique_ptr<gp::MappedFile> file;
    gp::DaedalusScript script;
    std::unique_ptr<gp::DaedalusVm> vm;
    std::unique_ptr<gp::ItemCatalog> catalog;
    gp::OutputUnits units;
    std::unique_ptr<gp::Dialogue> dialogue;

    bool load(const char* dir) {
        file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
        if (!file || !script.load(file->bytes())) return false;
        vm = std::make_unique<gp::DaedalusVm>(script);
        catalog = std::make_unique<gp::ItemCatalog>(*vm);
        if (!gp::load_output_units(dir, units)) return false;
        dialogue = std::make_unique<gp::Dialogue>(*vm, *catalog, &units);
        if (script.index_of("STARTUP_GLOBAL") >= 0) vm->call("STARTUP_GLOBAL");
        const int32_t hero = script.index_of("PC_HERO");
        if (hero < 0) return false;
        dialogue->set_hero(vm->init_instance(static_cast<uint32_t>(hero)));
        return true;
    }

    gp::DaedalusInstance* npc(const char* name) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0) return nullptr;
        gp::DaedalusInstance* instance = vm->instance_of(static_cast<uint32_t>(symbol));
        return instance ? instance : vm->init_instance(static_cast<uint32_t>(symbol));
    }
};

size_t count_lines(const gp::Dialogue& dialogue) {
    size_t lines = 0;
    for (const gp::DialogueEvent& event : dialogue.events()) lines += event.kind == gp::DialogueEventKind::Line;
    return lines;
}

}

GP_TEST(integration_gothic2_dialogue) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    GP_CHECK(game.units.size() > 10000);
    GP_CHECK(game.dialogue->infos().size() > 3000);

    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    GP_REQUIRE(xardas);
    const auto important = game.dialogue->topics(xardas, true);
    const auto selectable = game.dialogue->topics(xardas, false);
    GP_REQUIRE(!important.empty());
    GP_CHECK(important[0].instance == "DIA_XARDAS_HELLO");
    GP_REQUIRE(!selectable.empty());
    for (size_t i = 1; i < selectable.size(); ++i) GP_CHECK(selectable[i - 1].nr <= selectable[i].nr);
    bool has_description = false;
    for (const gp::DialogueTopic& topic : selectable) has_description = has_description || !topic.description.empty();
    GP_CHECK(has_description);

    const int32_t hello = game.script.index_of("DIA_XARDAS_HELLO");
    GP_REQUIRE(hello >= 0);
    const gp::InfoDef* def = game.dialogue->info(hello);
    GP_REQUIRE(def);
    GP_CHECK(def->important && def->condition >= 0 && def->information >= 0);
    GP_CHECK(def->npc == game.script.index_of("NONE_100_XARDAS"));

    GP_REQUIRE(game.dialogue->run(xardas, hello));
    GP_CHECK(count_lines(*game.dialogue) >= 4);
    size_t spoken = 0;
    for (const gp::DialogueEvent& event : game.dialogue->events()) {
        if (event.kind != gp::DialogueEventKind::Line) continue;
        GP_REQUIRE(!event.name.empty());
        GP_CHECK(event.sound.ends_with(".WAV"));
        GP_CHECK(event.npc >= 0 && event.other >= 0);
        spoken += !event.text.empty();
    }
    GP_CHECK(spoken == count_lines(*game.dialogue));
    GP_CHECK(game.dialogue->known(hello));
    GP_CHECK(game.dialogue->topics(xardas, true).empty());

    GP_REQUIRE(game.dialogue->choices().size() >= 2);
    const std::string first_choice = game.dialogue->choices()[0].text;
    GP_CHECK(!first_choice.empty());
    GP_REQUIRE(game.dialogue->run_choice(xardas, 0));
    GP_CHECK(count_lines(*game.dialogue) >= 1);
}

GP_TEST(integration_gothic2_dialogue_gives_items_and_journal) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::DaedalusInstance* hero = game.dialogue->hero();
    GP_REQUIRE(hero);
    gp::Inventory* bag = game.dialogue->inventory_of(hero);
    GP_REQUIRE(bag);

    size_t with_items = 0;
    size_t with_journal = 0;
    size_t stops = 0;
    size_t ran = 0;
    for (const gp::InfoDef& info : game.dialogue->infos()) {
        if (info.information < 0 || info.npc < 0) continue;
        gp::DaedalusInstance* npc = game.npc(game.script.symbols[info.npc].name.c_str());
        if (!npc) continue;
        if (!game.dialogue->run(npc, info.symbol)) continue;
        ++ran;
        for (const gp::DialogueEvent& event : game.dialogue->events()) {
            with_items += event.kind == gp::DialogueEventKind::GiveItem;
            with_journal += event.kind == gp::DialogueEventKind::JournalEntry;
        }
        stops += game.dialogue->finished();
        if (ran >= 400) break;
    }
    GP_CHECK(ran >= 400);
    GP_CHECK(with_items > 0);
    GP_CHECK(with_journal > 0);
    GP_CHECK(stops > 0);
    GP_CHECK(bag->size() > 0);
}

GP_TEST(integration_gothic1_dialogue) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    GP_CHECK(game.units.size() > 5000);
    gp::DaedalusInstance* diego = game.npc("PC_THIEF");
    GP_REQUIRE(diego);
    const auto important = game.dialogue->topics(diego, true);
    GP_REQUIRE(!important.empty());
    GP_CHECK(important[0].instance == "INFO_DIEGO_GAMESTART");
    GP_REQUIRE(game.dialogue->run(diego, important[0].info));
    GP_CHECK(count_lines(*game.dialogue) >= 4);
    for (const gp::DialogueEvent& event : game.dialogue->events()) {
        if (event.kind != gp::DialogueEventKind::Line) continue;
        GP_CHECK(!event.text.empty());
    }
}

GP_TEST(integration_gothic2_dialogue_speech) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    std::vector<std::string> played;
    session.set_speech([&](const std::string& file) { played.push_back(file); },
                       [](const std::string& file, size_t) { return file.empty() ? 0.0f : 2.0f; });
    GP_CHECK(played.empty());

    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    GP_REQUIRE(xardas);
    GP_REQUIRE(session.start(xardas, "Xardas"));
    GP_REQUIRE(session.speaking());
    GP_REQUIRE(played.size() == 1);
    GP_CHECK(played.front() == session.state().line.sound);
    GP_CHECK(played.front().ends_with(".WAV"));
    GP_CHECK(session.speech() == played.front());
    GP_CHECK(session.line_seconds() == 2.0f);
    GP_CHECK(session.line_remaining() == 2.0f);

    GP_CHECK(!session.tick(1.0f));
    GP_CHECK(session.line_remaining() == 1.0f);
    GP_CHECK(played.size() == 1);
    GP_CHECK(session.tick(1.5f));
    GP_REQUIRE(played.size() == 2);
    GP_CHECK(played[1] == session.state().line.sound);
    GP_CHECK(played[1] != played[0]);
    GP_CHECK(session.line_remaining() == 2.0f);

    const uint64_t serial = session.speech_serial();
    GP_CHECK(session.advance());
    GP_CHECK(session.speech_serial() == serial + 1);
    GP_REQUIRE(played.size() == 3);
    GP_CHECK(played[2] == session.state().line.sound);

    GP_CHECK(session.speech_finished());
    GP_REQUIRE(played.size() == 4);
    size_t guard = 0;
    while (session.speaking() && guard++ < 32) session.advance();
    GP_CHECK(!session.speaking());
    GP_CHECK(played.size() >= 6);
    GP_CHECK(played.back().empty());
    GP_CHECK(session.speech().empty());
    GP_CHECK(session.line_seconds() == 0.0f);
    GP_CHECK(!session.tick(5.0f));
    GP_CHECK(!session.speech_finished());
}

GP_TEST(integration_gothic2_dialogue_lines_follow_the_cutscene_tick) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    float now = 0;
    std::vector<std::pair<float, std::string>> played;
    session.set_speech([&](const std::string& file) { played.emplace_back(now, file); },
                       [](const std::string& file, size_t) { return file.empty() ? 0.0f : 2.0f; });
    session.set_pacing(true);
    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    GP_REQUIRE(xardas && session.start(xardas, "Xardas"));
    GP_REQUIRE(session.speaking());
    GP_CHECK(session.line_waiting());

    const float frame = 1.0f / 60.0f;
    auto voice_start = [&]() -> float {
        const size_t from = played.size();
        for (int i = 0; i < 120; ++i) {
            now += frame;
            session.tick(frame, false);
            for (size_t k = from; k < played.size(); ++k) {
                if (!played[k].second.empty()) return played[k].first;
            }
        }
        return -1.0f;
    };

    const float first = voice_start();
    GP_CHECK(first > 0 && first <= 0.25f + 2 * frame);
    GP_CHECK(!session.line_waiting());
    const std::string line1 = session.state().line.sound;
    for (int i = 0; i < 120; ++i) {
        now += frame;
        GP_CHECK(!session.tick(frame, true));
    }
    const float end = now;
    GP_CHECK(!session.speech_finished());
    GP_CHECK(session.line_waiting());
    GP_CHECK(session.state().line.sound == line1);
    const float second = voice_start();
    GP_CHECK(second - end >= 0.25f - frame && second - end <= 0.5f + 2 * frame);
    GP_CHECK(session.state().line.sound != line1);
    GP_CHECK(played.back().second == session.state().line.sound);

    const size_t before = played.size();
    GP_CHECK(session.advance());
    GP_REQUIRE(played.size() == before + 1);
    GP_CHECK(played.back().second.empty());
    GP_CHECK(session.line_waiting());
    GP_CHECK(session.advance());
    GP_CHECK(played.size() == before + 1);
    const float skipped = now;
    const float third = voice_start();
    GP_CHECK(third - skipped >= 0.25f - frame && third - skipped <= 0.5f + 2 * frame);

    size_t guard = 0;
    while (session.speaking() && guard++ < 64) {
        session.speech_finished();
        voice_start();
    }
    GP_CHECK(!session.speaking());
}

GP_TEST(integration_gothic2_dialogue_without_speech_waits_for_the_player) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    GP_REQUIRE(xardas && session.start(xardas, "Xardas"));
    GP_REQUIRE(session.speaking());
    GP_CHECK(session.speech() == session.state().line.sound);
    GP_CHECK(!session.speech().empty());
    GP_CHECK(session.line_seconds() == 0.0f);
    GP_CHECK(!session.tick(60.0f));
    GP_CHECK(session.speaking());
    GP_CHECK(session.speech_finished());
    GP_CHECK(session.speaking());
}

GP_TEST(integration_gothic2_player_reactions_speak) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    std::vector<gp::DialogueEvent> barks;
    game.dialogue->set_bark_sink([&](const gp::DialogueEvent& line) { barks.push_back(line); });
    gp::DaedalusInstance* hero = game.dialogue->hero();
    GP_REQUIRE(hero);

    GP_REQUIRE(game.dialogue->say(hero, "PLAYER_MOB_MISSING_KEY"));
    GP_REQUIRE(barks.size() == 1);
    GP_CHECK(barks.front().sound == "SVM_15_KEYMISSING.WAV");
    GP_CHECK(!barks.front().text.empty());
    GP_CHECK(barks.front().npc == int32_t(hero->symbol));
    GP_CHECK(game.dialogue->last_bark().sound == barks.front().sound);

    barks.clear();
    GP_REQUIRE(game.dialogue->say(hero, "player_mob_missing_lockpick"));
    GP_REQUIRE(barks.size() == 1);
    GP_CHECK(barks.front().sound == "SVM_15_NOPICKLOCKTALENT.WAV");

    barks.clear();
    GP_CHECK(game.dialogue->say(hero, "PLAYER_MOB_NEVER_OPEN"));
    GP_CHECK(barks.empty());
    GP_CHECK(game.dialogue->last_bark().name.empty());

    GP_CHECK(!game.dialogue->say(hero, "NOT_A_SCRIPT_FUNCTION"));
    GP_CHECK(!game.dialogue->last_error().empty());

    barks.clear();
    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    const int32_t hello = game.script.index_of("DIA_XARDAS_HELLO");
    GP_REQUIRE(xardas && hello >= 0 && game.dialogue->run(xardas, hello));
    GP_CHECK(barks.empty());
    GP_CHECK(count_lines(*game.dialogue) >= 4);
}

GP_TEST(integration_gothic2_using_a_book_speaks) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    std::vector<gp::DialogueEvent> barks;
    game.dialogue->set_bark_sink([&](const gp::DialogueEvent& line) { barks.push_back(line); });
    gp::DaedalusInstance* hero = game.dialogue->hero();
    gp::Inventory* bag = game.dialogue->inventory_of(hero);
    GP_REQUIRE(hero && bag);
    gp::ItemActions actions(*game.vm, *game.catalog);
    const int32_t book = game.script.index_of("ITWR_ADDON_BOOKXP250");
    const gp::ItemDef* def = game.catalog->def(book);
    GP_REQUIRE(def && def->on_state[0] >= 0);
    GP_REQUIRE(actions.load_consuming_schemes(dir));
    GP_CHECK(actions.consumed_on_use(*def));
    bag->add(book, 1);
    GP_REQUIRE(actions.use(hero, *bag, book));
    GP_CHECK(bag->count(book) == 0);
    GP_REQUIRE(barks.size() == 1);
    GP_CHECK(barks.front().sound == "SVM_15_ADDON_VERSTEHE.WAV");
    GP_CHECK(!barks.front().text.empty());
}

GP_TEST(integration_gothic2_dialogue_installs_its_externals_once) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Game game;
    GP_REQUIRE(game.load(dir));
    game.dialogue->install();
    game.dialogue->install();
    int barks = 0;
    game.dialogue->set_bark_sink([&](const gp::DialogueEvent&) { ++barks; });
    gp::DaedalusInstance* xardas = game.npc("NONE_100_XARDAS");
    GP_REQUIRE(xardas);
    const gp::DaedalusVm::External output = game.vm->external("AI_OUTPUT");
    GP_REQUIRE(output);
    game.vm->push_instance(xardas);
    game.vm->push_instance(xardas);
    game.vm->push_string("DIA_XARDAS_HELLO_14_00");
    output(*game.vm);
    GP_CHECK(barks == 1);
}
