#pragma once

#include "gp/daedalus.h"
#include "gp/lens_flare.h"
#include "gp/math.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/visual_fx.h"
#include "gp/vob.h"
#include "gp/world.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr float kSoftParticleScale = 0.35f;
constexpr float kSoftParticleMin = 5.0f;
constexpr float kSoftParticleMax = 100.0f;

enum class SpriteBlend : uint8_t { Blend, Add, Multiply };

enum class ParticleShape : uint8_t { Point, Line, Box, Circle, Sphere, Mesh };
enum class ParticleDirection : uint8_t { None, Dir, Target, Mesh };
enum class ParticleOrientation : uint8_t { None, Velocity, Vob, Velocity3d };
enum class ParticleDistribution : uint8_t { Random, Uniform, Walk };

constexpr size_t kParticlePool = 10000;
constexpr float kParticleNearCut = 35.0f;

struct SpriteTexture {
    std::vector<uint32_t> frames;
};

struct ParticleDef {
    std::string name;
    float pps = 0;
    bool looping = true;
    std::string shape;
    Vec3 shape_dim;
    Vec3 offset;
    bool volume = false;
    std::string direction_mode;
    float head = 0;
    float head_variance = 0;
    float elevation = 0;
    float elevation_variance = 0;
    float velocity = 0;
    float velocity_variance = 0;
    float life = 1;
    float life_variance = 0;
    Vec3 gravity;
    uint32_t texture = 0;
    float texture_fps = 0;
    bool texture_looping = true;
    Vec3 color_start{255, 255, 255};
    Vec3 color_end{255, 255, 255};
    Vec2 size_start{10, 10};
    float size_end_scale = 1;
    float alpha_start = 255;
    float alpha_end = 255;
    SpriteBlend blend = SpriteBlend::Add;
    int32_t flock_mode = 0;
    float flock_strength = 0;
    std::vector<float> pps_keys;
    float pps_fps = 0;
    bool pps_smooth = false;
    ParticleShape shape_kind = ParticleShape::Point;
    bool shape_object = false;
    ParticleDistribution distribution = ParticleDistribution::Random;
    float walk_speed = 0;
    float radius = 0;
    std::vector<float> shape_keys;
    float shape_fps = 0;
    bool shape_smooth = false;
    bool shape_looping = false;
    ParticleDirection direction = ParticleDirection::None;
    int32_t direction_frame = 0;
    bool target_object = false;
    Vec3 target;
    Vec3 box_min;
    Vec3 box_size;
    int32_t texture_mode = 0;
    ParticleOrientation orientation = ParticleOrientation::None;
    bool quad = false;
    bool emitter_frame = false;
    float hour_start = -1;
    float hour_end = -1;
    int32_t collision = 0;
    bool one_shot = false;
    std::string create_em;
    float create_em_delay = 0;
    int32_t dependent = -1;
};

struct Emitter {
    uint32_t definition = 0;
    Transform transform;
    int32_t group = -1;
    float alpha = 1;
    int32_t vob = -1;
    bool active = true;
};

struct Decal {
    uint32_t texture = 0;
    Transform transform;
    Vec2 size{25, 25};
    Vec2 offset;
    uint8_t camera_align = 0;
    SpriteBlend blend = SpriteBlend::Blend;
    float alpha = 1;
    float animation_fps = 0;
    int32_t group = -1;
    bool daylight = true;
};

struct FlareEmitter {
    Vec3 position;
    Vec3 color{255, 255, 255};
    uint32_t fx = 0;
    int32_t group = -1;
};

struct EffectLight {
    Vec3 position;
    LightInfo light;
    int32_t group = -1;
};

struct EffectStats {
    size_t emitters = 0;
    size_t decals = 0;
    size_t missing_effects = 0;
    size_t missing_textures = 0;
    size_t fire_trees = 0;
    size_t missing_fire_trees = 0;
    size_t flares = 0;
    size_t missing_flares = 0;
};

struct EffectScene {
    std::vector<std::string> textures;
    std::vector<SpriteTexture> sprite_textures;
    std::vector<ParticleDef> definitions;
    std::vector<Emitter> emitters;
    std::vector<Decal> decals;
    std::vector<EffectLight> lights;
    std::vector<LensFlareFxDef> flare_fx;
    std::vector<std::vector<uint32_t>> flare_sprites;
    std::vector<FlareEmitter> flares;
    int32_t sun_flare = -1;
    int32_t sun_flare_rings = -1;
    int32_t sky_pfx = -1;
    uint32_t sky_pfx_trail = 0;
    uint32_t glow = 0;
    uint32_t arrow_strip = 0;
    uint32_t flash = 0;
    uint32_t burn_mark = 0;
    Vec2 sky_pfx_head{0.5f, 0.5f};
    int32_t underwater_pfx = -1;
    std::vector<std::string> groups;
    std::vector<int32_t> group_vobs;
    std::vector<MobRoutine> mob_routines;
    std::unordered_map<std::string, uint32_t> definition_names;
    std::unordered_map<std::string, uint32_t> visual_sprites;
    std::shared_ptr<const VisualFxLibrary> visual_fx;
    std::vector<LightPreset> light_presets;
    EffectStats stats;

    std::vector<uint8_t> group_states(float minutes_of_day, const std::function<int(int32_t)>& fire_state = {}) const;
};

bool load_particle_def(DaedalusVm& vm, const std::string& name, ParticleDef& def, std::string& texture_name);
bool flame_near(const EffectScene& scene, const Vec3& light, float radius, Vec3& flame);

struct FlameExtent {
    float height = 0;
    float width = 0;
};

bool is_flame_particle(const ParticleDef& def);
FlameExtent flame_extent(const ParticleDef& def);
void build_effects(const World& world, const Vfs& vfs, const DaedalusScript* particle_script, EffectScene& scene,
                   const std::vector<LensFlareFxDef>* flare_presets = nullptr,
                   const std::vector<std::string>* preload_visuals = nullptr);

struct Particle {
    Vec3 position;
    Vec3 world;
    Vec3 velocity;
    float death = 0;
    float alpha = 0;
    float alpha_velocity = 0;
    Vec2 size;
    Vec2 size_velocity;
    Vec3 color;
    Vec3 color_velocity;
    float age = 0;
};

using ParticleTrace = std::function<bool(const Vec3& from, const Vec3& to, Vec3& hit, Vec3& normal)>;

struct ParticleFrame {
    float dt = 0;
    Vec3 camera;
    float radius = 0;
    const std::vector<uint8_t>* groups = nullptr;
    Vec3 wind;
    float sky_time = 0;
    const ParticleTrace* trace = nullptr;
};

class ParticleSimulator {
public:
    explicit ParticleSimulator(const EffectScene& scene);

    void update(const ParticleFrame& frame);
    uint32_t spawn(const ParticleDef& def, const Transform& transform);
    void place(uint32_t emitter, const Transform& transform);
    ParticleDef* dynamic_definition(uint32_t emitter);
    void stop_output(uint32_t emitter);
    void release(uint32_t emitter);
    void release_when_dead(uint32_t emitter);
    void discard(uint32_t emitter);
    void set_alpha(uint32_t emitter, float alpha);
    void set_looping(uint32_t emitter, bool looping);
    void set_vob_output(int32_t vob, bool on);
    bool output_stopped(uint32_t emitter) const { return states_[emitter].stopped; }
    bool dead(uint32_t emitter) const;
    bool empty(uint32_t emitter) const { return particles_[emitter].empty(); }
    const Emitter& emitter(uint32_t index) const;
    const ParticleDef& definition(uint32_t index) const;
    const std::vector<Particle>& particles(size_t emitter) const { return particles_[emitter]; }
    const std::vector<uint32_t>& active_emitters() const { return active_; }
    size_t particle_count() const;
    float time_ms() const { return time_ms_; }

private:
    struct State {
        float local = 0;
        float pps_key = 0;
        float carry = 0;
        float shape_key = 0;
        float walk = 0;
        bool stopped = false;
        bool started = false;
        int bbox_countdown = 0;
        bool bbox_valid = false;
        float bbox_min_y = 0;
        float bbox_max_y = 0;
        float create_em_timer = 0;
        bool create_em_spawned = false;
    };

    float rand_signed();
    float rand_unit();
    int particles_this_frame(const ParticleDef& def, State& state, float dt_ms);
    float shape_scale(const ParticleDef& def, State& state, float dt_ms);
    bool in_hours(const ParticleDef& def, float sky_time) const;
    void create(size_t emitter, int count, float dt_ms);
    Vec3 shape_point(const ParticleDef& def, State& state, float& cursor, float step);
    void step(const Emitter& emitter, const ParticleDef& def, State& state, Particle& particle, float dt_ms,
              const ParticleFrame& frame, float inverse_height, float bottom);
    Vec3 world_of(const Emitter& emitter, const ParticleDef& def, const Vec3& position) const;

    struct Dynamic {
        Emitter emitter;
        ParticleDef def;
        bool used = false;
        bool released = false;
        bool remove_when_dead = false;
    };

    void check_dependent(uint32_t e, float dt_ms, bool emitting);

    void update_emitter(uint32_t e, const ParticleFrame& frame, float dt_ms);
    void clear_emitter(uint32_t e);

    const EffectScene& scene_;
    std::vector<Dynamic> dynamic_;
    std::vector<std::vector<Particle>> particles_;
    std::vector<State> states_;
    std::vector<uint32_t> active_;
    size_t pool_used_ = 0;
    uint32_t random_ = 0x9E3779B9u;
    uint32_t collision_counter_ = 0;
    float time_ms_ = 0;
};

}
