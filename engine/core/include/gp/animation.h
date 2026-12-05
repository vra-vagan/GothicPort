#pragma once

#include "gp/model.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct Quaternion {
    float x = 0;
    float y = 0;
    float z = 0;
    float w = 1;
};

struct AnimationSample {
    Quaternion rotation;
    Vec3 position;
};

struct AnimationEvent {
    float time = 0;
    std::string type;
    std::string slot;
    std::string item;
    float range = 2500.0f;
    bool empty_slot = false;
    float intensity = 1.0f;
    float hold = -2.0f;
};

struct Animation {
    std::string name;
    std::string next;
    uint32_t layer = 0;
    uint32_t frame_count = 0;
    float fps = 25;
    uint32_t checksum = 0;
    bool reverse = false;
    float blend_in = 0;
    float blend_out = 0;
    bool fly = false;
    std::vector<AnimationEvent> events;
    std::vector<uint32_t> node_indices;
    std::vector<AnimationSample> samples;

    float duration() const { return fps > 0 ? frame_count / fps : 0; }
    bool loops() const { return next == name; }
};

struct PoseTrack {
    const Animation* animation = nullptr;
    float time = 0;
    float weight = 1;
    bool replace_root = false;
    Vec3 root;
    bool replace_height = false;
};

struct CombinePose {
    const Animation* corners[4] = {};
    float u = 0;
    float v = 0;
    float weight = 0;
    float time = 0;
};

bool parse_animation(std::span<const std::byte> data, Animation& animation, std::string* error = nullptr);

Matrix4 rotation_matrix(const Quaternion& q, const Vec3& translation);
Quaternion slerp(const Quaternion& a, Quaternion b, float t);
float blend_curve(float t);
float blend_rate(float seconds);
float root_motion_speed(const Animation& animation);
Vec3 root_start(const Animation& animation);
Vec3 root_position(const Animation& animation, float time);
Vec3 root_travel(const Animation& animation, float from, float to);
std::vector<Matrix4> animation_pose(const ModelHierarchy& hierarchy, const Animation& animation, float time,
                                    bool lock_root_motion = false, const Vec3& root_anchor = {},
                                    const Animation* overlay = nullptr, float overlay_time = 0);
std::vector<Matrix4> blended_pose(const ModelHierarchy& hierarchy, std::span<const PoseTrack> base,
                                  std::span<const PoseTrack> overlays = {},
                                  std::span<const float> base_under_overlays = {},
                                  std::span<const PoseTrack> frozen = {},
                                  std::span<const CombinePose> combines = {});

}
