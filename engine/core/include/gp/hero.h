#pragma once

#include "gp/actor.h"
#include "gp/char_collision.h"
#include "gp/char_motor.h"
#include "gp/combat.h"
#include "gp/math.h"
#include "gp/population.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gp {

class StaticCollision;
class StaticLight;

struct HeroInput {
    Vec2 move{0, 0};
    bool aim = false;
    bool munition = true;
    float facing = 0;
    bool run = false;
    bool jump = false;
    bool jump_held = false;
    bool sneak = false;
    bool look = false;
    bool dive = false;
    bool surface = false;
    bool attack = false;
    bool attack_left = false;
    bool attack_right = false;
    bool parry = false;
    bool draw_melee = false;
    bool draw_ranged = false;
    bool draw_magic = false;
    bool holster = false;
    bool lock_target = false;
    bool has_target = false;
    Vec3 target;
    float target_reach = 0;
    char parade_direction = 'O';
    float look_yaw = 0;
    float look_pitch = 0;
    bool tank = false;
    float turn = 0;
    bool turn_animated = false;
    bool back_jump = false;
};

enum class HeroState : uint8_t {
    Stand,
    Turn,
    Move,
    Backward,
    Strafe,
    Jump,
    Fall,
    Land,
    Climb,
    JumpUp,
    Hang,
    PullUp,
    Slide,
    Swim,
    Dive,
    ChangeWeapon,
    Attack,
    Parry,
    Stumble,
    Aim,
    Unconscious,
    Dead
};

const char* hero_state_name(HeroState state);

class HeroWorld {
public:
    virtual ~HeroWorld() = default;
    virtual bool ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const = 0;
    virtual bool blocked(const Vec3& from, const Vec3& to) const = 0;
    virtual bool water(const Vec3& at, float& surface) const = 0;
    virtual bool ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const = 0;
    virtual bool ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                           HeroRay& hit) const {
        return (level || objects) && ray(from, to, water_hits, hit);
    }
    virtual void bodies(const Vec3&, float, std::vector<CharBody>& out) const { out.clear(); }
};

class StaticHeroWorld final : public HeroWorld {
public:
    StaticHeroWorld(std::shared_ptr<const StaticLight> surface, std::shared_ptr<const StaticCollision> objects);

    bool ground(const Vec3& from, float max_drop, float& height, Vec3& normal) const override;
    bool blocked(const Vec3& from, const Vec3& to) const override;
    bool water(const Vec3& at, float& surface) const override;
    bool ray(const Vec3& from, const Vec3& to, bool water_hits, HeroRay& hit) const override;
    bool ray_parts(const Vec3& from, const Vec3& to, bool water_hits, bool level, bool objects,
                   HeroRay& hit) const override;

private:
    std::shared_ptr<const StaticLight> surface_;
    std::shared_ptr<const StaticCollision> objects_;
};

struct HeroWalk {
    Vec3 goal;
    Vec3 sight;
    float stop_distance = 60;
    float face_yaw = 0;
    float timeout = 0;
    bool sight_needed = false;
    bool face = false;
    bool face_goal = false;
    bool run = false;
};

enum class HeroGait : uint8_t { Run, Walk, Sneak, Wade };

enum class HeroLedgeKind : uint8_t { None, Low, Mid, Hang };

struct HeroLedge {
    HeroLedgeKind kind = HeroLedgeKind::None;
    float height = 0;
    float distance = 0;
    bool found = false;
    Vec3 point;
    Vec3 facing;
    Vec3 onward;
    float space = 0;
};

struct HeroStatus {
    HeroState state = HeroState::Stand;
    Vec3 velocity;
    bool grounded = true;
    float fall_height = 0;
    float last_landing = 0;
    bool hard_landing = false;
    float fall_damage = 0;
    uint32_t falls = 0;
    bool hurt = false;
    float climbed = 0;
    float water_depth = 0;
    float water_surface = 0;
    float submerged = 0;
    float dived = 0;
    float breath = 0;
    float breath_max = 0;
    float dive_pitch = 0;
    uint32_t drown_hits = 0;
    WeaponMode weapon = WeaponMode::None;
    HeroGait gait = HeroGait::Run;
    HeroGait land_gait = HeroGait::Run;
    bool attack_hit = false;
    int attack_swing = -1;
    bool shot = false;
    bool parrying = false;
    bool dead = false;
    bool down = false;
    bool lying = false;
    bool falling_flat = false;
    bool walking = false;
    bool arrived = false;
    bool stuck = false;
    uint32_t dust = 0;
    Vec3 dust_at;
};

constexpr int kHeroModeCount = 4;

class HeroController {
public:
    HeroController(ActorAsset& asset, const Vfs& vfs, const GuildMovement& movement, const Vec3& scale = {1, 1, 1});

    void place(Actor& actor, const HeroWorld& world, float yaw);
    void walk_to(const HeroWalk& walk);
    void stop_walk();
    bool script_animation(Actor& actor, const std::string& name, bool move = false);
    void script_turn(float yaw);
    void script_weapon(bool draw);
    void script_stop();
    bool script_busy() const;
    bool take_script_interrupt();
    void teleport(Actor& actor, const Vec3& position, float yaw);
    void look_at(const Vec3& point);
    void look_toward(float x, float y);
    void stop_look();
    bool walking() const { return walk_active_; }
    const HeroWalk& walk_goal() const { return walk_; }
    void set_weapon(Actor& actor, WeaponMode mode);
    void set_weapons(WeaponMode melee, WeaponMode ranged);
    void set_monster(Actor& actor);
    bool monster() const { return monster_; }
    WeaponMode weapon() const { return weapon_; }
    bool busy() const;
    void hurt(Actor& actor, float from_yaw, bool heavy);
    void kill(Actor& actor, float from_yaw);
    void drown(Actor& actor);
    void set_god_mode(bool on) { god_ = on; }
    char hit_direction() const;
    bool god_mode() const { return god_; }
    void knock_out(Actor& actor, float from_yaw);
    void fly(Actor& actor, const Vec3& velocity, bool backward);
    void drop(Actor& actor, const HeroWorld& world, float yaw, const Vec3& velocity);
    bool stand_up(Actor& actor);
    void adopt_heading(const Actor& actor);
    void carry(const Vec3& velocity);
    void set_events_pending(bool pending) { events_pending_ = pending; }
    void finished(Actor& actor);
    void adopt(const HeroController& other, Actor& actor);
    void scale_fall_height(float factor);
    bool aiming() const { return aim_stage_ != 0; }
    void set_casting(bool casting) { casting_ = casting; }
    bool magic_play(Actor& actor, const std::string& name);
    bool animation_is(const Actor& actor, const std::string& name) const;
    bool in_walk_cycle(const Actor& actor) const;
    void set_magic_available(bool available) { magic_available_ = available && !monster_; }
    bool parrying() const { return status_.parrying; }
    bool parries(const Actor& actor, const Vec3& attacker, bool attacker_human, bool attacker_fist, bool attacker_fly) const;
    const AttackTiming& attack() const { return attack_timing_; }
    void update(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt);
    HeroLedge find_ledge(const Actor& actor, const HeroWorld& world) const;
    HeroLedge find_ledge(const Actor& actor, const HeroWorld& world, float yaw) const;
    HeroLedge find_ledge(const Actor& actor, const HeroWorld& world, float yaw, bool swimming) const;
    bool jump_from_stand(Actor& actor, const HeroWorld& world);

    void set_speed_scale(float scale) { speed_scale_ = scale > 0 ? scale : 1.0f; }
    float speed_scale() const { return speed_scale_; }
    const HeroStatus& status() const { return status_; }
    const GuildMovement& movement() const { return movement_; }
    float yaw() const { return yaw_; }
    float radius() const { return radius_; }
    float half_width() const { return half_width_; }
    float speed() const { return std::sqrt(status_.velocity.x * status_.velocity.x + status_.velocity.z * status_.velocity.z); }
    float loop_speed(int mode) const;
    float swim_speed() const { return swim_forward_speed_; }
    float dive_speed() const { return dive_forward_speed_; }
    Vec3 feet(const Actor& actor) const;

private:
    enum class Intent : uint8_t { None, Forward, Backward, Left, Right };

    enum class WaterMove : uint8_t { None, Ahead, Back };

    struct Mode {
        std::string name;
        int32_t stand = -1;
        int32_t loop = -1;
        int32_t back = -1;
        AnimationTransition start;
        AnimationTransition stop_left;
        AnimationTransition stop_right;
        AnimationTransition back_start;
        AnimationTransition back_stop;
        AnimationTransition back_stop_right;
        int32_t strafe_left = -1;
        int32_t strafe_right = -1;
        int32_t turn_left = -1;
        int32_t turn_right = -1;
        float speed = 0;
    };

    struct Water {
        bool present = false;
        bool floor_known = false;
        float surface = 0;
        float floor = 0;
        float depth = 0;
    };

    struct Climb {
        HeroLedgeKind kind = HeroLedgeKind::None;
        float top = 0;
        HeroLedge ledge;
    };

    struct LedgeReport;
    struct LedgeSearch;

    int32_t find(const char* name);
    AnimationTransition transition(const std::string& name);
    const AnimationTransition& cached(const std::string& name);
    void play(Actor& actor, int32_t index, float blend_in = -1, float blend_out = -1);
    void play(Actor& actor, const AnimationTransition& transition);
    void play_next(Actor& actor);
    int mode_of(const HeroInput& input) const;
    int mode_with(int32_t animation) const;
    bool is_turn_overlay(int32_t animation) const;
    bool turn_overlay_done(const Actor& actor) const;
    Intent intent_of(const HeroInput& input) const;
    Intent intent_along(const HeroInput& input, float yaw) const;
    float target_yaw(const HeroInput& input) const;
    bool is_stand(int32_t animation) const;
    bool is_loop(int32_t animation) const;

    void ground_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void jump_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void air_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended);
    void reflect_off_wall(const Actor& actor, const HeroWorld& world, const Vec3& move);
    void climb_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void land_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void slide_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended);
    void swim_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void weapon_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended);
    void attack_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void parry_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);
    void hurt_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, bool ended);
    bool start_attack(Actor& actor, const HeroInput& input);
    bool start_parry(Actor& actor, const HeroInput& input, bool jump = false);
    void end_combo(Actor& actor);
    void build_modes();
    bool change_weapon(Actor& actor, const HeroInput& input);
    bool begin_weapon_change(Actor& actor, WeaponMode wanted);
    bool bow_step(Actor& actor, const HeroInput& input, bool ended);
    int32_t weapon_animation(const char* suffix);
    void dive_step(Actor& actor, const HeroInput& input, const HeroWorld& world, float dt, const Vec3& local, bool ended);

    void start_jump(Actor& actor, const HeroWorld& world);
    void jump_forward(Actor& actor, const HeroWorld& world);
    Vec3 origin(const Actor& actor) const;
    float head_height() const;
    float body_height() const;
    void start_fall(Actor& actor, const Vec3& velocity, bool keep_speed = false);
    bool fall_animation_blocked(const Actor& actor) const;
    void land(Actor& actor, const HeroInput& input, const HeroWorld& world);
    float slide_limit() const;
    float bounce_limit() const;
    bool floor_slides(Actor& actor, const Vec3& normal, bool sliding);
    void start_slide(Actor& actor, const Vec3& normal, const Vec3& velocity);
    void bounce(Actor& actor, const Vec3& normal);
    float turn_step(float diff, float dt) const;
    void turn_to_enemy(Actor& actor, const HeroInput& input, float dt);
    float tank_factor(const Actor& actor) const;
    void start_climb(Actor& actor, const HeroLedge& ledge);
    void finish_climb(Actor& actor, const HeroWorld& world);
    LedgeReport ledge_report(const LedgeSearch& search, const Vec3& at) const;
    void ledge_split(LedgeSearch& search, const LedgeReport& high, const LedgeReport& low) const;
    void ledge_test(LedgeSearch& search, const LedgeReport& high, const LedgeReport& low) const;
    void lerp_feet(Actor& actor, int32_t last, const Vec3& target, float dt);
    void relax_hands(Actor& actor, float dt);
    bool ledge_too_far(const Actor& actor) const;
    void let_go(Actor& actor, const AnimationTransition& into);
    bool void_below(const Actor& actor, const HeroWorld& world, float& floor);
    bool long_fall_below(const Actor& actor, const HeroWorld& world) const;
    float fall_damage(float height) const;
    void walk_input(const Actor& actor, const HeroWorld& world, const HeroInput& player, HeroInput& driven,
                    float dt);
    bool walk_sight(const Actor& actor, const HeroWorld& world) const;
    float walk_heading(const Actor& actor, const HeroWorld& world, float direct, float distance);
    Water sense_water(const Actor& actor, const HeroWorld& world) const;
    WaterMove water_intent(const HeroInput& input, float dt);
    void breathe(float dt);
    void start_swim(Actor& actor, const Water& water);
    void start_dive(Actor& actor);
    void enter_dive(Actor& actor);
    void end_dive(Actor& actor, float root);
    void surface_from_dive(Actor& actor);
    float rendered_root(const Actor& actor) const;
    float active_root(const Actor& actor, bool lowest) const;
    float dive_pitch_target(const HeroInput& input) const;
    void apply_rotation(Actor& actor);
    bool leave_water(Actor& actor, const HeroInput& input, const HeroWorld& world, const Water& water);
    bool climb_out(Actor& actor, const HeroWorld& world);
    float float_level(const Water& water) const;
    void turn(Actor& actor, float target, float dt, bool overlay, int32_t left = -1, int32_t right = -1,
              float factor = 1.0f);
    void tank_turn(Actor& actor, const HeroInput& input, bool overlay, int32_t left, int32_t right);
    void look_step(Actor& actor, float dt);
    bool move_horizontal(Actor& actor, const HeroWorld& world, Vec3 delta, float lift, bool on_foot, float band = 0);
    bool step_blocked(const HeroWorld& world, const Vec3& from, const Vec3& to) const;
    bool enclosed(const HeroWorld& world, const Vec3& at) const;
    bool push_out(Actor& actor, const HeroWorld& world);
    bool follow_ground(Actor& actor, const HeroWorld& world, bool allow_fall);
    bool clear(const HeroWorld& world, const Vec3& from, const Vec3& to, float lift, bool tall = false, float band = 0) const;
    bool enough_space(const Actor& actor, const HeroWorld& world, const Vec3& direction, bool swimming = false) const;
    void land_dust(Actor& actor);
    bool roll_physics() const;
    void roll_begin(Actor& actor);
    void roll_end(Actor& actor);
    void roll_turn(float yaw_step, float dt);
    void reset_roll(Actor& actor);
    Vec3 world_delta(const Actor& actor, const Vec3& local) const;
    void set_yaw(Actor& actor, float yaw);

    float collision_root() const;
    Aabb collision_box() const;
    void shape_motor(CharMotor& motor) const;
    CharSpace find_space(const HeroWorld& world, const Vec3& vob) const;
    bool test_hard(const HeroWorld& world, const Vec3& old_vob, const Vec3& new_vob, Vec3& out, CharSpace& temp,
                   Vec3& normal, uint32_t& flags) const;
    bool ground_move(Actor& actor, const HeroWorld& world, const Vec3& delta, bool wall_slide);

    ActorAsset& asset_;
    const Vfs& vfs_;
    GuildMovement movement_;
    Vec3 scale_;
    float radius_ = 25;
    float half_width_ = 25;
    float hands_hang_ = 0;
    float hands_reach_ = 0;
    float size_ = 1;
    Mode modes_[kHeroModeCount];
    WeaponMode weapon_ = WeaponMode::None;
    WeaponMode wanted_weapon_ = WeaponMode::None;
    WeaponMode weapon_from_ = WeaponMode::None;
    WeaponMode melee_weapon_ = WeaponMode::Fist;
    WeaponMode ranged_weapon_ = WeaponMode::Bow;
    AttackTiming attack_timing_;
    float attack_time_ = 0;
    int attack_swing_ = -1;
    int combo_step_ = 0;
    bool combo_open_ = false;
    bool combo_continue_ = false;
    bool combo_hit_pending_ = false;
    bool attack_held_ = false;
    bool attack_left_held_ = false;
    bool attack_right_held_ = false;
    bool parry_held_ = false;
    bool draw_held_ = false;
    bool ranged_held_ = false;
    int parry_variant_ = 0;
    int weapon_stage_ = 0;
    std::map<std::string, AnimationTransition> transitions_;
    int32_t stand_jump_ = -1;
    int32_t jump_ = -1;
    int32_t jump_land_ = -1;
    int32_t jump_back_ = -1;
    int32_t fall_short_ = -1;
    int32_t fall_short_land_ = -1;
    int32_t fall_long_ = -1;
    int32_t fall_long_land_ = -1;
    int32_t fallen_ = -1;
    int32_t fallen_stand_ = -1;
    int32_t fall_back_ = -1;
    int32_t fall_back_land_ = -1;
    int32_t fallen_back_ = -1;
    int32_t fallen_back_stand_ = -1;
    int32_t low_start_ = -1;
    int32_t low_lift_ = -1;
    int32_t low_end_ = -1;
    int32_t mid_start_ = -1;
    int32_t mid_lift_ = -1;
    int32_t mid_end_ = -1;
    int32_t jump_up_start_ = -1;
    int32_t jump_up_ = -1;
    int32_t hang_ = -1;
    int32_t hang_stand_ = -1;
    int32_t slide_ = -1;
    int32_t slide_back_ = -1;
    int32_t swim_ = -1;
    int32_t swim_forward_ = -1;
    int32_t swim_back_ = -1;
    int32_t swim_turn_left_ = -1;
    int32_t swim_turn_right_ = -1;
    int32_t dive_ = -1;
    int32_t dive_forward_ = -1;
    int32_t dive_turn_left_ = -1;
    int32_t dive_turn_right_ = -1;
    float swim_forward_speed_ = 0;
    float dive_forward_speed_ = 0;

    HeroStatus status_;
    float yaw_ = 0;
    bool wounded_back_ = false;
    int aim_stage_ = 0;
    bool casting_ = false;
    bool magic_held_ = false;
    bool magic_available_ = false;
    bool shoot_held_ = false;
    bool standing_up_ = false;
    bool events_pending_ = false;
    float speed_scale_ = 1;
    int mode_ = 0;
    bool jump_held_ = false;
    bool jump_request_ = false;
    float fall_start_ = 0;
    float vertical_ = 0;
    Vec3 carried_;
    int carry_frames_ = 0;
    float last_floor_ = 0;
    bool last_floor_known_ = false;
    bool fall_animated_ = true;
    bool flying_ = false;
    Vec3 slide_velocity_;
    Vec3 slide_normal_{0, 1, 0};
    float dt_ = 0;
    bool dive_held_ = false;
    float dive_pitch_ = 0;
    float roll_ = 0;
    float roll_target_ = 0;
    float roll_turn_ = 0;
    float roll_angle_ = 0;
    float dive_root_ = 0;
    bool dive_locked_ = false;
    bool swim_exit_ = false;
    float breath_ = 0;
    bool god_ = false;
    bool breath_ready_ = false;
    WaterMove water_move_ = WaterMove::None;
    float water_move_rest_ = 0;
    Water water_;
    Climb climb_;
    HeroWalk walk_;
    bool walk_active_ = false;
    int32_t script_animation_ = -1;
    int32_t script_overlay_ = -1;
    bool script_move_ = false;
    bool script_turning_ = false;
    float script_yaw_ = 0;
    int script_weapon_ = -1;
    bool script_weapon_started_ = false;
    bool script_interrupted_ = false;
    bool look_pending_ = false;
    bool look_stop_ = false;
    Vec3 look_point_;
    bool look_direct_ = false;
    float look_x_ = 0.5f;
    float look_y_ = 0.5f;
    int walk_stage_ = 0;
    float walk_budget_ = 0;
    float walk_side_ = 0;
    CharMotor motor_;
    bool halt_ = false;
    bool stop_chasm_ = false;
    uint32_t random_ = 1;
    bool water_weapon_removed_ = false;
    bool exact_turn_ = false;
    bool monster_ = false;
};

}
