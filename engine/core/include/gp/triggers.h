#pragma once

#include "gp/actor.h"
#include "gp/cutscene_camera.h"
#include "gp/game_state.h"
#include "gp/scene.h"
#include "gp/world.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

struct TriggerCause {
    int32_t vob = -1;
    int32_t actor = -1;
    int character = 0;
};

struct TriggerHooks {
    std::function<void(const std::string& function, int32_t actor)> call_script;
    std::function<void(const std::string& level, const std::string& start)> change_level;
    std::function<uint32_t(const std::string& sound, const Vec3& position)> play_sound;
    std::function<void(uint32_t voice)> stop_sound;
    std::function<void(int32_t actor, float damage, uint32_t mask)> damage;
    std::function<void(const Vec3& position, float radius_squared, float milliseconds, const Vec3& amplitude)> tremor;
    std::function<void(int32_t mob_vob, bool on, const TriggerCause& cause)> mob;
    std::function<void(int32_t vob, bool on)> other;
    std::function<bool(const Vec3& from, const Vec3& to)> blocked;
    std::function<bool(const Vec3& from, const Vec3& to, Vec3& hit)> trace;
};

class WorldTriggers {
public:
    void build(const World& world, SceneGeometry& scene);
    void mirror_scene(SceneGeometry* scene);
    void set_hooks(TriggerHooks hooks) { hooks_ = std::move(hooks); }
    void set_actors(const ActorScene* actors, int32_t hero) {
        actors_ = actors;
        hero_ = hero;
    }

    void start_world();
    void update(float seconds);
    void send(const std::string& target, bool on, const TriggerCause& other, const TriggerCause& instigator);
    void send_to_vob(const std::string& name, bool on);
    void send_routine(const std::string& name, bool on);
    void mob_changed(int32_t mob_vob, int from, int to, int32_t actor);
    void item_left(const Vec3& position);
    void projectile(const Vec3& from, const Vec3& to);
    void damage(int32_t vob, float amount, uint32_t types, int32_t actor);
    std::vector<TriggerRecord> capture() const;
    void restore(const std::vector<TriggerRecord>& records);
    void name_index(int32_t vob, const std::string& name);

    const std::vector<uint32_t>& moved_instances() const { return moved_; }
    void clear_moved() { moved_.clear(); }
    size_t count() const { return entities_.size(); }
    bool is_mover_instance(uint32_t instance) const;
    int32_t find_vob(const std::string& name) const;
    int32_t mover_state(int32_t vob) const;
    bool vob_transform(int32_t vob, Transform& out) const;
    std::string vob_class(int32_t vob) const;
    void set_game_camera(const CameraPose& pose) { cameras_.set_game_camera(pose); }
    bool cutscene_camera(CameraPose& pose) const { return cameras_.active(pose); }
    void set_camera_hook(std::function<void(int32_t, bool)> hook) { cameras_.set_trigger_hook(std::move(hook)); }
    float motion_factor() const { return cameras_.motion_factor(); }

private:
    enum class Mover : uint8_t { Open, Opening, Closed, Closing };

    struct Entity {
        int32_t vob = -1;
        TriggerInfo info;
        std::string name;
        Aabb box;
        Aabb local_box;
        Transform transform;
        Transform origin;
        bool enabled = true;
        int32_t count = -1;
        double next_time = 0;
        double timer = -1;
        TriggerCause saved;
        bool fired = false;
        size_t list_act = 0;
        bool list_on = true;
        std::array<TriggerCause, 6> slots{};
        std::array<bool, 6> filled{};
        size_t code_count = 0;
        std::vector<int32_t> touching;
        double damage_timer = -1;
        Mover state = Mover::Closed;
        float frame = 0;
        int act = 0;
        int next = 0;
        float dir = 0;
        float unit = 0;
        int events = 0;
        double open_until = 0;
        uint32_t moving_voice = 0;
        bool awake = false;
    };

    struct Child {
        int32_t vob = -1;
        std::array<float, 12> local{};
    };

    Entity* entity_of(int32_t vob);
    const Entity* entity_of(int32_t vob) const;
    bool is_fire(int32_t vob) const;
    void receive(int32_t vob, bool on, const TriggerCause& other, const TriggerCause& instigator);
    void fire(const std::string& target, bool on, int32_t from, const TriggerCause& instigator);
    void message(int32_t vob, int subtype, int32_t from);
    bool can_activate(const Entity& e, const TriggerCause& cause) const;
    void activate(Entity& e, const TriggerCause& cause);
    void deactivate(Entity& e, const TriggerCause& cause);
    void trigger_target(Entity& e, const TriggerCause& cause);
    void untrigger_target(Entity& e, const TriggerCause& cause);
    void list_run(Entity& e, const TriggerCause& cause);
    void list_finish(Entity& e);
    void code_trigger(Entity& e, int32_t from, const TriggerCause& instigator);
    void on_timer(Entity& e);
    void touch(Entity& e, const TriggerCause& cause, bool on);
    void touch_damage(Entity& e, const TriggerCause& cause);
    bool damage_test(const Entity& e, int32_t actor) const;

    void mover_trigger(Entity& e, const TriggerCause& cause);
    void mover_untrigger(Entity& e);
    void mover_open(Entity& e);
    void mover_close(Entity& e);
    void mover_invert(Entity& e);
    void mover_set(Entity& e, float frame, float dir);
    void mover_frame(Entity& e, float frame);
    void mover_interpolate(Entity& e);
    void mover_finished(Entity& e);
    void mover_tick(Entity& e, float ms);
    void place_vob(int32_t vob, const Transform& transform);
    void play(Entity& e, size_t sfx);

    void touches(float ms);
    Aabb actor_box(size_t actor, const Vec3& at) const;
    void camera_lookup();

    const World* world_ = nullptr;
    SceneGeometry* scene_ = nullptr;
    SceneGeometry* mirror_ = nullptr;
    const ActorScene* actors_ = nullptr;
    int32_t hero_ = -1;
    TriggerHooks hooks_;
    std::vector<Entity> entities_;
    std::vector<int32_t> entity_index_;
    std::unordered_map<std::string, std::vector<int32_t>> names_;
    std::vector<std::vector<Child>> children_;
    std::vector<std::vector<uint32_t>> vob_instances_;
    std::vector<std::array<float, 12>> instance_local_;
    std::vector<std::string> vob_names_;
    std::vector<Vec3> previous_;
    std::vector<uint32_t> moved_;
    std::vector<uint8_t> mover_instance_;
    double now_ = 0;
    int depth_ = 0;
    uint32_t random_ = 0x1234567u;
    CutsceneCameras cameras_;
};

}
