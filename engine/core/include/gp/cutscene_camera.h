#pragma once

#include "gp/vob.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace gp {

struct CameraPose {
    Vec3 position;
    std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
    float fov_scale = 1;
    float time_scale = 1;
    bool player_movable = true;

    Vec3 forward() const { return Vec3{rotation[2], rotation[5], rotation[8]}; }
    Vec3 up() const { return Vec3{rotation[1], rotation[4], rotation[7]}; }
};

struct SplineKey {
    float time = 0;
    Vec3 position;
    std::array<float, 4> rotation{0, 0, 0, 1};
    float tension = 0;
    float continuity = 0;
    float bias = 0;
};

class KbSpline {
public:
    void build(std::vector<SplineKey> keys);
    bool empty() const { return segments_.empty(); }
    void clear();
    Transform pose(float time, uint32_t lerp) const;
    float length(float time) const;
    float total_length() const { return lengths_.empty() ? 0.0f : lengths_.back(); }

private:
    struct Segment {
        Vec3 a;
        Vec3 b;
        Vec3 c;
        Vec3 d;
        float start = 0;
        float end = 0;
        float span = 0;
    };

    void locate(float time, size_t& index, float& u) const;

    std::vector<SplineKey> keys_;
    std::vector<Segment> segments_;
    std::vector<float> lengths_;
};

struct CameraLookup {
    std::function<bool(const std::string& name, int32_t& vob)> vob_by_name;
    std::function<bool(int32_t vob, int32_t actor, Transform& transform)> transform_of;
    std::function<bool(int32_t& actor)> player;
    std::function<bool(const Vec3& from, const Vec3& to)> blocked;
    std::function<bool(const Vec3& from, const Vec3& to, Vec3& hit)> trace;
};

class CutsceneCameras {
public:
    void build(const std::vector<Vob>& vobs, bool gothic1);
    bool is_camera(int32_t vob) const;
    void set_lookup(CameraLookup lookup) { lookup_ = std::move(lookup); }
    void set_game_camera(const CameraPose& pose) { game_ = pose; }
    void trigger(int32_t vob, int32_t other_vob, int32_t other_actor, int32_t instigator_vob, int32_t instigator_actor);
    void untrigger(int32_t vob);
    void set_trigger_hook(std::function<void(int32_t, bool)> hook) { trigger_hook_ = std::move(hook); }
    void update(float seconds);
    bool active(CameraPose& pose) const;
    float motion_factor() const { return motion_; }

private:
    struct Key {
        CameraKeyInfo info;
        Transform local;
        Transform original;
        bool adjusted = false;
    };

    struct Camera {
        int32_t vob = -1;
        Transform own;
        CameraTrajectoryInfo info;
        std::vector<Key> keys;
        std::vector<Key> targets;
        float total = 10;
        float time = 0;
        float direction = 1;
        float speed = 1;
        float untrigger_wait = 0;
        bool started = false;
        bool playing = false;
        bool ease_failed = false;
        bool auto_times = true;
        bool referenced = false;
        int32_t reference_vob = -1;
        int32_t reference_actor = -1;
        Transform reference_start;
        int fov_source = 0;
        int roll_source = 0;
        int time_scale_source = 0;
        KbSpline camera_spline;
        KbSpline target_spline;
        CameraPose pose;
        bool posed = false;
    };

    Camera* camera_of(int32_t vob);
    void prepare(Camera& c);
    void auto_key_times(const Camera& c, std::vector<Key>& keys) const;
    void play(Camera& c);
    void stop(Camera& c);
    void initialize(Camera& c);
    void tick(Camera& c, float seconds);
    bool reference(const Camera& c, Transform& out) const;
    Transform to_world(const Camera& c, const Transform& local, bool ignore_rotation) const;
    bool correct_pose(const Camera& c, Transform& pose) const;
    bool reset_adjusted_keys(Camera& c) const;
    void recalc_trajectories(Camera& c);

    std::vector<Camera> cameras_;
    std::vector<int32_t> index_;
    CameraLookup lookup_;
    std::function<void(int32_t, bool)> trigger_hook_;
    CameraPose game_;
    int32_t current_ = -1;
    bool gothic1_ = false;
    float motion_ = 1;
    float saved_motion_ = 1;
};

}
