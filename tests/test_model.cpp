#include "test.h"

#include "gp/actor.h"
#include "gp/animation.h"
#include "gp/model.h"
#include "gp/scene.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdlib>

GP_TEST(matrix_multiply_and_transform) {
    gp::Matrix4 translate;
    translate.m[3] = 10;
    translate.m[7] = 20;
    translate.m[11] = 30;
    gp::Matrix4 rotate;
    rotate.m = {0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 0, 1};
    const gp::Matrix4 combined = translate * rotate;
    const gp::Vec3 p = combined.transform_point({1, 2, 3});
    GP_CHECK(p.x == 13 && p.y == 22 && p.z == 29);
    GP_CHECK(combined.translation().y == 20);
}

GP_TEST(rest_pose_chains_parents_and_root_translation) {
    gp::ModelHierarchy hierarchy;
    hierarchy.root_translation = {0, 100, 0};
    hierarchy.nodes.resize(2);
    hierarchy.nodes[1].parent = 0;
    hierarchy.nodes[1].transform.m[3] = 5;
    const auto pose = gp::rest_pose(hierarchy);
    GP_REQUIRE(pose.size() == 2);
    GP_CHECK(pose[0].translation().y == 100);
    GP_CHECK(pose[1].translation().x == 5 && pose[1].translation().y == 100);
    const auto placed = gp::rest_pose(hierarchy, false);
    GP_CHECK(placed[0].translation().y == 0 && placed[1].translation().x == 5 && placed[1].translation().y == 0);
}

GP_TEST(integration_gothic2_models) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);

    gp::ModelHierarchy humans;
    gp::ModelMesh body;
    GP_REQUIRE(gp::parse_model_chunks(vfs.read("HUMANS.MDH"), &humans, nullptr));
    GP_REQUIRE(gp::parse_model_chunks(vfs.read("HUM_BODY_NAKED0.MDM"), nullptr, &body));
    GP_CHECK(humans.nodes.size() == 34);
    GP_CHECK(humans.checksum == body.checksum);
    GP_REQUIRE(body.softskins.size() == 1);
    const auto baked = gp::bake_model(humans, body, gp::rest_pose(humans));
    GP_REQUIRE(baked.positions.size() == body.softskins[0].mesh.positions.size());
    float worst = 0;
    for (size_t i = 0; i < baked.positions.size(); ++i) {
        const auto& a = baked.positions[i];
        const auto& b = body.softskins[0].mesh.positions[i];
        worst = std::max(worst, std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z));
    }
    GP_CHECK(worst < 0.05f);

    gp::ProtoMesh door;
    GP_REQUIRE(gp::load_visual_mesh(vfs, "DOOR_NW_CITY_01.ASC", door));
    GP_CHECK(door.submeshes.size() == 1);

    gp::ProtoMesh lectern;
    GP_REQUIRE(gp::load_visual_mesh(vfs, "BOOK_NW_CITY_CUPBOARD_01.ASC", lectern));
    float bottom = 0;
    for (const gp::Vec3& p : lectern.positions) bottom = std::min(bottom, p.y);
    GP_CHECK(std::fabs(bottom + 133.6f) < 1.0f);

    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    const auto scene = gp::build_scene(world, vfs);
    GP_CHECK(scene.stats.model_instances > 800);
    GP_CHECK(scene.stats.missing_meshes == 0);
}

GP_TEST(quaternion_matrix_matches_rest_pose_convention) {
    const gp::Matrix4 m = gp::rotation_matrix({0, 0.70710678f, 0, 0.70710678f}, {1, 2, 3});
    GP_CHECK(std::fabs(m.m[2] + 1) < 1e-5f && std::fabs(m.m[8] - 1) < 1e-5f);
    GP_CHECK(m.translation().z == 3);
}

GP_TEST(integration_gothic2_animation) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::ModelHierarchy humans;
    gp::ModelMesh body;
    gp::Animation idle;
    std::string error;
    GP_REQUIRE(gp::parse_model_chunks(vfs.read("HUMANS.MDH"), &humans, nullptr));
    GP_REQUIRE(gp::parse_model_chunks(vfs.read("HUM_BODY_NAKED0.MDM"), nullptr, &body));
    GP_REQUIRE(gp::parse_animation(vfs.read("HUMANS-S_RUN.MAN"), idle, &error));
    GP_CHECK(idle.name == "S_RUN" && idle.next == "S_RUN");
    GP_CHECK(idle.frame_count == 50 && idle.node_indices.size() == 34);
    GP_CHECK(idle.checksum == humans.checksum);

    for (const auto& sample : idle.samples) {
        const auto& q = sample.rotation;
        const float length = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        GP_REQUIRE(std::fabs(length - 1.0f) < 0.01f);
    }

    const auto rest = gp::rest_pose(humans);
    const auto pose = gp::animation_pose(humans, idle, 0.5f);
    const int pelvis = humans.find("BIP01 PELVIS");
    GP_REQUIRE(pelvis >= 0);
    const auto a = rest[pelvis].translation();
    const auto b = pose[pelvis].translation();
    GP_CHECK(std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z) < 10.0f);

    gp::ActorAsset actor;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", actor, &error));
    GP_CHECK(actor.mesh.ranges.size() >= 2);
    GP_REQUIRE(!actor.animations.empty());
    GP_CHECK(actor.animations[0].name == "S_RUN");
    for (const auto& vertex : actor.mesh.vertices) {
        float total = 0;
        for (int i = 0; i < gp::kMaxSkinWeights; ++i) {
            total += vertex.weighted_positions[i][3];
            if (vertex.weighted_positions[i][3] > 0) GP_REQUIRE(vertex.nodes[i] < actor.hierarchy.nodes.size());
        }
        GP_REQUIRE(std::fabs(total - 1.0f) < 0.01f);
    }
    for (uint32_t index : actor.mesh.indices) {
        GP_REQUIRE(index < actor.mesh.vertices.size());
    }

    const auto standing = gp::bake_model(humans, body, pose);
    gp::Aabb box;
    for (const auto& p : standing.positions) box.extend(p);
    GP_CHECK(box.min.y > -15 && box.min.y < 15);
    GP_CHECK(box.max.y > 150 && box.max.y < 200);
}
