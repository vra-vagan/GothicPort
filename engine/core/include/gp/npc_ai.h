#pragma once

#include "gp/actor.h"
#include "gp/char_motor.h"
#include "gp/collision.h"
#include "gp/combat.h"
#include "gp/fight.h"
#include "gp/flash.h"
#include "gp/focus.h"
#include "gp/hero.h"
#include "gp/item.h"
#include "gp/daedalus.h"
#include "gp/light.h"
#include "gp/mob.h"
#include "gp/navigation.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <algorithm>
#include <array>
#include <deque>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <utility>
#include <vector>

namespace gp {

class Interaction;
class VisualFxSystem;
class ItemActions;
class Dialogue;
struct NpcRecord;

struct AttackSound {
    Vec3 position;
    int32_t attacker_medium = 0;
    int32_t attacker_material = 0;
    int32_t target_medium = 0;
    int32_t target_material = 0;
};

struct QuadMark {
    Vec3 position;
    Vec3 axis_u;
    Vec3 axis_v;
};

struct BloodMark {
    QuadMark quad;
    std::string texture;
    float scale = 1.0f;
    float initial = 1.0f;
    bool wall = false;
};

struct BloodVob {
    uint32_t owner = 0;
    float alpha = 1.0f;
    float min_x = 0;
    float max_x = 0;
    float min_z = 0;
    float max_z = 0;
    std::vector<BloodMark> marks;
};

struct NpcSimulationStats {
    size_t agents = 0;
    size_t active = 0;
    size_t walking = 0;
    size_t on_mob = 0;
    size_t on_spot = 0;
    size_t state_animations = 0;
    size_t monsters = 0;
    size_t turning = 0;
    size_t overlapping = 0;
    size_t body_overlapping = 0;
    size_t in_state = 0;
    size_t queued = 0;
    size_t script_calls = 0;
    size_t holding = 0;
    size_t blending = 0;
};

class NpcSimulation {
public:
    NpcSimulation(std::shared_ptr<const DaedalusScript> script, std::unique_ptr<DaedalusVm> vm, Population population,
                  std::vector<size_t> actor_npcs, const World& world, const Vfs& vfs, ActorScene& scene,
                  float minutes_of_day, std::shared_ptr<const StaticLight> ground = nullptr);
    ~NpcSimulation();
    NpcSimulation(const NpcSimulation&) = delete;
    NpcSimulation& operator=(const NpcSimulation&) = delete;

    void set_focus(const Vec3& position, float insert_range = 4500.0f, float remove_range = 5000.0f);
    size_t hero_actor() const { return hero_actor_; }
    float hero_reach() const { return hero_actor_ == kNoHero ? 0.0f : reach_of(uint32_t(hero_actor_)); }
    float hero_double_fight_range(uint32_t target) const;
    const Population& population() const { return population_; }
    DaedalusVm& vm() { return *vm_; }
    GuildMovement movement_of_actor(uint32_t actor) const;
    const std::shared_ptr<const StaticCollision>& objects() const { return collision_; }
    void set_collision(std::shared_ptr<const StaticCollision> collision);
    bool segment_blocked(const Vec3& from, const Vec3& to) const;
    bool segment_trace(const Vec3& from, const Vec3& to, Vec3& hit) const;
    void update(float dt, float time_scale);
    float minutes_of_day() const { return minutes_; }
    int day() const { return day_; }
    bool spawn_point(const std::string& name, Vec3& position) const;
    void set_interaction(Interaction* interaction) { interaction_ = interaction; }
    void set_visual_fx(VisualFxSystem* fx);
    void set_rain_weight(float weight) { rain_weight_ = weight; }
    void set_hero_rebind(std::function<void()> rebind) { hero_rebind_ = std::move(rebind); }
    void set_hero_switch(std::function<void(uint32_t actor)> change) { hero_switch_ = std::move(change); }
    void set_dialogue_partner(std::function<DaedalusInstance*()> partner) { dialogue_partner_ = std::move(partner); }
    bool gothic1() const { return gothic1_; }
    bool monster_guild(int32_t true_guild) const;
    bool transformed() const { return transform_.active || control_.active; }
    DaedalusInstance* player_instance() const;
    bool controlling() const { return control_.active; }
    void end_transform();
    void swap_asset(uint32_t actor, int64_t asset);
    NpcSimulationStats stats() const;
    size_t agent_count() const { return agents_.size(); }
    std::string agent_name(size_t agent) const;
    std::string agent_instance(size_t agent) const;
    std::string describe(size_t agent) const;
    std::string describe_hero() const;
    size_t nearest_agent(const Vec3& position) const;
    void set_hero(HeroController* hero, size_t actor);
    void set_mob_scene(MobScene* mobs);
    MobScene* mob_scene() const { return mob_scene_; }
    const Navigator& navigator() const { return navigator_; }
    bool climbing(size_t agent) const;
    bool jumping(size_t agent) const;
    bool jump_forward(size_t agent);
    bool jump_ledge(size_t agent);
    size_t hero_queue_size() const { return hero_queue_.size(); }
    char parade_direction(uint32_t self, uint32_t enemy) const;
    bool hero_in_state() const { return hero_state_ >= 0; }
    const FightTable& fight_table() const { return fight_; }
    const AttitudeTable& attitudes() const { return attitudes_; }
    int32_t hitpoints_of(size_t agent) const;
    int32_t hitpoints_max_of(size_t agent) const;
    bool no_focus(size_t agent) const;
    bool dead(size_t agent) const;
    bool downed(size_t agent) const;
    float hero_fight_range() const;
    bool actor_dead(uint32_t actor) const;
    void restore_dead(uint32_t actor);
    void restore_clock(int day, float minutes);
    AttitudeTable& attitude_table() { return attitudes_; }
    void call_trigger_script(const std::string& function, int32_t actor);
    void touch_damage(int32_t actor, float damage, uint32_t mask);
    void talent_skill_changed(DaedalusInstance* instance, int32_t talent, int32_t old_skill, int32_t new_skill);
    bool hero_finish(uint32_t victim);
    bool empty_body(uint32_t actor) const;
    void attack_hero(size_t agent);
    std::string fight_line(size_t agent) const;
    uint32_t agent_actor(size_t agent) const;
    int32_t actor_of_instance(const DaedalusInstance* instance) const;
    int32_t hero_hitpoints() const { return hero_fighter_.attribute[AttrHitpoints]; }
    const Fighter& hero_fighter() const { return hero_fighter_; }
    void set_agent_weapon(size_t agent, WeaponMode mode);
    bool set_hero_weapon(std::string_view instance);
    const ItemDef* hero_weapon() const { return hero_weapon_; }
    std::string agent_state(size_t agent) const;
    bool going(size_t agent) const;
    bool routine_place(size_t agent, Vec3& place) const;
    uint32_t agent_look_target(size_t agent) const;
    bool agent_pointing(size_t agent) const;
    bool sees(size_t agent, uint32_t actor) const;
    void sound_perception(int32_t perception, uint32_t source, const Vec3& at, uint32_t other, uint32_t victim);
    void passive_perception(int32_t perception, uint32_t sender, uint32_t other, uint32_t victim);
    int32_t sector_of(uint32_t actor) const;
    std::string sector_name(int32_t sector) const;
    int32_t room_guild(int32_t sector) const;
    int32_t hero_sector() const { return hero_sector_; }
    int32_t hero_threat() const;
    bool waypoint_place(const std::string& name, Vec3& position, float& yaw) const;
    void set_hero_ignored(bool ignored) { hero_ignored_ = ignored; }
    void set_god_mode(bool on);
    bool mod_refuses_drop(int32_t item);
    bool mod_refuses_sale(int32_t item);
    bool mod_inventory_locked() const;
    bool mod_dive_take() const { return mod_.dive_take; }
    void mod_dive_taken(const std::string& name);
    bool mod_music_zone_hook() const { return mod_.music_zone; }
    void mod_music_zone_changed(const std::string& theme);
    bool mod_camera_hooks() const { return mod_.camera_flags; }
    void mod_camera_trigger(int32_t vob, bool on);
    bool mod_camera_lock() const;
    bool mod_save_disabled() const { return mod_.save_disabled; }
    bool mod_load_disabled() const { return mod_.load_disabled; }
    bool god_mode() const { return god_mode_; }
    std::vector<AttackSound> take_attack_sounds() { return std::exchange(attack_sounds_, {}); }
    struct HitSound {
        Vec3 position;
        Vec3 velocity;
        int32_t medium = 1;
        int32_t material = 0;
        int32_t other_medium = 3;
        int32_t other_material = 1;
        bool level = true;
    };
    std::vector<HitSound> take_hit_sounds() { return std::exchange(hit_sounds_, {}); }
    std::vector<Vec3> take_arrow_dust() { return std::exchange(arrow_dust_, {}); }
    struct Spark {
        std::string name;
        Vec3 position;
    };
    std::vector<Spark> take_sparks() { return std::exchange(sparks_, {}); }
    struct HeroRumble {
        int casts = 0;
        int shots = 0;
    };
    HeroRumble take_hero_rumble() { return std::exchange(hero_rumble_, {}); }
    static std::vector<std::string> spark_names();
    struct TrailPoint {
        Vec3 position;
        float alpha = 255.0f;
    };
    struct Arrow {
        std::string visual;
        Vec3 position;
        Vec3 velocity;
        Vec3 direction{0, 0, 1};
        uint32_t shooter = kNone;
        uint32_t target = kNone;
        Attack attack;
        int32_t talent = 0;
        bool flying = true;
        bool gravity = false;
        bool collided = false;
        float life = 1.0f;
        float alpha = 1.0f;
        std::vector<uint32_t> ignore;
        std::vector<TrailPoint> trail;
        float trail_timer = 0;
        int32_t material = 0;
    };
    const std::vector<Arrow>& arrows() const { return arrows_; }
    void set_projectile_hook(std::function<void(const Vec3&, const Vec3&, uint32_t)> hook) { projectile_hook_ = std::move(hook); }
    void set_vob_damage_hook(std::function<void(uint32_t, float, uint32_t, uint32_t)> hook) { vob_damage_hook_ = std::move(hook); }
    bool shoot_arrow(uint32_t shooter, uint32_t target);
    static constexpr uint32_t kNoItem = std::numeric_limits<uint32_t>::max();
    bool hero_spell_accepts_actor(uint32_t actor) const;
    bool hero_spell_accepts_item(uint32_t vob) const;
    bool hero_spell_accepts_mob(uint32_t vob) const;
    bool hero_focus_hidden(uint32_t actor) const;
    int32_t hero_magic_mob_priority(int32_t base) const;
    void set_hero_cast(bool held, uint32_t focus, uint32_t focus_item = kNoItem, float steer = 0,
                       uint32_t focus_mob = kNoItem) {
        hero_cast_held_ = held;
        hero_focus_ = focus;
        hero_focus_item_ = focus_item;
        hero_focus_mob_ = focus_mob;
        hero_steer_ = steer;
    }
    bool select_hero_spell(int index);
    bool select_hero_spell_key(int key);
    int hero_spell_key() const;
    std::string hero_spell_name() const;
    bool has_munition(uint32_t actor) const;
    void aim_threat(uint32_t shooter, uint32_t target);

    struct ScriptSound {
        std::string name;
        Vec3 position;
    };
    std::vector<ScriptSound> take_script_sounds() { return std::exchange(script_sounds_, {}); }
    void hero_took_item(int32_t item, bool dropped);
    void item_landed(int32_t owner);
    void mob_used(uint32_t actor, uint32_t mob);
    void set_time(int hour, int minute);
    bool hero_talks_to(size_t agent);
    int32_t hero_body_state() const;
    void set_hero_inventory_open(bool open) { hero_inventory_open_ = open; }
    void attach_dialogue(Dialogue* dialogue);
    using PrintHook = std::function<void(const std::string& text, int32_t x, int32_t y, const std::string& font,
                                         int32_t seconds)>;
    void set_print_hook(PrintHook hook) { print_hook_ = std::move(hook); }
    void set_close_screens(std::function<void()> close) { close_screens_ = std::move(close); }
    const std::vector<LightningFlash>& flashes() const { return frontier_flashes_; }
    const std::vector<QuadMark>& quad_marks() const { return frontier_marks_; }
    void set_blood_mode(int mode) { blood_mode_ = std::clamp(mode, 0, 3); }
    int blood_mode() const { return blood_mode_; }
    const std::vector<BloodVob>& blood_vobs() const { return blood_vobs_; }
    void capture_ai(uint32_t actor, NpcRecord& record) const;
    void restore_ai(uint32_t actor, const NpcRecord& record, bool reentry);
    void capture_news(uint32_t actor, NpcRecord& record) const;
    void restore_news(uint32_t actor, const NpcRecord& record);
    void set_object_routine_hook(std::function<void(const std::string&, bool)> hook) {
        object_routine_hook_ = std::move(hook);
    }
    void play_player_effect(const std::string& name);
    bool catch_thief(DaedalusInstance* victim, DaedalusInstance* thief);
    int32_t body_state_of(size_t agent) const;

private:
    static constexpr uint32_t kNone = std::numeric_limits<uint32_t>::max();
    static constexpr float kPerceptionRange = 500.0f;
    static constexpr int32_t kPerceptionSlots = 33;

    enum class Ai : uint8_t {
        WalkMode,
        GotoWp,
        GotoFp,
        GotoNextFp,
        GotoNpc,
        AlignToWp,
        AlignToFp,
        TurnToNpc,
        StandUp,
        StandUpQuick,
        PlayAni,
        Wait,
        UseMob,
        UseItem,
        Attack,
        DrawWeapon,
        StartState,
        ContinueRoutine,
        Output,
        StopLookAt,
        StopPointAt,
        Dodge,
        Teleport,
        TakeItem,
        ReadySpell,
        UnreadySpell,
        SetNpcsToState,
        GotoItem,
        GoRoute,
        EquipBest,
        UnequipArmor,
        FinishingMove,
        StopFx,
        ItemEffect,
        WaitTillEnd,
        ProcessInfos,
        StopProcessInfos,
        PrintScreen,
        QuickLook,
        TurnAway,
        WhirlAround,
        StopAim,
        DropItem,
        LookAt,
        OutputOverlay,
        PlayOverlay,
    };

    struct Message {
        Ai kind = Ai::Wait;
        std::string text;
        int32_t a = 0;
        int32_t b = 0;
        float seconds = 0;
        float timer = 0;
        uint32_t other = kNone;
        int stage = 0;
        int sub = 0;
        Vec3 at;
        uint64_t id = 0;
        uint64_t wait = 0;
        uint64_t serial = 0;
        std::string extra;
        DaedalusInstance* other_instance = nullptr;
        DaedalusInstance* victim_instance = nullptr;
    };

    struct Spot {
        std::string name;
        Vec3 position;
        float yaw = 0;
        int32_t owner = -1;
        double reserved_until = 0;
    };

    struct MobSlot {
        uint32_t mob = 0;
        Vec3 position;
        float yaw = 0;
        std::string scheme;
        int32_t owner = -1;
        int32_t shared = -1;
        bool distance = false;
    };

    struct Mob {
        std::string scheme;
        size_t vob = 0;
        Vec3 position;
        std::vector<uint32_t> slots;
        int32_t item = -1;
        bool door = false;
        int32_t shared = -1;
    };

    using Transition = AnimationTransition;

    struct Gait {
        int32_t stand = -1;
        int32_t loop = -1;
        Transition start;
        Transition stop_left;
        Transition stop_right;
    };

    struct Agent {
        bool summoned = false;
        size_t npc = 0;
        uint32_t actor = 0;
        DaedalusInstance* self = nullptr;
        bool monster = false;
        int32_t walk = -1;
        int32_t run = -1;
        int32_t stand_walk = 0;
        int32_t stand_run = 0;
        int32_t turn_left = -1;
        int32_t turn_right = -1;
        float walk_speed = 0;
        float run_speed = 0;
        float turn_speed = 0;
        float radius = 25;
        float water_knee = -1;
        float water_chest = -1;
        int water_level = 0;
        int32_t swim = -2;
        int32_t swim_idle = -1;
        float swim_speed = 0;
        int32_t wade = -1;
        float wade_speed = 0;
        Gait wade_gait;
        bool diving = false;
        float yaw = 0;
        int32_t walk_mode = 1;
        Gait walk_gait;
        Gait run_gait;
        int32_t stopping = -1;
        std::vector<Vec3> path;
        std::vector<int32_t> path_ladders;
        size_t next = 0;
        struct Climb {
            int32_t mob = -1;
            int32_t slot = -1;
            int stage = 0;
            int walk = 0;
            bool up = false;
            Vec3 approach;
        } climb;
        std::shared_ptr<HeroController> jumper;
        const ActorAsset* jumper_asset = nullptr;
        bool jumping = false;
        bool dropping = false;
        float jump_time = 0;
        bool leg = false;
        int32_t jump_ani = -2;
        CharMotor motor;
        Vec3 motor_at;
        Vec3 light_at;
        std::deque<Message> queue;
        int32_t state = -1;
        int32_t state_loop = -1;
        int32_t state_end = -1;
        bool state_started = false;
        bool state_ending = false;
        bool state_routine = false;
        int32_t left_state = -1;
        int32_t next_state = -1;
        bool next_routine = false;
        bool routine_pending = false;
        bool queue_cut = false;
        float state_time = 0;
        int routine = -2;
        int last_routine = -1;
        struct RouteCache {
            int from = -1;
            int to = -1;
            std::vector<Vec3> points;
        };
        mutable RouteCache route;
        int32_t body_state = 0;
        int32_t spot = -1;
        int32_t slot = -1;
        int mob_state = -1;
        std::string interaction;
        int32_t base_loop = -1;
        int32_t item = -1;
        bool active = false;
        bool restored = false;
        Vec3 home;
        bool turning = false;

        int32_t fight_tactic = 0;
        WeaponMode weapon = WeaponMode::None;
        WeaponMode melee = WeaponMode::Fist;
        const ItemDef* weapon_item = nullptr;
        DaedalusInstance* other_instance = nullptr;
        DaedalusInstance* victim_instance = nullptr;
        uint32_t enemy = kNone;
        int32_t flee_waypoint = -1;
        int bow_stage = 0;
        std::vector<int8_t> combo;
        bool run_attack = false;
        bool controlled = false;
        struct Robust {
            struct Direction {
                Vec3 way;
                bool chasm = false;
                bool small = false;
            };
            Vec3 target;
            Vec3 item;
            uint32_t vob = kNone;
            bool item_vob = false;
            bool stand = false;
            bool stand_at = true;
            bool reached = false;
            bool refused = false;
            bool dir_chosen = false;
            bool small = false;
            bool visible = false;
            bool use_chasm = true;
            bool stop_chasm = true;
            float distance2 = std::numeric_limits<float>::max();
            float last_distance2 = std::numeric_limits<float>::max();
            float reach2 = 22500.0f;
            float timer = 0;
            float dir_turn = 0;
            float failure = 0;
            float sight_timer = 0;
            float trail_timer = 0;
            uint32_t frame = 0;
            int code = 0;
            int trail_count = 0;
            int trail_index = -1;
            std::array<Vec3, 5> trail{};
            std::vector<Direction> directions;
            uint32_t obstacle_actor = kNone;
            int32_t obstacle_mob = -1;
        } rbt;
        int32_t belt_emptied = -1;
        float bow_timer = 0;
        bool flee_direct = false;
        bool flee_stuck = false;
        Vec3 flee_goal;
        AttackTiming attack;
        float damage_multiplier = 1.0f;
        int32_t attack_animation = -1;
        float attack_time = 0;
        int attack_swing = -1;
        FightMove move = FightMove::None;
        float move_rest = 0;
        FightMove last_action = FightMove::None;
        float wait_timer = 0;
        int32_t fight_ani = -1;
        float fight_ani_time = 0;
        bool attack_cut = false;
        float attack_end = 0;
        bool level_armed = false;
        float parry_rest = 0;
        bool parry_jump = false;
        bool casting = false;
        bool dead = false;
        bool removed = false;
        bool spawn_flag = true;
        bool spawned_out = false;
        bool unconscious = false;
        bool fighting = false;
        float perception_time = 5.0f;
        float perception_rest = 0;
        int32_t attitude = -1;
        int32_t temp_attitude = -1;
        std::vector<int32_t> perceptions;
        std::vector<int32_t> perception_order;
        int32_t last_state = -1;
        uint32_t look_order = kNone;
        uint32_t look_target = kNone;
        uint32_t point_order = kNone;
        bool point_at_spot = false;
        Vec3 point_spot;
        bool look_at_spot = false;
        Vec3 look_spot;
    };

    void register_externals();
    void add_agent(uint32_t actor_index, size_t npc_index, int minutes);
    void fight_init(Agent& agent);
    DaedalusInstance* insert_npc(int32_t symbol, const std::string& spawn);
    void spawn_pending();
    Interaction* interaction_ = nullptr;
    VisualFxSystem* fx_ = nullptr;
    std::vector<ScriptSound> script_sounds_;
    std::vector<Arrow> arrows_;
    std::vector<HitSound> hit_sounds_;
    std::vector<Vec3> arrow_dust_;
    std::vector<Spark> sparks_;
    HeroRumble hero_rumble_;
    struct Bleed {
        Vec3 last;
        float threshold = 0;
    };
    int blood_mode_ = 2;
    uint32_t blood_seed_ = 1;
    std::vector<BloodVob> blood_vobs_;
    std::unordered_map<uint32_t, Bleed> bleed_;
    uint32_t frame_ = 0;
    void arrow_sound(const Arrow& arrow, const Vec3& at, int32_t medium, int32_t material, bool level);
    void arrow_damages_object(const Arrow& arrow, uint32_t instance);
    int32_t armour_sound_material(uint32_t actor) const;
    bool arrow_object(uint32_t instance, bool& wood, int32_t& medium, int32_t& material) const;
    struct Spell {
        int32_t id = -1;
        int32_t item = -1;
        int32_t key = 0;
        std::string name;
        float time_per_mana = 500.0f;
        int32_t damage_per_level = 0;
        int32_t damage_type = 4;
        int32_t spell_type = 0;
        bool can_turn = true;
        bool can_change_target = true;
        bool multi = false;
        int32_t algo = 4;
        int32_t types = 4;
        int32_t range = 10000;
        int32_t azimuth = 180;
        int32_t elevation = 90;
        uint32_t caster = kNone;
        uint32_t target = kNone;
        float mana_timer = 0;
        int32_t mana_invested = 0;
        int32_t level = 1;
        int32_t status = 1;
        int32_t info = -1;
        bool init_done = false;
        int64_t fx = -1;
        uint32_t target_vob = kNoItem;
        uint32_t target_item = 0;
        uint32_t target_mob = kNoItem;
        float lift = 0;
        float hover = 0;
        float hover_last = 0;
        float hover_sign = 1;
    };
    struct MagicBook {
        std::vector<Spell> spells;
        uint32_t keys = 0;
        int selected = 0;
        bool hand = false;
        int32_t invest_limit = 0;
        bool cast_done = false;
        bool release_done = false;
        bool in_use = false;
    };
    std::unordered_map<uint32_t, MagicBook> books_;
    std::unordered_map<uint32_t, int64_t> active_lights_;
    MorphEvents animation_events_;
    void munition_event(uint32_t actor, const AnimationEvent& event);
    bool munition_in_hand(uint32_t actor, int32_t munition) const;
    void trail_step(Arrow& arrow, float dt);
    MagicBook* book_of(uint32_t actor, bool create);
    Spell make_spell(int32_t id, int32_t item);
    bool register_spell(uint32_t actor, int32_t item);
    void spell_setup(Spell& spell, uint32_t caster, uint32_t target, bool force);
    bool spell_valid_target(const Spell& spell, uint32_t target) const;
    bool spell_target_type(uint32_t actor, int32_t types) const;
    void spell_invest(Spell& spell, float dt);
    void spell_release(Spell& spell);
    bool book_cast(uint32_t actor, MagicBook& book);
    void book_stop(MagicBook& book, int index);
    void book_hand(uint32_t actor, MagicBook& book, bool on);
    bool magic_invest(uint32_t actor, MagicBook& book, uint32_t focus, float dt);
    void magic_check(uint32_t actor, MagicBook& book, bool pressed, uint32_t focus);
    bool magic_transition(uint32_t actor, const Spell& spell, int kind);
    bool magic_active(uint32_t actor, const std::string& name) const;
    bool magic_walking(uint32_t actor) const;
    bool hero_party(const Agent& agent) const;
    bool magic_standing(uint32_t actor) const;
    bool spell_line_of_sight(uint32_t caster, uint32_t target) const;
    void magic_play(uint32_t actor, const std::string& name, bool stand_fallback);
    bool cast_spell_step(Agent& agent, float dt);
    bool ready_spell(Agent& agent, int32_t spell, int32_t invest);
    int32_t mana_of(uint32_t actor) const;
    void take_mana(uint32_t actor, int32_t amount);
    int32_t script_call(DaedalusInstance* self, DaedalusInstance* other, int32_t function, std::initializer_list<int32_t> args);
    std::string spell_letters(int32_t id) const;
    void register_magic_externals();
    void hero_magic_step(float dt);
    bool hero_cast_held_ = false;
    bool hero_cast_failed_ = false;
    uint32_t hero_focus_ = kNone;
    uint32_t hero_focus_item_ = kNoItem;
    uint32_t hero_focus_mob_ = kNoItem;
    float hero_steer_ = 0;
    bool spell_item_target(const Spell& spell, uint32_t caster, uint32_t vob, Vec3& position) const;
    void telekinesis_step(Spell& spell, uint32_t actor, float dt);
    void telekinesis_drop(const Spell& spell);
    double threat_clock_ = 0;
    double threat_time_ = -1000;
    uint32_t threat_target_ = kNone;
    void update_arrows(float dt);
    bool ranged_fight(Agent& agent, float dt);
    bool bow_attack(Agent& agent, float dt);
    void leave_aim(Agent& agent);
    Npc* npc_of_actor(uint32_t actor);
    const Npc* npc_of_actor(uint32_t actor) const;
    const ItemDef* ranged_weapon(uint32_t actor) const;
    WeaponMode actor_weapon(uint32_t actor) const;
    Vec3 actor_center(uint32_t actor) const;
    Vec3 actor_origin(uint32_t actor) const;
    struct SpellHit {
        int32_t id = -1;
        int32_t category = 0;
    };
    std::unordered_map<uint32_t, SpellHit> last_spell_hit_;
    DaedalusInstance* hero_instance() const;
    struct DetectedItem {
        int32_t item = -1;
        Vec3 position;
    };
    std::unordered_map<DaedalusInstance*, DetectedItem> detected_items_;
    bool detected_position(DaedalusInstance* npc, int32_t item, Vec3& position) const;
    void exchange_routine(DaedalusInstance* instance, const std::string& name);
    void start_hero_state(const char* name, uint32_t other);
    void hero_drop_in_hand(Actor& actor);
    void agent_drop_in_hand(Agent& agent);
    void hand_weapon(Agent& agent);
    bool run_draw(Agent& agent, Message& message);
    float w_range(uint32_t actor) const;
    float g_range(uint32_t actor) const;
    float surface_distance(uint32_t from, uint32_t to) const;
    bool fight_focus(uint32_t actor, uint32_t target) const;
    bool same_height(uint32_t actor, uint32_t target) const;
    bool start_swing(Agent& agent, int kind, bool cut = false);
    bool enemy_prehit(const Agent& agent, bool& storm) const;
    bool fight_walking(const Agent& agent) const;
    bool stand_reached(Agent& agent);
    bool fight_space(const Agent& agent, float yaw, float length) const;
    bool fight_chasm(const Agent& agent, const Vec3& at) const;
    float fight_ani_length(const Agent& agent, int32_t animation) const;
    bool npc_between(const Agent& agent, uint32_t target) const;
    void fight_backward(Agent& agent, float dt);
    bool fight_strafing(const Agent& agent) const;
    void fight_stand(Agent& agent);
    void check_running_fight_anis(Agent& agent, float dt);
    FightMove next_fight_action(Agent& agent);
    bool fight_turn(Agent& agent, float dt);
    void sound_material_ma(uint32_t actor, const std::string& name, int32_t& medium, int32_t& material) const;
    void parade_sound(uint32_t attacker, uint32_t defender);
    bool parries_hit(uint32_t attacker, uint32_t victim, const Attack& attack, const Fighter& striker) const;
    bool weapon_hits_level(uint32_t actor, const std::vector<std::string>& limbs, int32_t& material) const;
    bool limb_box(uint32_t actor, int node, LimbBox& box) const;
    bool node_world(uint32_t actor, const char* node, Vec3& position) const;
    void start_sparks(uint32_t actor, const std::string& materials);
    void level_hit_sound(uint32_t actor, int32_t material);
    void hero_level_step();
    static constexpr int32_t kHandWeapon = -2;
    void think_flee(Agent& agent);
    void init_agent_animations(Agent& agent);
    void apply_overlay(DaedalusInstance* instance, const std::string& name, bool add);
    void timed_overlay_step(float dt);
    struct TimedOverlay {
        DaedalusInstance* npc = nullptr;
        std::string overlay;
        float remaining = 0;
    };
    std::vector<TimedOverlay> timed_overlays_;
    float rain_weight_ = 0;
    struct RandomAnis {
        std::vector<int32_t> anis;
        float frequency = 0;
        float timer = 0;
    };
    std::unordered_map<uint32_t, std::unordered_map<int32_t, RandomAnis>> random_anis_;
    void random_ani_step(Agent& agent, float dt);
    FaceAnimator* face_of(uint32_t actor);
    void face_step(float dt);
    std::function<void()> hero_rebind_;
    std::function<void(uint32_t)> hero_switch_;
    struct TransformState {
        bool active = false;
        uint32_t hero = kNone;
        uint32_t monster = kNone;
        int32_t pending = -1;
        int32_t spell = -1;
        int32_t pending_spell = -1;
        DaedalusInstance* hero_global = nullptr;
    };
    TransformState transform_;
    size_t hero_body_actor() const;
    void set_hero_ranges(const Npc& npc);
    struct ControlState {
        bool active = false;
        uint32_t caster = kNone;
        uint32_t target = kNone;
        uint32_t pending = kNone;
        int32_t level = 1;
    };
    ControlState control_;
    int32_t hero_body_modifiers_ = 0;
    void begin_control(uint32_t target);
    void magic_hands_step();
    void end_control();
    bool spell_active(uint32_t actor, int32_t id) const;
    std::string spell_name_of(int32_t id) const;
    int32_t hero_body_state_of_controller() const;
    uint32_t spawn_one(size_t npc_index, const Vec3& at, float yaw);
    void begin_transform(int32_t instance);
    void copy_invariants(DaedalusInstance* from, DaedalusInstance* to);
    bool run_finishing_move(Agent& agent, Message& message);
    bool target_down(uint32_t actor, float& state_time);
    void reset_down_time(uint32_t actor);
    bool npc_can_use(DaedalusInstance* npc, const ItemDef& def) const;
    void equip_best(DaedalusInstance* instance, int32_t flag);
    DaedalusInstance* item_instance(int32_t item);
    void hero_state_step(float dt);
    int32_t hero_call(int32_t function);
    int32_t hero_state_ = -1;
    int32_t hero_state_loop_ = -1;
    int32_t hero_state_end_ = -1;
    float hero_state_time_ = 0;
    DaedalusInstance* hero_state_other_ = nullptr;
    std::vector<size_t> pending_spawns_;
    Dialogue* dialogue_ = nullptr;
    std::shared_ptr<NpcSimulation*> self_ = std::make_shared<NpcSimulation*>(this);
    PrintHook print_hook_;
    uint64_t message_serial_ = 0;
    double clock_ = 0;
    bool hero_went_ = false;
    int32_t perc_others_damage_ = 9;
    int32_t perc_remove_weapon_ = 11;
    int32_t perc_observe_intruder_ = 12;
    int32_t perc_assess_item_ = 5;
    int32_t perc_move_mob_ = -2;
    int32_t perc_move_npc_ = -2;
    struct Summon {
        Vec3 at;
        uint32_t caster = kNone;
        float radius = 0;
    };
    std::unordered_map<size_t, Summon> pending_points_;
    bool place_summon(uint32_t actor, const Summon& summon);
    uint32_t phase_seed_ = 7;
    size_t hero_actor_ = kNoHero;
    Agent* agent_of(DaedalusInstance* instance);
    void teleport_to_waypoint(DaedalusInstance* instance, const std::string& name);
    void sync_hero_trafo();
    uint64_t enqueue(DaedalusInstance* instance, Message message);
    std::deque<Message>* queue_of_actor(uint32_t actor);
    const std::deque<Message>* queue_of_actor(uint32_t actor) const;
    bool message_queued(uint32_t actor, uint64_t id) const;
    uint64_t talking_with_message(uint32_t target, uint32_t speaker) const;
    uint64_t enqueue_output(DaedalusInstance* speaker, DaedalusInstance* listener, Message message, bool reciprocal);
    bool queue_dialogue_line(DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& name, bool svm,
                             uint64_t serial);
    bool queue_stop_infos(DaedalusInstance* npc, uint64_t serial);
    bool queue_process_infos(DaedalusInstance* npc);
    bool dialogue_idle(DaedalusInstance* npc) const;
    bool dialogue_pending(uint64_t serial) const;
    static bool overlay_message(Ai kind) {
        return kind == Ai::ProcessInfos || kind == Ai::OutputOverlay || kind == Ai::PlayOverlay;
    }
    void set_perception_time(Agent& agent, float seconds);
    void refresh_npcs();
    void delete_torches();
    void refresh_npc(Agent& agent);
    bool dead_removable(const Agent& agent) const;
    Vec3 spawn_center() const;
    float spawn_factor(const Agent& agent) const;
    Vec3 spawn_home(const Agent& agent) const;
    void spawn_step(float dt);
    void spawn_check_remove(Agent& agent, const Vec3& center);
    void spawn_check_insert(const Vec3& center);
    void respawn_npc(Agent& agent);
    void respawn_check_insert(const Vec3& center);
    struct Respawn {
        size_t npc = 0;
        float timer = 0;
        bool insertable = false;
    };
    std::vector<Respawn> respawns_;
    Vec3 routine_position(const Agent& agent) const;
    void close_player_screens();
    std::function<void()> close_screens_;
    float spawn_timer_ = 1000.0f;
    void remove_agent(Agent& agent);
    float spawn_distance(const Vec3& a, const Vec3& b) const;
    bool spot_available(int32_t spot, const Agent& agent);
    int32_t find_spot_exe(const Agent& agent, const std::string& name, bool nearest, float range);
    bool free_line_of_sight(const Agent& agent, const Vec3& point) const;
    void hero_observe_step();
    void others_damage(uint32_t victim, uint32_t attacker);
    int32_t call(Agent& agent, int32_t function);
    bool start_ai_state(Agent& agent, int32_t function, bool end_old, bool routine);
    bool activate_rtn_state(Agent& agent, bool force);
    void start_rtn_state(Agent& agent, bool force);
    void update_single_routine(Agent& agent);
    void do_ai_state(Agent& agent);
    bool queue_empty(const Agent& agent) const;
    void clear_queue(Agent& agent, bool keep_overlay = false);
    void interrupt(Agent& agent, bool keep_mob);
    void set_waypoint(Agent& agent, const std::string& waypoint);
    bool agent_floor(const Agent& agent, const Vec3& at, float drop, float& height, uint32_t& color) const;
    bool start_drop(Agent& agent, const Vec3& velocity);
    const HeroWorld& drop_world(Agent& agent);
    void set_in_world(Agent& agent, bool in_world);
    void set_to_fight_mode(Agent& agent, int32_t item);
    void refresh_at_insert(Agent& agent);
    void equip_at_insert(Agent& agent);
    void enter_state(Agent& agent, int32_t function, bool routine);
    int32_t unconscious_state() const;
    bool interruptable_override(const Agent& agent) const;
    bool body_interruptable(const Agent& agent) const;
    void think(Agent& agent, float dt);
    void fight_setup();
    void mod_rules_setup();
    void mod_lock_setup();
    bool mod_lockable_locked(uint32_t vob) const;
    bool mod_skips_enemy(const Agent& agent, uint32_t other) const;
    int32_t mod_picklock_logic(int32_t mana_invested);
    int32_t call_with_string(const char* function, const std::string& argument);
    void mod_player_damage(Attack& attack, Fighter& victim);
    int32_t mod_hitpoints_change(DaedalusInstance* npc, int32_t change) const;
    bool mod_keeps_hand_items(DaedalusInstance* npc);
    bool mod_blocks_finish(uint32_t target);
    void mod_item_inserted(int32_t item);
    int32_t call_with_instance(const char* function, DaedalusInstance* argument);
    void register_fight_externals();
    void perceive(Agent& agent, float dt);
    bool send_perception(Agent& agent, int32_t perception, uint32_t other, uint32_t victim);
    bool fight_action(Agent& agent, float dt);
    bool run_move(Agent& agent, float dt);
    void start_fight_move(Agent& agent, FightMove move);
    FightSituation situation_of(Agent& agent) const;
    void advance_attack(Agent& agent, float dt);
    void apply_fight_motion(Agent& agent, float dt, bool loops = false);
    bool start_attack(Agent& agent);
    void set_fight_mode(Agent& agent, WeaponMode mode, bool stand = true);
    void apply_hit(uint32_t attacker, uint32_t victim, const Attack& attack, float from_yaw, bool melee = true);
    void fall_hero(float damage);
    void drown_hero(uint32_t hits);
    void hurt_agent(Agent& agent, int32_t damage, uint32_t from, float from_yaw, const Attack& attack, int32_t fly = 0);
    int32_t fly_amount(const Attack& attack, const Hit& hit) const;
    bool start_fly(uint32_t victim, int32_t amount, const Attack& attack, uint32_t attacker);
    void agent_fall_damage(Agent& agent, float damage);
    bool knock_out_rule(const Attack& attack, uint32_t attacker, int32_t hitpoints, bool wet) const;
    bool drops_unconscious(DaedalusInstance* victim, uint32_t from);
    bool dialogue_immune(uint32_t attacker, uint32_t victim) const;
    bool condition_valid(uint32_t actor) const;
    int32_t talent_value(DaedalusInstance* npc, int32_t talent) const;
    bool human_guild(int32_t guild) const;
    bool orc_guild(int32_t guild) const;
    bool goblin_guild(int32_t guild) const;
    bool skeleton_guild(int32_t guild) const;
    void regenerate(DaedalusInstance* npc, float dt);
    void reset_regeneration(DaedalusInstance* npc);
    void regeneration_step(float dt);
    void item_effects_step();
    bool spell_light(int32_t id) const;
    bool spell_transform(int32_t id) const;
    std::function<DaedalusInstance*()> dialogue_partner_;
    bool gothic1_ = false;
    DamageRules damage_rules_;
    int32_t gil_orc_first_ = 58;
    std::vector<int32_t> gil_goblins_;
    std::vector<int32_t> gil_skeletons_;
    int32_t npc_flag_immortal_ = 2;
    struct ModRules {
        bool damage = false;
        bool keep_important = false;
        bool finish_important = false;
        bool keep_hand_items = false;
        bool refuse_important_drop = false;
        bool refuse_important_sale = false;
        bool item_taken = false;
        bool lock_inventory = false;
        bool next_enemy = false;
        bool dive_take = false;
        bool music_zone = false;
        bool camera_flags = false;
        int32_t camera_vob = -1;
        bool save_disabled = false;
        bool load_disabled = false;
        bool best_weapons_skip_immortal = false;
        int32_t npc_flag_immortal = 2;
        bool hide_party_focus = false;
        bool picklock_focus = false;
        bool picklock_prio = false;
        int32_t picklock_spell = 103;
        int32_t picklock_mob = -1;
        bool picklock_part = false;
        int32_t npc_flag_important = 8;
        int32_t item_important = 134217728;
    } mod_;
    struct Regeneration {
        float hitpoints = 0;
        float mana = 0;
    };
    std::unordered_map<const DaedalusInstance*, Regeneration> regeneration_;
    void kill_agent(Agent& agent, uint32_t from, float from_yaw);
    int blood_rand();
    GuildBlood blood_of_actor(uint32_t actor) const;
    void spill_blood(uint32_t attacker, uint32_t victim, const Attack& attack, int32_t damage, bool immortal);
    void finish_blood(uint32_t attacker, uint32_t victim);
    void add_blood(uint32_t owner, const Vec3& position, const Vec3& ray, float size, bool flow, const std::string& texture);
    void bleed_step(uint32_t actor, int32_t hitpoints, int32_t hitpoints_max, bool in_water);
    void blood_step(float dt);
    void dead_state(Agent& agent, uint32_t killer);
    void unequip_weapons(Agent& agent);
    bool drop_unconscious(Agent& agent, uint32_t from);
    void hero_dies(uint32_t killer, float from_yaw);
    Fighter fighter_of(DaedalusInstance* instance) const;
    uint32_t actor_of(DaedalusInstance* instance) const;
    Fighter fighter_of_actor(uint32_t actor) const;
    DaedalusInstance* instance_of_actor(uint32_t actor) const;
    float reach_of(uint32_t actor) const;
    float approach_of(uint32_t actor) const;
    bool in_focus(uint32_t actor, uint32_t target, float azimuth) const;
    uint32_t nearest_enemy(Agent& agent, bool sensed = false);
    bool hostile(uint32_t a, uint32_t b);
    int32_t attitude_between(uint32_t a, uint32_t b);
    void hero_fight_step(float dt);
    void register_sense_externals();
    void gesture_step(Agent& agent, float dt);
    bool free_hands(const Agent& agent) const;
    bool can_see(uint32_t from, uint32_t to, bool free_los) const;
    bool can_sense(const Agent& agent, uint32_t target) const;
    bool can_sense_point(const Agent& agent, const Vec3& point) const;
    bool send_item_perception(Agent& agent, int32_t item, const Vec3& position);
    float center_height(uint32_t actor) const;
    void angles_to(uint32_t from, uint32_t to, float& azimuth, float& elevation) const;
    void angles_to_point(uint32_t from, const Vec3& point, float& azimuth, float& elevation) const;
    void end_state(Agent& agent);
    void hero_noise_step(float dt);
    void hero_room_step();
    void hero_weapon_step();
    void check_routine(Agent& agent, int now);
    void beam_to_routine(Agent& agent, const RoutineEntry& entry);
    bool run(Agent& agent, Message& message, float dt);
    bool run_use(Agent& agent, Message& message, float dt);

    int32_t animation(Agent& agent, const std::string& name);
    void play(Agent& agent, int32_t index, float blend_in = -1, float blend_out = -1);
    Transition transition(ActorAsset& asset, const std::string& name, float scale);
    Gait gait(ActorAsset& asset, int32_t stand, int32_t loop, float scale);
    const Transition* stop_transition(const Agent& agent, const Gait& gait) const;
    float root_step(const Agent& agent, int32_t animation, float dt) const;
    void play_stand(Agent& agent);
    void stop_walking(Agent& agent);
    bool playing(const Agent& agent, int32_t index) const;
    void advance_animation(Agent& agent, float dt);
    void fire_events(Agent& agent, const Animation& animation, float from, float to, bool inclusive_end);
    void apply_event(Agent& agent, const AnimationEvent& event);
    void put_item(Agent& agent, const std::string& slot, int32_t item);
    void drop_items(Agent& agent, const std::string& slot);
    int32_t item_symbol(const std::string& name) const;
    const std::string& item_visual(int32_t item);

    void place_on_objects();
    class BodyWorld;
    class SolidWaterWorld;
    std::unique_ptr<HeroWorld> solid_water_world_;
    enum class WalkState : uint8_t { Standing, Walking, Other };
    static constexpr int32_t kNoMob = -1;
    static constexpr int32_t kPlainMob = -3;
    bool walk_ray(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects, HeroRay& hit) const;
    void walk_bodies(const Agent& agent, const Vec3& near, std::vector<CharBody>& out) const;
    void near_agents(const Vec3& at, std::vector<uint32_t>& out) const;
    float vob_height(uint32_t actor) const;
    Vec3 vob_position(uint32_t actor) const;
    void shape_body(Agent& agent);
    void body_move(Agent& agent, const Vec3& delta, float dt, bool stop_chasm);
    void body_reset_moved(Agent& agent);
    void body_floor(Agent& agent, const Vec3& before, float dt);
    float body_step(const Agent& agent, float dt) const;
    void advance_body(Agent& agent, float dt, bool stop_chasm);
    const Gait& walking_gait(const Agent& agent) const;
    WalkState walk_state(const Agent& agent) const;
    void walk_forward(Agent& agent);
    bool walk_stand(Agent& agent);
    void walk_stand_up(Agent& agent, bool keep_walking);
    bool walk_sight(const Agent& agent, const Vec3& point, float lift) const;
    void rbt_reset(Agent& agent);
    float rbt_distance2(const Agent& agent, const Vec3& target) const;
    void rbt_update(Agent& agent, const Vec3& target, uint32_t vob);
    Vec3 rbt_vob_position(const Agent& agent) const;
    bool rbt_has_vob(const Agent& agent) const;
    bool robust_trace(Agent& agent, float dt);
    bool rbt_step(Agent& agent, float dt);
    void rbt_sight(Agent& agent, float ms);
    float rbt_probe(const Agent& agent) const;
    GuildMovement movement_of(const Agent& agent) const;
    float fall_height(const Agent& agent) const;
    bool walkable(const Agent& agent, const Vec3& normal) const;
    bool stair_instance(int64_t instance) const;
    int32_t mob_instance(int64_t instance) const;
    bool small_obstacle(const Agent& agent, const Vec3& ray, int32_t& mob, bool& stair, Vec3& normal) const;
    bool character_hit(const Agent& agent, const Vec3& from, const Vec3& ray, float limit, uint32_t& actor) const;
    bool body_obstacle(const Agent& agent, const Vec3& ray, int32_t& mob, uint32_t& actor, bool& object, Vec3& normal) const;
    bool chasm_at(const Agent& agent, const Vec3& start, const Vec3& ray, float& depth, Vec3& normal) const;
    bool can_jump(Agent& agent);
    int chasm_action(Agent& agent, const Vec3& start, const Vec3& ray);
    int ledge_code(Agent& agent);
    bool ledge_ahead(Agent& agent);
    int can_go(Agent& agent, float length, Vec3& normal);
    bool rbt_direction_valid(const Agent& agent, const Vec3& normal) const;
    float turn_side(Agent& agent, const Vec3& normal, float length);
    void rbt_remember(Agent& agent, const Vec3& direction, bool chasm, bool small);
    float rbt_turn(Agent& agent, const Vec3& point, float dt);
    void rbt_rotate(Agent& agent, float turn);
    void rbt_last_direction(Agent& agent, float length, float dt);
    void rbt_avoid(Agent& agent, float dt);
    void rbt_perceptions(Agent& agent);
    bool rbt_follow(Agent& agent, float dt);
    bool goto_vob(Agent& agent, uint32_t vob, const Vec3* item, float dt);
    bool goto_fight_position(Agent& agent, uint32_t enemy, float stop, bool ranged, float dt);
    void goto_swimming(Agent& agent, uint32_t enemy, float dt);
    bool goto_position(Agent& agent, const Vec3& position, int& stage, float dt);
    bool goto_spot(Agent& agent, const Vec3& position, int& stage, float dt);
    bool plan_route(Agent& agent, int32_t to);
    bool go_route(Agent& agent, int32_t to, int& stage, float dt);
    bool way_blocked(Agent& agent);
    std::unordered_set<size_t> stairs_;
    float frame_dt_ = 0;
    int32_t open_door_mob(uint32_t instance) const;
    void share_door_state(const Agent& agent);
    int32_t path_ladder(const Agent& agent, size_t index) const;
    int climb_leg(Agent& agent, float dt);
    bool climb_step(Agent& agent);
    void abort_climb(Agent& agent);
    int32_t ladder_slot(const Agent& agent, uint32_t mob) const;
    bool is_monster(const Agent& agent) const;
    HeroController* jumper_of(Agent& agent);
    const HeroWorld& jump_world();
    bool in_routine(const Agent& agent) const;
    bool try_ledge(Agent& agent, float yaw);
    bool start_npc_jump(Agent& agent);
    bool jump_step(Agent& agent, float dt);
    bool turn_to(Agent& agent, float yaw, float dt);
    void turn_in_place(Agent& agent, float difference, float dt);
    void stop_turn(Agent& agent);
    void follow_ground(Agent& agent);
    bool occupied(const Agent& agent, const Vec3& position) const;
    bool body_overlaps(const Agent& agent) const;
    Vec3 free_position(const Agent& agent, const Vec3& desired) const;
    void build_grid();

    int32_t find_slot(const Agent& agent, const std::string& scheme) const;
    int32_t free_mob_slot(const Agent& agent, const Mob& mob) const;
    void release_spot(Agent& agent);
    void release_slot(Agent& agent);
    int32_t body_state_for(const std::string& scheme) const;
    float output_duration(DaedalusInstance* speaker, const std::string& name, bool svm);
    void hero_ai_step(float dt);
    bool hero_run(Message& message, float dt);
    bool hero_finishing_move(Message& message);
    void equipment_step(float dt);
    void water_depths(Agent& agent);
    void swim_animation(Agent& agent);
    void water_change(Agent& agent, int before);
    void drown_agent(Agent& agent, uint32_t hits);
    bool hero_message(Ai kind) const;
    float random01();
    int32_t constant(const char* name, int32_t fallback) const;

    std::shared_ptr<const DaedalusScript> script_;
    std::unique_ptr<DaedalusVm> vm_;
    Population population_;
    const Vfs& vfs_;
    ActorScene& scene_;
    Navigator navigator_;
    std::shared_ptr<const StaticLight> light_;
    std::shared_ptr<const StaticCollision> collision_;
    std::unordered_map<std::string, Vec3> waypoint_positions_;
    std::unordered_map<std::string, float> waypoint_yaws_;
    std::vector<Spot> spots_;
    std::vector<Mob> mobs_;
    std::vector<MobSlot> slots_;
    std::vector<Agent> agents_;
    std::unordered_map<const DaedalusInstance*, uint32_t> agent_index_;
    std::unordered_map<int64_t, std::vector<uint32_t>> grid_;
    std::unordered_map<int64_t, std::vector<uint32_t>> spot_grid_;
    std::unordered_map<int64_t, std::vector<uint32_t>> mob_grid_;
    std::unordered_map<size_t, int32_t> mob_by_vob_;
    std::unordered_map<int32_t, std::string> item_schemes_;
    std::unordered_map<int32_t, std::string> item_visuals_;
    Vec3 focus_;
    float insert_range_ = std::numeric_limits<float>::max();
    float remove_range_ = std::numeric_limits<float>::max();
    float minutes_ = 600;
    int day_ = 0;
    uint32_t random_ = 0x2545F491u;
    size_t script_calls_ = 0;
    int32_t bs_stand_ = 0;
    int32_t bs_swim_ = 5;
    int32_t bs_walk_ = 1;
    int32_t bs_sneak_ = 2;
    int32_t bs_run_ = 3;
    int32_t bs_sit_ = 11;
    int32_t bs_lie_ = 12;
    int32_t bs_item_ = 14;
    int32_t bs_mob_ = 15;
    int32_t loop_end_ = 1;
    FightTable fight_;
    AttitudeTable attitudes_;
    FocusSetup focus_setup_;
    HeroController* hero_ = nullptr;
    uint32_t hero_falls_ = 0;
    uint32_t hero_drowns_ = 0;
    std::unique_ptr<ItemCatalog> catalog_;
    std::unique_ptr<ItemActions> item_actions_;
    std::vector<AttackSound> attack_sounds_;
    bool hero_ignored_ = false;
    bool god_mode_ = false;
    void attack_sound(uint32_t attacker, uint32_t victim);
    int32_t hero_level_animation_ = -1;
    int hero_level_step_ = -1;
    bool hero_level_armed_ = false;
    const ItemDef* hero_weapon_ = nullptr;
    FightRanges hero_ranges_;
    Fighter hero_fighter_;
    int32_t perception_count_ = 32;
    int32_t perc_assess_enemy_ = 2;
    int32_t perc_assess_damage_ = 8;
    int32_t perc_assess_fighter_ = 3;
    int32_t perc_assess_player_ = 1;
    int32_t perc_assess_murder_ = 6;
    int32_t perc_assess_defeat_ = 7;
    int32_t bs_unconscious_ = 22;
    bool hero_inventory_open_ = false;
    int32_t bs_free_hands_ = 65536;
    int32_t bs_modifiers_ = 0x3F80;
    std::vector<float> refuse_talk_;
    std::vector<float> perception_ranges_;
    MobScene* mob_scene_ = nullptr;
    std::unique_ptr<StaticHeroWorld> jump_world_;
    std::unique_ptr<StaticHeroWorld> drop_world_;
    std::deque<Message> hero_queue_;
    float equipment_rest_ = 0;
    std::function<void(const Vec3&, const Vec3&, uint32_t)> projectile_hook_;
    std::function<void(uint32_t, float, uint32_t, uint32_t)> vob_damage_hook_;
    std::vector<std::string> mob_sit_;
    std::vector<std::string> mob_lie_;
    std::vector<std::string> mob_climb_;
    std::vector<std::string> mob_hard_;
    int32_t bs_climb_ = 9;
    int32_t bs_mob_hard_ = 15;
    int32_t perc_quiet_sound_ = 14;
    int32_t perc_fight_sound_ = 13;
    uint32_t sound_source_ = kNone;
    float hero_step_noise_ = 0;
    float hero_observe_suspect_ = 0;
    bool hero_was_sneaking_ = false;
    int32_t perc_enter_room_ = 31;
    std::vector<std::string> sectors_;
    std::unordered_map<std::string, int32_t> room_guilds_;
    mutable std::unordered_map<const std::string*, int32_t> material_sectors_;
    int32_t hero_sector_ = -2;
    int32_t former_sector_ = -1;
    int32_t perc_theft_ = 17;
    int32_t perc_use_mob_ = 32;
    int32_t perc_draw_weapon_ = 24;
    int32_t perc_assess_talk_ = 19;
    int32_t perc_assess_call_ = 18;
    int32_t perc_observe_suspect_ = 25;
    int32_t item_dropped_flag_ = 1024;
    WeaponMode hero_weapon_seen_ = WeaponMode::None;
    int32_t gil_human_last_ = 16;
    int32_t gil_max_ = 66;
    float hero_attack_rest_ = 0;
    float hero_damage_multiplier_ = 1.0f;
    uint32_t hero_disguises_ = 0;
    void disguise_step();
    int frontier_state_ = 0;
    int64_t frontier_warning_ = -1;
    int64_t frontier_shoot_ = -1;
    int32_t frontier_level_ = 0;
    std::vector<LightningFlash> frontier_flashes_;
    std::vector<QuadMark> frontier_marks_;
    uint32_t frontier_seed_ = 1;
    void frontier_step(float dt);
    void frontier_gothic1(const Vec3& position);
    void frontier_lightning(const Vec3& hero);
    void frontier_gothic2(const Vec3& position);
    void frontier_dispose_warning();
    void frontier_dispose_shoot();
    void call_external(const char* name, const std::string& text, std::initializer_list<int32_t> numbers);
    bool search_npc_position(uint32_t actor, uint32_t ignore, Vec3& position) const;
    bool npc_space_at(uint32_t actor, uint32_t ignore, const Vec3& at) const;
    struct News {
        int32_t id = 0;
        bool gossip = false;
        bool guild_victim = false;
        bool told = false;
        uint32_t witness = kNone;
        uint32_t offender = kNone;
        uint32_t victim = kNone;
        float spread_time = 0;
        int32_t spread_type = 0;
    };
    std::unordered_map<uint32_t, std::deque<News>> news_;
    void register_news_externals();
    int32_t news_call(int32_t function, DaedalusInstance* self, DaedalusInstance* other, DaedalusInstance* victim,
                      std::initializer_list<int32_t> args);
    int32_t true_guild_of(uint32_t actor) const;
    int32_t guild_of(uint32_t actor) const;
    void create_news(int32_t id, bool gossip, uint32_t witness, uint32_t offender, uint32_t victim, bool guild_victim);
    bool news_receiver(const News& news, uint32_t receiver) const;
    void spread_news(const News& news);
    void news_step(float dt);
    const News* news_by_number(uint32_t actor, int32_t number) const;
    int32_t news_ref(uint32_t actor) const;
    uint32_t news_actor(int32_t ref) const;
    void register_gothic1_externals();
    const ItemDef* readied_weapon(DaedalusInstance* instance) const;
    bool can_see_point(uint32_t from, const Vec3& point, bool free_los) const;
    std::unordered_map<uint32_t, uint32_t> sound_sources_;
    std::unordered_set<uint32_t> knows_player_;
    std::unordered_map<std::string, std::string> room_owners_;
    struct RoutineOverlay {
        std::vector<RoutineEntry> saved;
        double end = -1;
        bool inserting = false;
    };
    std::unordered_map<const DaedalusInstance*, RoutineOverlay> overlays_;
    void overlay_step();
    void end_overlay_insert(DaedalusInstance* instance);
    std::vector<ObjectRoutine> object_routines_;
    size_t object_routine_next_ = 0;
    int object_routine_day_ = -1;
    std::function<void(const std::string&, bool)> object_routine_hook_;
    void set_object_routines(const std::vector<ObjectRoutine>& routines);
    void insert_object_routine(const ObjectRoutine& routine);
    void object_routine_step();
    bool run_quick_look(Agent& agent, Message& message, float dt);
    bool run_turn_away(Agent& agent, Message& message, float dt);
    bool run_whirl_around(Agent& agent, Message& message, float dt);
    bool run_drop_item(Agent& agent, Message& message);
};

}
