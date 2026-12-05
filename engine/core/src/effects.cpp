#include "gp/effects.h"

#include "gp/graphics.h"
#include "gp/sky_pfx.h"

#include "gp/model.h"
#include "gp/texture.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <sstream>

namespace gp {

namespace {

constexpr const char* kArrowStripTexture = "ARROWSTRIP.TGA";
constexpr const char* kFlashTexture = "LIGHTNINGNEU_BIG_A0.TGA";
constexpr const char* kBurnMarkTexture = "FIREBALLQUADMARK.TGA";

constexpr float kRadians = 3.14159265f / 180.0f;
constexpr int kMaxAnimationFrames = 64;
constexpr int kVisualFxLevels = 32;
constexpr float kMinFlameSprite = 8.0f;
constexpr float kWindFrameRate = 30.0f;

Vec3 parse_vec3(const std::string& text, Vec3 fallback) {
    float v[3] = {fallback.x, fallback.y, fallback.z};
    const int read = std::sscanf(text.c_str(), "%f %f %f", &v[0], &v[1], &v[2]);
    (void)fallback;
    if (read <= 0) return Vec3{};
    if (read < 3) v[2] = 0;
    if (read < 2) v[1] = 0;
    return Vec3{v[0], v[1], v[2]};
}

SpriteBlend blend_from_name(const std::string& name) {
    const std::string upper = to_upper_ascii(name);
    if (upper == "ADD") return SpriteBlend::Add;
    if (upper == "MUL" || upper == "MUL2") return SpriteBlend::Multiply;
    return SpriteBlend::Blend;
}

SpriteBlend blend_from_function(uint32_t function) {
    if (function == 3) return SpriteBlend::Add;
    if (function == 5 || function == 6) return SpriteBlend::Multiply;
    return SpriteBlend::Blend;
}

std::string strip_extension(const std::string& name) {
    std::string out = to_upper_ascii(name);
    const auto dot = out.rfind('.');
    if (dot != std::string::npos) out.resize(dot);
    return out;
}

std::string mob_scheme(const std::string& visual) {
    std::string scheme = strip_extension(visual);
    if (const auto underscore = scheme.find('_'); underscore != std::string::npos) scheme.resize(underscore);
    return scheme;
}

Vec3 model_node_position(const Vfs& vfs, const Vob& vob, const std::string& node_name) {
    const std::string visual = to_upper_ascii(vob.visual);
    if (!visual.ends_with(".ASC") && !visual.ends_with(".MDS")) return vob.transform.position;
    const std::string base = strip_extension(visual);
    ModelHierarchy hierarchy;
    bool parsed = false;
    for (const char* extension : {".MDL", ".MDH"}) {
        const auto data = vfs.read(base + extension);
        if (!data.empty() && parse_model_chunks(data, &hierarchy, nullptr)) {
            parsed = true;
            break;
        }
    }
    const int node = parsed ? hierarchy.find(to_upper_ascii(node_name)) : -1;
    if (node < 0) return vob.transform.position;
    const auto pose = rest_pose(hierarchy, false);
    return vob.transform.apply(pose[node].translation());
}

Vec3 rotate(const Transform& t, const Vec3& v) {
    const auto& m = t.rotation;
    return Vec3{m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
                m[6] * v.x + m[7] * v.y + m[8] * v.z};
}

}

std::vector<float> parse_keys(const std::string& text) {
    std::vector<float> keys;
    std::istringstream words(text);
    std::string word;
    while (words >> word) {
        word.erase(std::remove(word.begin(), word.end(), '['), word.end());
        word.erase(std::remove(word.begin(), word.end(), ']'), word.end());
        if (word.empty()) break;
        keys.push_back(std::strtof(word.c_str(), nullptr));
    }
    return keys;
}

Vec3 particle_direction(float head, float elevation) {
    return Vec3{-std::sin(head) * std::cos(elevation), std::sin(elevation), std::cos(head) * std::cos(elevation)};
}

bool first_letter(const std::string& text, char letter) {
    return !text.empty() && (text[0] == letter || text[0] == char(std::toupper(static_cast<unsigned char>(letter))));
}

bool load_particle_def(DaedalusVm& vm, const std::string& name, ParticleDef& def, std::string& texture_name) {
    const int32_t symbol = vm.script().index_of(name);
    if (symbol < 0 || vm.script().symbols[symbol].type != DaedalusType::Instance) {
        return false;
    }
    DaedalusInstance* instance = vm.init_instance(static_cast<uint32_t>(symbol));
    if (!instance) {
        return false;
    }
    auto f = [&](const char* member) { return vm.get_float(*instance, std::string("C_PARTICLEFX.") + member); };
    auto i = [&](const char* member) { return vm.get_int(*instance, std::string("C_PARTICLEFX.") + member); };
    auto s = [&](const char* member) { return vm.get_string(*instance, std::string("C_PARTICLEFX.") + member); };

    def.name = to_upper_ascii(name);
    def.pps = std::max(0.0f, f("PPSVALUE"));
    def.looping = i("PPSISLOOPING") != 0;
    def.shape = to_upper_ascii(s("SHPTYPE_S"));
    def.shape_dim = parse_vec3(s("SHPDIM_S"), Vec3{});
    def.offset = parse_vec3(s("SHPOFFSETVEC_S"), Vec3{});
    def.volume = i("SHPISVOLUME") != 0;
    def.direction_mode = to_upper_ascii(s("DIRMODE_S"));
    def.head = f("DIRANGLEHEAD");
    def.head_variance = f("DIRANGLEHEADVAR");
    def.elevation = f("DIRANGLEELEV");
    def.elevation_variance = f("DIRANGLEELEVVAR");
    def.velocity = f("VELAVG") * 1000.0f;
    def.velocity_variance = f("VELVAR") * 1000.0f;
    def.life = std::max(0.01f, f("LSPPARTAVG") / 1000.0f);
    def.life_variance = f("LSPPARTVAR") / 1000.0f;
    const Vec3 gravity = parse_vec3(s("FLYGRAVITY_S"), Vec3{});
    def.gravity = Vec3{gravity.x * 1e6f, gravity.y * 1e6f, gravity.z * 1e6f};
    texture_name = s("VISNAME_S");
    def.texture_fps = f("VISTEXANIFPS");
    def.texture_looping = i("VISTEXANIISLOOPING") != 0;
    def.color_start = parse_vec3(s("VISTEXCOLORSTART_S"), Vec3{255, 255, 255});
    def.color_end = parse_vec3(s("VISTEXCOLOREND_S"), def.color_start);
    const Vec3 size = parse_vec3(s("VISSIZESTART_S"), Vec3{10, 10, 10});
    def.size_start = Vec2{size.x, size.y};
    def.size_end_scale = f("VISSIZEENDSCALE");
    def.blend = blend_from_name(s("VISALPHAFUNC_S"));
    def.alpha_start = f("VISALPHASTART");
    def.alpha_end = f("VISALPHAEND");
    def.flock_strength = f("FLOCKSTRENGTH");
    const std::string flock = to_upper_ascii(s("FLOCKMODE"));
    def.flock_mode = 0;
    if (flock.find("NONE") != std::string::npos) def.flock_mode = 0;
    if (flock.find("WIND") != std::string::npos) def.flock_mode = 1;
    if (flock.find("PLANTS") != std::string::npos) def.flock_mode = 2;
    def.pps_keys = parse_keys(s("PPSSCALEKEYS_S"));
    def.pps_fps = f("PPSFPS");
    def.pps_smooth = i("PPSISSMOOTH") != 0;
    def.shape_keys = parse_keys(s("SHPSCALEKEYS_S"));
    def.shape_fps = f("SHPSCALEFPS");
    def.shape_smooth = i("SHPSCALEISSMOOTH") != 0;
    def.shape_looping = i("SHPSCALEISLOOPING") != 0;
    def.shape_object = first_letter(s("SHPFOR_S"), 'o');
    const std::pair<const char*, ParticleShape> shapes[] = {{"POINT", ParticleShape::Point},   {"LINE", ParticleShape::Line},
                                                            {"BOX", ParticleShape::Box},       {"CIRCLE", ParticleShape::Circle},
                                                            {"SPHERE", ParticleShape::Sphere}, {"MESH", ParticleShape::Mesh}};
    def.shape_kind = ParticleShape::Point;
    for (const auto& [word, kind] : shapes) {
        if (def.shape.find(word) != std::string::npos) {
            def.shape_kind = kind;
            break;
        }
    }
    def.radius = std::strtof(s("SHPDIM_S").c_str(), nullptr);
    const std::string distribution = to_upper_ascii(s("SHPDISTRIBTYPE_S"));
    def.distribution = distribution.find("RAND") != std::string::npos   ? ParticleDistribution::Random
                       : distribution.find("UNI") != std::string::npos  ? ParticleDistribution::Uniform
                       : distribution.find("WALK") != std::string::npos ? ParticleDistribution::Walk
                                                                        : ParticleDistribution::Random;
    def.walk_speed = f("SHPDISTRIBWALKSPEED");
    const std::string dir_for = s("DIRFOR_S");
    def.direction_frame = first_letter(dir_for, 'o') ? 1 : first_letter(dir_for, 'f') ? 2 : 0;
    def.direction = def.direction_mode.find("DIR") != std::string::npos      ? ParticleDirection::Dir
                    : def.direction_mode.find("TARGET") != std::string::npos ? ParticleDirection::Target
                    : def.direction_mode.find("MESH") != std::string::npos && def.shape_kind == ParticleShape::Mesh
                        ? ParticleDirection::Mesh
                        : ParticleDirection::None;
    def.target_object = first_letter(s("DIRMODETARGETFOR_S"), 'o');
    def.target = parse_vec3(s("DIRMODETARGETPOS_S"), Vec3{});
    {
        const float head = def.head * kRadians;
        const float elevation = def.elevation * kRadians;
        const float head_var = def.head_variance * kRadians;
        const float elevation_var = def.elevation_variance * kRadians;
        Vec3 low = particle_direction(head, elevation);
        Vec3 high = low;
        if (head_var != 0 || elevation_var != 0) {
            const std::vector<float> heads = head_var != 0 ? std::vector<float>{head - head_var, head + head_var} : std::vector<float>{head};
            const std::vector<float> elevations =
                elevation_var != 0 ? std::vector<float>{elevation - elevation_var, elevation + elevation_var} : std::vector<float>{elevation};
            for (float h : heads) {
                for (float e : elevations) {
                    const Vec3 d = particle_direction(h, e);
                    low = Vec3{std::min(low.x, d.x), std::min(low.y, d.y), std::min(low.z, d.z)};
                    high = Vec3{std::max(high.x, d.x), std::max(high.y, d.y), std::max(high.z, d.z)};
                }
            }
        }
        def.box_min = low;
        def.box_size = Vec3{high.x - low.x, high.y - low.y, high.z - low.z};
    }
    def.texture_mode = i("VISTEXANIISLOOPING");
    const std::string orientation = to_upper_ascii(s("VISORIENTATION_S"));
    def.orientation = orientation.find("NONE") != std::string::npos     ? ParticleOrientation::None
                      : orientation.find("VELO3D") != std::string::npos ? ParticleOrientation::Velocity3d
                      : orientation.find("VEL") != std::string::npos    ? ParticleOrientation::Velocity
                      : orientation.find("VOB") != std::string::npos    ? ParticleOrientation::Vob
                                                                        : ParticleOrientation::None;
    def.quad = i("VISTEXISQUADPOLY") != 0 || def.orientation == ParticleOrientation::Vob;
    def.emitter_frame = i("USEEMITTERSFOR") != 0;
    def.collision = i("FLYCOLLDET_B");
    def.create_em = to_upper_ascii(strip_extension(s("PPSCREATEEM_S")));
    def.create_em_delay = f("PPSCREATEEMDELAY");
    def.one_shot = !def.looping && def.pps_keys.empty();
    {
        std::istringstream hours(s("TIMESTARTEND_S"));
        float start = 0;
        float end = 0;
        hours >> start >> end;
        if (start == 0 && end == 0) {
            def.hour_start = def.hour_end = -1;
        } else {
            def.hour_start = start;
            def.hour_end = end;
        }
    }
    return true;
}

void build_effects(const World& world, const Vfs& vfs, const DaedalusScript* particle_script, EffectScene& scene,
                   const std::vector<LensFlareFxDef>* flare_presets, const std::vector<std::string>* preload_visuals) {
    std::unique_ptr<DaedalusVm> vm;
    if (particle_script) vm = std::make_unique<DaedalusVm>(*particle_script);

    std::unordered_map<std::string, uint32_t> texture_index;
    std::unordered_map<std::string, uint32_t> sprite_index;
    std::unordered_map<std::string, int64_t> definition_index;

    auto texture = [&](const std::string& compiled) {
        const auto [it, inserted] = texture_index.try_emplace(compiled, static_cast<uint32_t>(scene.textures.size()));
        if (inserted) scene.textures.push_back(compiled);
        return it->second;
    };
    auto sprite = [&](const std::string& source) {
        if (is_generated_texture(source)) {
            const auto [it, inserted] = sprite_index.try_emplace(source, static_cast<uint32_t>(scene.sprite_textures.size()));
            if (inserted) scene.sprite_textures.push_back(SpriteTexture{{texture(source)}});
            return it->second;
        }
        const std::string base = strip_extension(source);
        const auto [it, inserted] = sprite_index.try_emplace(base, static_cast<uint32_t>(scene.sprite_textures.size()));
        if (!inserted) return it->second;
        SpriteTexture sprite_texture;
        if (base.size() > 3 && base.ends_with("_A0")) {
            const std::string prefix = base.substr(0, base.size() - 1);
            for (int frame = 0; frame < kMaxAnimationFrames; ++frame) {
                const std::string name = compiled_texture_name(prefix + std::to_string(frame) + ".TGA");
                if (!vfs.find(name)) break;
                sprite_texture.frames.push_back(texture(name));
            }
        }
        if (sprite_texture.frames.empty()) {
            const std::string name = compiled_texture_name(base + ".TGA");
            if (!vfs.find(name)) ++scene.stats.missing_textures;
            sprite_texture.frames.push_back(texture(name));
        }
        scene.sprite_textures.push_back(std::move(sprite_texture));
        return it->second;
    };

    std::unordered_map<std::string, int64_t> flare_index;
    auto flare_fx = [&](const std::string& name) -> int64_t {
        const auto [it, inserted] = flare_index.try_emplace(name, -1);
        if (!inserted || !flare_presets) return it->second;
        for (const LensFlareFxDef& fx : *flare_presets) {
            if (fx.name != name) continue;
            std::vector<uint32_t> sprites;
            for (const LensFlareDef& flare : fx.flares) sprites.push_back(sprite(flare.texture));
            it->second = static_cast<int64_t>(scene.flare_fx.size());
            scene.flare_fx.push_back(fx);
            scene.flare_sprites.push_back(std::move(sprites));
            break;
        }
        return it->second;
    };

    std::function<int64_t(const std::string&)> particle = [&](const std::string& name) -> int64_t {
        const auto found = definition_index.find(name);
        if (found != definition_index.end()) return found->second;
        definition_index.emplace(name, -1);
        if (!vm) return -1;
        ParticleDef def;
        std::string texture_name;
        if (!load_particle_def(*vm, name, def, texture_name) || texture_name.empty()) return -1;
        def.texture = sprite(texture_name);
        const int64_t index = static_cast<int64_t>(scene.definitions.size());
        definition_index[name] = index;
        scene.definition_names.emplace(name, static_cast<uint32_t>(index));
        const std::string dependent = def.create_em;
        scene.definitions.push_back(std::move(def));
        if (!dependent.empty()) scene.definitions[static_cast<size_t>(index)].dependent = static_cast<int32_t>(particle(dependent));
        return index;
    };

    auto add_vob = [&](const Vob& vob, int32_t group, int32_t index) {
        if (!vob.lens_flare.empty()) {
            const int64_t fx = flare_fx(to_upper_ascii(vob.lens_flare));
            if (fx >= 0) {
                const Vec3 color = vob.light.present ? vob.light.color : Vec3{255, 255, 255};
                scene.flares.push_back(FlareEmitter{vob.transform.position, color, static_cast<uint32_t>(fx), group});
            } else {
                ++scene.stats.missing_flares;
            }
        }
        if (vob.light.present && !vob.light.is_static && vob.light.turned_on && vob.light.range > 0 && group >= 0) {
            scene.lights.push_back(EffectLight{vob.transform.position, vob.light, group});
        }
        if (!vob.show_visual || vob.visual.empty()) return;
        const std::string visual = to_upper_ascii(vob.visual);
        if (visual.ends_with(".PFX")) {
            const int64_t definition = particle(strip_extension(visual));
            if (definition < 0) {
                ++scene.stats.missing_effects;
                return;
            }
            scene.emitters.push_back(Emitter{static_cast<uint32_t>(definition), vob.transform, group, 1.0f, index,
                                             !vob.pfx_controller || vob.pfx_start_on});
        } else if (visual.ends_with(".TGA")) {
            Decal decal;
            decal.texture = sprite(visual);
            decal.transform = vob.transform;
            decal.camera_align = vob.camera_align;
            if (vob.decal.present) {
                decal.size = vob.decal.dimension;
                decal.offset = vob.decal.offset;
                decal.animation_fps = vob.decal.animation_fps;
                decal.blend = blend_from_function(vob.decal.alpha_function);
                decal.alpha = vob.decal.alpha_weight / 255.0f;
                decal.daylight = !vob.decal.ignore_daylight;
            }
            decal.group = group;
            scene.decals.push_back(decal);
        }
    };

    std::unordered_map<std::string, std::vector<Vob>> fire_trees;
    for (size_t vob_index = 0; vob_index < world.vobs.size(); ++vob_index) {
        const Vob& vob = world.vobs[vob_index];
        add_vob(vob, -1, static_cast<int32_t>(vob_index));
        if (!vob.class_name.starts_with("oCMobFire")) continue;
        const std::string tree_name = vob.fire_vobtree.empty() ? "FIRETREE_SMALL.ZEN" : to_upper_ascii(vob.fire_vobtree);
        auto [tree, inserted] = fire_trees.try_emplace(tree_name);
        if (inserted) load_vob_archive(vfs.read(tree_name), tree->second);
        if (tree->second.empty()) {
            ++scene.stats.missing_fire_trees;
            continue;
        }
        const auto group = static_cast<int32_t>(scene.groups.size());
        scene.groups.push_back(mob_scheme(to_upper_ascii(vob.visual)));
        scene.group_vobs.push_back(static_cast<int32_t>(vob_index));
        const Vec3 slot = model_node_position(vfs, vob, vob.fire_slot);
        const Vec3 root = tree->second.front().transform.position;
        for (Vob part : tree->second) {
            const Vec3 p = part.transform.position;
            part.transform.position = Vec3{slot.x + p.x - root.x, slot.y + p.y - root.y, slot.z + p.z - root.z};
            add_vob(part, group, -1);
        }
        ++scene.stats.fire_trees;
    }
    if (preload_visuals) {
        for (const std::string& raw : *preload_visuals) {
            const std::string visual = to_upper_ascii(raw);
            if (visual.ends_with(".PFX")) {
                particle(strip_extension(visual));
            } else if (visual.ends_with(".TGA")) {
                scene.visual_sprites.emplace(visual, sprite(visual));
            } else if (!visual.empty() && visual.find('.') == std::string::npos) {
                particle(visual);
                for (int level = 1; level < kVisualFxLevels; ++level) particle(visual + "_L" + std::to_string(level));
            }
        }
    }
    scene.stats.emitters = scene.emitters.size();
    scene.stats.decals = scene.decals.size();
    scene.stats.flares = scene.flares.size();
    scene.glow = sprite(kGlowTexture);
    scene.arrow_strip = sprite(kArrowStripTexture);
    scene.flash = sprite(kFlashTexture);
    scene.burn_mark = sprite(kBurnMarkTexture);
    scene.sun_flare = static_cast<int32_t>(flare_fx("ZSUN_FLARE"));
    if (scene.sun_flare >= 0) {
        const LensFlareFxDef rings = sun_flare_with_rings(scene.flare_fx[static_cast<size_t>(scene.sun_flare)]);
        if (rings.flares.size() == scene.flare_fx[static_cast<size_t>(scene.sun_flare)].flares.size()) {
            scene.sun_flare_rings = scene.sun_flare;
        } else {
            std::vector<uint32_t> sprites;
            for (const LensFlareDef& flare : rings.flares) sprites.push_back(sprite(flare.texture));
            scene.sun_flare_rings = static_cast<int32_t>(scene.flare_fx.size());
            scene.flare_fx.push_back(rings);
            scene.flare_sprites.push_back(std::move(sprites));
        }
    }
    if (vm) {
        ParticleDef def;
        std::string texture_name;
        if (load_particle_def(*vm, "ZSKYNIGHT1", def, texture_name) && !texture_name.empty()) {
            def.texture = sprite(texture_name);
            scene.sky_pfx_trail = sprite(kShootingStarTrailTexture);
            Image spark;
            if (decode_ztex(vfs.read(compiled_texture_name(strip_extension(texture_name) + ".TGA")), spark)) {
                scene.sky_pfx_head = brightest_point(spark);
            }
            scene.sky_pfx = static_cast<int32_t>(scene.definitions.size());
            scene.definitions.push_back(std::move(def));
        }
        ParticleDef underwater;
        if (load_particle_def(*vm, "ZUNDERWATER", underwater, texture_name) && !texture_name.empty()) {
            underwater.texture = sprite(texture_name);
            scene.underwater_pfx = static_cast<int32_t>(scene.definitions.size());
            scene.definitions.push_back(std::move(underwater));
        }
    }
}

ParticleSimulator::ParticleSimulator(const EffectScene& scene)
    : scene_(scene), particles_(scene.emitters.size()), states_(scene.emitters.size()) {
    for (size_t e = 0; e < scene.emitters.size(); ++e) {
        if (!scene.emitters[e].active) states_[e].stopped = true;
    }
}

void ParticleSimulator::set_vob_output(int32_t vob, bool on) {
    if (vob < 0) return;
    for (size_t e = 0; e < scene_.emitters.size(); ++e) {
        if (scene_.emitters[e].vob != vob) continue;
        State& state = states_[e];
        state.stopped = !on;
        if (!on) continue;
        state.started = false;
        state.pps_key = 0;
        state.carry = 0;
    }
}

size_t ParticleSimulator::particle_count() const { return pool_used_; }

std::vector<uint8_t> EffectScene::group_states(float minutes_of_day, const std::function<int(int32_t)>& fire_state) const {
    std::vector<uint8_t> states(groups.size(), 0);
    for (size_t g = 0; g < groups.size(); ++g) {
        const int32_t vob = g < group_vobs.size() ? group_vobs[g] : -1;
        const int state = fire_state && vob >= 0 ? fire_state(vob) : -1;
        states[g] = state >= 0 ? state == 1 : mob_routine_state(mob_routines, groups[g], minutes_of_day) == 1;
    }
    return states;
}

float ParticleSimulator::rand_signed() {
    random_ = random_ * 1664525u + 1013904223u;
    const float r = float((random_ >> 9) % 32768u);
    return (r - 16383.5f) / 16383.5f;
}

float ParticleSimulator::rand_unit() {
    random_ = random_ * 1664525u + 1013904223u;
    return float((random_ >> 9) % 32768u) / 32767.0f;
}

bool ParticleSimulator::in_hours(const ParticleDef& def, float sky_time) const {
    if (def.hour_end == -1) return true;
    float hour = sky_time * 24.0f + 12.0f;
    float start = def.hour_start;
    float end = def.hour_end;
    if (end < start) {
        if (hour < start) hour += 24.0f;
        end += 24.0f;
    }
    if (end == start) return false;
    const float f = (hour - start) / (end - start);
    return f >= 0.0f && f <= 1.0f;
}

int ParticleSimulator::particles_this_frame(const ParticleDef& def, State& state, float dt_ms) {
    float rate = def.pps;
    const size_t keys = def.pps_keys.size();
    if (def.pps_fps > 0 && keys > 0) {
        const size_t i = std::min(static_cast<size_t>(std::max(state.pps_key, 0.0f)), keys - 1);
        float k = def.pps_keys[i];
        if (def.pps_smooth) k += (def.pps_keys[(i + 1) % keys] - k) * (state.pps_key - float(i));
        rate = k * def.pps;
        state.pps_key += def.pps_fps * 0.001f * dt_ms;
        if (static_cast<size_t>(state.pps_key) >= keys) {
            if (!def.looping) {
                state.stopped = true;
                state.pps_key = float(keys - 1);
            } else {
                while (state.pps_key >= float(keys)) state.pps_key -= float(keys);
            }
        }
    } else if (state.stopped) {
        return static_cast<int>(def.pps);
    }
    const float x = rate * 0.001f * dt_ms + state.carry;
    const float whole = std::floor(x);
    state.carry = x - whole;
    return static_cast<int>(whole);
}

float ParticleSimulator::shape_scale(const ParticleDef& def, State& state, float dt_ms) {
    const size_t keys = def.shape_keys.size();
    if (def.shape_fps <= 0 || keys == 0) return 1.0f;
    const size_t i = static_cast<size_t>(std::max(state.shape_key, 0.0f));
    if (i > keys) return 1.0f;
    const size_t at = std::min(i, keys - 1);
    float k = def.shape_keys[at];
    if (def.shape_smooth) k += (def.shape_keys[(at + 1) % keys] - k) * (state.shape_key - float(at));
    state.shape_key += def.shape_fps * 0.001f * dt_ms;
    if (static_cast<size_t>(state.shape_key) >= keys) {
        if (!def.shape_looping) {
            state.shape_key = float(keys - 1);
        } else {
            while (state.shape_key >= float(keys)) state.shape_key -= float(keys);
        }
    }
    return k;
}

Vec3 ParticleSimulator::shape_point(const ParticleDef& def, State& state, float& cursor, float step) {
    (void)state;
    const bool even = def.distribution != ParticleDistribution::Random;
    switch (def.shape_kind) {
        case ParticleShape::Line: {
            float t = 0;
            if (even) {
                t = 2.0f * cursor - 1.0f;
                cursor += step;
            } else {
                t = rand_signed();
            }
            return Vec3{0, t * def.shape_dim.x, 0};
        }
        case ParticleShape::Box: {
            const float x = rand_signed();
            const float y = rand_signed();
            const float z = rand_signed();
            return Vec3{x * def.shape_dim.x, y * def.shape_dim.y, z * def.shape_dim.z};
        }
        case ParticleShape::Circle: {
            float angle = 0;
            if (even) {
                angle = 2.0f * cursor * 3.14159265f;
                cursor += step;
            } else {
                angle = rand_unit() * 2.0f * 3.14159265f;
            }
            const float r = def.volume ? def.radius * rand_unit() : def.radius;
            return Vec3{-std::sin(angle) * r, 0, std::cos(angle) * r};
        }
        case ParticleShape::Sphere: {
            Vec3 d{rand_signed(), rand_signed(), rand_signed()};
            const float length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            d = length > 0 ? Vec3{d.x / length, d.y / length, d.z / length} : Vec3{0, 1, 0};
            const float r = def.volume ? def.radius * rand_unit() : def.radius;
            return Vec3{d.x * r, d.y * r, d.z * r};
        }
        default: return Vec3{};
    }
}

Vec3 ParticleSimulator::world_of(const Emitter& emitter, const ParticleDef& def, const Vec3& position) const {
    if (!def.emitter_frame) return position;
    const Vec3 rotated = rotate(emitter.transform, position);
    Vec3 out{rotated.x + emitter.transform.position.x, rotated.y + emitter.transform.position.y,
             rotated.z + emitter.transform.position.z};
    if (def.shape_object) {
        const Vec3 offset = rotate(emitter.transform, def.offset);
        out = Vec3{out.x + offset.x, out.y + offset.y, out.z + offset.z};
    }
    return out;
}

const Emitter& ParticleSimulator::emitter(uint32_t index) const {
    return index < scene_.emitters.size() ? scene_.emitters[index] : dynamic_[index - scene_.emitters.size()].emitter;
}

const ParticleDef& ParticleSimulator::definition(uint32_t index) const {
    return index < scene_.emitters.size() ? scene_.definitions[scene_.emitters[index].definition]
                                          : dynamic_[index - scene_.emitters.size()].def;
}

uint32_t ParticleSimulator::spawn(const ParticleDef& def, const Transform& transform) {
    size_t slot = 0;
    while (slot < dynamic_.size() && dynamic_[slot].used) ++slot;
    if (slot == dynamic_.size()) {
        dynamic_.emplace_back();
        particles_.emplace_back();
        states_.emplace_back();
    }
    Dynamic& d = dynamic_[slot];
    d.emitter = Emitter{0, transform, -1};
    d.def = def;
    d.used = true;
    d.released = false;
    const uint32_t index = static_cast<uint32_t>(scene_.emitters.size() + slot);
    clear_emitter(index);
    states_[index] = State{};
    return index;
}

void ParticleSimulator::place(uint32_t emitter, const Transform& transform) {
    if (emitter >= scene_.emitters.size()) dynamic_[emitter - scene_.emitters.size()].emitter.transform = transform;
}

ParticleDef* ParticleSimulator::dynamic_definition(uint32_t emitter) {
    return emitter >= scene_.emitters.size() ? &dynamic_[emitter - scene_.emitters.size()].def : nullptr;
}

void ParticleSimulator::stop_output(uint32_t emitter) {
    if (emitter < states_.size()) states_[emitter].stopped = true;
}

void ParticleSimulator::release(uint32_t emitter) {
    if (emitter < scene_.emitters.size()) return;
    states_[emitter].stopped = true;
    dynamic_[emitter - scene_.emitters.size()].released = true;
}

void ParticleSimulator::release_when_dead(uint32_t emitter) {
    if (emitter < scene_.emitters.size()) return;
    dynamic_[emitter - scene_.emitters.size()].remove_when_dead = true;
}

void ParticleSimulator::discard(uint32_t emitter) {
    if (emitter < scene_.emitters.size()) return;
    clear_emitter(emitter);
    dynamic_[emitter - scene_.emitters.size()].used = false;
}

void ParticleSimulator::set_alpha(uint32_t emitter, float alpha) {
    if (emitter >= scene_.emitters.size()) dynamic_[emitter - scene_.emitters.size()].emitter.alpha = alpha;
}

void ParticleSimulator::set_looping(uint32_t emitter, bool looping) {
    if (ParticleDef* def = dynamic_definition(emitter)) def->looping = looping;
}

bool ParticleSimulator::dead(uint32_t emitter) const {
    const State& state = states_[emitter];
    return state.started && state.stopped && particles_[emitter].empty();
}

void ParticleSimulator::check_dependent(uint32_t e, float dt_ms, bool emitting) {
    const ParticleDef& def = definition(e);
    State& state = states_[e];
    if (def.dependent < 0 || state.create_em_spawned) return;
    state.create_em_timer += emitting ? 2.0f * dt_ms : dt_ms;
    if (state.create_em_timer < def.create_em_delay) return;
    Transform at;
    at.position = emitter(e).transform.position;
    const uint32_t child = spawn(scene_.definitions[static_cast<size_t>(def.dependent)], at);
    dynamic_[child - scene_.emitters.size()].remove_when_dead = true;
    states_[e].create_em_spawned = true;
}

void ParticleSimulator::clear_emitter(uint32_t e) {
    pool_used_ -= particles_[e].size();
    particles_[e].clear();
}

void ParticleSimulator::create(size_t emitter_index, int count, float dt_ms) {
    const Emitter& emitter = this->emitter(static_cast<uint32_t>(emitter_index));
    const ParticleDef& def = definition(static_cast<uint32_t>(emitter_index));
    State& state = states_[emitter_index];
    auto& list = particles_[emitter_index];
    if (list.empty()) {
        state.bbox_countdown = 0;
        state.bbox_valid = false;
    }
    const float scale = shape_scale(def, state, dt_ms);
    float cursor = 0;
    float step = 0;
    if (def.distribution == ParticleDistribution::Uniform) {
        state.walk = 0;
        step = 1.0f / float(count);
    } else if (def.distribution == ParticleDistribution::Walk) {
        state.walk += def.walk_speed * dt_ms;
        if (state.walk > 1.0f) state.walk -= std::floor(state.walk);
        cursor = state.walk;
        step = def.walk_speed * dt_ms / float(count);
    }
    const Transform& t = emitter.transform;
    const Vec3 rotated_offset = rotate(t, def.offset);
    for (int n = 0; n < count; ++n) {
        if (pool_used_ >= kParticlePool) break;
        Vec3 p = shape_point(def, state, cursor, step);
        p = Vec3{p.x * scale, p.y * scale, p.z * scale};
        Particle particle;
        Vec3 world;
        if (def.shape_object) {
            const Vec3 r = rotate(t, p);
            world = Vec3{t.position.x + rotated_offset.x + r.x, t.position.y + rotated_offset.y + r.y,
                         t.position.z + rotated_offset.z + r.z};
        } else {
            world = Vec3{t.position.x + def.offset.x + p.x, t.position.y + def.offset.y + p.y, t.position.z + def.offset.z + p.z};
        }
        particle.world = world;
        particle.position = def.emitter_frame ? p : world;
        const float speed_random = rand_signed();
        Vec3 direction;
        switch (def.direction) {
            case ParticleDirection::Dir:
                direction = Vec3{def.box_min.x + rand_unit() * def.box_size.x, def.box_min.y + rand_unit() * def.box_size.y,
                                 def.box_min.z + rand_unit() * def.box_size.z};
                break;
            case ParticleDirection::Target: {
                const Vec3 target = def.target_object ? t.apply(def.target) : def.target;
                direction = Vec3{target.x - particle.position.x, target.y - particle.position.y, target.z - particle.position.z};
                break;
            }
            case ParticleDirection::Mesh: direction = Vec3{}; break;
            default: {
                const float x = rand_signed();
                const float y = rand_signed();
                const float z = rand_signed();
                direction = Vec3{x, y, z};
                break;
            }
        }
        if (def.direction != ParticleDirection::Mesh) {
            const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
            direction = length > 0 ? Vec3{direction.x / length, direction.y / length, direction.z / length} : Vec3{};
        }
        const float speed = def.velocity + speed_random * def.velocity_variance;
        particle.velocity = Vec3{direction.x * speed, direction.y * speed, direction.z * speed};
        if (def.direction_frame > 0) particle.velocity = rotate(t, particle.velocity);
        const float life = def.life + rand_signed() * def.life_variance;
        particle.death = state.local + life;
        const float f = 1.0f / (life + 0.005f);
        particle.alpha = def.alpha_start;
        particle.alpha_velocity = (def.alpha_end - def.alpha_start) * f;
        particle.size = def.size_start;
        particle.size_velocity = def.size_end_scale == 1.0f
                                     ? Vec2{}
                                     : Vec2{(def.size_end_scale * def.size_start.x - def.size_start.x) * f,
                                            (def.size_end_scale * def.size_start.y - def.size_start.y) * f};
        particle.color = def.color_start;
        const bool same = def.color_start.x == def.color_end.x && def.color_start.y == def.color_end.y &&
                          def.color_start.z == def.color_end.z;
        particle.color_velocity = same ? Vec3{}
                                       : Vec3{(def.color_end.x - def.color_start.x) * f, (def.color_end.y - def.color_start.y) * f,
                                              (def.color_end.z - def.color_start.z) * f};
        list.push_back(particle);
        ++pool_used_;
    }
    if (!list.empty()) {
        const float y = list.back().world.y;
        if (!state.bbox_valid) {
            state.bbox_min_y = state.bbox_max_y = y;
            state.bbox_valid = true;
        } else {
            state.bbox_min_y = std::min(state.bbox_min_y, y);
            state.bbox_max_y = std::max(state.bbox_max_y, y);
        }
    }
}

void ParticleSimulator::step(const Emitter& emitter, const ParticleDef& def, State& state, Particle& particle, float dt_ms,
                             const ParticleFrame& frame, float inverse_height, float bottom) {
    const float dt = dt_ms * 0.001f;
    if (def.direction_frame == 2) particle.velocity = rotate(emitter.transform, particle.velocity);
    if (def.flock_mode == 1) {
        const float drift = def.flock_strength * dt * kWindFrameRate;
        particle.position = Vec3{particle.position.x + frame.wind.x * drift, particle.position.y + frame.wind.y * drift,
                                 particle.position.z + frame.wind.z * drift};
    }
    const uint32_t counter = collision_counter_++;
    const bool test = def.collision >= 1 && (counter & 4u) == 0 && frame.trace && *frame.trace;
    const Vec3 move{particle.velocity.x * dt, particle.velocity.y * dt, particle.velocity.z * dt};
    if (!test) {
        particle.position = Vec3{particle.position.x + move.x, particle.position.y + move.y, particle.position.z + move.z};
        particle.world = world_of(emitter, def, particle.position);
    } else {
        particle.world = world_of(emitter, def, particle.position);
        const Vec3 from{particle.world.x - move.x, particle.world.y - move.y, particle.world.z - move.z};
        const Vec3 to{particle.world.x + move.x, particle.world.y + move.y, particle.world.z + move.z};
        Vec3 hit;
        Vec3 normal;
        if (!(*frame.trace)(from, to, hit, normal)) {
            particle.position = Vec3{particle.position.x + move.x, particle.position.y + move.y, particle.position.z + move.z};
            particle.world = world_of(emitter, def, particle.position);
        } else {
            const Vec3& v = particle.velocity;
            const float d = 2.0f * (normal.x * v.x + normal.y * v.y + normal.z * v.z);
            const Vec3 reflected{v.x - normal.x * d, v.y - normal.y * d, v.z - normal.z * d};
            if (def.collision == 1) {
                particle.velocity = Vec3{reflected.x * 0.6f, reflected.y * 0.6f, reflected.z * 0.6f};
            } else if (def.collision == 2) {
                particle.velocity = Vec3{reflected.x * 1.6f, reflected.y * 1.6f, reflected.z * 1.6f};
            } else if (def.collision == 3) {
                particle.velocity = Vec3{};
            } else {
                particle.death = 0;
            }
        }
    }
    if (def.flock_mode == 2) {
        const float h = std::clamp((particle.world.y - bottom) * inverse_height + 0.2f, 0.0f, 1.0f);
        const float sway = (1.0f - std::cos(h * 3.14159265f * 0.5f)) * def.flock_strength;
        particle.world = Vec3{particle.world.x + frame.wind.x * sway, particle.world.y + frame.wind.y * sway,
                              particle.world.z + frame.wind.z * sway};
    }
    particle.velocity = Vec3{particle.velocity.x + def.gravity.x * dt, particle.velocity.y + def.gravity.y * dt,
                             particle.velocity.z + def.gravity.z * dt};
    particle.alpha += particle.alpha_velocity * dt;
    particle.size = Vec2{particle.size.x + particle.size_velocity.x * dt, particle.size.y + particle.size_velocity.y * dt};
    particle.color = Vec3{particle.color.x + particle.color_velocity.x * dt, particle.color.y + particle.color_velocity.y * dt,
                          particle.color.z + particle.color_velocity.z * dt};
    particle.age += dt;
    if (state.bbox_countdown == 0) {
        if (!state.bbox_valid) {
            state.bbox_min_y = state.bbox_max_y = particle.world.y;
            state.bbox_valid = true;
        } else {
            state.bbox_min_y = std::min(state.bbox_min_y, particle.world.y);
            state.bbox_max_y = std::max(state.bbox_max_y, particle.world.y);
        }
    }
}

void ParticleSimulator::update(const ParticleFrame& frame) {
    active_.clear();
    const float dt_ms = frame.dt * 1000.0f;
    time_ms_ += dt_ms;
    const float radius_squared = frame.radius * frame.radius;
    for (uint32_t e = 0; e < scene_.emitters.size(); ++e) {
        const Emitter& emitter = scene_.emitters[e];
        const Vec3& p = emitter.transform.position;
        const float dx = p.x - frame.camera.x, dy = p.y - frame.camera.y, dz = p.z - frame.camera.z;
        const bool off = emitter.group >= 0 &&
                         (!frame.groups || size_t(emitter.group) >= frame.groups->size() || !(*frame.groups)[emitter.group]);
        if (off || dx * dx + dy * dy + dz * dz > radius_squared) {
            clear_emitter(e);
            continue;
        }
        update_emitter(e, frame, dt_ms);
    }
    for (size_t slot = 0; slot < dynamic_.size(); ++slot) {
        if (!dynamic_[slot].used) continue;
        const uint32_t e = static_cast<uint32_t>(scene_.emitters.size() + slot);
        update_emitter(e, frame, dt_ms);
        Dynamic& d = dynamic_[slot];
        if ((d.released && particles_[e].empty()) || (d.remove_when_dead && dead(e))) {
            d.used = false;
            active_.pop_back();
        }
    }
}

void ParticleSimulator::update_emitter(uint32_t e, const ParticleFrame& frame, float dt_ms) {
    const Emitter& emitter = this->emitter(e);
    const ParticleDef& def = definition(e);
    auto& list = particles_[e];
    State& state = states_[e];
    active_.push_back(e);
    if (!state.started) {
        state.started = true;
        state.stopped = state.stopped || def.one_shot;
        if (def.one_shot) create(e, particles_this_frame(def, state, dt_ms), dt_ms);
    }
    const float dt = dt_ms * 0.001f;
    for (size_t i = 0; i < list.size();) {
        if (list[i].death < state.local) {
            list[i] = list.back();
            list.pop_back();
            --pool_used_;
            continue;
        }
        ++i;
    }
    if (state.bbox_countdown == 0) state.bbox_valid = false;
    float bottom = state.bbox_min_y;
    float inverse_height = 0;
    if (def.flock_mode == 2 && state.bbox_valid) {
        const float pad = (def.size_start.x + def.size_start.y) * std::max(def.size_end_scale * 0.8f, 1.0f) * 0.5f;
        bottom = state.bbox_min_y - pad;
        const float height = std::abs(state.bbox_max_y + pad - bottom);
        inverse_height = height > 0 ? 1.0f / height : 0;
    }
    for (Particle& particle : list) step(emitter, def, state, particle, dt_ms, frame, inverse_height, bottom);
    const bool emitting = !state.stopped && dt > 0 && in_hours(def, frame.sky_time);
    if (emitting) {
        const int count = particles_this_frame(def, state, dt_ms);
        if (count > 0) create(e, count, dt_ms);
    }
    check_dependent(e, dt_ms, emitting);
    State& after = states_[e];
    after.bbox_countdown = after.bbox_countdown == 0 ? 8 : after.bbox_countdown - 1;
    after.local += dt;
}

bool is_flame_particle(const ParticleDef& def) {
    if (def.blend != SpriteBlend::Add) return false;
    const float size = std::max(def.size_start.x, def.size_start.y);
    if (std::max(size, size * def.size_end_scale) < kMinFlameSprite) return false;
    const std::string name = to_upper_ascii(def.name);
    return name.find("FIRE") != std::string::npos || name.find("FLAME") != std::string::npos ||
           name.find("TORCH") != std::string::npos;
}

FlameExtent flame_extent(const ParticleDef& def) {
    const float life = std::max(0.01f, def.life);
    const float peak = std::max(def.alpha_start, def.alpha_end);
    float visible = life;
    if (peak > 0 && def.alpha_end < def.alpha_start) {
        const float visible_alpha = peak * 0.25f;
        visible = def.alpha_end >= visible_alpha
                      ? life
                      : life * (def.alpha_start - visible_alpha) / (def.alpha_start - def.alpha_end);
    }
    float rise = 0.5f;
    float across = 0.5f;
    if (def.direction_mode == "DIR") {
        const float low = (def.elevation - def.elevation_variance) * kRadians;
        const float high = (def.elevation + def.elevation_variance) * kRadians;
        rise = std::sin(def.elevation * kRadians);
        across = std::max(std::abs(std::cos(low)), std::abs(std::cos(high)));
        if (low <= 0.0f && high >= 0.0f) across = 1.0f;
    }
    const float speed = std::max(0.0f, def.velocity);
    float travel = 0;
    for (int i = 1; i <= 8; ++i) {
        const float t = visible * float(i) / 8.0f;
        travel = std::max(travel, speed * rise * t + 0.5f * def.gravity.y * t * t);
    }
    const float scale = 1.0f + (def.size_end_scale - 1.0f) * visible / life;
    const float size = std::max(def.size_start.x, def.size_start.y) * std::max(0.0f, scale);
    const float spread = def.shape == "CIRCLE" || def.shape == "SPHERE"
                             ? def.shape_dim.x
                             : std::max(def.shape_dim.x, def.shape_dim.z) * 0.5f;
    FlameExtent extent;
    extent.height = std::max(0.0f, def.offset.y + travel + size * 0.5f);
    extent.width = 2.0f * (spread + speed * across * visible) + size;
    return extent;
}

bool flame_near(const EffectScene& scene, const Vec3& light, float radius, Vec3& flame) {
    float best = radius * radius;
    bool found = false;
    auto consider = [&](const Vec3& p) {
        const float dx = p.x - light.x;
        const float dy = p.y - light.y;
        const float dz = p.z - light.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d < best) {
            best = d;
            flame = p;
            found = true;
        }
    };
    for (const Emitter& emitter : scene.emitters) {
        if (scene.definitions[emitter.definition].blend == SpriteBlend::Add) consider(emitter.transform.position);
    }
    for (const Decal& decal : scene.decals) {
        if (decal.blend == SpriteBlend::Add) consider(decal.transform.position);
    }
    return found;
}

}
