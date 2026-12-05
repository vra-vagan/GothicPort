#pragma once

#include "gp/actor.h"
#include "gp/daedalus.h"
#include "gp/focus.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <array>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

class StaticLight;
class StaticCollision;

constexpr float kMobUseRange = 350.0f;
constexpr int kMobToggle = std::numeric_limits<int>::min();
constexpr int kMobLeave = -1;
constexpr int32_t kTalentPickLock = 5;
constexpr int32_t kAttributeDexterity = 5;

enum class MobKind : uint8_t { Plain, Inter, Door, Container, Switch, Bed, Ladder, Wheel, Fire, ItemSlot };

enum class MobBody : uint8_t { Interact, Sit, Lie, Climb };

enum class MobUseResult : uint8_t {
    Ok,
    NotInteractive,
    Destroyed,
    ConditionFailed,
    MissingItem,
    MissingKey,
    MissingLockpick,
    MissingKeyOrLockpick,
    NeverOpen,
    AnotherIsUsing,
    TooFarAway,
    WrongSide,
    NoAnimation,
    Busy,
    NotUsing,
};

enum class MobStage : uint8_t { Idle, Enter, Loop, Change, Lock, Leave };

enum class MobLabel : uint8_t { None, Named, Silent, Unresolved };

enum class MobLockRule : uint8_t { Gothic2, Gothic1 };

const char* mob_kind_name(MobKind kind);
const char* mob_body_name(MobBody body);
const char* mob_result_name(MobUseResult result);
const char* mob_result_script(MobUseResult result);
const char* mob_stage_name(MobStage stage);
const char* mob_label_name(MobLabel label);

std::string mob_scheme_of(std::string_view visual);
std::string mob_base_scheme(const std::string& scheme);
std::string mob_state_name(int state);
std::vector<std::pair<std::string, int32_t>> parse_mob_contains(std::string_view text);

struct MobSlot {
    uint32_t mob = 0;
    int32_t node = 0;
    Vec3 position;
    float yaw = 0;
    std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::string scheme;
    int32_t owner = -1;
    bool distance = false;
};

struct Mob {
    size_t vob = 0;
    MobKind kind = MobKind::Plain;
    std::string name;
    std::string visual;
    std::string scheme;
    std::string focus_name;
    std::string display_name;
    std::string label_symbol;
    std::string trigger_target;
    std::string condition_func;
    std::string on_state_func;
    std::string use_with_item;
    std::string key_instance;
    std::string pick_lock_str;
    std::string fire_slot;
    std::string fire_vobtree;
    std::string owner;
    std::string owner_guild;
    Vec3 position;
    Aabb bbox;
    bool interactive = false;
    bool locked = false;
    bool rewind = false;
    bool interruptable = true;
    bool destroyed = false;
    bool takeable = false;
    bool moveable = false;
    bool focus_override = false;
    int32_t hitpoints = 10;
    int32_t state_num = 0;
    int state = 0;
    int states = 0;
    int mob_states = 0;
    size_t pick_progress = 0;
    MobBody body = MobBody::Interact;
    MobLabel label = MobLabel::None;
    uint32_t material = 0;
    int32_t asset = -1;
    int32_t user = -1;
    std::vector<uint32_t> slots;
    std::vector<std::pair<std::string, int32_t>> contains;
    Inventory contents;
    int32_t animation = -1;
    float animation_time = 0;
    float animation_length = 0;
};

struct MobUse {
    uint32_t actor = 0;
    int32_t mob = -1;
    int32_t slot = -1;
    int target = 0;
    int pending = -1;
    bool leaving = false;
    MobStage stage = MobStage::Idle;
    int32_t animation = -1;
    std::string animation_name;
    float time = 0;
    float length = 0;
    float events_done = 0;
    int32_t interact_item = -1;
    std::string hand_slot;
    bool container_open = false;
    int32_t production = 0;
    Vec3 place;
    float place_yaw = 0;
    Vec3 lean{0, 1, 0};
    float lean_height = 0;
    float perceive_rest = 0;
    int ladder_direction = 0;
    std::array<Vec3, 8> velocity{};
    size_t velocity_next = 0;
    bool stepped_off = false;
};

class MobScene {
public:
    bool build(const World& world, const Vfs& vfs, std::string* error = nullptr);

    void set_actors(ActorScene& actors, const Vfs& vfs);
    void set_script(DaedalusVm& vm);
    void set_catalog(ItemCatalog& catalog);
    void set_ground(std::shared_ptr<const StaticLight> ground);
    void set_objects(std::shared_ptr<const StaticCollision> objects);
    void set_trigger(std::function<void(size_t, const std::string&, bool, int32_t)> trigger);
    void set_talent(std::function<int32_t(uint32_t, int32_t)> talent);
    void set_pick_breaks(std::function<bool(uint32_t)> breaks);
    void set_talent_value(std::function<int32_t(uint32_t, int32_t)> value);
    void set_attribute(std::function<int32_t(uint32_t, int32_t)> attribute);
    void set_use_perception(std::function<void(uint32_t, uint32_t)> perceive);
    void set_interaction_state(std::function<int(uint32_t)> state) { interaction_state_ = std::move(state); }
    void set_pick_length(std::function<size_t(const std::string&)> length) { pick_length_ = std::move(length); }
    void set_auto_open(std::function<bool(const std::string&)> opened) { auto_open_ = std::move(opened); }
    void randomize_pick_locks(const std::function<int32_t(int32_t)>& random);
    void set_user(uint32_t actor, Inventory* inventory, DaedalusInstance* instance = nullptr);

    void resolve_states(ActorAsset& asset, const Vfs& vfs);
    void set_routines(std::vector<MobRoutine> routines);
    size_t update_routines(int day, float minutes_of_day);
    size_t routine_state(const std::string& scheme, int state);

    const std::vector<Mob>& mobs() const { return mobs_; }
    std::vector<Mob>& mobs() { return mobs_; }
    const std::vector<MobSlot>& slots() const { return slots_; }
    const std::vector<ActorAsset>& assets() const { return assets_; }
    std::vector<ActorAsset>& assets() { return assets_; }

    int32_t find_by_vob(size_t vob) const;
    int32_t find_by_name(std::string_view name) const;
    int32_t find_by_name(std::string_view name, const Vec3& near) const;
    std::vector<uint32_t> find_all_by_name(std::string_view name) const;
    int32_t find_near(const Vec3& position, float range = kMobUseRange) const;
    void focus_candidates(std::vector<FocusCandidate>& out) const;
    bool takes_focus(const Mob& mob) const;

    int32_t find_slot(uint32_t mob, const Vec3& position, float range = kMobUseRange) const;
    MobUseResult can_use(uint32_t mob, uint32_t actor);
    MobUseResult begin_use(uint32_t mob, uint32_t actor, int target = kMobToggle, int32_t slot = -1);
    void slot_pose(const MobSlot& slot, const Vec3& from, Vec3& position, float& yaw) const;
    MobUseResult step(uint32_t actor, int delta);
    MobUseResult leave(uint32_t actor);
    void abort(uint32_t actor);
    void close_container(uint32_t actor);
    int32_t slot_at(size_t vob, const Vec3& position) const;
    bool slot_free(uint32_t slot, uint32_t actor) const;
    void claim_slot(uint32_t slot, uint32_t actor);
    void free_slot(uint32_t slot, uint32_t actor);
    MobUseResult pick_lock(uint32_t actor, bool right);
    bool on_ladder(uint32_t actor) const;
    bool take_exit_velocity(uint32_t actor, Vec3& velocity);
    bool can_pick(uint32_t actor) const;
    bool ladder_input(uint32_t actor, int direction, bool action);
    void update(float dt);

    const MobUse* use_of(uint32_t actor) const;
    void set_detected(uint32_t actor, int32_t mob) { detected_[actor] = mob; }
    bool busy(uint32_t actor) const;
    int state_of(uint32_t mob) const;
    int fire_state(size_t vob) const;
    bool fire_trigger(size_t vob, bool on);
    bool set_state(uint32_t mob, int state);
    bool unlock(uint32_t mob, bool locked);
    int32_t take_contents(uint32_t mob, Inventory& into);
    int32_t take_item(uint32_t mob, int32_t item, int32_t count, Inventory& into);
    int32_t put_item(uint32_t mob, int32_t item, int32_t count, Inventory& from);
    int32_t open_container(uint32_t actor) const;
    int32_t production_of(uint32_t actor) const;
    int32_t interact_item_of(uint32_t actor) const;
    int32_t lockpick_item() const;
    MobLockRule lock_rule() const;
    int32_t pick_break_chance(uint32_t actor) const;
    void register_externals(DaedalusVm& vm, std::function<int32_t(const DaedalusInstance*)> actor_of);
    int32_t content_count(uint32_t mob, std::string_view instance) const;
    int32_t create_contents(uint32_t mob, std::string_view instance, int32_t count);

    std::string describe(uint32_t mob) const;
    const std::vector<std::string>& events() const { return events_; }
    void clear_events() { events_.clear(); }
    size_t script_calls() const { return script_calls_; }

private:
    struct User {
        Inventory* inventory = nullptr;
        DaedalusInstance* instance = nullptr;
    };

    int32_t ensure_asset(const std::string& visual, const Vfs& vfs);
    int32_t mob_animation(Mob& mob, const std::string& name);
    int32_t actor_animation(uint32_t actor, const std::string& name);
    float animation_length(uint32_t actor, int32_t animation) const;
    void play_mob(Mob& mob, const std::string& name);
    void play_actor(MobUse& use, const std::string& name);
    void place_actor(MobUse& use, int32_t entry);
    void release(MobUse& use);
    void climb_frame(MobUse& use, float before, float dt);
    void let_rays_pass(uint32_t mob, bool on, uint32_t actor);
    void enter_state(Mob& mob, int from, int to);
    int32_t find_mob_inter(uint32_t actor, const std::string& scheme) const;
    void call_state(Mob& mob, int state);
    bool call_condition(const Mob& mob, uint32_t actor) const;
    void call_pick(uint32_t actor, bool success, bool broken);
    bool pick_breaks(uint32_t actor);
    void fire_item_events(MobUse& use, float from, float to, bool inclusive_end);
    void apply_item_event(MobUse& use, const AnimationEvent& event);
    void hold(MobUse& use, const std::string& slot, int32_t item);
    void unhold(MobUse& use);
    void return_interact_item(MobUse& use);
    void check_production(MobUse& use, Mob& mob);
    void on_entered(MobUse& use, Mob& mob);
    void arrive(MobUse& use, Mob& mob);
    void sync_contains(Mob& mob);
    int32_t production_global() const;
    void trigger(const Mob& mob, bool on);
    int32_t item_symbol(std::string_view instance) const;
    int32_t carried(uint32_t actor, std::string_view instance) const;
    int states_of(const std::string& scheme) const;
    int probe_states(ActorAsset& asset, const Vfs& vfs, const std::string& scheme);
    void resolve_slots(Mob& mob, ActorAsset& asset, const Vfs& vfs);
    void resolve_script();
    void note(std::string text);
    const User* user_of(uint32_t actor) const;
    MobUse& use_for(uint32_t actor);

    std::vector<Mob> mobs_;
    std::vector<MobSlot> slots_;
    std::vector<ActorAsset> assets_;
    std::vector<MobUse> uses_;
    std::unordered_map<std::string, int32_t> asset_index_;
    std::unordered_map<std::string, int> scheme_states_;
    std::unordered_map<size_t, uint32_t> fire_by_vob_;
    std::unordered_map<uint32_t, User> users_;
    std::unordered_map<uint32_t, int32_t> detected_;
    std::unordered_map<int64_t, std::vector<uint32_t>> grid_;
    ActorScene* actors_ = nullptr;
    const Vfs* actor_vfs_ = nullptr;
    DaedalusVm* vm_ = nullptr;
    ItemCatalog* catalog_ = nullptr;
    std::shared_ptr<const StaticLight> ground_;
    std::shared_ptr<const StaticCollision> objects_;
    std::function<int(uint32_t)> interaction_state_;
    std::function<size_t(const std::string&)> pick_length_;
    std::function<bool(const std::string&)> auto_open_;
    std::function<void(size_t, const std::string&, bool, int32_t)> trigger_;
    std::function<int32_t(uint32_t, int32_t)> talent_;
    std::function<bool(uint32_t)> pick_breaks_;
    std::function<int32_t(uint32_t, int32_t)> talent_value_;
    std::function<int32_t(uint32_t, int32_t)> attribute_;
    std::function<void(uint32_t, uint32_t)> use_perception_;
    uint32_t random_ = 0x9E3779B9u;
    std::vector<std::string> events_;
    std::vector<MobRoutine> routines_;
    size_t routine_next_ = 0;
    int routine_day_ = -1;
    size_t script_calls_ = 0;
    bool built_ = false;
    bool states_resolved_ = false;
};

}
