#include "test.h"

#include "gp/morph.h"
#include "gp/scene.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>

namespace {

bool near(float a, float b, float eps = 0.001f) { return std::abs(a - b) < eps; }

gp::MorphAnimation wave() {
    gp::MorphAnimation a;
    a.name = "S_WINDY";
    a.speed = 0.04f;
    a.flags = gp::MorphAnimation::kLoop;
    a.frame_count = 4;
    a.vertices = {1};
    a.samples = {{0, 0, 0}, {0, 0, 4}, {0, 0, 8}, {0, 0, 2}};
    return a;
}

}

GP_TEST(morph_player_loops_and_interpolates) {
    const gp::MorphAnimation a = wave();
    gp::MorphPlayer player(a);
    const std::vector<gp::Vec3> base{{1, 1, 1}, {10, 0, 0}};
    std::vector<gp::Vec3> out;

    player.advance(12.5f);
    GP_CHECK(player.frame() == 0 && player.next_frame() == 1 && near(player.fraction(), 0.5f));
    player.apply(base, out);
    GP_CHECK(out[0].z == 1 && near(out[1].z, 2) && out[1].x == 10);

    player.advance(75.0f);
    GP_CHECK(player.frame() == 3 && player.next_frame() == 0 && near(player.fraction(), 0.5f));
    player.apply(base, out);
    GP_CHECK(near(out[1].z, 1));

    player.advance(25.0f);
    GP_CHECK(player.frame() == 0 && near(player.fraction(), 0.5f));

    gp::MorphAnimation jumpy = wave();
    jumpy.flags = gp::MorphAnimation::kDiscontinuous | gp::MorphAnimation::kLoop;
    gp::MorphPlayer random(jumpy, 7);
    for (int i = 0; i < 20; ++i) {
        random.advance(25.0f);
        GP_CHECK(random.frame() != random.next_frame() && random.next_frame() < 4);
    }
}

GP_TEST(integration_gothic2_morph_vobs) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::MorphMesh fish;
    std::string error;
    GP_REQUIRE(gp::load_morph_mesh(vfs.read("NW_MORPH_FISH_01.MMB"), fish, &error));
    GP_CHECK(fish.positions.size() == fish.base.positions.size());
    GP_REQUIRE(fish.animations.size() == 1);
    const gp::MorphAnimation& swim = fish.animations[0];
    GP_CHECK(swim.name == "S_WINDY" && swim.frame_count == 51 && swim.vertices.size() == 37);
    GP_CHECK((swim.flags & gp::MorphAnimation::kLoop) && near(swim.speed, 0.04f));

    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    const gp::SceneGeometry scene = gp::build_scene(world, vfs);
    GP_CHECK(scene.morph_assets.size() == 3);
    for (const gp::MorphAsset& morph : scene.morph_assets) {
        const gp::MeshAsset& asset = scene.assets[morph.asset];
        GP_CHECK(asset.name.ends_with(".MMS"));
        size_t wedges = 0;
        for (const auto& sub : morph.mesh->base.submeshes) wedges += sub.wedges.size();
        GP_CHECK(morph.wedge_positions.size() == wedges);
    }
}
