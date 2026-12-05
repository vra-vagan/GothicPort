#include "test.h"

#include "gp/camera_def.h"
#include "gp/daedalus.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct SymbolSpec {
    std::string name;
    uint32_t vary = 0;
    uint32_t count = 0;
    gp::DaedalusType type = gp::DaedalusType::Void;
    uint8_t flags = 0;
    uint32_t address = 0;
    int32_t parent = -1;
};

void put32(std::string& out, uint32_t value) { out.append(reinterpret_cast<const char*>(&value), 4); }

std::string build_dat(const std::vector<SymbolSpec>& symbols, const std::string& code) {
    std::string out(1, char(50));
    put32(out, static_cast<uint32_t>(symbols.size()));
    for (uint32_t i = 0; i < symbols.size(); ++i) put32(out, i);
    for (const SymbolSpec& s : symbols) {
        put32(out, 1);
        out += s.name + "\n";
        put32(out, s.vary);
        put32(out, s.count | (uint32_t(s.type) << 12) | (uint32_t(s.flags) << 16));
        out.append(20, '\0');
        if (!(s.flags & gp::kDaedalusClassVar)) {
            switch (s.type) {
                case gp::DaedalusType::Int:
                case gp::DaedalusType::Float:
                    for (uint32_t k = 0; k < s.count; ++k) put32(out, 0);
                    break;
                case gp::DaedalusType::String:
                    for (uint32_t k = 0; k < s.count; ++k) out += "\n";
                    break;
                case gp::DaedalusType::Class:
                    put32(out, 0);
                    break;
                case gp::DaedalusType::Function:
                case gp::DaedalusType::Prototype:
                case gp::DaedalusType::Instance:
                    put32(out, s.address);
                    break;
                default:
                    break;
            }
        }
        put32(out, static_cast<uint32_t>(s.parent));
    }
    put32(out, static_cast<uint32_t>(code.size()));
    return out + code;
}

struct Code {
    std::string bytes;
    Code& op(uint8_t opcode) {
        bytes.push_back(char(opcode));
        return *this;
    }
    Code& op(uint8_t opcode, uint32_t argument) {
        bytes.push_back(char(opcode));
        put32(bytes, argument);
        return *this;
    }
};

gp::DaedalusScript load(const std::vector<SymbolSpec>& symbols, const std::string& code) {
    const std::string dat = build_dat(symbols, code);
    gp::DaedalusScript script;
    script.load({reinterpret_cast<const std::byte*>(dat.data()), dat.size()});
    return script;
}

}

GP_TEST(daedalus_arithmetic_and_externals) {
    Code code;
    code.op(64, 3).op(64, 10).op(1).op(64, 2).op(2).op(65, 2).op(9);
    code.op(65, 2).op(62, 1);
    code.op(64, 7).op(62, 3).op(60);
    const std::vector<SymbolSpec> symbols = {
        {"MAIN", 0, 0, gp::DaedalusType::Function, gp::kDaedalusConst, 0},
        {"CHECK", 0, 1, gp::DaedalusType::Function, gp::kDaedalusConst | gp::kDaedalusExternal},
        {"X", 0, 1, gp::DaedalusType::Int},
        {"STUBBED", uint32_t(gp::DaedalusType::Int), 1, gp::DaedalusType::Function,
         gp::kDaedalusConst | gp::kDaedalusExternal | gp::kDaedalusReturn},
    };
    const gp::DaedalusScript script = load(symbols, code.bytes);
    GP_REQUIRE(script.symbols.size() == 4);
    GP_CHECK(script.index_of("main") == 0);

    gp::DaedalusVm vm(script);
    int32_t checked = -1;
    vm.register_external("CHECK", [&](gp::DaedalusVm& v) { checked = v.pop_int(); });
    GP_REQUIRE(vm.call("MAIN"));
    GP_CHECK(checked == 14);
    GP_CHECK(vm.pop_int() == 0);
    GP_CHECK(vm.stubbed_calls().at("STUBBED") == 1);
    GP_CHECK(vm.last_error().empty());
}

GP_TEST(daedalus_instance_members_and_parameters) {
    Code code;
    code.op(64, 42).op(65, 2).op(9).op(60);
    const uint32_t setter = static_cast<uint32_t>(code.bytes.size());
    code.op(67, 5).op(74);
    code.op(67, 5).op(62, 6).op(60);
    const uint32_t caller = static_cast<uint32_t>(code.bytes.size());
    code.op(67, 4).op(61, setter).op(60);

    const std::vector<SymbolSpec> symbols = {
        {"C_THING", 4, 1, gp::DaedalusType::Class},
        {"THING", 0, 0, gp::DaedalusType::Instance, 0, 0, 0},
        {"C_THING.VALUE", 0, 1, gp::DaedalusType::Int, gp::kDaedalusClassVar, 0, 0},
        {"SETTER", 0, 1, gp::DaedalusType::Function, gp::kDaedalusConst, setter},
        {"SELF", 0, 0, gp::DaedalusType::Instance, 0, 0, 0},
        {"SETTER.ARG", 0, 0, gp::DaedalusType::Instance, 0, 0, 0},
        {"SEE", 0, 1, gp::DaedalusType::Function, gp::kDaedalusConst | gp::kDaedalusExternal},
        {"CALLER", 0, 0, gp::DaedalusType::Function, gp::kDaedalusConst, caller},
    };
    const gp::DaedalusScript script = load(symbols, code.bytes);
    gp::DaedalusVm vm(script);
    gp::DaedalusInstance* seen = nullptr;
    vm.register_external("SEE", [&](gp::DaedalusVm& v) { seen = v.pop_instance(); });

    int marker = 0;
    gp::DaedalusInstance* thing = vm.init_instance(1, &marker);
    GP_REQUIRE(thing != nullptr);
    GP_CHECK(vm.get_int(*thing, "C_THING.VALUE") == 42);
    GP_CHECK(thing->user == &marker);

    vm.set_global_instance("SELF", thing);
    GP_REQUIRE(vm.call("CALLER"));
    GP_CHECK(seen == thing);
}

GP_TEST(integration_gothic2_population) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    GP_CHECK(world.waypoints.size() > 2000);

    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(file != nullptr);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::Population population;
    GP_REQUIRE(gp::populate_world(script, "NEWWORLD.ZEN", population));
    GP_CHECK(population.npcs.size() > 1000);
    size_t humans = 0, armored = 0, routines = 0;
    for (const auto& npc : population.npcs) {
        GP_REQUIRE(!npc.visual.model.empty());
        humans += npc.visual.model == "HUMANS";
        armored += !npc.visual.armor.empty();
        routines += !npc.routine.empty();
    }
    GP_CHECK(humans > 300 && armored > 300 && routines > 300);

    gp::ActorScene scene;
    gp::PlacementStats stats;
    gp::place_npcs(population, world, vfs, 10 * 60, scene, &stats);
    GP_CHECK(stats.placed == population.npcs.size());
    GP_CHECK(stats.on_routine > 300);
    for (const auto& actor : scene.actors) {
        GP_REQUIRE(actor.materials.size() == scene.assets[actor.asset].mesh.ranges.size());
    }
}

GP_TEST(integration_gothic1_population) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world));
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(file != nullptr);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::Population population;
    GP_REQUIRE(gp::populate_world(script, "WORLD.ZEN", population));
    gp::ActorScene scene;
    gp::PlacementStats stats;
    gp::place_npcs(population, world, vfs, 10 * 60, scene, &stats);
    GP_CHECK(stats.placed > 1000);
    GP_CHECK(stats.missing_visual == 0);
}

GP_TEST(integration_camera_setup) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::CameraSetup setup;
    std::string error;
    GP_REQUIRE(gp::load_camera_setup(dir, "CamModNormal", setup, &error));
    GP_CHECK(std::fabs(setup.best_range - 300.0f) < 1.0f);
    GP_CHECK(std::fabs(setup.min_range - 200.0f) < 1.0f);
    GP_CHECK(std::fabs(setup.best_elevation - 30.0f) < 0.5f);
    GP_CHECK(std::fabs(setup.rot_offset_x - 23.0f) < 0.5f);
    GP_CHECK(setup.collision);

    gp::CameraModes modes;
    GP_REQUIRE(gp::load_camera_modes(dir, modes, &error));
    GP_CHECK(modes.size() > 20);
    GP_REQUIRE(modes.count("CAMMODNORMAL") == 1);
    GP_CHECK(std::fabs(modes["CAMMODNORMAL"].best_range - setup.best_range) < 0.01f);
    GP_REQUIRE(modes.count("CAMMODMELEE") == 1);
    GP_CHECK(std::fabs(modes["CAMMODMELEE"].best_elevation - 35.0f) < 0.5f);
    GP_REQUIRE(modes.count("CAMMODLOOKBACK") == 1);
    GP_CHECK(std::fabs(modes["CAMMODLOOKBACK"].rot_offset_y - 180.0f) < 0.5f);
    GP_REQUIRE(modes.count("CAMMODDIVE") == 1);
    GP_CHECK(modes["CAMMODDIVE"].best_elevation < 0);

    GP_CHECK(std::fabs(modes["CAMMODNORMAL"].velo_trans - 40.0f) < 0.5f);
    gp::apply_mobile_camera_speeds(modes);
    GP_CHECK(std::fabs(modes["CAMMODNORMAL"].velo_trans - 5.0f) < 0.01f);
    GP_CHECK(std::fabs(modes["CAMMODINVENTORY"].velo_trans - 5.0f) < 0.01f);
    GP_CHECK(std::fabs(modes["CAMMODDIALOG"].velo_trans - 10.0f) < 0.01f);
    GP_CHECK(std::fabs(modes["CAMMODDIVE"].velo_trans - 10.0f) < 0.01f);
    GP_CHECK(std::fabs(modes["CAMMODMELEE"].velo_rot - 2.0f) < 0.01f);
    GP_CHECK(std::fabs(gp::mobile_camera_speed("CamModSwim") - 10.0f) < 0.01f);
}
