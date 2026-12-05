#include "test.h"

#include "gp/daedalus.h"
#include "gp/focus.h"
#include "gp/mapped_file.h"
#include "gp/population.h"

#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

gp::FocusSetup normal_setup() {
    gp::FocusSetup setup;
    setup.npc_long_range = 500;
    setup.npc = gp::FocusRule{0, 300, 30, -45, 30, 1};
    setup.item = gp::FocusRule{0, 300, 30, -89, 60, 1};
    setup.mob = gp::FocusRule{0, 350, 30, -89, 89, 0};
    return setup;
}

gp::Vec3 ahead(float distance, float degrees, float height) {
    const float a = degrees * 3.14159265f / 180.0f;
    return gp::Vec3{std::sin(a) * distance, height, std::cos(a) * distance};
}

}

GP_TEST(focus_takes_the_item_in_front) {
    const gp::FocusSetup setup = normal_setup();
    const std::vector<gp::FocusCandidate> candidates{
        gp::FocusCandidate{ahead(200, 5, 0), gp::FocusKind::Item, 7},
    };
    const gp::FocusPick pick = gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, candidates);
    GP_CHECK(pick.kind == gp::FocusKind::Item);
    GP_CHECK(pick.index == 7);
    GP_CHECK(std::fabs(pick.distance - 200.0f) < 1.0f);
}

GP_TEST(focus_keeps_the_original_cone) {
    const gp::FocusSetup setup = normal_setup();
    const std::vector<gp::FocusCandidate> far_away{gp::FocusCandidate{ahead(320, 0, 0), gp::FocusKind::Item, 1}};
    const std::vector<gp::FocusCandidate> aside{gp::FocusCandidate{ahead(200, 40, 0), gp::FocusKind::Item, 2}};
    const std::vector<gp::FocusCandidate> above{gp::FocusCandidate{ahead(100, 0, 400), gp::FocusKind::Npc, 3}};
    const std::vector<gp::FocusCandidate> mob_far{gp::FocusCandidate{ahead(330, 0, 0), gp::FocusKind::Mob, 4}};
    GP_CHECK(gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, far_away).kind == gp::FocusKind::None);
    GP_CHECK(gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, aside).kind == gp::FocusKind::None);
    GP_CHECK(gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, above).kind == gp::FocusKind::None);
    GP_CHECK(gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, mob_far).kind == gp::FocusKind::Mob);
}

GP_TEST(focus_prefers_npc_over_mob) {
    const gp::FocusSetup setup = normal_setup();
    const std::vector<gp::FocusCandidate> candidates{
        gp::FocusCandidate{ahead(120, 2, 0), gp::FocusKind::Mob, 10},
        gp::FocusCandidate{ahead(250, 20, 0), gp::FocusKind::Npc, 11},
    };
    const gp::FocusPick pick = gp::pick_focus(setup, gp::Vec3{0, 0, 0}, gp::Vec3{0, 0, 1}, candidates);
    GP_CHECK(pick.kind == gp::FocusKind::Npc);
    GP_CHECK(pick.index == 11);
}

GP_TEST(integration_focus_setup_from_scripts) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    auto file = gp::MappedFile::open(gp::find_compiled_script(dir, "GOTHIC.DAT"));
    GP_REQUIRE(file != nullptr);
    gp::DaedalusScript script;
    GP_REQUIRE(script.load(file->bytes()));
    gp::DaedalusVm vm(script);
    gp::FocusSetup setup;
    std::string error;
    GP_REQUIRE(gp::read_focus_setup(vm, "Focus_Normal", setup, &error));
    GP_CHECK(std::fabs(setup.npc.range_far - 300.0f) < 1.0f);
    GP_CHECK(std::fabs(setup.npc.azimuth - 30.0f) < 0.5f);
    GP_CHECK(std::fabs(setup.item.elevation_up - 60.0f) < 0.5f);
    GP_CHECK(std::fabs(setup.mob.range_far - 350.0f) < 1.0f);
    GP_CHECK(setup.npc.priority == 1);
}
