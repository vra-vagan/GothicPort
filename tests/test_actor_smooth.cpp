#include "test.h"

#include "gp/actor_smooth.h"
#include "gp/animation.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace {

gp::SkinnedVertex rigid(float x, float y, float z) {
    gp::SkinnedVertex v{};
    v.weighted_positions[0][0] = x;
    v.weighted_positions[0][1] = y;
    v.weighted_positions[0][2] = z;
    v.weighted_positions[0][3] = 1.0f;
    v.nodes[0] = 3;
    return v;
}

gp::SkinnedMesh tent() {
    const float s = std::sqrt(0.5f);
    gp::SkinnedMesh mesh;
    mesh.vertices = {rigid(0, 10, 0), rigid(30, 0, 0), rigid(0, 0, 30), rigid(-30, 0, 0), rigid(0, 0, -30)};
    mesh.normals = {gp::Vec3{0, 1, 0}, gp::Vec3{s, s, 0}, gp::Vec3{0, s, s}, gp::Vec3{-s, s, 0}, gp::Vec3{0, s, -s}};
    mesh.indices = {0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 1};
    mesh.ranges = {gp::DrawRange{0, 0, 12}};
    mesh.parts = {gp::MeshPart::Attachment};
    mesh.materials.resize(1);
    return mesh;
}

float lift_over_ridge(const gp::SkinnedMesh& mesh, bool along_x) {
    float best = -1e9f;
    for (const gp::SkinnedVertex& v : mesh.vertices) {
        const float x = v.weighted_positions[0][0];
        const float z = v.weighted_positions[0][2];
        const float across = along_x ? z : x;
        const float along = along_x ? x : z;
        if (std::abs(across) > 0.5f || along < 5.0f || along > 25.0f) continue;
        best = std::max(best, v.weighted_positions[0][1] - (10.0f - along / 3.0f));
    }
    return best;
}

gp::Vec3 skinned(const gp::SkinnedVertex& v, const std::vector<gp::Matrix4>& pose) {
    gp::Vec3 sum{0, 0, 0};
    for (int i = 0; i < gp::kMaxSkinWeights; ++i) {
        const float w = v.weighted_positions[i][3];
        if (w <= 0) continue;
        const gp::Vec3 p = pose[v.nodes[i]].transform_point(
            gp::Vec3{v.weighted_positions[i][0], v.weighted_positions[i][1], v.weighted_positions[i][2]});
        sum = gp::Vec3{sum.x + p.x * w, sum.y + p.y * w, sum.z + p.z * w};
    }
    return sum;
}

}

GP_TEST(skinned_smoothing_bends_soft_edges_only) {
    gp::SkinnedMesh soft = tent();
    const gp::SkinSmoothStats bent = gp::smooth_skinned(soft, nullptr);
    GP_CHECK(bent.split_edges >= 4 && bent.triangles_after > bent.triangles_before);
    GP_CHECK(soft.normals.size() == soft.vertices.size());
    GP_CHECK(lift_over_ridge(soft, true) > 0.1f);
    for (const gp::SkinnedVertex& v : soft.vertices) GP_CHECK(std::abs(v.weighted_positions[0][3] - 1.0f) < 1e-5f && v.nodes[0] == 3);

    gp::SkinnedMesh hard = tent();
    hard.vertices.push_back(hard.vertices[0]);
    hard.normals.push_back(gp::Vec3{0, 0, -1});
    hard.indices[9] = 5;
    gp::smooth_skinned(hard, nullptr);
    GP_CHECK(lift_over_ridge(hard, true) < 0.01f);
    GP_CHECK(lift_over_ridge(hard, false) > 0.1f);
}

GP_TEST(integration_gothic2_character_smoothing_keeps_seams_closed) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::ActorAsset plain;
    gp::ActorAsset smooth;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", plain));
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", smooth, nullptr, {}, {}, true));
    const size_t original = plain.mesh.vertices.size();
    std::printf("character smoothing: %zu -> %zu triangles, %zu -> %zu vertices\n", plain.mesh.indices.size() / 3,
                smooth.mesh.indices.size() / 3, original, smooth.mesh.vertices.size());
    GP_CHECK(smooth.mesh.indices.size() > plain.mesh.indices.size());
    GP_REQUIRE(smooth.mesh.vertices.size() >= original);
    for (size_t i = 0; i < original; ++i) {
        GP_CHECK(std::memcmp(&smooth.mesh.vertices[i], &plain.mesh.vertices[i], sizeof(gp::SkinnedVertex)) == 0);
    }
    for (const gp::SkinnedVertex& v : smooth.mesh.vertices) {
        float total = 0;
        for (int i = 0; i < gp::kMaxSkinWeights; ++i) {
            total += v.weighted_positions[i][3];
            if (v.weighted_positions[i][3] > 0) GP_REQUIRE(v.nodes[i] < smooth.hierarchy.nodes.size());
        }
        GP_REQUIRE(std::abs(total - 1.0f) < 0.01f);
    }
    for (uint32_t index : smooth.mesh.indices) GP_REQUIRE(index < smooth.mesh.vertices.size());
    GP_REQUIRE(smooth.mesh.ranges.size() == plain.mesh.ranges.size());
    const auto rest = gp::rest_pose(smooth.hierarchy, true);
    const auto pose = gp::animation_pose(smooth.hierarchy, smooth.animations[0], 0.37f);
    std::map<std::tuple<long, long, long>, gp::Vec3> moved;
    size_t shared = 0;
    for (size_t i = original; i < smooth.mesh.vertices.size(); ++i) {
        const gp::Vec3 bind = skinned(smooth.mesh.vertices[i], rest);
        const gp::Vec3 now = skinned(smooth.mesh.vertices[i], pose);
        const auto key = std::make_tuple(std::lround(bind.x * 100), std::lround(bind.y * 100), std::lround(bind.z * 100));
        const auto [it, inserted] = moved.try_emplace(key, now);
        if (inserted) continue;
        ++shared;
        GP_CHECK(std::abs(it->second.x - now.x) + std::abs(it->second.y - now.y) + std::abs(it->second.z - now.z) < 0.01f);
    }
    GP_CHECK(shared > 0);
}

GP_TEST(integration_gothic2_ranged_weapons_load_from_morph_meshes) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::ActorScene scene;
    GP_CHECK(scene.ensure_held_mesh(vfs, "ItRw_Bow_L_01.mms", 10) >= 0);
    GP_CHECK(scene.ensure_held_mesh(vfs, "ItRw_Crossbow_L_01.mms", 10) >= 0);
    gp::ActorAsset holstered;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", holstered));
    gp::ActorAsset armed;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", armed, nullptr,
                                    {{"ItRw_Crossbow_L_01.mms", "ZS_CROSSBOW"}}));
    GP_CHECK(armed.mesh.vertices.size() > holstered.mesh.vertices.size());
}

GP_TEST(integration_gothic2_bow_aim_starts_the_bow_string_morph) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::ActorAsset asset;
    GP_REQUIRE(gp::load_actor_asset(vfs, "HUMANS", "HUM_BODY_NAKED0", "HUM_HEAD_BALD", "S_RUN", asset));
    const int32_t aim = asset.ensure_animation(vfs, "T_BOWRUN_2_BOWAIM");
    GP_REQUIRE(aim >= 0);
    std::vector<std::string> morphs;
    for (const gp::AnimationEvent& event : asset.animations[size_t(aim)].events) {
        if (event.type == "*EVENTMMSTARTANI") morphs.push_back(event.slot + "@" + event.item);
    }
    GP_REQUIRE(morphs.size() == 2);
    GP_CHECK(morphs[0] == "S_SHOOT@ZS_LEFTHAND");
    GP_CHECK(morphs[1] == "S_READY@ZS_LEFTHAND");
}
