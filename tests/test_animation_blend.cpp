#include "test.h"

#include "gp/actor.h"
#include "gp/animation.h"
#include "gp/model_script.h"

#include <cmath>

namespace {

constexpr float kPi = 3.14159265f;

gp::Quaternion yaw_quaternion(float degrees) {
    const float half = degrees * kPi / 360.0f;
    return gp::Quaternion{0, std::sin(half), 0, std::cos(half)};
}

gp::Animation make_animation(const char* name, float first_angle, float last_angle, float height, float blend_in,
                             float blend_out, bool loop, uint32_t layer = 1, bool with_root = true,
                             gp::Vec3 root_xz = {}) {
    gp::Animation a;
    a.name = name;
    a.next = loop ? name : "";
    a.layer = layer;
    a.frame_count = 2;
    a.fps = 10;
    a.blend_in = blend_in;
    a.blend_out = blend_out;
    if (with_root) a.node_indices.push_back(0);
    a.node_indices.push_back(1);
    for (int frame = 0; frame < 2; ++frame) {
        if (with_root) {
            gp::AnimationSample root;
            root.position = gp::Vec3{root_xz.x, height, root_xz.z};
            a.samples.push_back(root);
        }
        gp::AnimationSample arm;
        arm.rotation = yaw_quaternion(frame == 0 ? first_angle : last_angle);
        arm.position = gp::Vec3{10, 0, 0};
        a.samples.push_back(arm);
    }
    return a;
}

gp::ActorAsset make_asset() {
    gp::ActorAsset asset;
    asset.hierarchy.nodes.resize(2);
    asset.hierarchy.nodes[0].parent = -1;
    asset.hierarchy.nodes[1].parent = 0;
    asset.hierarchy.nodes[1].transform.m[3] = 10;
    asset.stand_root = gp::Vec3{0, 100, 0};
    return asset;
}

float arm_angle(const std::vector<gp::Matrix4>& pose) {
    return std::acos(std::clamp(pose[1].m[0], -1.0f, 1.0f)) * 180.0f / kPi;
}

float root_height(const std::vector<gp::Matrix4>& pose) { return pose[0].m[7]; }

bool near(float a, float b, float tolerance = 0.05f) { return std::fabs(a - b) <= tolerance; }

bool same_pose(const std::vector<gp::Matrix4>& a, const std::vector<gp::Matrix4>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        for (size_t k = 0; k < 16; ++k) {
            if (std::fabs(a[i].m[k] - b[i].m[k]) > 1e-4f) return false;
        }
    }
    return true;
}

}

GP_TEST(blend_curve_and_slerp) {
    GP_CHECK(gp::blend_curve(0) == 0 && gp::blend_curve(1) == 1);
    GP_CHECK(near(gp::blend_curve(0.5f), 0.5f, 1e-5f));
    GP_CHECK(near(gp::blend_curve(0.25f), 0.5f - 0.5f * std::cos(0.25f * kPi), 1e-5f));
    const gp::Quaternion half = gp::slerp(yaw_quaternion(0), yaw_quaternion(120), 0.5f);
    GP_CHECK(near(2.0f * std::acos(half.w) * 180.0f / kPi, 60.0f, 0.01f));
    GP_CHECK(std::isinf(gp::blend_rate(0)) && gp::blend_rate(0.25f) == 4.0f);
}

GP_TEST(blend_starts_from_previous_pose) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_STAND", 0, 0, 100, 0.2f, 0.2f, true));
    asset.animations.push_back(make_animation("S_SIT", 90, 90, 50, 0.2f, 0.2f, true));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    gp::advance_blending(actor, asset, 0.05f);
    actor.animation_time += 0.05f;
    const auto before = gp::actor_pose(asset, actor);
    gp::start_animation(actor, asset, 1, 0, true);
    GP_REQUIRE(actor.fades.size() == 1);
    GP_CHECK(same_pose(before, gp::actor_pose(asset, actor)));

    gp::advance_blending(actor, asset, 0.1f);
    actor.animation_time += 0.1f;
    const auto middle = gp::actor_pose(asset, actor);
    GP_CHECK(near(arm_angle(middle), 45.0f));
    GP_CHECK(near(root_height(middle), 75.0f));

    gp::advance_blending(actor, asset, 0.11f);
    GP_CHECK(actor.fades.empty());
    const auto after = gp::actor_pose(asset, actor);
    GP_CHECK(near(arm_angle(after), 90.0f));
    GP_CHECK(near(root_height(after), 50.0f));
}

GP_TEST(blend_follows_original_weights) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_WALK", 0, 0, 100, 0.1f, 0.1f, true));
    asset.animations.push_back(make_animation("S_WALKL", 90, 90, 100, 0.0f, 0.1f, true));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    gp::start_animation(actor, asset, 1, 0, true);
    GP_CHECK(actor.animation_weight == 1.0f);
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 45.0f));
    gp::advance_blending(actor, asset, 0.05f);
    const float expected = 90.0f * gp::blend_curve(1.0f / 1.5f);
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), expected));
    gp::advance_blending(actor, asset, 0.06f);
    GP_CHECK(actor.fades.empty());
}

GP_TEST(zero_blend_out_cuts_at_once) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_A", 0, 0, 100, 0.0f, 0.0f, true));
    asset.animations.push_back(make_animation("S_B", 90, 90, 100, 0.3f, 0.3f, true));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    gp::start_animation(actor, asset, 1, 0, true);
    GP_CHECK(actor.fades.empty());
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 90.0f));
}

GP_TEST(fading_one_shot_holds_last_frame) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("T_ONCE", 0, 60, 100, 0.0f, 0.5f, false));
    asset.animations.push_back(make_animation("S_LOOP", 0, 60, 100, 0.0f, 0.5f, true));
    const gp::PoseTrack once{&asset.animations[0], 0.19f, 1.0f, false, {}, false};
    GP_CHECK(near(arm_angle(gp::blended_pose(asset.hierarchy, std::span<const gp::PoseTrack>(&once, 1))), 60.0f));
    const gp::PoseTrack late{&asset.animations[0], 3.0f, 1.0f, false, {}, false};
    GP_CHECK(near(arm_angle(gp::blended_pose(asset.hierarchy, std::span<const gp::PoseTrack>(&late, 1))), 60.0f));
    const gp::PoseTrack wrap{&asset.animations[1], 0.15f, 1.0f, false, {}, false};
    GP_CHECK(near(arm_angle(gp::blended_pose(asset.hierarchy, std::span<const gp::PoseTrack>(&wrap, 1))), 30.0f));

    asset.animations.push_back(make_animation("S_STAND", 0, 0, 100, 0.0f, 0.0f, true));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    actor.animation_time = 0.2f;
    gp::start_animation(actor, asset, 2, 0, true);
    gp::advance_blending(actor, asset, 0.25f);
    GP_REQUIRE(actor.fades.size() == 1);
    GP_CHECK(near(actor.fades[0].weight, 0.5f, 1e-4f));
    const float expected = 60.0f * (1.0f - gp::blend_curve(1.0f / 1.5f));
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), expected));
}

GP_TEST(overlay_fades_in_and_out) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_STAND", 0, 0, 100, 0.1f, 0.1f, true));
    asset.animations.push_back(make_animation("T_GESTURE", 80, 80, 0, 0.2f, 0.4f, true, 20, false));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    const auto before = gp::actor_pose(asset, actor);
    gp::start_overlay(actor, asset, 1);
    GP_CHECK(same_pose(before, gp::actor_pose(asset, actor)));
    gp::advance_blending(actor, asset, 0.1f);
    GP_REQUIRE(actor.base_under_overlay.size() == 2);
    GP_CHECK(near(actor.overlay_weight, 0.5f, 1e-4f) && near(actor.base_under_overlay[1], 0.5f, 1e-4f));
    GP_CHECK(actor.base_under_overlay[0] == 1.0f);
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 40.0f));
    gp::start_overlay(actor, asset, 1);
    GP_CHECK(near(actor.overlay_weight, 0.5f, 1e-4f));
    gp::advance_blending(actor, asset, 0.11f);
    const auto full = gp::actor_pose(asset, actor);
    GP_CHECK(near(arm_angle(full), 80.0f));
    GP_CHECK(near(root_height(full), 100.0f));

    gp::stop_overlay(actor, asset);
    GP_CHECK(actor.overlay < 0 && actor.overlay_fades.size() == 1);
    GP_CHECK(same_pose(full, gp::actor_pose(asset, actor)));
    gp::advance_blending(actor, asset, 0.05f);
    const float overlay = 1.0f - 0.05f / 0.4f;
    const float expected = 80.0f * gp::blend_curve(overlay / (overlay + 0.5f));
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), expected));
    gp::advance_blending(actor, asset, 0.4f);
    GP_CHECK(actor.overlay_fades.empty());
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 0.0f));
}

GP_TEST(locked_fade_keeps_root_where_unlocked_animation_starts) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_WALK", 0, 0, 100, 0.1f, 0.1f, true, 1, true, gp::Vec3{30, 0, 5}));
    asset.animations.push_back(
        make_animation("T_BENCH_STAND_2_S0", 0, 0, 60, 0.2f, 0.0f, false, 1, true, gp::Vec3{40, 0, 7}));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    const auto locked = gp::actor_pose(asset, actor);
    GP_CHECK(near(locked[0].m[3], 0.0f) && near(locked[0].m[11], 0.0f));
    gp::start_animation(actor, asset, 1, 0, false);
    const auto start = gp::actor_pose(asset, actor);
    GP_CHECK(near(start[0].m[3], 40.0f) && near(start[0].m[11], 7.0f));
    GP_CHECK(near(root_height(start), 100.0f));
    gp::advance_blending(actor, asset, 0.05f);
    const auto moving = gp::actor_pose(asset, actor);
    GP_CHECK(near(moving[0].m[3], 40.0f) && root_height(moving) < 100.0f && root_height(moving) > 60.0f);
}

GP_TEST(nodes_without_animation_keep_their_last_pose) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("T_LIE_DOWN", 0, 70, 40, 0.0f, 0.0f, false));
    asset.animations.push_back(make_animation("S_LIE", 20, 20, 0, 0.0f, 0.0f, true, 1, false));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, false);
    actor.animation_time = 1.0f;
    gp::start_animation(actor, asset, 1, 0, false);
    const auto pose = gp::actor_pose(asset, actor);
    GP_CHECK(near(root_height(pose), 40.0f));
    GP_CHECK(near(arm_angle(pose), 20.0f));
    const gp::PoseTrack lie{&asset.animations[1], 0.0f, 1.0f, false, {}, false};
    GP_CHECK(near(root_height(gp::blended_pose(asset.hierarchy, std::span<const gp::PoseTrack>(&lie, 1))), 0.0f));
}

GP_TEST(model_script_text_reads_blend_entries) {
    const std::string text =
        "Model (\"HUMANS\") {\n"
        "  aniEnum {\n"
        "    ani (\"S_WALK\" 1 \"S_WALK\" 0.1 0.1 MI \"Hum_Stand.asc\" F 0 49)\n"
        "    aniBlend (\"t_WalkR_2_Walk\" \"s_Walk\" 0.2 0.3)\n"
        "  }\n"
        "}\n";
    gp::ModelScript script;
    GP_REQUIRE(gp::parse_model_script_text(std::as_bytes(std::span(text.data(), text.size())), script));
    const gp::ScriptAnimation* blend = script.find("T_WALKR_2_WALK");
    GP_REQUIRE(blend != nullptr);
    GP_CHECK(blend->blend && blend->next == "S_WALK");
    GP_CHECK(near(blend->blend_in, 0.2f, 1e-5f) && near(blend->blend_out, 0.3f, 1e-5f));
    const gp::ScriptAnimation* walk = script.find("S_WALK");
    GP_REQUIRE(walk != nullptr);
    GP_CHECK(!walk->blend && walk->last_frame == 49);
}

GP_TEST(blend_times_can_be_overridden_at_start) {
    gp::ActorAsset asset = make_asset();
    asset.animations.push_back(make_animation("S_FISTWALK", 0, 0, 100, 0.0f, 0.0f, true));
    asset.animations.push_back(make_animation("S_FISTWALKL", 90, 90, 100, 0.0f, 0.0f, true));
    gp::Actor actor;
    gp::start_animation(actor, asset, 0, 0, true);
    gp::start_animation(actor, asset, 1, 0, true, 0.1f, 0.1f);
    GP_REQUIRE(actor.fades.size() == 1);
    GP_CHECK(near(actor.fades[0].rate, 10.0f, 1e-4f));
    GP_CHECK(actor.animation_weight == 0.0f);
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 0.0f));
    gp::advance_blending(actor, asset, 0.05f);
    GP_CHECK(near(arm_angle(gp::actor_pose(asset, actor)), 45.0f));
    gp::advance_blending(actor, asset, 0.06f);
    GP_CHECK(actor.fades.empty());
}

GP_TEST(root_position_follows_the_root_samples) {
    gp::Animation a = make_animation("T_WALK_2_WALKL", 0, 0, 100, 0.0f, 0.0f, false);
    a.samples[2].position = gp::Vec3{0, 100, 30};
    const gp::Vec3 start = gp::root_position(a, 0.0f);
    const gp::Vec3 middle = gp::root_position(a, 0.05f);
    const gp::Vec3 end = gp::root_position(a, 1.0f);
    GP_CHECK(near(start.z, 0.0f) && near(middle.z, 15.0f) && near(end.z, 30.0f));
}
