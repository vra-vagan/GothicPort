#include "test.h"

#include "gp/collision.h"
#include "gp/hero_world.h"
#include "gp/scene.h"

#include <cmath>
#include <memory>
#include <vector>

namespace {

gp::Transform rotated_y(float cos_a, float sin_a, gp::Vec3 position) {
    gp::Transform t;
    t.rotation = {cos_a, 0, sin_a, 0, 1, 0, -sin_a, 0, cos_a};
    t.position = position;
    return t;
}

}

GP_TEST(static_collision_blocks_segments) {
    gp::ProtoMesh wall;
    wall.positions = {{-100, 0, 0}, {100, 0, 0}, {100, 200, 0}, {-100, 200, 0}};
    gp::ProtoSubmesh sub;
    for (uint16_t i = 0; i < 4; ++i) sub.wedges.push_back(gp::ProtoWedge{{}, {}, i});
    sub.triangles = {{0, 1, 2}, {0, 2, 3}};
    wall.submeshes.push_back(sub);

    gp::SceneBuilder builder;
    const uint32_t asset = builder.add_asset("WALL", wall);
    builder.add_instance(asset, rotated_y(1, 0, {1000, 0, 0}), gp::kNeutralLight, true);
    builder.add_instance(asset, rotated_y(0, 1, {3000, 0, 0}), gp::kNeutralLight, true);
    builder.add_instance(asset, rotated_y(1, 0, {5000, 0, 0}), gp::kNeutralLight, false);
    auto scene = std::make_shared<const gp::SceneGeometry>(builder.finish());
    const gp::StaticCollision collision(scene);
    GP_CHECK(collision.instance_count() == 2);

    GP_CHECK(collision.segment_hits({1000, 50, -30}, {1000, 50, 30}));
    GP_CHECK(!collision.segment_hits({1000, 50, -30}, {1000, 50, -5}));
    GP_CHECK(!collision.segment_hits({1000, 250, -30}, {1000, 250, 30}));
    GP_CHECK(!collision.segment_hits({1150, 50, -30}, {1150, 50, 30}));
    GP_CHECK(collision.segment_hits({2970, 50, 50}, {3030, 50, 50}));
    GP_CHECK(!collision.segment_hits({3000, 50, 150}, {3000, 50, 250}));
    GP_CHECK(!collision.segment_hits({5000, 50, -30}, {5000, 50, 30}));
}

GP_TEST(hero_can_step_out_of_an_actor_but_not_into_it) {
    auto scene = std::make_shared<gp::ActorScene>();
    scene->assets.resize(1);
    scene->assets[0].hierarchy.collision_bbox.min = gp::Vec3{-17, -90, -8};
    scene->assets[0].hierarchy.collision_bbox.max = gp::Vec3{17, 90, 8};
    scene->assets[0].stand_root = gp::Vec3{0, 90, 0};
    scene->actors.resize(3);
    scene->actors[0].transform.position = gp::Vec3{-200, 0, 0};
    scene->actors[1].transform.position = gp::Vec3{0, 0, 0};
    scene->actors[2].transform.position = gp::Vec3{0, 0, 40};
    scene->actors[2].dead = true;
    const gp::ActorHeroWorld world(nullptr, scene, 0, 25.0f);
    GP_CHECK(!world.blocked({-200, 50, 0}, {-20, 50, 0}));
    std::vector<gp::CharBody> bodies;
    world.bodies({-200, 0, 0}, 400.0f, bodies);
    GP_REQUIRE(bodies.size() == 1);
    GP_CHECK(std::fabs(bodies[0].radius_x - 15.0f) < 0.01f && std::fabs(bodies[0].radius_z - 15.0f) < 0.01f);
    GP_CHECK(std::fabs(bodies[0].center.y - 90.0f) < 0.01f);

    auto stops = [&](gp::Vec3 from, gp::Vec3 to) {
        gp::Actor hero;
        hero.transform.position = from;
        const gp::CharBody moved = gp::char_body_moved(gp::char_body(scene->assets[0], hero), from, to);
        gp::Vec3 n;
        float gap = 0;
        if (!gp::char_contact(moved, bodies[0], n, gap)) return false;
        return (to.x - from.x) * n.x + (to.y - from.y) * n.y + (to.z - from.z) * n.z >= 0;
    };
    GP_CHECK(stops({-200, 0, 0}, {-20, 0, 0}));
    GP_CHECK(!stops({-200, 0, 100}, {200, 0, 100}));
    GP_CHECK(!stops({-20, 0, 0}, {-40, 0, 0}));
    GP_CHECK(stops({-20, 0, 0}, {-10, 0, 0}));
}
