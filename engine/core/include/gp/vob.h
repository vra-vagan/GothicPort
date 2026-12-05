#pragma once

#include "gp/archive.h"
#include "gp/geometry.h"
#include "gp/math.h"

#include <array>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct Transform {
    Vec3 position;
    std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};

    Vec3 apply(const Vec3& p) const {
        const auto& m = rotation;
        return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + position.x,
                    m[3] * p.x + m[4] * p.y + m[5] * p.z + position.y,
                    m[6] * p.x + m[7] * p.y + m[8] * p.z + position.z};
    }

    Vec3 forward() const { return Vec3{rotation[2], rotation[5], rotation[8]}; }
};

struct DecalInfo {
    bool present = false;
    Vec2 dimension{25, 25};
    Vec2 offset;
    bool two_sided = false;
    uint32_t alpha_function = 0;
    float animation_fps = 0;
    uint8_t alpha_weight = 255;
    bool ignore_daylight = false;
};

struct LightInfo {
    bool present = false;
    bool is_static = true;
    bool turned_on = true;
    uint32_t type = 0;
    float range = 0;
    Vec3 color{255, 255, 255};
    std::vector<float> range_scale;
    float range_fps = 0;
    bool range_smooth = false;
    std::vector<Vec3> colors;
    float color_fps = 0;
    bool color_smooth = false;
};

struct SoundInfo {
    bool present = false;
    bool daytime = false;
    std::string name;
    std::string name_night;
    float volume = 100;
    float radius = 0;
    uint32_t mode = 0;
    float random_delay = 0;
    float random_delay_var = 0;
    bool start_on = true;
    bool ambient_3d = false;
    bool obstruction = true;
    float cone_angle = 0;
    uint32_t volume_type = 0;
    float start_time = 0;
    float end_time = 24;
};

struct MusicInfo {
    bool present = false;
    bool enabled = true;
    bool loop = true;
    bool ellipsoid = false;
    int32_t priority = 0;
    float reverb_level = 0;
    float volume_level = 1.0f;
};

struct ZoneInfo {
    float fog_range = 0;
    float inner_range = 0;
    Vec3 fog_color{120, 120, 120};
    bool fade_out_sky = false;
    bool override_color = false;
    float vob_far_plane = 0;
};

struct MobInfo {
    bool present = false;
    bool interactive = false;
    bool lockable = false;
    bool container = false;
    bool item_slot = false;
    std::string focus_name;
    int32_t hitpoints = 10;
    int32_t damage = 0;
    bool moveable = false;
    bool takeable = false;
    bool focus_override = false;
    uint32_t sound_material = 0;
    std::string visual_destroyed;
    std::string owner;
    std::string owner_guild;
    bool destroyed = false;
    int32_t state_num = 0;
    std::string trigger_target;
    std::string condition_func;
    std::string on_state_func;
    bool rewind = false;
    bool locked = false;
    std::string key_instance;
    std::string pick_lock_str;
    std::string contains;
    std::string inserted_item;
    bool item_removeable = true;
};

struct MoverKey {
    Vec3 position;
    std::array<float, 4> rotation{0, 0, 0, 1};
};

enum class TriggerKind : uint8_t {
    None,
    Trigger,
    List,
    Untouch,
    WorldStart,
    Filter,
    CodeMaster,
    Script,
    ChangeLevel,
    Mover,
    TouchDamage,
    Earthquake,
};

struct TriggerInfo {
    TriggerKind kind = TriggerKind::None;
    std::string target;
    uint8_t flags = 7;
    uint8_t filter = 0x3f;
    std::string respond_to;
    int32_t can_activate = -1;
    float retrigger_wait = 0;
    float damage_threshold = 0;
    float fire_delay = 0;
    uint32_t list_process = 0;
    std::array<std::string, 6> list_targets;
    std::array<float, 6> list_delays{};
    std::string script_func;
    std::string level_name;
    std::string start_vob;
    uint32_t on_trigger = 0;
    uint32_t on_untrigger = 0;
    bool order_relevant = false;
    bool first_false_failure = false;
    bool untrigger_cancels = false;
    std::string failure_target;
    std::array<std::string, 6> slaves;
    bool fire_only_first = false;
    uint32_t behavior = 0;
    float touch_blocker_damage = 0;
    float stay_open = 2;
    bool locked = false;
    bool auto_link = false;
    bool auto_rotate = false;
    float move_speed = 0.3f;
    uint32_t lerp = 1;
    uint32_t speed_type = 1;
    std::vector<MoverKey> keys;
    std::array<std::string, 8> sfx;
    float damage = 0;
    uint32_t damage_mask = 0;
    float damage_repeat = 0;
    float damage_scale = 1;
    uint32_t damage_shape = 1;
    float quake_radius = 200;
    float quake_time = 5;
    Vec3 quake_amplitude{2, 30, 2};
};

struct CameraKeyInfo {
    float time = -1;
    float roll = 0;
    float fov_scale = 1;
    uint32_t motion = 1;
    uint32_t motion_fov = 1;
    uint32_t motion_roll = 1;
    uint32_t motion_time_scale = 1;
    float tension = 0;
    float bias = 0;
    float continuity = 0;
    float time_scale = 1;
    bool time_fixed = false;
    std::array<float, 16> pose{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

struct CameraTrajectoryInfo {
    bool present = false;
    uint32_t camera_frame = 0;
    uint32_t target_frame = 0;
    uint32_t loop = 0;
    uint32_t lerp = 0;
    bool ignore_frame_rotation_camera = false;
    bool ignore_frame_rotation_target = false;
    bool adapt = false;
    bool ease_first = false;
    bool ease_last = false;
    float total_time = 10;
    std::string focus;
    bool player_movable = false;
    bool untrigger_last = false;
    float untrigger_delay = 0;
    int32_t camera_count = 0;
    int32_t target_count = 0;
    std::vector<CameraKeyInfo> camera_keys;
    std::vector<CameraKeyInfo> target_keys;
};

template <class T>
class Boxed {
public:
    Boxed() = default;
    Boxed(const Boxed& other) : value_(other.value_ ? std::make_unique<T>(*other.value_) : nullptr) {}
    Boxed(Boxed&&) noexcept = default;
    Boxed& operator=(const Boxed& other) {
        if (this != &other) value_ = other.value_ ? std::make_unique<T>(*other.value_) : nullptr;
        return *this;
    }
    Boxed& operator=(Boxed&&) noexcept = default;
    const T& operator*() const { return value_ ? *value_ : empty(); }
    const T* operator->() const { return &**this; }
    T& edit() {
        if (!value_) value_ = std::make_unique<T>();
        return *value_;
    }

private:
    static const T& empty() {
        static const T value{};
        return value;
    }
    std::unique_ptr<T> value_;
};

struct Vob {
    std::string class_name;
    int32_t parent = -1;
    bool reference = false;
    Boxed<TriggerInfo> trigger;
    std::string name;
    std::string visual;
    std::string use_with_item;
    std::string fire_slot;
    std::string fire_vobtree;
    std::string lens_flare;
    std::string pfx_name;
    bool pfx_controller = false;
    bool pfx_start_on = true;
    Transform transform;
    Aabb bbox;
    bool show_visual = true;
    bool cd_static = false;
    bool cd_dyn = false;
    bool start_on = false;
    uint8_t dyn_shadow = 0;
    uint8_t visual_ani_mode = 0;
    float visual_ani_strength = 0;
    float far_clip_scale = 1;
    uint8_t camera_align = 0;
    DecalInfo decal;
    LightInfo light;
    SoundInfo sound;
    MusicInfo music;
    ZoneInfo zone;
    Boxed<MobInfo> mob;
    Boxed<CameraTrajectoryInfo> camera;
};

const char* mob_material_name(uint32_t material);

bool read_vob_tree(ArchiveReader& archive, std::vector<Vob>& vobs, std::string* error = nullptr);

struct LightPreset {
    std::string name;
    LightInfo light;
};

bool parse_light_presets(std::span<const std::byte> data, std::vector<LightPreset>& presets, std::string* error = nullptr);
bool read_light_presets(const std::string& game_dir, std::vector<LightPreset>& presets, std::string* error = nullptr);

}
