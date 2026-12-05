#pragma once

#include "gp/geometry.h"
#include "gp/math.h"
#include "gp/vob.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

class DaedalusScript;
class DaedalusVm;
class ParticleSimulator;
struct EffectScene;
struct ParticleDef;

struct VisualFxKeyDef {
    std::string name;
    std::string vis_name;
    float vis_size_scale = 0;
    float scale_duration = 0;
    float pfx_pps_value = 0;
    int32_t pfx_pps_is_smooth_chg = 0;
    int32_t pfx_pps_is_looping_chg = 0;
    float pfx_sc_time = 0;
    std::string pfx_fly_gravity;
    std::string pfx_shp_dim;
    int32_t pfx_shp_is_volume_chg = 0;
    float pfx_shp_scale_fps = 0;
    float pfx_shp_distrib_walk_speed = 0;
    std::string pfx_shp_offset_vec;
    std::string pfx_shp_distrib_type;
    std::string pfx_dir_mode;
    std::string pfx_dir_for;
    std::string pfx_dir_mode_target_for;
    std::string pfx_dir_mode_target_pos;
    float pfx_vel_avg = 0;
    float pfx_lsp_part_avg = 0;
    float pfx_vis_alpha_start = 0;
    std::string light_preset_name;
    float light_range = 0;
    std::string sfx_id;
    int32_t sfx_is_ambient = 0;
    std::string em_create_fx_id;
    float em_fly_gravity = 0;
    std::string em_self_rot_vel;
    std::string em_trj_mode;
    float em_trj_ease_vel = 0;
    int32_t em_check_collision = 0;
    float em_fx_life_span = 0;
};

struct VisualFxDef {
    std::string name;
    std::string vis_name;
    std::string vis_size;
    float vis_alpha = 0;
    std::string vis_alpha_blend_func;
    float vis_tex_ani_fps = 0;
    int32_t vis_tex_ani_is_looping = 0;
    std::string em_trj_mode;
    std::string em_trj_origin_node;
    std::string em_trj_target_node;
    float em_trj_target_range = 0;
    float em_trj_target_azi = 0;
    float em_trj_target_elev = 0;
    int32_t em_trj_num_keys = 0;
    int32_t em_trj_num_keys_var = 0;
    float em_trj_angle_elev_var = 0;
    float em_trj_angle_head_var = 0;
    float em_trj_key_dist_var = 0;
    std::string em_trj_loop_mode;
    std::string em_trj_ease_func;
    float em_trj_ease_vel = 0;
    float em_trj_dyn_update_delay = 0;
    int32_t em_trj_dyn_update_target_only = 0;
    std::string em_fx_create;
    std::string em_fx_invest_origin;
    std::string em_fx_invest_target;
    float em_fx_trigger_delay = 0;
    int32_t em_fx_created_own_trj = 0;
    std::string em_action_coll_dyn;
    std::string em_action_coll_stat;
    std::string em_fx_coll_stat;
    std::string em_fx_coll_dyn;
    std::string em_fx_coll_dyn_perc;
    std::string em_fx_coll_stat_align;
    std::string em_fx_coll_dyn_align;
    float em_fx_life_span = 0;
    int32_t em_check_collision = 0;
    int32_t em_adjust_shp_to_origin = 0;
    float em_invest_next_key_duration = 0;
    float em_fly_gravity = 0;
    std::string em_self_rot_vel;
    std::array<std::string, 5> user_string;
    std::string light_preset_name;
    std::string sfx_id;
    int32_t sfx_is_ambient = 0;
    int32_t send_assess_magic = 0;
    float secs_per_damage = 0;
    std::vector<VisualFxKeyDef> keys;
};

class VisualFxLibrary {
public:
    bool load(const DaedalusScript& script, std::string* error = nullptr);
    const VisualFxDef* find(const std::string& name) const;
    const std::vector<VisualFxDef>& definitions() const { return definitions_; }

private:
    std::vector<VisualFxDef> definitions_;
    std::unordered_map<std::string, size_t> index_;
};

struct VisualFxVob {
    int32_t actor = -1;
    bool point = false;
    Transform transform;

    static VisualFxVob of_actor(int32_t index) {
        VisualFxVob vob;
        vob.actor = index;
        return vob;
    }
    static VisualFxVob at(const Transform& where) {
        VisualFxVob vob;
        vob.point = true;
        vob.transform = where;
        return vob;
    }
    bool valid() const { return actor >= 0 || point; }
};

struct VisualFxDamage {
    int32_t victim = -1;
    int32_t inflictor = -1;
    int32_t spell_type = 0;
    int32_t spell_cat = 0;
    int32_t level = 0;
    int32_t damage_type = 0;
    float total = 0;
    std::array<int32_t, 8> per_type{};
    Vec3 hit_point;
    bool dont_kill = false;
    std::string victim_fx;
    bool send = true;
};

struct VisualFxHost {
    std::function<bool(int32_t actor, Transform& out)> actor_transform;
    std::function<bool(int32_t actor, const std::string& node, Transform& out)> actor_node;
    std::function<bool(int32_t actor, Aabb& world, Aabb& local)> actor_bounds;
    std::function<void(const Aabb& box, std::vector<int32_t>& actors)> actors_in_box;
    std::function<bool(int32_t actor)> actor_is_npc;
    std::function<bool(int32_t actor)> actor_is_monster;
    std::function<bool(int32_t actor)> actor_condition_valid;
    std::function<int32_t()> player;
    std::function<bool(const Vec3& from, const Vec3& to, Vec3& hit, Vec3& normal)> trace;
    std::function<Transform()> camera;
    std::function<bool(int32_t actor, int32_t target_types)> target_type_valid;
    std::function<int32_t(int32_t self, int32_t other, int32_t spell_type)> can_npc_collide_with_spell;
    std::function<void(const VisualFxDamage& damage)> damage;
    std::function<void(int32_t origin, int32_t inflictor, int32_t spell_type, int32_t spell_cat)> assess_magic;
    std::function<void(int32_t origin, int32_t inflictor, int32_t spell_type)> assess_stop_magic;
    std::function<void(int32_t actor, int32_t delta)> change_hitpoints;
    std::function<int32_t()> burn_ticks_per_damage_point;
    std::function<int32_t(const std::string& sfx, const Vec3& position, bool ambient)> play_sound;
    std::function<void(int32_t sound, const Vec3& position)> move_sound;
    std::function<void(int32_t sound, float volume)> sound_volume;
    std::function<void(int32_t sound)> stop_sound;
    std::function<bool(int32_t sound)> sound_playing;
};

struct VisualFxLight {
    Vec3 position;
    LightInfo light;
    bool casts_static = false;
};

struct VisualFxDecal {
    Transform transform;
    Vec2 size;
    uint32_t sprite = 0;
    uint8_t blend = 0;
    float alpha = 1;
    float fps = 0;
    bool looping = true;
    float age = 0;
};

class VisualFxSystem {
public:
    using Handle = int64_t;
    static constexpr Handle kNone = -1;

    VisualFxSystem(const VisualFxLibrary& library, const EffectScene& scene, ParticleSimulator& particles,
                   const std::vector<LightPreset>& presets);
    ~VisualFxSystem();

    VisualFxHost& host() { return host_; }
    void set_gothic1(bool on) { gothic1_ = on; }

    Handle create();
    void set_by_script(Handle effect, const std::string& name);
    Handle create_and_play(const std::string& name, const VisualFxVob& origin, const VisualFxVob& target, int32_t level,
                           float damage, int32_t damage_type, bool projectile);
    void release(Handle effect);
    bool stop_by_name(const std::string& name);

    void open(Handle effect);
    void init(Handle effect, const VisualFxVob& origin, const VisualFxVob& target, const VisualFxVob& inflictor);
    void init(Handle effect, const VisualFxVob& origin, const Vec3& target);
    void init(Handle effect, const std::vector<VisualFxVob>& vobs);
    void invest_next(Handle effect);
    void set_level(Handle effect, int32_t level, bool keep_state);
    void cast(Handle effect);
    void stop(Handle effect);
    void kill(Handle effect);
    void reset(Handle effect);

    void set_damage(Handle effect, float damage);
    void set_damage_type(Handle effect, int32_t type);
    void set_spell_type(Handle effect, int32_t type);
    void set_spell_cat(Handle effect, int32_t cat);
    void set_spell_target_types(Handle effect, int32_t types);
    void set_projectile(Handle effect, bool projectile);
    void set_sends_assess_magic(Handle effect, bool sends);
    void set_collision_candidates(Handle effect, const std::vector<int32_t>& actors);
    void set_duration(Handle effect, float seconds);
    void set_position(Handle effect, const Vec3& position);

    bool alive(Handle effect) const;
    int32_t state(Handle effect) const;
    int32_t level(Handle effect) const;
    bool finished(Handle effect) const;
    bool looping(Handle effect) const;
    bool can_be_deleted(Handle effect) const;
    int32_t target_actor(Handle effect) const;
    bool projectile(Handle effect) const;
    bool sends_assess_magic(Handle effect) const;
    std::vector<int32_t> collided(Handle effect) const;
    std::string name(Handle effect) const;

    void update(float dt);
    const std::vector<VisualFxLight>& lights() const { return lights_; }
    const std::vector<VisualFxDecal>& decals() const { return decals_; }
    size_t count() const;

    struct Effect;

private:
    Effect* get(Handle effect) const;
    Handle insert_effect(std::unique_ptr<Effect> effect);
    Handle make(const std::string& name);

    void set_by_script(Effect& fx, const std::string& name);
    void parse_strings(Effect& fx);
    void create_hierarchy(Effect& fx);
    void create_invest_fx(Effect& fx);
    void init_invest_fx(Effect& fx);
    void stop_invest_fx(Effect& fx);
    void do_open(Effect& fx);
    void do_init(Effect& fx, const VisualFxVob& origin, const VisualFxVob& target, const VisualFxVob& inflictor);
    void init_effect(Effect& fx);
    void set_visual(Effect& fx, const std::string& name);
    void apply_key(Effect& fx, const std::string& key);
    void update_by_key(Effect& fx, int32_t key);
    void do_invest_next(Effect& fx);
    void do_set_level(Effect& fx, int32_t level, bool keep_state);
    void do_cast(Effect& fx);
    void do_stop(Effect& fx);
    void do_kill(Effect& fx);
    void do_reset(Effect& fx);
    void do_collide(Effect& fx, bool remove);
    void end_effect(Effect& fx, bool remove);
    void set_collision(Effect& fx, int32_t enable);
    void set_origin(Effect& fx, const VisualFxVob& origin, bool recalc);
    void set_target(Effect& fx, const VisualFxVob& target, bool recalc);
    void set_target_position(Effect& fx, const Vec3& position, bool recalc);
    void set_inflictor(Effect& fx, const VisualFxVob& inflictor);
    void set_show_visual(Effect& fx, bool show);
    Handle create_and_cast(Effect& parent, const std::string& name, const VisualFxVob& origin,
                           const VisualFxVob& inflictor);
    Handle create_and_cast_at(Effect& parent, const std::string& name, const Transform& where);

    bool finished(const Effect& fx) const;
    bool looping(const Effect& fx) const;
    bool check_deletion(Effect& fx);
    bool check_delayed_trigger(Effect& fx);
    void on_tick(Effect& fx);
    void update_act_key(Effect& fx);
    void update_effects(Effect& fx);
    void adjust_shape_to_origin(Effect& fx);
    void do_movements(Effect& fx);
    void calc_trajectory(Effect& fx, bool target_only);
    bool vob_transform(const Effect& fx, const VisualFxVob& vob, int32_t node, Transform& out) const;
    bool origin_transform(const Effect& fx, Transform& out) const;
    void detect_collisions(Effect& fx, const Vec3& from);
    void report_static(Effect& fx, const Vec3& point, const Vec3& normal);
    bool process_collision(Effect& fx, int32_t victim, const Vec3& point, const Vec3& normal);
    void collision_response(Effect& fx, const Vec3& normal, bool use_normal);
    bool can_collide_with(const Effect& fx, int32_t actor) const;
    void start_sound(Effect& fx);
    void sync_visual(Effect& fx);
    void remove_visuals(Effect& fx);
    float rand01();

    const VisualFxLibrary& library_;
    const EffectScene& scene_;
    ParticleSimulator& particles_;
    std::unordered_map<std::string, const LightPreset*> presets_;
    VisualFxHost host_;
    std::vector<std::unique_ptr<Effect>> effects_;
    std::vector<uint32_t> generations_;
    std::vector<VisualFxLight> lights_;
    std::vector<VisualFxDecal> decals_;
    uint32_t random_ = 0x2545F491u;
    bool gothic1_ = false;
    uint64_t frame_ = 0;
    float dt_ = 0;
};

}
