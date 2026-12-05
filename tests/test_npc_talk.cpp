#include "test.h"

#include "gp/actor.h"
#include "gp/collision.h"
#include "gp/daedalus.h"
#include "gp/dialogue.h"
#include "gp/hero.h"
#include "gp/hero_world.h"
#include "gp/interaction.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/light.h"
#include "gp/mapped_file.h"
#include "gp/npc_ai.h"
#include "gp/population.h"
#include "gp/scene.h"
#include "gp/ui_dialogue.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <unordered_map>

namespace {

struct Tower {
    gp::Vfs vfs;
    gp::World world;
    gp::Population population;
    std::shared_ptr<gp::DaedalusScript> script = std::make_shared<gp::DaedalusScript>();
    gp::DaedalusVm* vm = nullptr;
    gp::ActorScene scene;
    std::unique_ptr<gp::NpcSimulation> simulation;
    std::unique_ptr<gp::HeroController> hero;
    std::shared_ptr<const gp::StaticHeroWorld> surface;
    std::unique_ptr<gp::ActorHeroWorld> ground;
    std::unique_ptr<gp::ItemCatalog> catalog;
    std::unique_ptr<gp::Dialogue> dialogue;
    std::unique_ptr<gp::UiDialogueSession> session;
    size_t hero_actor = 0;
};

bool open_tower(const char* dir, Tower& tower) {
    if (tower.vfs.mount_game(dir) == 0) return false;
    if (!gp::load_world(tower.vfs.read("NEWWORLD.ZEN"), tower.world)) return false;
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    if (!file || !tower.script->load(file->bytes())) return false;
    auto vm = std::make_unique<gp::DaedalusVm>(*tower.script);
    tower.vm = vm.get();
    if (!gp::populate_world(*vm, "NEWWORLD.ZEN", tower.population)) return false;
    if (tower.population.hero == gp::kNoHero) return false;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(tower.population, tower.world, tower.vfs, 10 * 60, tower.scene, nullptr, &actor_npcs);
    const gp::GuildMovement movement = tower.population.movement_of(tower.population.npcs[tower.population.hero]);
    const auto items = gp::item_vobs(tower.population, tower.world);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(tower.world, tower.vfs, items));
    auto light = std::make_shared<const gp::StaticLight>(tower.world.mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    tower.surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);
    tower.simulation = std::make_unique<gp::NpcSimulation>(tower.script, std::move(vm), std::move(tower.population),
                                                           std::move(actor_npcs), tower.world, tower.vfs, tower.scene,
                                                           10 * 60.0f, light);
    tower.simulation->set_collision(objects);
    tower.hero_actor = tower.simulation->hero_actor();
    if (tower.hero_actor >= tower.scene.actors.size()) return false;
    gp::Actor& body = tower.scene.actors[tower.hero_actor];
    tower.hero = std::make_unique<gp::HeroController>(tower.scene.assets[body.asset], tower.vfs, movement, body.scale);
    tower.ground = std::make_unique<gp::ActorHeroWorld>(
        tower.surface, std::shared_ptr<const gp::ActorScene>(&tower.scene, [](const gp::ActorScene*) {}),
        tower.hero_actor, tower.hero->radius());
    tower.simulation->set_hero(tower.hero.get(), tower.hero_actor);

    const gp::Population& live = tower.simulation->population();
    std::unordered_map<const gp::DaedalusInstance*, size_t> by_instance;
    for (size_t i = 0; i < live.npcs.size(); ++i) {
        if (live.npcs[i].script_instance) by_instance[live.npcs[i].script_instance] = i;
    }
    tower.catalog = std::make_unique<gp::ItemCatalog>(*tower.vm);
    tower.dialogue = std::make_unique<gp::Dialogue>(*tower.vm, *tower.catalog, nullptr);
    tower.dialogue->set_hero(live.npcs[live.hero].script_instance);
    gp::Population* population = const_cast<gp::Population*>(&live);
    tower.dialogue->set_inventory_lookup([population, by_instance](gp::DaedalusInstance* npc) -> gp::Inventory* {
        const auto found = by_instance.find(npc);
        return found == by_instance.end() ? nullptr : &population->npcs[found->second].inventory;
    });
    tower.session = std::make_unique<gp::UiDialogueSession>(*tower.dialogue, *tower.catalog);
    return true;
}

void step(Tower& tower, float seconds) {
    gp::HeroInput input;
    const float dt = 1.0f / 30.0f;
    for (float t = 0; t < seconds; t += dt) {
        tower.hero->update(tower.scene.actors[tower.hero_actor], input, *tower.ground, dt);
        tower.simulation->update(dt, 14.4f);
        tower.session->poll();
    }
}

void finish_lines(Tower& tower) {
    for (int guard = 0; guard < 64 && tower.session->speaking(); ++guard) {
        step(tower, 0.1f);
        tower.session->advance();
    }
}

int topic_index(const gp::UiDialogueSession& session, const std::string& text) {
    for (size_t i = 0; i < session.state().topics.size(); ++i) {
        if (session.state().topics[i].text.find(text) != std::string::npos) return int(i);
    }
    return -1;
}

int32_t has_finished(gp::DaedalusVm& vm) {
    vm.call("INFOMANAGER_HASFINISHED");
    const int32_t value = vm.pop_int();
    vm.truncate_stack(0);
    return value;
}

}

GP_TEST(integration_gothic2_npc_starts_the_talk_and_zs_talk_ends) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Tower tower;
    GP_REQUIRE(open_tower(dir, tower));
    gp::NpcSimulation& simulation = *tower.simulation;
    size_t xardas = simulation.agent_count();
    for (size_t i = 0; i < simulation.agent_count(); ++i) {
        if (simulation.agent_instance(i) == "NONE_100_XARDAS") xardas = i;
    }
    GP_REQUIRE(xardas < simulation.agent_count());
    step(tower, 0.5f);
    const gp::Transform& body = tower.scene.actors[simulation.agent_actor(xardas)].transform;
    const float yaw = std::atan2(body.rotation[2], body.rotation[8]);
    gp::Actor& hero = tower.scene.actors[tower.hero_actor];
    hero.transform.position = gp::Vec3{body.position.x + std::sin(yaw) * 250.0f, body.position.y + 100.0f,
                                       body.position.z + std::cos(yaw) * 250.0f};
    tower.hero->place(hero, *tower.ground, yaw + 3.14159265f);
    GP_CHECK(has_finished(*tower.vm) == 1);

    for (float waited = 0; waited < 10.0f && !tower.session->active(); waited += 0.1f) step(tower, 0.1f);
    GP_REQUIRE(tower.session->active());
    GP_CHECK(tower.session->partner_instance() != nullptr &&
             tower.vm->script().symbols[tower.session->partner_instance()->symbol].name == "NONE_100_XARDAS");
    GP_CHECK(has_finished(*tower.vm) == 0);
    step(tower, 1.0f);
    GP_CHECK(simulation.agent_state(xardas) == "ZS_TALK");

    finish_lines(tower);
    GP_REQUIRE(tower.session->state().topics.size() == 2);
    const int threat = topic_index(*tower.session, "NEW threat");
    GP_REQUIRE(threat >= 0);
    GP_CHECK(tower.session->choose(size_t(threat)));
    finish_lines(tower);
    step(tower, 2.0f);
    GP_REQUIRE(tower.session->active());
    GP_CHECK(tower.session->state().topics.size() == 1);
    GP_CHECK(topic_index(*tower.session, "NEW threat") < 0);
    GP_CHECK(topic_index(*tower.session, "plenty of time") >= 0);

    GP_CHECK(tower.session->choose(0));
    finish_lines(tower);
    step(tower, 2.0f);
    GP_REQUIRE(tower.session->active());
    GP_CHECK(topic_index(*tower.session, "plenty of time") < 0);
    const int todo = topic_index(*tower.session, "What can we do");
    GP_REQUIRE(todo >= 0);
    GP_CHECK(tower.session->choose(size_t(todo)));
    finish_lines(tower);
    int end = -1;
    for (size_t i = 0; i < tower.session->state().topics.size(); ++i) {
        const std::string& text = tower.session->state().topics[i].text;
        if (text.find("(END)") != std::string::npos) end = int(i);
    }
    GP_REQUIRE(end >= 0);
    GP_CHECK(tower.session->choose(size_t(end)));
    finish_lines(tower);
    GP_CHECK(!tower.session->active());
    GP_CHECK(has_finished(*tower.vm) == 1);
    step(tower, 3.0f);
    GP_CHECK(simulation.agent_state(xardas) != "ZS_TALK");
    GP_CHECK(!tower.session->active());
}

GP_TEST(integration_gothic2_hero_drinks_and_eats_with_the_scheme_animations) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    Tower tower;
    GP_REQUIRE(open_tower(dir, tower));
    gp::Population& live = const_cast<gp::Population&>(tower.simulation->population());
    gp::DaedalusInstance* hero = live.npcs[live.hero].script_instance;
    gp::Inventory& bag = live.npcs[live.hero].inventory;
    gp::ItemActions actions(*tower.vm, *tower.catalog);
    gp::Interaction interaction;
    interaction.set_catalog(tower.catalog.get());
    interaction.set_inventory(&bag);
    interaction.set_actors(&tower.scene, &tower.vfs);
    interaction.set_hero(tower.hero_actor);
    interaction.set_item_actions(&actions, hero);
    const gp::Actor& body = tower.scene.actors[tower.hero_actor];

    const int32_t potion = tower.vm->script().index_of("ITPO_HEALTH_01");
    const int32_t apple = tower.vm->script().index_of("ITFO_APPLE");
    GP_REQUIRE(potion >= 0 && apple >= 0);
    bag.add(potion, 2);
    bag.add(apple, 1);
    tower.vm->set_int(*hero, "C_NPC.ATTRIBUTE", 10, 0);
    tower.vm->set_int(*hero, "C_NPC.ATTRIBUTE", 400, 1);

    GP_REQUIRE(interaction.use_item(potion));
    GP_CHECK(interaction.using_item());
    GP_CHECK(interaction.busy());
    GP_CHECK(tower.vm->get_int(*hero, "C_NPC.ATTRIBUTE", 0) == 10);
    GP_CHECK(bag.count(potion) == 2);
    GP_CHECK(!interaction.use_item(apple));
    bool held = false;
    bool healed_while_holding = false;
    float healed_at = -1;
    float t = 0;
    for (; t < 10.0f && interaction.using_item(); t += 1.0f / 30.0f) {
        interaction.update(1.0f / 30.0f);
        for (const gp::HeldItem& item : body.held) held = held || item.item == potion;
        if (healed_at < 0 && tower.vm->get_int(*hero, "C_NPC.ATTRIBUTE", 0) > 10) {
            healed_at = t;
            healed_while_holding = !body.held.empty();
        }
    }
    GP_CHECK(!interaction.using_item());
    GP_CHECK(held);
    GP_CHECK(healed_at > 0.1f);
    GP_CHECK(healed_while_holding);
    GP_CHECK(t > healed_at + 0.5f);
    GP_CHECK(tower.vm->get_int(*hero, "C_NPC.ATTRIBUTE", 0) > 10);
    GP_CHECK(bag.count(potion) == 1);
    GP_CHECK(body.held.empty());

    const int32_t before = tower.vm->get_int(*hero, "C_NPC.ATTRIBUTE", 0);
    GP_REQUIRE(interaction.use_item(apple));
    for (float s = 0; s < 10.0f && interaction.using_item(); s += 1.0f / 30.0f) interaction.update(1.0f / 30.0f);
    GP_CHECK(!interaction.using_item());
    GP_CHECK(bag.count(apple) == 0);
    GP_CHECK(tower.vm->get_int(*hero, "C_NPC.ATTRIBUTE", 0) > before);
    GP_CHECK(body.held.empty());
}
