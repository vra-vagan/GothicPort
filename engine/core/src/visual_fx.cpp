#include "gp/visual_fx.h"

#include "gp/daedalus.h"
#include "gp/effects.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace gp {

namespace {

bool derives_from(const DaedalusScript& script, int32_t symbol, int32_t base) {
    for (int guard = 0; symbol >= 0 && guard < 8; ++guard) {
        if (symbol == base) return true;
        symbol = script.symbols[static_cast<size_t>(symbol)].parent;
    }
    return false;
}

void read_key(DaedalusVm& vm, DaedalusInstance& instance, VisualFxKeyDef& key) {
    auto f = [&](const char* m) { return vm.get_float(instance, std::string("C_PARTICLEFXEMITKEY.") + m); };
    auto i = [&](const char* m) { return vm.get_int(instance, std::string("C_PARTICLEFXEMITKEY.") + m); };
    auto s = [&](const char* m) { return vm.get_string(instance, std::string("C_PARTICLEFXEMITKEY.") + m); };
    key.vis_name = s("VISNAME_S");
    key.vis_size_scale = f("VISSIZESCALE");
    key.scale_duration = f("SCALEDURATION");
    key.pfx_pps_value = f("PFX_PPSVALUE");
    key.pfx_pps_is_smooth_chg = i("PFX_PPSISSMOOTHCHG");
    key.pfx_pps_is_looping_chg = i("PFX_PPSISLOOPINGCHG");
    key.pfx_sc_time = f("PFX_SCTIME");
    key.pfx_fly_gravity = s("PFX_FLYGRAVITY_S");
    key.pfx_shp_dim = s("PFX_SHPDIM_S");
    key.pfx_shp_is_volume_chg = i("PFX_SHPISVOLUMECHG");
    key.pfx_shp_scale_fps = f("PFX_SHPSCALEFPS");
    key.pfx_shp_distrib_walk_speed = f("PFX_SHPDISTRIBWALKSPEED");
    key.pfx_shp_offset_vec = s("PFX_SHPOFFSETVEC_S");
    key.pfx_shp_distrib_type = s("PFX_SHPDISTRIBTYPE_S");
    key.pfx_dir_mode = s("PFX_DIRMODE_S");
    key.pfx_dir_for = s("PFX_DIRFOR_S");
    key.pfx_dir_mode_target_for = s("PFX_DIRMODETARGETFOR_S");
    key.pfx_dir_mode_target_pos = s("PFX_DIRMODETARGETPOS_S");
    key.pfx_vel_avg = f("PFX_VELAVG");
    key.pfx_lsp_part_avg = f("PFX_LSPPARTAVG");
    key.pfx_vis_alpha_start = f("PFX_VISALPHASTART");
    key.light_preset_name = s("LIGHTPRESETNAME");
    key.light_range = f("LIGHTRANGE");
    key.sfx_id = s("SFXID");
    key.sfx_is_ambient = i("SFXISAMBIENT");
    key.em_create_fx_id = s("EMCREATEFXID");
    key.em_fly_gravity = f("EMFLYGRAVITY");
    key.em_self_rot_vel = s("EMSELFROTVEL_S");
    key.em_trj_mode = s("EMTRJMODE_S");
    key.em_trj_ease_vel = f("EMTRJEASEVEL");
    key.em_check_collision = i("EMCHECKCOLLISION");
    key.em_fx_life_span = f("EMFXLIFESPAN");
}

void read_fx(DaedalusVm& vm, DaedalusInstance& instance, VisualFxDef& fx) {
    auto f = [&](const char* m) { return vm.get_float(instance, std::string("CFX_BASE.") + m); };
    auto i = [&](const char* m) { return vm.get_int(instance, std::string("CFX_BASE.") + m); };
    auto s = [&](const char* m, uint32_t index = 0) { return vm.get_string(instance, std::string("CFX_BASE.") + m, index); };
    fx.vis_name = s("VISNAME_S");
    fx.vis_size = s("VISSIZE_S");
    fx.vis_alpha = f("VISALPHA");
    fx.vis_alpha_blend_func = s("VISALPHABLENDFUNC_S");
    fx.vis_tex_ani_fps = f("VISTEXANIFPS");
    fx.vis_tex_ani_is_looping = i("VISTEXANIISLOOPING");
    fx.em_trj_mode = s("EMTRJMODE_S");
    fx.em_trj_origin_node = s("EMTRJORIGINNODE");
    fx.em_trj_target_node = s("EMTRJTARGETNODE");
    fx.em_trj_target_range = f("EMTRJTARGETRANGE");
    fx.em_trj_target_azi = f("EMTRJTARGETAZI");
    fx.em_trj_target_elev = f("EMTRJTARGETELEV");
    fx.em_trj_num_keys = i("EMTRJNUMKEYS");
    fx.em_trj_num_keys_var = i("EMTRJNUMKEYSVAR");
    fx.em_trj_angle_elev_var = f("EMTRJANGLEELEVVAR");
    fx.em_trj_angle_head_var = f("EMTRJANGLEHEADVAR");
    fx.em_trj_key_dist_var = f("EMTRJKEYDISTVAR");
    fx.em_trj_loop_mode = s("EMTRJLOOPMODE_S");
    fx.em_trj_ease_func = s("EMTRJEASEFUNC_S");
    fx.em_trj_ease_vel = f("EMTRJEASEVEL");
    fx.em_trj_dyn_update_delay = f("EMTRJDYNUPDATEDELAY");
    fx.em_trj_dyn_update_target_only = i("EMTRJDYNUPDATETARGETONLY");
    fx.em_fx_create = s("EMFXCREATE_S");
    fx.em_fx_invest_origin = s("EMFXINVESTORIGIN_S");
    fx.em_fx_invest_target = s("EMFXINVESTTARGET_S");
    fx.em_fx_trigger_delay = f("EMFXTRIGGERDELAY");
    fx.em_fx_created_own_trj = i("EMFXCREATEDOWNTRJ");
    fx.em_action_coll_dyn = s("EMACTIONCOLLDYN_S");
    fx.em_action_coll_stat = s("EMACTIONCOLLSTAT_S");
    fx.em_fx_coll_stat = s("EMFXCOLLSTAT_S");
    fx.em_fx_coll_dyn = s("EMFXCOLLDYN_S");
    fx.em_fx_coll_dyn_perc = s("EMFXCOLLDYNPERC_S");
    fx.em_fx_coll_stat_align = s("EMFXCOLLSTATALIGN_S");
    fx.em_fx_coll_dyn_align = s("EMFXCOLLDYNALIGN_S");
    fx.em_fx_life_span = f("EMFXLIFESPAN");
    fx.em_check_collision = i("EMCHECKCOLLISION");
    fx.em_adjust_shp_to_origin = i("EMADJUSTSHPTOORIGIN");
    fx.em_invest_next_key_duration = f("EMINVESTNEXTKEYDURATION");
    fx.em_fly_gravity = f("EMFLYGRAVITY");
    fx.em_self_rot_vel = s("EMSELFROTVEL_S");
    for (uint32_t k = 0; k < fx.user_string.size(); ++k) fx.user_string[k] = s("USERSTRING", k);
    fx.light_preset_name = s("LIGHTPRESETNAME");
    fx.sfx_id = s("SFXID");
    fx.sfx_is_ambient = i("SFXISAMBIENT");
    fx.send_assess_magic = i("SENDASSESSMAGIC");
    fx.secs_per_damage = f("SECSPERDAMAGE");
}

}

bool VisualFxLibrary::load(const DaedalusScript& script, std::string* error) {
    definitions_.clear();
    index_.clear();
    const int32_t fx_class = script.index_of("CFX_BASE");
    const int32_t key_class = script.index_of("C_PARTICLEFXEMITKEY");
    if (fx_class < 0 || key_class < 0) {
        if (error) *error = "no CFX_BASE or C_PARTICLEFXEMITKEY class";
        return false;
    }
    DaedalusVm vm(script);
    std::vector<std::pair<std::string, VisualFxKeyDef>> keys;
    for (size_t symbol = 0; symbol < script.symbols.size(); ++symbol) {
        const DaedalusSymbol& entry = script.symbols[symbol];
        if (entry.type != DaedalusType::Instance) continue;
        const int32_t index = static_cast<int32_t>(symbol);
        const bool is_fx = derives_from(script, entry.parent, fx_class);
        const bool is_key = !is_fx && derives_from(script, entry.parent, key_class);
        if (!is_fx && !is_key) continue;
        DaedalusInstance* instance = vm.init_instance(static_cast<uint32_t>(index), nullptr, [&](DaedalusInstance& fresh) {
            if (is_fx) {
                vm.set_float(fresh, "CFX_BASE.VISALPHA", 1.0f);
                vm.set_string(fresh, "CFX_BASE.VISALPHABLENDFUNC_S", "ADD");
                vm.set_float(fresh, "CFX_BASE.EMTRJTARGETRANGE", 5.0f);
                vm.set_int(fresh, "CFX_BASE.EMTRJNUMKEYS", 1);
                vm.set_float(fresh, "CFX_BASE.EMTRJDYNUPDATEDELAY", 0.1f);
                vm.set_float(fresh, "CFX_BASE.EMFXLIFESPAN", -1.0f);
                vm.set_float(fresh, "CFX_BASE.SECSPERDAMAGE", -1.0f);
            } else {
                vm.set_float(fresh, "C_PARTICLEFXEMITKEY.SCALEDURATION", 1.0f);
            }
        });
        if (!instance) continue;
        const std::string name = to_upper_ascii(entry.name);
        if (is_fx) {
            VisualFxDef fx;
            fx.name = name;
            read_fx(vm, *instance, fx);
            index_.emplace(name, definitions_.size());
            definitions_.push_back(std::move(fx));
        } else {
            VisualFxKeyDef key;
            key.name = name;
            read_key(vm, *instance, key);
            keys.emplace_back(name, std::move(key));
        }
    }
    for (auto& [name, key] : keys) {
        const size_t split = name.rfind("_KEY_");
        if (split == std::string::npos) continue;
        const auto it = index_.find(name.substr(0, split));
        if (it == index_.end()) continue;
        key.name = name.substr(split + 5);
        definitions_[it->second].keys.push_back(std::move(key));
    }
    return true;
}

const VisualFxDef* VisualFxLibrary::find(const std::string& name) const {
    const auto it = index_.find(to_upper_ascii(name));
    return it == index_.end() ? nullptr : &definitions_[it->second];
}

}

namespace gp {

namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kDegrees = kPi / 180.0f;
constexpr int32_t kMaxLevel = 20;
constexpr float kFadeSeconds = 2.0f;
constexpr float kSleepDistance = 6000.0f;
constexpr float kSleepDelay = 5.0f;
constexpr float kProjectileReach = 50.0f;
constexpr float kDecalAhead = 50.0f;
constexpr float kDecalLift = 10.0f;
constexpr float kCameraFallback = 300.0f;
constexpr float kFollowPull = 0.6f;
constexpr int kFollowRing = 10;

constexpr uint32_t kTrjFixed = 0x1;
constexpr uint32_t kTrjTarget = 0x2;
constexpr uint32_t kTrjLine = 0x4;
constexpr uint32_t kTrjSpline = 0x8;
constexpr uint32_t kTrjRandom = 0x10;
constexpr uint32_t kTrjFollow = 0x40;
constexpr uint32_t kTrjMissile = 0x80;

constexpr uint32_t kCollCollide = 0x1;
constexpr uint32_t kCollBounce = 0x2;
constexpr uint32_t kCollCreate = 0x4;
constexpr uint32_t kCollCreateOnce = 0x8;
constexpr uint32_t kCollCreateQuad = 0x20;

constexpr int32_t kDamageFire = 8;

enum State : int32_t { kCreated, kOpened, kInitialised, kInvesting, kCast, kStopped, kCollided };
enum class Visual : uint8_t { None, Particles, Decal, Unsupported };

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 mul(const Vec3& a, float k) { return Vec3{a.x * k, a.y * k, a.z * k}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }
bool zero(const Vec3& a) { return a.x == 0 && a.y == 0 && a.z == 0; }
bool same(const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

Vec3 normalise(const Vec3& a) {
    const float l = length(a);
    return l > 0 ? mul(a, 1.0f / l) : a;
}

float length_approx(const Vec3& v) {
    float a = std::abs(v.x), b = std::abs(v.y), c = std::abs(v.z);
    if (a < b) std::swap(a, b);
    if (a < c) std::swap(a, c);
    return a - a / 16.0f + (b + c) * (0.25f + 0.125f);
}

Vec3 column(const Transform& t, int c) { return Vec3{t.rotation[c], t.rotation[3 + c], t.rotation[6 + c]}; }

void set_column(Transform& t, int c, const Vec3& v) {
    t.rotation[c] = v.x;
    t.rotation[3 + c] = v.y;
    t.rotation[6 + c] = v.z;
}

Transform pose_of_heading(const Vec3& position, const Vec3& heading) {
    Transform out;
    const Vec3 axes[] = {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}};
    Vec3 up;
    bool found = false;
    for (const Vec3& axis : axes) {
        up = sub(axis, mul(heading, dot(heading, axis)));
        if (length(up) >= 1e-6f) {
            found = true;
            break;
        }
    }
    if (!found) return out;
    up = normalise(up);
    const Vec3 right = normalise(cross(up, heading));
    set_column(out, 0, right);
    set_column(out, 1, up);
    set_column(out, 2, heading);
    out.position = position;
    return out;
}

Vec3 sphere_point(const Transform& base, bool negate_at, float radius, float azimuth, float elevation) {
    const Vec3 c = base.position;
    Vec3 a = column(base, 2);
    if (negate_at) a = mul(a, -1.0f);
    if (std::abs(a.y) != 1.0f) a.y = 0;
    Vec3 r = column(base, 0);
    r.y = 0;
    a = normalise(a);
    r = normalise(r);
    Vec3 p1 = add(c, add(mul(r, radius * std::sin(azimuth)), mul(a, radius * std::cos(azimuth))));
    p1.y = c.y;
    const Vec3 h = normalise(sub(p1, c));
    const Vec3 y{0, 1, 0};
    const Vec3 u = normalise(sub(y, mul(h, dot(y, h))));
    return add(c, add(mul(u, radius * std::sin(elevation)), mul(h, radius * std::cos(elevation))));
}

Vec3 parse_vector(const std::string& text) {
    std::istringstream in(text);
    Vec3 v;
    in >> v.x;
    in >> v.y;
    in >> v.z;
    if (!in) {
        std::istringstream again(text);
        float values[3] = {0, 0, 0};
        for (float& value : values) {
            if (!(again >> value)) break;
        }
        v = Vec3{values[0], values[1], values[2]};
    }
    return v;
}

bool contains(const std::string& text, const char* word) { return text.find(word) != std::string::npos; }

float first_number(const std::string& text) { return static_cast<float>(std::atof(text.c_str())); }

uint32_t parse_trajectory(const std::string& raw, bool key, float roll) {
    const std::string text = to_upper_ascii(raw);
    uint32_t mode = 0;
    if (contains(text, "FIXED")) mode |= kTrjFixed;
    if (contains(text, "TARGET")) mode |= kTrjTarget;
    if (key) {
        if (contains(text, "LINE")) mode |= kTrjLine;
        if (contains(text, "SPLINE")) mode |= kTrjSpline;
    } else if (contains(text, "SPLINE")) {
        mode |= kTrjSpline;
    } else if (contains(text, "LINE")) {
        mode |= kTrjLine;
    }
    if (contains(text, "RANDOM")) mode |= kTrjRandom;
    if (contains(text, "FOLLOW")) mode |= kTrjFollow;
    if (contains(text, "MISSILE")) mode |= roll > 0.7f ? kTrjMissile : kTrjTarget;
    return mode;
}

SpriteBlend blend_of(const std::string& name) {
    const std::string upper = to_upper_ascii(name);
    if (upper == "ADD") return SpriteBlend::Add;
    if (upper == "MUL" || upper == "MUL2") return SpriteBlend::Multiply;
    return SpriteBlend::Blend;
}

float ease_curve(float t) { return (std::sin(t * kPi - kPi * 0.5f) + 1.0f) * 0.5f; }

Transform rotate_local(const Transform& t, int axis, float radians) {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    std::array<float, 9> r{1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (axis == 0) r = {1, 0, 0, 0, c, -s, 0, s, c};
    if (axis == 1) r = {c, 0, s, 0, 1, 0, -s, 0, c};
    if (axis == 2) r = {c, -s, 0, s, c, 0, 0, 0, 1};
    Transform out = t;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out.rotation[i * 3 + j] = t.rotation[i * 3] * r[j] + t.rotation[i * 3 + 1] * r[3 + j] + t.rotation[i * 3 + 2] * r[6 + j];
        }
    }
    return out;
}

bool segment_hits_box(const Vec3& from, const Vec3& to, const Aabb& box, Vec3& point) {
    float t0 = 0;
    float t1 = 1;
    const float o[3] = {from.x, from.y, from.z};
    const float d[3] = {to.x - from.x, to.y - from.y, to.z - from.z};
    const float lo[3] = {box.min.x, box.min.y, box.min.z};
    const float hi[3] = {box.max.x, box.max.y, box.max.z};
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-6f) {
            if (o[i] < lo[i] || o[i] > hi[i]) return false;
            continue;
        }
        float a = (lo[i] - o[i]) / d[i];
        float b = (hi[i] - o[i]) / d[i];
        if (a > b) std::swap(a, b);
        t0 = std::max(t0, a);
        t1 = std::min(t1, b);
        if (t0 > t1) return false;
    }
    point = add(from, mul(sub(to, from), t0));
    return true;
}

bool inside(const Aabb& box, const Vec3& p) {
    return p.x >= box.min.x && p.x <= box.max.x && p.y >= box.min.y && p.y <= box.max.y && p.z >= box.min.z &&
           p.z <= box.max.z;
}

struct SplineSegment {
    Vec3 a, b, c, d;
    float t1 = 0;
    float t2 = 1;
};

const float kGaussNodes[5] = {0.0469101f, 0.2307653f, 0.5f, 0.7692347f, 0.9530899f};
const float kGaussWeights[5] = {0.1184634f, 0.2393143f, 0.2844444f, 0.2393143f, 0.1184634f};

bool projectile_spell(int32_t type) {
    static const int32_t list[] = {2, 4, 6, 19, 20, 23, 24, 26, 29, 30, 33, 34, 36, 43, 71, 72, 73, 75, 85, 86};
    if (std::find(std::begin(list), std::end(list), type) != std::end(list)) return true;
    return (type >= 60 && type <= 69) || (type >= 77 && type <= 82) || (type >= 89 && type <= 99);
}

bool marked_projectile_spell(int32_t type) {
    static const int32_t list[] = {2, 6, 19, 20, 23, 26, 30, 33, 34, 36, 43, 71, 72, 73, 80, 81, 82, 86};
    return std::find(std::begin(list), std::end(list), type) != std::end(list);
}

}

namespace {

Transform spline_at(const std::vector<SplineSegment>& spline, float t) {
    const SplineSegment* seg = &spline.front();
    float u = 0;
    if (t <= spline.front().t1) {
        u = 0;
    } else if (t >= spline.back().t2) {
        seg = &spline.back();
        u = 1;
    } else {
        for (const SplineSegment& s : spline) {
            if (t <= s.t2) {
                seg = &s;
                u = (t - s.t1) / (s.t2 - s.t1);
                break;
            }
        }
    }
    const Vec3 p = add(add(seg->a, mul(seg->b, u)), add(mul(seg->c, u * u), mul(seg->d, u * u * u)));
    Vec3 h = add(add(seg->b, mul(seg->c, 2.0f * u)), mul(seg->d, 3.0f * u * u));
    if (!zero(h)) h = normalise(h);
    return pose_of_heading(p, h);
}

Transform line_at(const std::vector<Transform>& keys, float total, float dist, int32_t& key_index) {
    if (keys.empty()) return Transform{};
    if (dist >= total) {
        Transform t;
        t.position = keys.back().position;
        return t;
    }
    float before = 0;
    for (size_t i = 1; i < keys.size(); ++i) {
        const Vec3 d = sub(keys[i].position, keys[i - 1].position);
        const float l = length(d);
        if (before + l >= dist) {
            const Vec3 n = normalise(d);
            key_index = static_cast<int32_t>(i - 1);
            return pose_of_heading(add(keys[i - 1].position, mul(n, dist - before)), n);
        }
        before += l;
    }
    Transform t;
    t.position = keys.back().position;
    return t;
}

}

struct VisualFxSystem::Effect {
    VisualFxDef def;
    std::string name;
    Handle self = kNone;
    Handle root = kNone;
    Handle parent = kNone;
    std::vector<Handle> fx_list;
    std::vector<Handle> child_list;
    Handle origin_invest = kNone;
    Handle target_invest = kNone;

    uint32_t trj_mode = kTrjFixed;
    uint32_t trj_mode_at_calc = 0;
    int32_t loop_mode = 0;
    int32_t ease_func = 0;
    uint32_t coll_stat = 0;
    uint32_t coll_dyn = 0;
    Vec3 self_rot;
    Vec3 base_size;
    Vec3 size_at_key;
    Vec3 size;
    Vec3 target_size;

    int32_t state = kCreated;
    bool collided_flag = false;
    bool show_flag = false;
    bool child = false;
    bool ended = false;
    bool init_done = false;
    bool killed = false;
    bool origin_invest_init = false;
    bool target_invest_init = false;
    bool invest_stopped = false;
    bool deleted = false;
    int32_t level = 1;
    int32_t queued_level = -1;
    int32_t coll_counter = 0;

    float damage = 0;
    int32_t damage_type = 1;
    int32_t spell_type = 0;
    int32_t spell_cat = 0;
    int32_t target_types = 1;
    bool projectile = false;
    bool projectile_class = false;
    float sleep = -1;
    bool sleeping = false;

    VisualFxVob origin;
    VisualFxVob target;
    VisualFxVob inflictor;
    bool origin_node = false;
    bool target_node = false;
    Vec3 target_pos;
    std::vector<VisualFxVob> vob_list;

    int32_t act_key = -1;
    int32_t last_key = -1;
    std::vector<int32_t> key_sounds;

    float invest_timer = 0;
    float lifespan_timer = 0;
    float fade_timer = 0;
    float trigger_timer = 0;
    float trj_timer = 0;
    float damage_timer = 0;

    bool has_light = false;
    bool light_in_world = false;
    bool light_casts_static = false;
    LightInfo light;
    float light_base = 0;
    float light_range = 0;

    std::string sfx;
    int32_t sound = -1;

    Visual visual = Visual::None;
    std::string visual_name;
    uint32_t emitter = UINT32_MAX;
    float pfx_pps = 0;
    Vec2 pfx_size_start;
    uint32_t decal_sprite = 0;
    float alpha = 1;
    bool alpha_enabled = false;
    bool show_visual = true;
    float age = 0;

    bool in_world = false;
    Transform transform;
    Vec3 last_pos;
    Vec3 move_dir;

    std::vector<Transform> keys;
    std::vector<SplineSegment> spline;
    float spline_start = 0;
    float spline_end = 0;
    Transform result;
    float length = 0;
    int32_t key_index = 0;
    float dist = 0;
    float ease_param = 0;
    float dir_sign = 1;
    std::array<Vec3, kFollowRing> follow_ring{};
    int32_t follow_index = -1;
    bool follow_hit = false;

    bool static_detection = false;
    bool dynamic_detection = false;
    std::vector<int32_t> candidates;
    std::vector<int32_t> collided;
    std::vector<int32_t> ignore;
    std::vector<int32_t> touching;
};

VisualFxSystem::VisualFxSystem(const VisualFxLibrary& library, const EffectScene& scene, ParticleSimulator& particles,
                               const std::vector<LightPreset>& presets)
    : library_(library), scene_(scene), particles_(particles) {
    for (const LightPreset& preset : presets) presets_.emplace(preset.name, &preset);
}

VisualFxSystem::~VisualFxSystem() {
    for (auto& fx : effects_) {
        if (fx) remove_visuals(*fx);
    }
}

float VisualFxSystem::rand01() {
    random_ = random_ * 214013u + 2531011u;
    return float((random_ >> 16) & 0x7FFF) / 32767.0f;
}

VisualFxSystem::Effect* VisualFxSystem::get(Handle effect) const {
    if (effect < 0) return nullptr;
    const auto slot = static_cast<size_t>(effect & 0xFFFFFFFF);
    const auto generation = static_cast<uint32_t>(effect >> 32);
    if (slot >= effects_.size() || !effects_[slot] || generations_[slot] != generation) return nullptr;
    return effects_[slot].get();
}

VisualFxSystem::Handle VisualFxSystem::insert_effect(std::unique_ptr<Effect> effect) {
    size_t slot = 0;
    while (slot < effects_.size() && effects_[slot]) ++slot;
    if (slot == effects_.size()) {
        effects_.emplace_back();
        generations_.push_back(0);
    }
    ++generations_[slot];
    const Handle handle = static_cast<Handle>(slot) | (static_cast<Handle>(generations_[slot]) << 32);
    effect->self = handle;
    effect->root = handle;
    effect->parent = handle;
    effects_[slot] = std::move(effect);
    return handle;
}

size_t VisualFxSystem::count() const {
    size_t n = 0;
    for (const auto& fx : effects_) n += fx != nullptr;
    return n;
}

VisualFxSystem::Handle VisualFxSystem::make(const std::string& name) {
    auto fx = std::make_unique<Effect>();
    fx->def.em_trj_target_range = 5.0f;
    fx->def.em_trj_num_keys = 1;
    fx->def.em_trj_dyn_update_delay = 0.1f;
    fx->def.em_fx_life_span = -1.0f;
    fx->def.secs_per_damage = -1.0f;
    fx->def.vis_alpha = 1.0f;
    fx->def.vis_alpha_blend_func = "ADD";
    (void)name;
    return insert_effect(std::move(fx));
}

void VisualFxSystem::parse_strings(Effect& fx) {
    VisualFxDef& d = fx.def;
    fx.trj_mode = parse_trajectory(d.em_trj_mode, false, rand01());
    const std::string loop = to_upper_ascii(d.em_trj_loop_mode);
    fx.loop_mode = contains(loop, "RESTART") ? 1 : contains(loop, "PINGPONG_ONCE") ? 4 : contains(loop, "PINGPONG") ? 2 : contains(loop, "HALT") ? 3 : 0;
    const std::string ease = to_upper_ascii(d.em_trj_ease_func);
    if (contains(ease, "LINEAR")) {
        fx.ease_func = 0;
    } else if (contains(ease, "SINE")) {
        fx.ease_func = 1;
    } else if (contains(ease, "EXP")) {
        fx.ease_func = 2;
    }
    const std::string stat = to_upper_ascii(d.em_action_coll_stat);
    if (contains(stat, "BOUNCE")) fx.coll_stat = kCollBounce;
    if (contains(stat, "CREATE")) fx.coll_stat |= kCollCreate;
    if (contains(stat, "COLLIDE")) fx.coll_stat |= kCollCollide;
    if (contains(stat, "CREATEQUAD")) fx.coll_stat |= kCollCreateQuad;
    const std::string dyn = to_upper_ascii(d.em_action_coll_dyn);
    if (contains(dyn, "BOUNCE")) fx.coll_dyn = kCollBounce;
    if (contains(dyn, "CREATEONCE")) {
        fx.coll_dyn |= kCollCreateOnce;
    } else if (contains(dyn, "CREATE")) {
        fx.coll_dyn |= kCollCreate;
    }
    if (contains(dyn, "COLLIDE")) fx.coll_dyn |= kCollCollide;
    d.em_fx_coll_stat = to_upper_ascii(d.em_fx_coll_stat);
    d.em_fx_coll_dyn = to_upper_ascii(d.em_fx_coll_dyn);
    d.em_fx_coll_dyn_perc = to_upper_ascii(d.em_fx_coll_dyn_perc);
    d.em_fx_coll_stat_align = to_upper_ascii(d.em_fx_coll_stat_align);
    d.em_fx_coll_dyn_align = to_upper_ascii(d.em_fx_coll_dyn_align);
    fx.self_rot = parse_vector(d.em_self_rot_vel);
    fx.base_size = parse_vector(d.vis_size);
    fx.size_at_key = fx.base_size;
    fx.size = fx.base_size;
}

void VisualFxSystem::set_by_script(Effect& fx, const std::string& raw) {
    const std::string name = to_upper_ascii(raw);
    const VisualFxDef* def = library_.find(name);
    fx.name = name;
    if (!def) return;
    std::vector<VisualFxKeyDef> keys;
    const char* fixed[] = {"OPEN", "INIT", "CAST", "STOP"};
    auto find_key = [&](const std::string& key) -> const VisualFxKeyDef* {
        for (const VisualFxKeyDef& k : def->keys) {
            if (k.name == key) return &k;
        }
        return nullptr;
    };
    for (const char* key : fixed) {
        if (const VisualFxKeyDef* k = find_key(key)) keys.push_back(*k);
    }
    for (int i = 1;; ++i) {
        const VisualFxKeyDef* k = find_key("INVEST_" + std::to_string(i));
        if (!k) break;
        keys.push_back(*k);
    }
    if (const VisualFxKeyDef* k = find_key("COLLIDE")) keys.push_back(*k);
    const float range = fx.def.em_trj_target_range;
    fx.def = *def;
    (void)range;
    fx.def.keys = std::move(keys);
    parse_strings(fx);
    if (!fx.def.light_preset_name.empty()) {
        const auto preset = presets_.find(to_upper_ascii(fx.def.light_preset_name));
        fx.has_light = true;
        const std::string name = to_upper_ascii(fx.def.light_preset_name);
        fx.light_casts_static = name == "AURA" || name == "JUSTWHITE";
        if (preset != presets_.end()) fx.light = preset->second->light;
        fx.light_base = fx.light.range;
        fx.light_range = fx.light.range;
    }
    fx.sfx = fx.def.sfx_id;
    fx.key_sounds.assign(fx.def.keys.size(), -1);
    create_hierarchy(fx);
    create_invest_fx(fx);
}

VisualFxSystem::Handle VisualFxSystem::create() { return make(std::string()); }

void VisualFxSystem::set_by_script(Handle effect, const std::string& name) {
    if (Effect* fx = get(effect)) set_by_script(*fx, name);
}

void VisualFxSystem::create_hierarchy(Effect& fx) {
    if (fx.def.em_fx_create.empty() || !library_.find(fx.def.em_fx_create)) return;
    const Handle child_handle = make(fx.def.em_fx_create);
    Effect& c = *get(child_handle);
    c.root = fx.root;
    c.spell_type = fx.spell_type;
    c.spell_cat = fx.spell_cat;
    c.damage = fx.damage;
    c.damage_type = fx.damage_type;
    do_set_level(c, fx.level, false);
    c.inflictor = fx.inflictor;
    const std::string name = fx.def.em_fx_create;
    const bool own = fx.def.em_fx_created_own_trj != 0;
    if (!own) {
        c.child = true;
        c.parent = fx.parent;
        set_by_script(c, name);
        Effect* owner = get(get(child_handle)->parent);
        if (owner) owner->child_list.push_back(child_handle);
    } else {
        c.parent = child_handle;
        set_by_script(c, name);
        Effect& again = *get(child_handle);
        again.parent = again.root;
        if (Effect* root = get(again.root)) root->fx_list.push_back(child_handle);
    }
}

void VisualFxSystem::create_invest_fx(Effect& fx) {
    const Handle self = fx.self;
    if (fx.origin_invest == kNone && !fx.def.em_fx_invest_origin.empty() && library_.find(fx.def.em_fx_invest_origin)) {
        const std::string name = fx.def.em_fx_invest_origin;
        const Handle h = make(name);
        set_by_script(*get(h), name);
        get(self)->origin_invest = h;
    }
    Effect& again = *get(self);
    if (again.target_invest == kNone && !again.def.em_fx_invest_target.empty() && library_.find(again.def.em_fx_invest_target)) {
        const std::string name = again.def.em_fx_invest_target;
        const Handle h = make(name);
        set_by_script(*get(h), name);
        get(self)->target_invest = h;
    }
}

void VisualFxSystem::init_invest_fx(Effect& fx) {
    auto inherit = [&](Effect& e) {
        e.damage = fx.damage;
        e.damage_type = fx.damage_type;
        e.spell_type = fx.spell_type;
        e.spell_cat = fx.spell_cat;
    };
    if (Effect* o = get(fx.origin_invest); o && !fx.origin_invest_init) {
        fx.origin_invest_init = true;
        inherit(*o);
        do_init(*o, fx.origin, fx.target, fx.inflictor);
    }
    if (Effect* t = get(fx.target_invest); t && !fx.target_invest_init && fx.target.valid()) {
        fx.target_invest_init = true;
        inherit(*t);
        do_init(*t, fx.target, fx.origin, fx.origin);
    }
}

void VisualFxSystem::stop_invest_fx(Effect& fx) {
    if (fx.invest_stopped || fx.state <= kInitialised) return;
    fx.invest_stopped = true;
    if (Effect* o = get(fx.origin_invest)) do_stop(*o);
    if (Effect* t = get(fx.target_invest)) do_stop(*t);
    fx.origin_invest = kNone;
    fx.target_invest = kNone;
}

template <typename F>
void for_lists(VisualFxSystem& system, std::vector<VisualFxSystem::Handle> first, std::vector<VisualFxSystem::Handle> second,
               F&& f) {
    (void)system;
    for (auto h : first) f(h);
    for (auto h : second) f(h);
}

void VisualFxSystem::apply_key(Effect& fx, const std::string& key) {
    const std::string wanted = "_KEY_" + key;
    for (size_t i = 0; i < fx.def.keys.size(); ++i) {
        const std::string full = fx.name + "_KEY_" + fx.def.keys[i].name;
        if (full.find(wanted) == std::string::npos) continue;
        fx.act_key = static_cast<int32_t>(i);
        update_by_key(fx, static_cast<int32_t>(i));
        return;
    }
}

void VisualFxSystem::do_open(Effect& fx) {
    if (fx.state >= kOpened) return;
    const Handle self = fx.self;
    init_effect(fx);
    apply_key(*get(self), "OPEN");
    Effect& e = *get(self);
    for_lists(*this, e.fx_list, e.child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_open(*c);
    });
    get(self)->state = std::max(get(self)->state, int32_t(kOpened));
}

void VisualFxSystem::set_origin(Effect& fx, const VisualFxVob& origin, bool recalc) {
    fx.origin = origin;
    if (recalc) calc_trajectory(fx, false);
    for_lists(*this, fx.fx_list, fx.child_list, [&](Handle h) {
        if (Effect* c = get(h)) set_origin(*c, origin, true);
    });
}

void VisualFxSystem::set_target(Effect& fx, const VisualFxVob& target, bool recalc) {
    fx.target = target;
    if (target.valid()) {
        Transform t;
        if (vob_transform(fx, target, -1, t)) fx.target_pos = t.position;
        Transform node;
        fx.target_node = target.actor >= 0 && !fx.def.em_trj_target_node.empty() && host_.actor_node &&
                         host_.actor_node(target.actor, to_upper_ascii(fx.def.em_trj_target_node), node);
    }
    if (recalc) calc_trajectory(fx, false);
    for_lists(*this, fx.fx_list, fx.child_list, [&](Handle h) {
        if (Effect* c = get(h)) set_target(*c, target, true);
    });
}

void VisualFxSystem::set_target_position(Effect& fx, const Vec3& position, bool recalc) {
    fx.target_pos = position;
    fx.target = VisualFxVob{};
    if (recalc) calc_trajectory(fx, false);
    for_lists(*this, fx.fx_list, fx.child_list, [&](Handle h) {
        if (Effect* c = get(h)) set_target_position(*c, position, true);
    });
}

void VisualFxSystem::set_inflictor(Effect& fx, const VisualFxVob& inflictor) {
    fx.inflictor = inflictor;
    for_lists(*this, fx.fx_list, fx.child_list, [&](Handle h) {
        if (Effect* c = get(h)) set_inflictor(*c, inflictor);
    });
}

void VisualFxSystem::do_init(Effect& fx, const VisualFxVob& origin, const VisualFxVob& target, const VisualFxVob& inflictor) {
    if (fx.state > kInvesting) return;
    const Handle self = fx.self;
    const bool reinit = fx.state > kOpened;
    if (reinit && fx.target_invest != kNone) {
        if (Effect* t = get(fx.target_invest)) do_stop(*t);
        fx.target_invest = kNone;
        create_invest_fx(fx);
    }
    Effect* e = get(self);
    set_origin(*e, origin, false);
    set_target(*get(self), target, false);
    set_inflictor(*get(self), inflictor.valid() ? inflictor : origin);
    e = get(self);
    Transform node;
    e->origin_node = origin.actor >= 0 && !e->def.em_trj_origin_node.empty() && host_.actor_node &&
                     host_.actor_node(origin.actor, to_upper_ascii(e->def.em_trj_origin_node), node);
    e->target_node = target.actor >= 0 && !e->def.em_trj_target_node.empty() && host_.actor_node &&
                     host_.actor_node(target.actor, to_upper_ascii(e->def.em_trj_target_node), node);
    init_effect(*e);
    e = get(self);
    if (!e->origin.valid()) set_origin(*e, VisualFxVob::at(e->transform), true);
    e = get(self);
    if (!reinit) {
        apply_key(*e, "INIT");
        e = get(self);
        if (e->def.em_fx_trigger_delay <= e->trigger_timer) start_sound(*e);
        e->level = 1;
        e->state = kInitialised;
    }
    if (!e->child) {
        calc_trajectory(*e, false);
        if (e->trj_mode_at_calc & kTrjSpline) {
            e->transform = e->spline.empty() ? Transform{} : spline_at(e->spline, e->spline_start);
        } else if (!e->keys.empty()) {
            e->transform = line_at(e->keys, e->length, 0, e->key_index);
        }
    } else if (Effect* p = get(e->parent)) {
        e->transform = p->transform;
    }
    if (e->origin.actor >= 0 && e->def.send_assess_magic && host_.actor_is_npc && host_.actor_is_npc(e->origin.actor)) {
        const int32_t inf = e->inflictor.actor >= 0 && host_.actor_is_npc(e->inflictor.actor) ? e->inflictor.actor : -1;
        if (e->origin.actor != inf && host_.assess_magic) host_.assess_magic(e->origin.actor, inf, e->spell_type, e->spell_cat);
    }
    adjust_shape_to_origin(*e);
    e = get(self);
    const std::vector<Handle> fx_list = e->fx_list;
    const std::vector<Handle> child_list = e->child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_init(*c, origin, target, inflictor);
    });
}

void VisualFxSystem::init_effect(Effect& fx) {
    fx.sleeping = false;
    if (fx.init_done) return;
    const Handle self = fx.self;
    if (!fx.in_world) {
        Transform base;
        if (origin_transform(fx, base)) {
            fx.transform = base;
        } else if (Effect* p = get(fx.parent); p && p != &fx && p->in_world) {
            fx.transform = p->transform;
        } else if (Effect* r = get(fx.root); r && r != &fx && r->in_world) {
            fx.transform = r->transform;
        } else if (host_.camera) {
            const Transform camera = host_.camera();
            fx.transform = camera;
            fx.transform.position = sub(camera.position, mul(column(camera, 2), kCameraFallback));
        }
        fx.in_world = true;
    }
    fx.last_pos = fx.transform.position;
    set_visual(fx, fx.def.vis_name);
    Effect& e = *get(self);
    if (e.has_light) e.light_in_world = true;
    e.init_done = true;
    if (!gothic1_ && marked_projectile_spell(e.spell_type)) e.projectile = true;
    if (!gothic1_ && (e.spell_type == 38 || e.spell_type == 87) && !contains(e.def.vis_name, "_SPREAD")) e.projectile = true;
    set_collision(e, e.def.em_check_collision);
    Effect& after = *get(self);
    if (after.queued_level == -2) {
        after.queued_level = -1;
        do_invest_next(after);
    } else if (after.queued_level >= 0) {
        const int32_t level = after.queued_level;
        after.queued_level = -1;
        do_set_level(after, level, false);
    }
    if (Effect* last = get(self)) last->queued_level = -1;
}

void VisualFxSystem::remove_visuals(Effect& fx) {
    if (fx.emitter != UINT32_MAX) {
        particles_.discard(fx.emitter);
        fx.emitter = UINT32_MAX;
    }
    fx.visual = Visual::None;
}

void VisualFxSystem::set_visual(Effect& fx, const std::string& raw) {
    if (!fx.in_world) return;
    if (raw == fx.def.vis_name && fx.visual != Visual::None && fx.visual_name == raw) return;
    if (fx.def.em_fx_trigger_delay > fx.trigger_timer) return;
    fx.def.vis_name = raw;
    const std::string name = raw;
    if (name.find('.') == std::string::npos) {
        const std::string upper = to_upper_ascii(name);
        auto found = scene_.definition_names.find(upper + "_L" + std::to_string(fx.level));
        if (found == scene_.definition_names.end()) found = scene_.definition_names.find(upper);
        if (found == scene_.definition_names.end()) return;
        remove_visuals(fx);
        fx.emitter = particles_.spawn(scene_.definitions[found->second], fx.transform);
        fx.visual = Visual::Particles;
        const ParticleDef* def = particles_.dynamic_definition(fx.emitter);
        fx.pfx_pps = def->pps;
        fx.pfx_size_start = def->size_start;
        fx.alpha_enabled = fx.def.vis_alpha < 1.0f;
        fx.alpha = fx.alpha_enabled ? fx.def.vis_alpha : 1.0f;
    } else {
        const std::string upper = to_upper_ascii(name);
        if (upper.ends_with(".TGA")) {
            remove_visuals(fx);
            const auto sprite = scene_.visual_sprites.find(upper);
            if (sprite == scene_.visual_sprites.end()) return;
            fx.decal_sprite = sprite->second;
            fx.visual = Visual::Decal;
            fx.age = 0;
        } else if (upper.ends_with(".3DS") || upper.ends_with(".MDS") || upper.ends_with(".TRL") || upper.ends_with(".LTN") ||
                   upper.ends_with(".MMS") || upper.ends_with(".SLW")) {
            remove_visuals(fx);
            fx.visual = Visual::Unsupported;
        } else if (upper.ends_with(".EQK") || upper.ends_with(".FOV") || upper.ends_with(".SCX")) {
            fx.visual = Visual::Unsupported;
            return;
        } else if (fx.def.vis_name.empty()) {
            remove_visuals(fx);
        }
    }
    fx.visual_name = fx.def.vis_name;
    fx.show_visual = fx.def.vis_alpha > 0;
}

void VisualFxSystem::update_by_key(Effect& fx, int32_t index) {
    if (index < 0 || index == fx.last_key) return;
    const Handle self = fx.self;
    const VisualFxKeyDef key = fx.def.keys[static_cast<size_t>(index)];
    fx.size_at_key = fx.size;
    const std::string vis = to_upper_ascii(key.vis_name);
    if (!vis.empty()) set_visual(fx, vis);
    Effect& e = *get(self);
    if (e.visual == Visual::Particles && e.emitter != UINT32_MAX) {
        ParticleDef& p = *particles_.dynamic_definition(e.emitter);
        if (key.pfx_pps_value != 0) {
            p.pps = key.pfx_pps_value;
            e.pfx_pps = p.pps;
        }
        const std::string dir = to_upper_ascii(key.pfx_dir_mode);
        const ParticleDirection mode = contains(dir, "DIR") ? ParticleDirection::Dir
                                       : contains(dir, "TARGET") ? ParticleDirection::Target
                                       : contains(dir, "MESH")   ? ParticleDirection::Mesh
                                                                 : ParticleDirection::None;
        if (mode != ParticleDirection::None) p.direction = mode;
        if (!key.pfx_dir_mode_target_for.empty() && (key.pfx_dir_mode_target_for[0] == 'o' || key.pfx_dir_mode_target_for[0] == 'O')) {
            p.target_object = true;
        }
        if (key.pfx_shp_distrib_walk_speed != 0) p.walk_speed = key.pfx_shp_distrib_walk_speed;
        if (key.pfx_shp_scale_fps != 0) p.shape_fps = key.pfx_shp_scale_fps;
        if (key.pfx_vel_avg != 0) p.velocity = key.pfx_vel_avg * 1000.0f;
        if (key.pfx_lsp_part_avg != 0) p.life = key.pfx_lsp_part_avg / 1000.0f;
        if (key.pfx_vis_alpha_start != 0) p.alpha_start = key.pfx_vis_alpha_start;
        if (key.vis_size_scale != 0) p.size_end_scale = key.vis_size_scale;
        const Vec3 dim = parse_vector(key.pfx_shp_dim);
        if (!zero(dim)) p.shape_dim = dim;
        const float radius = first_number(key.pfx_shp_dim);
        if (radius != 0) p.radius = radius;
        const Vec3 gravity = parse_vector(key.pfx_fly_gravity);
        if (!zero(gravity)) p.gravity = mul(gravity, 1e6f);
        const Vec3 offset = parse_vector(key.pfx_shp_offset_vec);
        if (!zero(offset)) p.offset = offset;
        const Vec3 target = parse_vector(key.pfx_dir_mode_target_pos);
        if (!zero(target)) p.target = target;
        if (key.pfx_shp_is_volume_chg != 0) p.volume = !p.volume;
        if (key.pfx_pps_is_smooth_chg != 0) p.pps_smooth = !p.pps_smooth;
        if (key.pfx_pps_is_looping_chg != 0) {
            if (p.looping) particles_.stop_output(e.emitter);
            p.looping = !p.looping;
        }
        e.pfx_size_start = p.size_start;
    }
    if (e.has_light && e.light_in_world) {
        const std::string preset = to_upper_ascii(key.light_preset_name);
        if (!key.light_preset_name.empty() && key.light_preset_name != e.def.light_preset_name) {
            const auto found = presets_.find(preset);
            e.light_casts_static = preset == "AURA" || preset == "JUSTWHITE";
            e.light = found != presets_.end() ? found->second->light : LightInfo{};
            e.light_range = e.light.range;
        }
        if (key.light_range != 0) {
            e.light.range = key.light_range;
            e.light_base = key.light_range;
            e.light_range = key.light_range;
        }
    }
    if (!key.sfx_id.empty() && host_.play_sound) {
        int32_t& sound = e.key_sounds[static_cast<size_t>(index)];
        if (sound < 0 || !host_.sound_playing || !host_.sound_playing(sound)) {
            sound = host_.play_sound(key.sfx_id, e.transform.position, key.sfx_is_ambient != 0);
        }
    }
    set_collision(e, key.em_check_collision);
    Effect& k = *get(self);
    if (key.em_fly_gravity != 0) k.def.em_fly_gravity = key.em_fly_gravity;
    const Vec3 rot = parse_vector(key.em_self_rot_vel);
    if (!zero(rot)) k.self_rot = rot;
    if (key.em_trj_ease_vel != 0) k.def.em_trj_ease_vel = key.em_trj_ease_vel;
    if (!key.em_trj_mode.empty()) k.trj_mode = parse_trajectory(key.em_trj_mode, true, rand01());
    if (key.em_fx_life_span != 0) k.def.em_fx_life_span = key.em_fx_life_span;
    if (!k.child) calc_trajectory(k, k.def.em_trj_dyn_update_target_only != 0);
    Effect& c = *get(self);
    if (!key.em_create_fx_id.empty()) {
        const Handle made = create_and_cast(c, key.em_create_fx_id, c.origin, VisualFxVob{});
        if (Effect* m = get(made)) {
            if (Effect* owner = get(self)) set_inflictor(*m, owner->inflictor);
        }
    }
    if (Effect* last = get(self)) {
        last->last_key = index;
        last->act_key = index;
    }
}

void VisualFxSystem::do_invest_next(Effect& fx) {
    if (fx.state >= kCast) return;
    if (!fx.in_world) {
        fx.queued_level = -2;
        return;
    }
    const Handle self = fx.self;
    fx.level = std::min(fx.level + 1, kMaxLevel);
    fx.invest_timer = 0;
    init_invest_fx(fx);
    if (Effect* t = get(get(self)->target_invest)) do_invest_next(*t);
    if (Effect* o = get(get(self)->origin_invest)) do_invest_next(*o);
    Effect& e = *get(self);
    apply_key(e, "INVEST_" + std::to_string(e.level));
    Effect& again = *get(self);
    const std::vector<Handle> fx_list = again.fx_list;
    const std::vector<Handle> child_list = again.child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_invest_next(*c);
    });
    get(self)->state = kInvesting;
}

void VisualFxSystem::do_set_level(Effect& fx, int32_t level, bool keep_state) {
    if (level == 0 || (fx.state >= kCast && !keep_state)) return;
    if (!fx.in_world) {
        fx.queued_level = level;
        return;
    }
    const Handle self = fx.self;
    fx.level = std::min(level, kMaxLevel);
    fx.invest_timer = 0;
    init_invest_fx(fx);
    if (Effect* t = get(get(self)->target_invest)) do_set_level(*t, level, false);
    if (Effect* o = get(get(self)->origin_invest)) do_set_level(*o, level, false);
    apply_key(*get(self), "INVEST_" + std::to_string(get(self)->level));
    Effect& again = *get(self);
    const std::vector<Handle> fx_list = again.fx_list;
    const std::vector<Handle> child_list = again.child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_set_level(*c, level, false);
    });
    if (!keep_state) get(self)->state = kInvesting;
}

void VisualFxSystem::do_cast(Effect& fx) {
    if (fx.state >= kCast) return;
    const Handle self = fx.self;
    init_effect(fx);
    apply_key(*get(self), "CAST");
    Effect& e = *get(self);
    const std::vector<Handle> fx_list = e.fx_list;
    const std::vector<Handle> child_list = e.child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_cast(*c);
    });
    Effect& a = *get(self);
    a.size_at_key = a.size;
    a.invest_timer = 0;
    if (a.act_key >= 0) a.target_size = mul(a.size, a.def.keys[static_cast<size_t>(a.act_key)].vis_size_scale);
    stop_invest_fx(a);
    get(self)->state = kCast;
}

void VisualFxSystem::do_stop(Effect& fx) {
    if (fx.state >= kStopped) return;
    const Handle self = fx.self;
    const std::vector<Handle> fx_list = fx.fx_list;
    const std::vector<Handle> child_list = fx.child_list;
    for_lists(*this, child_list, fx_list, [&](Handle h) {
        if (Effect* c = get(h)) do_stop(*c);
    });
    apply_key(*get(self), "STOP");
    stop_invest_fx(*get(self));
    Effect& e = *get(self);
    e.state = kStopped;
    end_effect(e, true);
}

void VisualFxSystem::do_collide(Effect& fx, bool remove) {
    const Handle self = fx.self;
    const std::vector<Handle> child_list = fx.child_list;
    for (Handle h : child_list) {
        if (Effect* c = get(h)) do_collide(*c, remove);
    }
    apply_key(*get(self), "COLLIDE");
    Effect& e = *get(self);
    e.state = kCollided;
    end_effect(e, remove);
}

void VisualFxSystem::do_kill(Effect& fx) {
    const Handle self = fx.self;
    const std::vector<Handle> child_list = fx.child_list;
    const std::vector<Handle> fx_list = fx.fx_list;
    for_lists(*this, child_list, fx_list, [&](Handle h) {
        if (Effect* c = get(h)) do_kill(*c);
    });
    Effect& e = *get(self);
    e.child_list.clear();
    e.fx_list.clear();
    if (Effect* o = get(e.origin_invest)) do_kill(*o);
    if (Effect* t = get(get(self)->target_invest)) do_kill(*t);
    Effect& k = *get(self);
    k.origin_invest = kNone;
    k.target_invest = kNone;
    k.killed = true;
    check_deletion(k);
    k.light_in_world = false;
    if (k.sound >= 0 && host_.stop_sound) host_.stop_sound(k.sound);
    k.sound = -1;
    k.in_world = false;
    remove_visuals(k);
}

void VisualFxSystem::end_effect(Effect& fx, bool remove) {
    fx.static_detection = false;
    fx.dynamic_detection = false;
    if (!fx.in_world) {
        fx.deleted = true;
    } else if (!remove) {
        set_show_visual(fx, false);
    } else if (fx.sleeping) {
        fx.in_world = false;
        fx.killed = true;
        fx.deleted = true;
    } else {
        fx.ended = true;
    }
}

void VisualFxSystem::do_reset(Effect& fx) {
    const Handle self = fx.self;
    fx.init_done = false;
    fx.light_in_world = false;
    if (fx.sound >= 0 && host_.stop_sound) host_.stop_sound(fx.sound);
    fx.sound = -1;
    if (Effect* o = get(fx.origin_invest)) do_reset(*o);
    if (Effect* t = get(get(self)->target_invest)) do_reset(*t);
    Effect& e = *get(self);
    e.target = VisualFxVob{};
    e.origin = VisualFxVob{};
    e.inflictor = VisualFxVob{};
    const std::vector<Handle> fx_list = e.fx_list;
    const std::vector<Handle> child_list = e.child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) do_reset(*c);
    });
    Effect& r = *get(self);
    r.fade_timer = 0;
    r.damage_timer = 0;
    r.trj_timer = 0;
    r.invest_timer = 0;
    r.lifespan_timer = 0;
    r.state = kCreated;
    r.origin_invest_init = false;
    r.target_invest_init = false;
    r.queued_level = -1;
}

void VisualFxSystem::set_collision(Effect& fx, int32_t enable) {
    if (fx.static_detection || fx.dynamic_detection) {
        fx.def.em_check_collision = 1;
        return;
    }
    fx.def.em_check_collision = enable;
    fx.static_detection = enable != 0 && fx.coll_stat != 0;
    fx.dynamic_detection = enable != 0 && fx.coll_dyn != 0;
    if (fx.visual != Visual::None && enable != 0) {
        if (fx.projectile) {
            fx.projectile_class = true;
        } else if (gothic1_) {
            fx.projectile_class = false;
        } else if (fx.spell_type == 37 || fx.spell_type == 38 || fx.spell_type == 87) {
            fx.projectile_class = !contains(fx.def.vis_name, "_SPREAD");
        } else {
            fx.projectile_class = projectile_spell(fx.spell_type);
        }
    }
}

void VisualFxSystem::set_show_visual(Effect& fx, bool show) {
    if (show != fx.show_flag) {
        if (show) {
            set_visual(fx, fx.def.vis_name);
        } else {
            set_visual(fx, "");
        }
    }
    const Handle self = fx.self;
    const std::vector<Handle> fx_list = fx.fx_list;
    const std::vector<Handle> child_list = fx.child_list;
    for_lists(*this, fx_list, child_list, [&](Handle h) {
        if (Effect* c = get(h)) set_show_visual(*c, show);
    });
    if (Effect* e = get(self)) e->show_flag = show;
}

VisualFxSystem::Handle VisualFxSystem::create_and_play(const std::string& raw, const VisualFxVob& origin,
                                                       const VisualFxVob& target, int32_t level, float damage,
                                                       int32_t damage_type, bool projectile) {
    std::string name = to_upper_ascii(raw);
    if (name.empty() || !library_.find(name)) return kNone;
    const Handle handle = make(name);
    get(handle)->projectile = projectile;
    const std::string leveled = name + "_L" + std::to_string(level);
    if (library_.find(leveled)) name = leveled;
    set_by_script(*get(handle), name);
    Effect& fx = *get(handle);
    fx.damage = damage;
    fx.damage_type = damage_type;
    do_set_level(fx, level, false);
    do_init(*get(handle), origin, target, VisualFxVob{});
    do_cast(*get(handle));
    return handle;
}

VisualFxSystem::Handle VisualFxSystem::create_and_cast(Effect& parent, const std::string& raw, const VisualFxVob& origin,
                                                       const VisualFxVob& inflictor) {
    std::string name = to_upper_ascii(raw);
    if (name.empty() || !library_.find(name)) return kNone;
    const Handle parent_handle = parent.self;
    const Handle handle = make(name);
    Effect& p = *get(parent_handle);
    const std::string leveled = name + "_L" + std::to_string(p.level);
    if (library_.find(leveled)) name = leveled;
    Effect& e = *get(handle);
    e.spell_type = p.spell_type;
    e.spell_cat = p.spell_cat;
    e.damage = p.damage;
    e.damage_type = p.damage_type;
    do_set_level(e, p.level, false);
    set_by_script(*get(handle), name);
    const VisualFxVob target = get(parent_handle)->target;
    do_init(*get(handle), origin, target, inflictor);
    do_cast(*get(handle));
    return handle;
}

VisualFxSystem::Handle VisualFxSystem::create_and_cast_at(Effect& parent, const std::string& raw, const Transform& where) {
    std::string name = to_upper_ascii(raw);
    if (name.empty() || !library_.find(name)) return kNone;
    const Handle parent_handle = parent.self;
    const Handle handle = make(name);
    Effect& p = *get(parent_handle);
    const std::string leveled = name + "_L" + std::to_string(p.level);
    if (library_.find(leveled)) name = leveled;
    Effect& e = *get(handle);
    e.spell_type = p.spell_type;
    e.spell_cat = p.spell_cat;
    e.damage = p.damage;
    e.damage_type = p.damage_type;
    do_set_level(e, p.level, false);
    set_by_script(*get(handle), name);
    const VisualFxVob inflictor = get(parent_handle)->inflictor;
    do_init(*get(handle), VisualFxVob::at(where), VisualFxVob{}, inflictor);
    do_cast(*get(handle));
    return handle;
}

bool VisualFxSystem::vob_transform(const Effect& fx, const VisualFxVob& vob, int32_t node, Transform& out) const {
    if (vob.point) {
        out = vob.transform;
        return true;
    }
    if (vob.actor < 0) return false;
    if (node >= 0 && host_.actor_node) {
        const std::string& name = node == 0 ? fx.def.em_trj_origin_node : fx.def.em_trj_target_node;
        if (host_.actor_node(vob.actor, to_upper_ascii(name), out)) return true;
    }
    return host_.actor_transform && host_.actor_transform(vob.actor, out);
}

bool VisualFxSystem::origin_transform(const Effect& fx, Transform& out) const {
    return vob_transform(fx, fx.origin, fx.origin_node ? 0 : -1, out);
}

void VisualFxSystem::calc_trajectory(Effect& fx, bool target_only) {
    Transform o;
    const bool has_origin = origin_transform(fx, o);
    auto target_matrix = [&](Transform& t, bool full) {
        t = Transform{};
        Transform v;
        if (fx.target.valid() && vob_transform(fx, fx.target, fx.target_node ? 1 : -1, v)) {
            t = v;
        } else if (!zero(fx.target_pos)) {
            t.position = fx.target_pos;
        } else if (!full) {
            return;
        } else if (fx.def.em_trj_target_range == 0) {
            t = o;
        } else {
            const Vec3 p = sphere_point(o, true, fx.def.em_trj_target_range * 100.0f, (180.0f - fx.def.em_trj_target_azi) * kDegrees,
                                        (fx.def.em_trj_target_elev + 360.0f) * kDegrees);
            t = pose_of_heading(p, normalise(sub(o.position, p)));
        }
    };
    if (target_only) {
        Transform t;
        target_matrix(t, false);
        if (fx.keys.empty()) return;
        fx.keys.back() = t;
        return;
    }
    fx.keys.clear();
    fx.spline.clear();
    fx.length = 0;
    if (!has_origin) return;
    if ((fx.trj_mode & kTrjFollow) && fx.follow_index == -1) {
        fx.follow_ring.fill(o.position);
        fx.follow_index = 0;
    }
    if (!fx.vob_list.empty()) {
        std::vector<Transform> list;
        for (const VisualFxVob& vob : fx.vob_list) {
            Transform t;
            if (vob_transform(fx, vob, -1, t)) list.push_back(t);
        }
        for (size_t i = 0; i + 1 < list.size(); ++i) {
            fx.keys.push_back(pose_of_heading(list[i].position, normalise(sub(list[i + 1].position, list[i].position))));
        }
        if (!list.empty()) fx.keys.push_back(list.back());
        return;
    }
    Transform t;
    target_matrix(t, true);
    if ((fx.projectile || fx.projectile_class) && fx.target.valid() && !(fx.target.actor >= 0 && fx.target.actor == fx.origin.actor) &&
        !same(t.position, o.position)) {
        t.position = add(t.position, mul(normalise(sub(t.position, o.position)), kProjectileReach));
    }
    const bool target = fx.trj_mode & kTrjTarget;
    const bool random = fx.trj_mode & kTrjRandom;
    if (!(target && random)) {
        fx.keys.push_back(o);
        if (target) {
            fx.keys.push_back(same(t.position, o.position) ? t : pose_of_heading(t.position, normalise(sub(t.position, o.position))));
        }
    } else {
        int segs = int(float(fx.def.em_trj_num_keys) + rand01() * float(fx.def.em_trj_num_keys_var)) + 1;
        const float d = length_approx(sub(t.position, o.position));
        if ((fx.trj_mode & kTrjLine) && d > 100.0f) segs = int(std::lround(std::min(d, 4000.0f) * 0.01f)) * segs;
        const Vec3 dir = normalise(sub(t.position, o.position));
        const Vec3 span = sub(o.position, t.position);
        const float max_dist = dot(span, span);
        Transform base = pose_of_heading(o.position, mul(dir, -1.0f));
        const float seg_len = length_approx(span) / float(std::max(segs, 1));
        Vec3 walk = o.position;
        Vec3 prev = o.position;
        fx.keys.push_back(o);
        for (int i = 0; i < segs; ++i) {
            const float key_dist = rand01() * fx.def.em_trj_key_dist_var + seg_len;
            const float elev = (rand01() - 0.5f) * fx.def.em_trj_angle_elev_var * 2.0f;
            const float head = (rand01() - 0.5f) * fx.def.em_trj_angle_head_var * 2.0f;
            base.position = walk;
            const Vec3 p = sphere_point(base, false, key_dist, (180.0f - head) * kDegrees, (elev + 360.0f) * kDegrees);
            walk = add(walk, mul(dir, key_dist));
            const Vec3 w = sub(walk, o.position);
            if (dot(w, w) >= max_dist) break;
            fx.keys.push_back(pose_of_heading(prev, normalise(sub(p, prev))));
            prev = p;
        }
        fx.keys.push_back(same(t.position, prev) ? t : pose_of_heading(t.position, normalise(sub(t.position, prev))));
    }
    fx.trj_mode_at_calc = fx.trj_mode;
    if (fx.keys.size() >= 2) {
        if (fx.trj_mode & kTrjSpline) {
            std::vector<Vec3> p;
            p.push_back(fx.keys.front().position);
            for (const Transform& k : fx.keys) p.push_back(k.position);
            p.push_back(fx.keys.back().position);
            fx.spline.clear();
            fx.length = 0;
            for (size_t s = 0; s + 3 < p.size(); ++s) {
                SplineSegment seg;
                const Vec3 t1 = mul(sub(p[s + 2], p[s]), 0.5f);
                const Vec3 t2 = mul(sub(p[s + 3], p[s + 1]), 0.5f);
                const Vec3 delta = sub(p[s + 2], p[s + 1]);
                seg.a = p[s + 1];
                seg.b = t1;
                seg.c = sub(sub(mul(delta, 3.0f), mul(t1, 2.0f)), t2);
                seg.d = add(add(mul(delta, -2.0f), t1), t2);
                seg.t1 = float(s + 1);
                seg.t2 = float(s + 2);
                for (int g = 0; g < 5; ++g) {
                    const float u = kGaussNodes[g];
                    const Vec3 dp = add(add(seg.b, mul(seg.c, 2.0f * u)), mul(seg.d, 3.0f * u * u));
                    fx.length += kGaussWeights[g] * length(dp);
                }
                fx.spline.push_back(seg);
            }
            fx.spline_start = fx.spline.front().t1;
            fx.spline_end = fx.spline.back().t2;
            fx.keys.clear();
        } else if (fx.trj_mode & kTrjLine) {
            for (size_t i = 1; i < fx.keys.size(); ++i) fx.length += length(sub(fx.keys[i].position, fx.keys[i - 1].position));
        } else if (fx.trj_mode & kTrjTarget) {
            fx.length = length(sub(fx.keys[1].position, fx.keys[0].position));
        }
    }
    if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX) {
        ParticleDef& p = *particles_.dynamic_definition(fx.emitter);
        if (p.direction == ParticleDirection::Target && p.direction_frame == 0 && !p.target_object && p.velocity > 0) {
            p.target = t.position;
            p.life = length_approx(sub(t.position, o.position)) / p.velocity;
        }
    }
}

void VisualFxSystem::adjust_shape_to_origin(Effect& fx) {
    if (!fx.def.em_adjust_shp_to_origin || fx.origin.actor < 0 || !host_.actor_bounds) return;
    Aabb world;
    Aabb local;
    if (!host_.actor_bounds(fx.origin.actor, world, local)) return;
    if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX) {
        ParticleDef& p = *particles_.dynamic_definition(fx.emitter);
        const Vec3 e{std::abs(local.max.x - local.min.x), std::abs(local.max.y - local.min.y), std::abs(local.max.z - local.min.z)};
        const Vec3 dim = p.shape_dim;
        const float sphere = length(mul(e, 0.5f));
        float scale = 1;
        if (p.shape_kind == ParticleShape::Box) {
            const float base = length_approx(Vec3{std::abs(dim.x), std::abs(dim.y), std::abs(dim.z)});
            if (base > 0) scale = std::min(length_approx(e) / base, 5.0f);
        } else if (p.shape_kind == ParticleShape::Sphere) {
            if (dim.x != 0) scale = std::min(sphere / dim.x, 5.0f);
        } else {
            p.shape_dim = e;
        }
        p.radius = sphere;
        p.size_start = Vec2{fx.pfx_size_start.x * scale, fx.pfx_size_start.y * scale};
    } else if (fx.visual == Visual::Decal) {
        const Vec3 c = local.center();
        const float width = (local.max.x - local.min.x);
        const float height = (local.max.y - local.min.y) * 0.6f;
        (void)c;
        fx.size = Vec3{std::min(width, 350.0f), height, fx.size.z};
    }
}

void VisualFxSystem::detect_collisions(Effect& fx, const Vec3& from) {
    const Handle self = fx.self;
    const Vec3 to = fx.transform.position;
    if (fx.static_detection && host_.trace && !same(from, to)) {
        Vec3 hit;
        Vec3 normal;
        if (host_.trace(from, to, hit, normal)) {
            report_static(fx, hit, normal);
            if (!get(self) || get(self)->state >= kCollided) return;
        }
    }
    Effect* e = get(self);
    if (!e || !e->dynamic_detection || !host_.actors_in_box || !host_.actor_bounds) return;
    Aabb sweep;
    sweep.extend(from);
    sweep.extend(e->transform.position);
    sweep.min = sub(sweep.min, Vec3{100, 100, 100});
    sweep.max = add(sweep.max, Vec3{100, 100, 100});
    std::vector<int32_t> actors;
    host_.actors_in_box(sweep, actors);
    std::vector<int32_t> touching;
    for (int32_t actor : actors) {
        Effect* cur = get(self);
        if (!cur || !cur->dynamic_detection) return;
        Aabb world;
        Aabb local;
        if (!host_.actor_bounds(actor, world, local)) continue;
        Vec3 point = cur->transform.position;
        const bool hit = cur->projectile_class ? segment_hits_box(from, cur->transform.position, world, point)
                                               : inside(world, cur->transform.position);
        if (!hit || !can_collide_with(*cur, actor)) continue;
        touching.push_back(actor);
        if (std::find(cur->touching.begin(), cur->touching.end(), actor) != cur->touching.end()) continue;
        const Vec3 normal = normalise(sub(point, world.center()));
        if (process_collision(*cur, actor, point, normal)) {
            if (Effect* c = get(self)) do_collide(*c, true);
        }
    }
    if (Effect* cur = get(self)) cur->touching = std::move(touching);
}

void VisualFxSystem::report_static(Effect& fx, const Vec3& point, const Vec3& normal) {
    if (fx.state < kCast) return;
    const Handle self = fx.self;
    Effect* parent = get(fx.parent);
    if (parent && (fx.parent != fx.root || fx.child)) {
        if (parent != &fx) {
            report_static(*parent, point, normal);
            Effect* p = get(get(self)->parent);
            if (p) {
                get(self)->move_dir = p->move_dir;
                get(self)->coll_counter = p->coll_counter;
            }
        }
    }
    Effect& e = *get(self);
    e.collided_flag = true;
    const bool use_normal = e.def.em_fx_coll_stat_align == "COLLISIONNORMAL";
    bool collide = false;
    if (e.coll_stat & kCollBounce) {
        collision_response(e, normal, use_normal);
    } else if (e.coll_stat & kCollCollide) {
        e.transform.position = e.last_pos;
        collide = true;
    }
    Effect& a = *get(self);
    if ((a.coll_stat & kCollCreate) && a.coll_counter < 2 && !a.def.em_fx_coll_stat.empty()) {
        if (!(a.coll_stat & kCollBounce)) a.transform.position = a.last_pos;
        const Transform pose = pose_of_heading(a.transform.position, use_normal ? normal : column(a.transform, 2));
        const Handle made = create_and_cast_at(a, a.def.em_fx_coll_stat, pose);
        if (Effect* m = get(made); m && looping(*m)) m->def.em_fx_life_span = 1000.0f;
    }
    if (collide) {
        if (Effect* c = get(self)) do_collide(*c, true);
    }
}

void VisualFxSystem::collision_response(Effect& fx, const Vec3& normal, bool use_normal) {
    if (fx.child) return;
    fx.coll_counter = fx.coll_counter >= 3 ? -4 : fx.coll_counter + 1;
    fx.transform.position = fx.last_pos;
    Vec3 dir = fx.move_dir;
    if (fx.coll_counter == 3) {
        const float r0 = rand01();
        const float r1 = rand01();
        const float r2 = rand01();
        dir = normalise(add(fx.move_dir, mul(Vec3{r1, r0, r2}, 0.1f)));
    }
    Vec3 out = mul(dir, -1.0f);
    if (fx.keys.size() >= 2) {
        Vec3 r = use_normal ? normal : sub(dir, mul(normal, 2.0f * dot(normal, dir)));
        if (zero(r)) {
            out = Vec3{0, 1, 0};
        } else {
            const Vec3 pos = fx.transform.position;
            const size_t at = static_cast<size_t>(std::clamp(fx.key_index + 1, 0, int32_t(fx.keys.size())));
            fx.keys.insert(fx.keys.begin() + static_cast<long>(at), pose_of_heading(pos, r));
            if (at + 1 < fx.keys.size()) {
                const float keep = length(sub(fx.keys[at + 1].position, pos));
                fx.keys[at + 1] = pose_of_heading(add(pos, mul(r, keep)), r);
            }
            out = r;
        }
    }
    fx.move_dir = out;
    fx.collided_flag = false;
}

bool VisualFxSystem::can_collide_with(const Effect& fx, int32_t actor) const {
    if (fx.def.em_check_collision == 0) return false;
    if (actor == fx.origin.actor || actor == fx.inflictor.actor) return false;
    if (std::find(fx.ignore.begin(), fx.ignore.end(), actor) != fx.ignore.end()) return false;
    if (!fx.candidates.empty()) return std::find(fx.candidates.begin(), fx.candidates.end(), actor) != fx.candidates.end();
    if (host_.target_type_valid && !host_.target_type_valid(actor, fx.target_types)) return false;
    const int32_t player = host_.player ? host_.player() : -1;
    const bool npc = host_.actor_is_npc && host_.actor_is_npc(actor);
    if (fx.inflictor.actor != player) {
        const bool target_npc = fx.target.actor >= 0 && host_.actor_is_npc && host_.actor_is_npc(fx.target.actor);
        const bool monster = host_.actor_is_monster && host_.actor_is_monster(actor);
        if (target_npc && actor != fx.target.actor && npc && !monster) return false;
    } else if (actor == player) {
        return false;
    }
    for (const std::vector<Handle>* list : {&fx.child_list, &fx.fx_list}) {
        for (Handle h : *list) {
            const Effect* c = get(h);
            if (c && c->def.em_check_collision != 0 && !can_collide_with(*c, actor)) return false;
        }
    }
    return true;
}

bool VisualFxSystem::process_collision(Effect& fx, int32_t victim, const Vec3& point, const Vec3& normal) {
    if (victim == fx.origin.actor) return false;
    const Handle self = fx.self;
    if (fx.coll_dyn & kCollBounce) collision_response(fx, normal, fx.def.em_fx_coll_dyn_align == "COLLISIONNORMAL");
    Effect* e = get(self);
    if (std::find(e->collided.begin(), e->collided.end(), victim) == e->collided.end()) e->collided.push_back(victim);
    if (e->coll_dyn & kCollCreateOnce) e->ignore.push_back(victim);
    if (!e->def.em_fx_coll_dyn.empty()) {
        const Handle made = create_and_play(e->def.em_fx_coll_dyn, VisualFxVob::of_actor(victim), get(self)->origin, get(self)->level,
                                            get(self)->damage, get(self)->damage_type, false);
        if (Effect* m = get(made)) set_inflictor(*m, get(self)->inflictor);
    }
    e = get(self);
    int32_t result = 1;
    if (e->target.actor >= 0 && host_.actor_is_npc && host_.actor_is_npc(e->target.actor) && host_.can_npc_collide_with_spell) {
        const int32_t other = e->origin.actor >= 0 && host_.actor_is_npc(e->origin.actor) ? e->origin.actor : -1;
        result = host_.can_npc_collide_with_spell(e->target.actor, other, e->spell_type);
    }
    if (result == 0) return (get(self)->coll_dyn & kCollCollide) != 0;
    const bool npc = host_.actor_is_npc && host_.actor_is_npc(victim);
    const bool valid = !host_.actor_condition_valid || host_.actor_condition_valid(victim);
    bool perc = true;
    if (npc && valid) {
        const float mult = (result & 4) ? 0.5f : (result & 8) ? 2.0f : 1.0f;
        VisualFxDamage d;
        d.victim = victim;
        d.inflictor = e->inflictor.actor;
        d.spell_type = e->spell_type;
        d.spell_cat = e->spell_cat;
        d.level = e->level;
        d.damage_type = e->damage_type;
        d.total = e->damage * float(e->level) * mult;
        d.hit_point = point;
        d.dont_kill = (result & 32) != 0;
        if (result & 17) d.victim_fx = (e->damage_type & kDamageFire) ? std::string() : e->def.em_fx_coll_dyn_perc;
        d.send = e->def.em_check_collision != 2;
        int k = 0;
        for (int b = 0; b < 8; ++b) k += (e->damage_type >> b) & 1;
        for (int b = 0; b < 8; ++b) {
            if (((e->damage_type >> b) & 1) && k > 0) d.per_type[static_cast<size_t>(b)] = int32_t(std::trunc(d.total) / float(k) + 0.5f);
        }
        if (d.send && host_.damage) host_.damage(d);
        e = get(self);
        perc = !e->def.em_fx_coll_dyn_perc.empty() && (e->damage_type & kDamageFire);
    }
    e = get(self);
    if (perc && !e->def.em_fx_coll_dyn_perc.empty()) {
        const Handle made = create_and_cast(*e, e->def.em_fx_coll_dyn_perc, VisualFxVob::of_actor(victim), e->origin);
        if (Effect* m = get(made); m && looping(*m)) {
            const int32_t ticks = host_.burn_ticks_per_damage_point ? host_.burn_ticks_per_damage_point() : 1000;
            m->def.em_fx_life_span = get(self)->damage * float(ticks) * 0.001f;
        }
    }
    return (get(self)->coll_dyn & kCollCollide) != 0;
}

void VisualFxSystem::start_sound(Effect& fx) {
    if (fx.sfx.empty() || !host_.play_sound) return;
    fx.sound = host_.play_sound(fx.sfx, fx.transform.position, fx.def.sfx_is_ambient != 0);
}

bool VisualFxSystem::finished(const Effect& fx) const {
    if (fx.ended || fx.killed) return true;
    switch (fx.visual) {
        case Visual::None:
            return fx.def.vis_name.empty();
        case Visual::Particles:
            return fx.emitter == UINT32_MAX || particles_.dead(fx.emitter);
        default:
            return false;
    }
}

bool VisualFxSystem::looping(const Effect& fx) const {
    if (finished(fx)) return false;
    if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX && particles_.output_stopped(fx.emitter)) return false;
    return fx.def.em_fx_life_span == -1.0f;
}

bool VisualFxSystem::check_deletion(Effect& fx) {
    if (fx.killed) {
        if (fx.origin.actor >= 0 && fx.def.send_assess_magic && fx.origin.actor != fx.inflictor.actor && host_.actor_is_npc &&
            host_.actor_is_npc(fx.origin.actor) && host_.assess_stop_magic) {
            host_.assess_stop_magic(fx.origin.actor, fx.inflictor.actor, fx.spell_type);
        }
        if (fx.sound >= 0 && host_.stop_sound) host_.stop_sound(fx.sound);
        fx.sound = -1;
        for (int32_t& s : fx.key_sounds) {
            if (s >= 0 && host_.stop_sound) host_.stop_sound(s);
            s = -1;
        }
        fx.deleted = true;
        return true;
    }
    if (!fx.ended && finished(fx) && fx.state >= kCast) fx.ended = true;
    if (fx.def.em_fx_life_span != -1.0f) {
        fx.lifespan_timer += dt_;
        if (fx.lifespan_timer >= fx.def.em_fx_life_span) {
            fx.def.em_fx_life_span = -1.0f;
            fx.ended = true;
        }
    }
    if (!fx.ended) return false;
    if (fx.visual == Visual::Decal) {
        fx.killed = true;
        return true;
    }
    if (fx.fade_timer == 0) {
        if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX) {
            particles_.stop_output(fx.emitter);
            particles_.set_looping(fx.emitter, false);
        }
        fx.fade_timer = 1e-6f;
    }
    if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX && !particles_.dead(fx.emitter)) return false;
    fx.fade_timer += dt_;
    if (fx.fade_timer >= kFadeSeconds) {
        fx.fade_timer = kFadeSeconds;
        const std::vector<Handle> child_list = fx.child_list;
        const Handle self = fx.self;
        for (Handle h : child_list) {
            if (Effect* c = get(h)) do_stop(*c);
        }
        if (Effect* e = get(self)) e->killed = true;
    }
    Effect* e = get(fx.self);
    if (!e) return false;
    const float w = ease_curve(e->fade_timer / kFadeSeconds);
    if (e->has_light) e->light_range = (1.0f - w) * e->light_base;
    if (e->sound >= 0 && host_.sound_volume) host_.sound_volume(e->sound, 1.0f - w);
    if (e->visual != Visual::None && e->def.vis_alpha != 0) {
        e->alpha_enabled = true;
        e->alpha = 1.0f - w;
    }
    return false;
}

bool VisualFxSystem::check_delayed_trigger(Effect& fx) {
    fx.trigger_timer += dt_;
    if (fx.def.em_fx_trigger_delay == 0) return true;
    if (fx.trigger_timer < fx.def.em_fx_trigger_delay) return false;
    const Handle self = fx.self;
    const float delay = fx.def.em_fx_trigger_delay;
    fx.def.em_fx_trigger_delay = 0;
    set_visual(fx, fx.def.vis_name);
    Effect& e = *get(self);
    (void)delay;
    if (e.state > kOpened) start_sound(e);
    return true;
}

void VisualFxSystem::update_act_key(Effect& fx) {
    if (fx.act_key < 0) return;
    const VisualFxKeyDef& key = fx.def.keys[static_cast<size_t>(fx.act_key)];
    if ((fx.state <= kInvesting || key.vis_size_scale != 0) && fx.visual == Visual::Decal) {
        const float k = key.scale_duration != 0 ? std::min(1.0f, fx.invest_timer / key.scale_duration) : 1.0f;
        const Vec3 target = fx.state > kInvesting ? fx.target_size : mul(fx.base_size, key.vis_size_scale);
        fx.size = add(fx.size_at_key, mul(sub(target, fx.size_at_key), k));
    }
    const int32_t sound = fx.key_sounds[static_cast<size_t>(fx.act_key)];
    if (sound >= 0 && host_.move_sound) host_.move_sound(sound, fx.transform.position);
}

void VisualFxSystem::update_effects(Effect& fx) {
    if (fx.sound >= 0 && host_.move_sound) host_.move_sound(fx.sound, fx.transform.position);
    if (!fx.ended && !fx.child && fx.trj_timer > fx.def.em_trj_dyn_update_delay) {
        fx.trj_timer = 0;
        calc_trajectory(fx, fx.def.em_trj_dyn_update_target_only != 0);
    }
}

void VisualFxSystem::do_movements(Effect& fx) {
    const Vec3 last = fx.transform.position;
    fx.last_pos = last;
    bool do_stop_now = false;
    Transform origin;
    const bool has_origin = origin_transform(fx, origin);
    if (has_origin) {
        bool pos_only = !zero(fx.self_rot) || fx.visual == Visual::Decal;
        if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX) {
            const ParticleDef& p = particles_.definition(fx.emitter);
            if (p.direction_frame == 1 && p.direction == ParticleDirection::Target) pos_only = true;
        }
        auto place = [&](const Transform& m) {
            if (pos_only) {
                fx.transform.position = m.position;
            } else {
                fx.transform = m;
            }
        };
        auto loop_end = [&](auto reset) {
            switch (fx.loop_mode) {
                case 1:
                    reset();
                    break;
                case 2:
                    fx.dir_sign = -fx.dir_sign;
                    break;
                case 4:
                    if (fx.dir_sign > 0) {
                        fx.dir_sign = -fx.dir_sign;
                    } else {
                        do_stop_now = true;
                    }
                    break;
                case 3:
                    break;
                default:
                    do_stop_now = true;
                    break;
            }
        };
        const float g = fx.def.em_fly_gravity * dt_;
        if (fx.child) {
            if (Effect* p = get(fx.parent); p && p != &fx) {
                fx.transform.position = p->transform.position;
            } else if (fx.trj_mode == 0) {
                fx.transform.position = add(fx.transform.position, Vec3{g, g, g});
            }
        } else if (fx.trj_mode & kTrjFixed) {
            place(origin);
        } else if (fx.trj_mode == 0) {
            fx.transform.position.y += g;
        } else if (fx.trj_mode & kTrjMissile) {
            if (g != 0) {
                for (Transform& k : fx.keys) k.position.y += g;
            }
            Transform target;
            if (fx.target.valid() && vob_transform(fx, fx.target, -1, target)) {
                fx.target_pos = target.position;
            } else if (zero(fx.target_pos) || (fx.trj_mode & kTrjFollow)) {
                fx.target_pos = sphere_point(origin, true, fx.def.em_trj_target_range * 100.0f,
                                             (180.0f - fx.def.em_trj_target_azi) * kDegrees, (fx.def.em_trj_target_elev + 360.0f) * kDegrees);
            }
            const Vec3 step = mul(normalise(sub(fx.target_pos, fx.transform.position)), fx.def.em_trj_ease_vel * dt_ * fx.dir_sign);
            fx.transform.position = add(fx.transform.position, step);
            const Vec3 a = sub(fx.target_pos, origin.position);
            const Vec3 b = sub(fx.transform.position, origin.position);
            if (dot(a, a) <= dot(b, b)) {
                loop_end([&] {
                    if (!fx.keys.empty()) fx.transform.position = fx.keys.front().position;
                });
            }
        } else {
            if (g != 0) {
                for (Transform& k : fx.keys) k.position.y += g;
            }
            if (fx.ease_func == 0) {
                fx.dist += fx.def.em_trj_ease_vel * dt_ * fx.dir_sign;
                if (fx.dist > fx.length || fx.dist < 0) {
                    fx.dist = std::clamp(fx.dist, 0.0f, fx.length);
                    loop_end([&] { fx.dist = 0; });
                }
                Transform m;
                if (fx.trj_mode_at_calc & kTrjSpline) {
                    m = fx.spline.empty() || fx.length <= 0
                            ? Transform{}
                            : spline_at(fx.spline, fx.spline_start + (fx.spline_end - fx.spline_start) * fx.dist / fx.length);
                } else {
                    m = line_at(fx.keys, fx.length, fx.dist, fx.key_index);
                }
                place(m);
            } else if (fx.ease_func == 1) {
                if (fx.def.em_trj_ease_vel != 0) fx.ease_param += dt_ / fx.def.em_trj_ease_vel * fx.dir_sign;
                if (fx.ease_param > 1 || fx.ease_param < 0) {
                    fx.ease_param = std::clamp(fx.ease_param, 0.0f, 1.0f);
                    loop_end([&] { fx.ease_param = 0; });
                }
                const float n = ease_curve(fx.ease_param);
                if (fx.trj_mode_at_calc & kTrjSpline) {
                    if (!fx.spline.empty()) fx.result = spline_at(fx.spline, fx.spline_start + (fx.spline_end - fx.spline_start) * n);
                } else {
                    fx.result = line_at(fx.keys, fx.length, fx.length * n, fx.key_index);
                }
                place(fx.result);
            }
        }
        if (fx.trj_mode & kTrjFollow) {
            Vec3 sample = fx.follow_hit ? fx.follow_ring[static_cast<size_t>(fx.follow_index)] : fx.transform.position;
            if (frame_ % 3 != 0 && host_.trace) {
                const Vec3 k0 = fx.trj_mode_at_calc & kTrjSpline && !fx.spline.empty()
                                    ? spline_at(fx.spline, fx.spline_start).position
                                    : fx.keys.empty() ? fx.transform.position : fx.keys.front().position;
                Vec3 hit;
                Vec3 normal;
                if (!same(k0, sample) && host_.trace(k0, sample, hit, normal)) {
                    sample = add(k0, mul(sub(hit, k0), kFollowPull));
                    fx.follow_hit = true;
                } else {
                    fx.follow_hit = false;
                }
            }
            fx.follow_ring[static_cast<size_t>(fx.follow_index)] = sample;
            fx.follow_index = (fx.follow_index + 1) % kFollowRing;
            Vec3 sum;
            for (const Vec3& p : fx.follow_ring) sum = add(sum, p);
            fx.transform.position = mul(sum, 1.0f / kFollowRing);
        }
        fx.trj_timer += dt_;
        if (pos_only) {
            fx.transform = rotate_local(fx.transform, 0, dt_ * fx.self_rot.x * kDegrees);
            fx.transform = rotate_local(fx.transform, 1, dt_ * fx.self_rot.y * kDegrees);
            fx.transform = rotate_local(fx.transform, 2, dt_ * fx.self_rot.z * kDegrees);
        }
        if (fx.visual == Visual::Decal && host_.camera) {
            const Transform camera = host_.camera();
            const Vec3 at_axis = column(fx.transform, 2);
            const Vec3 position = add(add(fx.transform.position, mul(at_axis, kDecalAhead)), Vec3{0, kDecalLift, 0});
            const Vec3 at = normalise(sub(camera.position, position));
            Vec3 right = cross(at, column(camera, 1));
            right.y = 0;
            const float l = length(right);
            right = mul(right, 1.0f / (l > 0 ? l : 1e-6f));
            const Vec3 up = cross(right, at);
            set_column(fx.transform, 0, right);
            set_column(fx.transform, 1, up);
            set_column(fx.transform, 2, at);
            fx.transform.position = position;
        }
        detect_collisions(fx, last);
    }
    Effect* e = get(fx.self);
    if (!e) return;
    if (!e->collided_flag) e->move_dir = normalise(sub(e->transform.position, last));
    if (do_stop_now) do_stop(*e);
}

void VisualFxSystem::on_tick(Effect& fx) {
    const Handle self = fx.self;
    if (fx.sleep > 0) fx.sleep = std::max(0.0f, fx.sleep - dt_);
    if (check_deletion(fx)) return;
    if (!check_delayed_trigger(*get(self))) return;
    adjust_shape_to_origin(*get(self));
    Effect& e = *get(self);
    e.invest_timer += dt_;
    if (e.def.secs_per_damage != -1.0f && e.origin.actor >= 0 && host_.actor_is_npc && host_.actor_is_npc(e.origin.actor)) {
        e.damage_timer += dt_;
        if (e.damage_timer >= e.def.secs_per_damage) {
            if (host_.change_hitpoints) host_.change_hitpoints(e.origin.actor, -1);
            e.damage_timer = 0;
        }
    }
    update_act_key(e);
    update_effects(*get(self));
    do_movements(*get(self));
}

void VisualFxSystem::sync_visual(Effect& fx) {
    if (fx.visual == Visual::Particles && fx.emitter != UINT32_MAX) {
        particles_.place(fx.emitter, fx.transform);
        particles_.set_alpha(fx.emitter, fx.show_visual ? (fx.alpha_enabled ? fx.alpha : 1.0f) : 0.0f);
    } else if (fx.visual == Visual::Decal && fx.show_visual) {
        VisualFxDecal decal;
        decal.transform = fx.transform;
        decal.size = Vec2{fx.size.x, fx.size.y};
        decal.sprite = fx.decal_sprite;
        decal.blend = static_cast<uint8_t>(blend_of(fx.def.vis_alpha_blend_func));
        decal.alpha = std::clamp(fx.def.vis_alpha, 0.0f, 1.0f) * (fx.alpha_enabled ? fx.alpha : 1.0f);
        decal.fps = fx.def.vis_tex_ani_fps;
        decal.looping = fx.def.vis_tex_ani_is_looping != 0;
        decal.age = fx.age;
        decals_.push_back(decal);
    }
    if (fx.has_light && fx.light_in_world) {
        VisualFxLight light;
        light.position = fx.transform.position;
        light.light = fx.light;
        light.light.present = true;
        light.light.range = fx.light_range;
        light.casts_static = fx.light_casts_static;
        lights_.push_back(light);
    }
}

void VisualFxSystem::update(float dt) {
    dt_ = dt;
    ++frame_;
    lights_.clear();
    decals_.clear();
    const Vec3 camera = host_.camera ? host_.camera().position : Vec3{};
    const size_t count = effects_.size();
    for (size_t i = 0; i < count; ++i) {
        Effect* fx = effects_[i].get();
        if (!fx || !fx->in_world) continue;
        if (fx->trj_mode & kTrjFixed) {
            const Vec3 d = sub(fx->transform.position, camera);
            if (zero(fx->transform.position) || dot(d, d) <= kSleepDistance * kSleepDistance) {
                fx->sleeping = false;
                fx->sleep = -1;
            } else if (fx->sleep == -1) {
                fx->sleep = kSleepDelay;
            } else if (fx->sleep <= 0) {
                fx->sleeping = true;
            }
        } else {
            fx->sleeping = false;
            fx->sleep = -1;
        }
        if (fx->sleeping) continue;
        fx->age += dt;
        on_tick(*fx);
    }
    for (size_t i = 0; i < effects_.size(); ++i) {
        Effect* fx = effects_[i].get();
        if (!fx) continue;
        if (fx->deleted) {
            remove_visuals(*fx);
            for (Handle h : fx->child_list) {
                if (Effect* c = get(h)) {
                    c->parent = c->self;
                    if (c->root == fx->self) c->root = c->self;
                }
            }
            for (Handle h : fx->fx_list) {
                if (Effect* c = get(h)) c->root = c->parent = c->self;
            }
            effects_[i].reset();
            continue;
        }
        if (fx->in_world) sync_visual(*fx);
    }
}

void VisualFxSystem::release(Handle effect) {
    Effect* fx = get(effect);
    if (!fx || fx->in_world) return;
    fx->deleted = true;
    for (Handle h : fx->child_list) release(h);
    for (Handle h : fx->fx_list) release(h);
    release(fx->origin_invest);
    release(fx->target_invest);
}

bool VisualFxSystem::stop_by_name(const std::string& name) {
    for (auto& fx : effects_) {
        if (fx && fx->in_world && fx->name == name) {
            do_stop(*fx);
            return true;
        }
    }
    return false;
}

void VisualFxSystem::open(Handle effect) {
    if (Effect* fx = get(effect)) do_open(*fx);
}

void VisualFxSystem::init(Handle effect, const VisualFxVob& origin, const VisualFxVob& target, const VisualFxVob& inflictor) {
    if (Effect* fx = get(effect)) do_init(*fx, origin, target, inflictor);
}

void VisualFxSystem::init(Handle effect, const VisualFxVob& origin, const Vec3& target) {
    Effect* fx = get(effect);
    if (!fx || fx->state >= kInvesting) return;
    set_target_position(*fx, target, true);
    do_init(*get(effect), origin, VisualFxVob{}, origin);
}

void VisualFxSystem::init(Handle effect, const std::vector<VisualFxVob>& vobs) {
    Effect* fx = get(effect);
    if (!fx || fx->init_done) return;
    fx->vob_list = vobs;
    set_origin(*fx, vobs.empty() ? VisualFxVob{} : vobs.front(), true);
    const VisualFxVob first = vobs.empty() ? VisualFxVob{} : vobs[0];
    do_init(*get(effect), first, vobs.size() >= 2 ? vobs[1] : VisualFxVob{}, VisualFxVob{});
}

void VisualFxSystem::invest_next(Handle effect) {
    if (Effect* fx = get(effect)) do_invest_next(*fx);
}

void VisualFxSystem::set_level(Handle effect, int32_t level, bool keep_state) {
    if (Effect* fx = get(effect)) do_set_level(*fx, level, keep_state);
}

void VisualFxSystem::cast(Handle effect) {
    if (Effect* fx = get(effect)) do_cast(*fx);
}

void VisualFxSystem::stop(Handle effect) {
    if (Effect* fx = get(effect)) do_stop(*fx);
}

void VisualFxSystem::kill(Handle effect) {
    if (Effect* fx = get(effect)) do_kill(*fx);
}

void VisualFxSystem::reset(Handle effect) {
    if (Effect* fx = get(effect)) do_reset(*fx);
}

void VisualFxSystem::set_damage(Handle effect, float damage) {
    if (Effect* fx = get(effect)) fx->damage = damage;
}

void VisualFxSystem::set_damage_type(Handle effect, int32_t type) {
    if (Effect* fx = get(effect)) fx->damage_type = type;
}

void VisualFxSystem::set_spell_type(Handle effect, int32_t type) {
    if (Effect* fx = get(effect)) fx->spell_type = type;
}

void VisualFxSystem::set_spell_cat(Handle effect, int32_t cat) {
    if (Effect* fx = get(effect)) fx->spell_cat = cat;
}

void VisualFxSystem::set_spell_target_types(Handle effect, int32_t types) {
    if (Effect* fx = get(effect)) fx->target_types = types;
}

void VisualFxSystem::set_projectile(Handle effect, bool projectile) {
    if (Effect* fx = get(effect)) fx->projectile = projectile;
}

void VisualFxSystem::set_sends_assess_magic(Handle effect, bool sends) {
    Effect* fx = get(effect);
    if (!fx) return;
    fx->def.send_assess_magic = sends;
    for (Handle h : fx->child_list) {
        if (Effect* c = get(h)) c->def.send_assess_magic = sends;
    }
    if (fx->root == fx->self) {
        for (Handle h : fx->fx_list) {
            Effect* c = get(h);
            if (!c) continue;
            c->def.send_assess_magic = sends;
            for (Handle g : c->child_list) {
                if (Effect* child = get(g)) child->def.send_assess_magic = sends;
            }
        }
    }
}

void VisualFxSystem::set_collision_candidates(Handle effect, const std::vector<int32_t>& actors) {
    if (Effect* fx = get(effect)) fx->candidates = actors;
}

void VisualFxSystem::set_duration(Handle effect, float seconds) {
    if (Effect* fx = get(effect)) fx->def.em_fx_life_span = seconds;
}

void VisualFxSystem::set_position(Handle effect, const Vec3& position) {
    if (Effect* fx = get(effect)) fx->transform.position = position;
}

bool VisualFxSystem::alive(Handle effect) const { return get(effect) != nullptr; }

int32_t VisualFxSystem::state(Handle effect) const {
    const Effect* fx = get(effect);
    return fx ? fx->state : -1;
}

int32_t VisualFxSystem::level(Handle effect) const {
    const Effect* fx = get(effect);
    return fx ? fx->level : 0;
}

bool VisualFxSystem::finished(Handle effect) const {
    const Effect* fx = get(effect);
    return !fx || finished(*fx);
}

bool VisualFxSystem::looping(Handle effect) const {
    const Effect* fx = get(effect);
    return fx && looping(*fx);
}

int32_t VisualFxSystem::target_actor(Handle effect) const {
    const Effect* fx = get(effect);
    return fx ? fx->target.actor : -1;
}

bool VisualFxSystem::projectile(Handle effect) const {
    const Effect* fx = get(effect);
    return fx && fx->projectile;
}

bool VisualFxSystem::can_be_deleted(Handle effect) const {
    const Effect* fx = get(effect);
    if (!fx) return true;
    if (!fx->killed) return false;
    for (Handle h : fx->fx_list) {
        const Effect* c = get(h);
        if (c && !c->killed) return false;
    }
    return true;
}

bool VisualFxSystem::sends_assess_magic(Handle effect) const {
    const Effect* fx = get(effect);
    if (!fx) return false;
    if (fx->def.send_assess_magic) return true;
    for (Handle h : fx->child_list) {
        const Effect* c = get(h);
        if (c && c->def.send_assess_magic) return true;
    }
    for (Handle h : fx->fx_list) {
        const Effect* c = get(h);
        if (c && c->def.send_assess_magic) return true;
    }
    return false;
}

std::vector<int32_t> VisualFxSystem::collided(Handle effect) const {
    const Effect* fx = get(effect);
    return fx ? fx->collided : std::vector<int32_t>{};
}

std::string VisualFxSystem::name(Handle effect) const {
    const Effect* fx = get(effect);
    return fx ? fx->name : std::string();
}

}
