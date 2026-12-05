#include "gp/actor.h"

#include "gp/actor_smooth.h"
#include "gp/binary_reader.h"
#include "gp/face.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr uint16_t kMorphProtoMesh = 0xB100;

bool blank_material(const Material& material) {
    return material.texture.empty() && material.color.r == 0 && material.color.g == 0 && material.color.b == 0;
}

void append_lods(SkinnedMesh& out, const ProtoMesh& mesh, uint32_t base_vertex, uint32_t first_range) {
    SkinnedLodGroup group{lod_shape(mesh), first_range, static_cast<uint32_t>(out.ranges.size()) - first_range,
                          static_cast<uint32_t>(out.lods.size()), 0};
    if (group.shape.vertices == 0 || group.range_count == 0) return;
    uint32_t previous = 0;
    for (uint32_t r = first_range; r < first_range + group.range_count; ++r) previous += out.ranges[r].index_count / 3;
    for (uint32_t vertices : lod_level_vertices(group.shape.vertices)) {
        const size_t index_mark = out.lod_indices.size();
        const size_t range_mark = out.lod_ranges.size();
        MeshLod level{vertices, 0, static_cast<uint32_t>(range_mark)};
        uint32_t local_base = base_vertex;
        uint32_t range = first_range;
        for (const ProtoSubmesh& sub : mesh.submeshes) {
            if (!sub.triangles.empty()) {
                const auto triangles = blank_material(sub.material) ? std::vector<std::array<uint16_t, 3>>{}
                                                                    : lod_triangles(sub, vertices);
                out.lod_ranges.push_back(DrawRange{out.ranges[range++].material, static_cast<uint32_t>(out.lod_indices.size()),
                                                   static_cast<uint32_t>(triangles.size() * 3)});
                for (const auto& triangle : triangles) {
                    for (uint16_t index : triangle) out.lod_indices.push_back(local_base + index);
                }
                level.triangles += static_cast<uint32_t>(triangles.size());
            }
            local_base += static_cast<uint32_t>(sub.wedges.size());
        }
        if (float(level.triangles) > kLodLevelGain * float(previous)) {
            out.lod_indices.resize(index_mark);
            out.lod_ranges.resize(range_mark);
            continue;
        }
        previous = level.triangles;
        out.lods.push_back(level);
        ++group.level_count;
    }
    out.lod_groups.push_back(group);
}

void append_submeshes(SkinnedMesh& out, const ProtoMesh& mesh, uint32_t base_vertex, MeshPart part, int32_t node = -1) {
    const auto first_range = static_cast<uint32_t>(out.ranges.size());
    uint32_t local_base = base_vertex;
    for (const ProtoSubmesh& sub : mesh.submeshes) {
        const bool blank = blank_material(sub.material);
        DrawRange range{static_cast<uint32_t>(out.materials.size()), static_cast<uint32_t>(out.indices.size()),
                        blank ? 0 : static_cast<uint32_t>(sub.triangles.size() * 3)};
        out.materials.push_back(sub.material);
        if (!blank) {
            for (const auto& triangle : sub.triangles) {
                for (uint16_t index : triangle) {
                    out.indices.push_back(local_base + index);
                }
            }
        }
        if (!sub.triangles.empty()) {
            out.ranges.push_back(range);
            out.parts.push_back(part);
            out.nodes.push_back(node);
        }
        local_base += static_cast<uint32_t>(sub.wedges.size());
    }
    append_lods(out, mesh, base_vertex, first_range);
}

std::string material_key(const Material& m) {
    return to_upper_ascii(m.texture) + "|" + std::to_string(static_cast<uint32_t>(m.alpha_function)) + "|" +
           std::to_string(m.color.r) + "," + std::to_string(m.color.g) + "," + std::to_string(m.color.b);
}

void replace_token(std::string& text, const std::string& token, const std::string& replacement) {
    const auto at = text.find(token);
    if (at != std::string::npos) {
        text.replace(at, token.size(), replacement);
    }
}

}

std::string vary_texture(const std::string& texture, int variant, int color) {
    std::string out = to_upper_ascii(texture);
    if (variant > 0) replace_token(out, "_V0", "_V" + std::to_string(variant));
    if (color > 0) replace_token(out, "_C0", "_C" + std::to_string(color));
    return out;
}

uint32_t ActorScene::add_material(const Material& material) {
    const auto [it, inserted] = material_slots_.try_emplace(material_key(material), static_cast<uint32_t>(materials.size()));
    if (inserted) {
        materials.push_back(material);
    }
    return it->second;
}

void ActorScene::assign_default_materials(Actor& actor) {
    const ActorAsset& asset = assets[actor.asset];
    actor.materials.clear();
    for (const DrawRange& range : asset.mesh.ranges) {
        actor.materials.push_back(add_material(asset.mesh.materials[range.material]));
    }
}

static bool load_rigid_visual(const Vfs& vfs, const std::string& visual, ProtoMesh& mesh) {
    if (visual.size() < 4) return false;
    const std::string base = visual.substr(0, visual.size() - 4);
    if (visual.ends_with(".3DS")) return parse_proto_mesh(vfs.read(base + ".MRM"), mesh);
    if (visual.ends_with(".MMS")) return parse_morph_mesh(vfs.read(base + ".MMB"), mesh);
    return false;
}

int32_t ActorScene::ensure_held_mesh(const Vfs& vfs, const std::string& visual, int node) {
    if (node < 0 || node > 255) return -1;
    std::string name = to_upper_ascii(visual);
    const std::string key = name + "@" + std::to_string(node);
    if (const auto it = held_index_.find(key); it != held_index_.end()) return it->second;
    int32_t index = -1;
    if (name.ends_with(".3DS") || name.ends_with(".MMS")) {
        ProtoMesh proto;
        if (load_rigid_visual(vfs, name, proto)) {
            HeldMesh held;
            held.key = key;
            append_rigid(held.mesh, proto, static_cast<uint8_t>(node), MeshPart::Attachment);
            if (name.ends_with(".MMS")) {
                auto morph = std::make_shared<MorphMesh>();
                if (load_morph_mesh(vfs.read(name.substr(0, name.size() - 4) + ".MMB"), *morph) && !morph->animations.empty()) {
                    for (const ProtoSubmesh& sub : proto.submeshes) {
                        for (const ProtoWedge& wedge : sub.wedges) held.sources.push_back(wedge.vertex);
                    }
                    held.morph = std::move(morph);
                }
            }
            if (smooth_meshes && !held.morph) smooth_skinned(held.mesh, nullptr);
            for (const DrawRange& range : held.mesh.ranges) {
                held.materials.push_back(add_material(held.mesh.materials[range.material]));
            }
            index = static_cast<int32_t>(held_meshes.size());
            held_meshes.push_back(std::move(held));
        }
    }
    held_index_.emplace(key, index);
    return index;
}

void append_rigid(SkinnedMesh& out, const ProtoMesh& mesh, uint8_t node, MeshPart part) {
    const auto base = static_cast<uint32_t>(out.vertices.size());
    for (const ProtoSubmesh& sub : mesh.submeshes) {
        for (const ProtoWedge& wedge : sub.wedges) {
            const Vec3& p = mesh.positions[wedge.vertex];
            SkinnedVertex vertex{};
            vertex.weighted_positions[0][0] = p.x;
            vertex.weighted_positions[0][1] = p.y;
            vertex.weighted_positions[0][2] = p.z;
            vertex.weighted_positions[0][3] = 1.0f;
            vertex.nodes[0] = node;
            vertex.uv[0] = wedge.uv.x;
            vertex.uv[1] = wedge.uv.y;
            vertex.normals[0] = pack_normal(wedge.normal);
            out.vertices.push_back(vertex);
            out.normals.push_back(wedge.normal);
        }
    }
    append_submeshes(out, mesh, base, part, part == MeshPart::Attachment ? int32_t(node) : -1);
}

void append_skinned(SkinnedMesh& out, const ModelHierarchy& hierarchy, const ModelMesh& mesh) {
    for (const auto& [name, proto] : mesh.attachments) {
        const int node = hierarchy.find(name);
        if (node >= 0 && node < 256) {
            append_rigid(out, proto, static_cast<uint8_t>(node));
        }
    }
    const std::vector<Matrix4> pose = rest_pose(hierarchy, true);
    for (const SoftSkinMesh& skin : mesh.softskins) {
        const auto base = static_cast<uint32_t>(out.vertices.size());
        for (const ProtoSubmesh& sub : skin.mesh.submeshes) {
            for (const ProtoWedge& wedge : sub.wedges) {
                std::vector<SoftSkinWeight> weights = skin.weights[wedge.vertex];
                std::sort(weights.begin(), weights.end(),
                          [](const SoftSkinWeight& a, const SoftSkinWeight& b) { return a.weight > b.weight; });
                if (weights.size() > kMaxSkinWeights) {
                    weights.resize(kMaxSkinWeights);
                }
                float total = 0;
                for (const SoftSkinWeight& w : weights) total += w.weight;
                SkinnedVertex vertex{};
                for (size_t i = 0; i < weights.size(); ++i) {
                    vertex.weighted_positions[i][0] = weights[i].position.x;
                    vertex.weighted_positions[i][1] = weights[i].position.y;
                    vertex.weighted_positions[i][2] = weights[i].position.z;
                    vertex.weighted_positions[i][3] = total > 0 ? weights[i].weight / total : 0;
                    vertex.nodes[i] = weights[i].node;
                }
                vertex.uv[0] = wedge.uv.x;
                vertex.uv[1] = wedge.uv.y;
                const Vec3& n = wedge.normal;
                auto to_node = [&](uint8_t node) {
                    if (node >= pose.size()) return n;
                    const auto& m = pose[node].m;
                    return Vec3{m[0] * n.x + m[4] * n.y + m[8] * n.z, m[1] * n.x + m[5] * n.y + m[9] * n.z,
                                m[2] * n.x + m[6] * n.y + m[10] * n.z};
                };
                for (size_t i = 0; i < weights.size(); ++i) vertex.normals[i] = pack_normal(to_node(weights[i].node));
                out.vertices.push_back(vertex);
                out.normals.push_back(weights.empty() ? n : to_node(weights[0].node));
            }
        }
        append_submeshes(out, skin.mesh, base, MeshPart::Body);
    }
}

bool parse_morph_mesh(std::span<const std::byte> data, ProtoMesh& base, std::string* error) {
    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) break;
        const auto chunk = r.bytes(length);
        if (id == kMorphProtoMesh) {
            return parse_proto_mesh_chunk(chunk, base, error);
        }
    }
    if (error) *error = "morph mesh has no base mesh";
    return false;
}

int32_t ActorAsset::find_animation(const std::string& name) const {
    const auto it = animations.index().find(to_upper_ascii(name));
    return it == animations.index().end() ? -1 : it->second;
}

const ScriptAnimation* ActorAsset::find_entry(const std::string& name) const {
    const std::string key = to_upper_ascii(name);
    for (auto it = scripts.rbegin(); it != scripts.rend(); ++it) {
        if (const ScriptAnimation* entry = (*it)->find(key)) return entry;
    }
    return nullptr;
}

int32_t ActorAsset::ensure_animation(const Vfs& vfs, const std::string& name) {
    const std::string key = to_upper_ascii(name);
    if (const auto it = animations.index().find(key); it != animations.index().end()) {
        return it->second;
    }
    const ScriptAnimation* entry = nullptr;
    const ModelScript* owner = nullptr;
    for (auto it = scripts.rbegin(); it != scripts.rend() && !entry; ++it) {
        entry = (*it)->find(key);
        owner = it->get();
    }
    if (entry && (entry->blend || entry->combine_count > 0)) {
        animations.index().emplace(key, -1);
        return -1;
    }
    std::vector<std::string> files;
    if (entry) {
        files.push_back(owner->name + "-" + entry->source + ".MAN");
        for (const auto& script : scripts) files.push_back(script->name + "-" + entry->source + ".MAN");
    }
    files.push_back(model + "-" + key + ".MAN");
    int32_t index = -1;
    for (const std::string& file : files) {
        Animation animation;
        const auto data = vfs.read(file);
        if (data.empty() || !parse_animation(data, animation) || animation.checksum != hierarchy.checksum) continue;
        if (entry) {
            animation.name = key;
            animation.next = entry->next;
            animation.layer = entry->layer;
            animation.reverse = entry->reverse;
            animation.blend_in = entry->blend_in;
            animation.blend_out = entry->blend_out;
            animation.fly = entry->flags.find('F') != std::string::npos;
            const float span = float(entry->last_frame - entry->first_frame);
            for (const ScriptEvent& event : entry->events) {
                float position = span > 0 ? std::clamp(float(event.frame - entry->first_frame) / span, 0.0f, 1.0f) : 0;
                if (entry->reverse) position = 1.0f - position;
                animation.events.push_back(AnimationEvent{position * animation.duration(), event.type, event.slot,
                                                          event.item, event.range, event.empty_slot, event.intensity,
                                                          event.hold});
            }
        }
        index = static_cast<int32_t>(animations.size());
        animations.push_back(std::move(animation));
        break;
    }
    animations.index().emplace(key, index);
    return index;
}

bool load_actor_asset(const Vfs& vfs, const std::string& model, const std::string& body, const std::string& head,
                      const std::string& idle, ActorAsset& asset, std::string* error,
                      const std::vector<std::pair<std::string, std::string>>& attachments,
                      const std::vector<std::string>& overlays, bool smooth) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    const std::string model_name = to_upper_ascii(model);
    asset.name = model_name + "/" + to_upper_ascii(body);
    if (!parse_model_chunks(vfs.read(model_name + ".MDH"), &asset.hierarchy, nullptr, error)) {
        return fail(model_name + ".MDH: " + (error ? *error : std::string()));
    }
    ModelMesh mesh;
    if (!parse_model_chunks(vfs.read(to_upper_ascii(body) + ".MDM"), nullptr, &mesh, error)) {
        return fail(body + ".MDM: " + (error ? *error : std::string()));
    }
    append_skinned(asset.mesh, asset.hierarchy, mesh);

    if (!head.empty()) {
        ProtoMesh head_mesh;
        const int head_node = asset.hierarchy.find("BIP01 HEAD");
        const auto head_data = vfs.read(to_upper_ascii(head) + ".MMB");
        if (head_node >= 0 && parse_morph_mesh(head_data, head_mesh, error)) {
            asset.head_first = static_cast<uint32_t>(asset.mesh.vertices.size());
            asset.head_sources.clear();
            for (const ProtoSubmesh& sub : head_mesh.submeshes) {
                for (const ProtoWedge& wedge : sub.wedges) asset.head_sources.push_back(wedge.vertex);
            }
            append_rigid(asset.mesh, head_mesh, static_cast<uint8_t>(head_node), MeshPart::Head);
            auto morph = std::make_shared<MorphMesh>();
            if (load_morph_mesh(head_data, *morph) && !morph->animations.empty()) asset.head_morph = std::move(morph);
        }
    }

    for (const auto& [visual, node_name] : attachments) {
        const int node = asset.hierarchy.find(node_name);
        const std::string mesh_name = to_upper_ascii(visual);
        if (node < 0 || node > 255) continue;
        ProtoMesh mesh;
        if (load_rigid_visual(vfs, mesh_name, mesh)) {
            append_rigid(asset.mesh, mesh, static_cast<uint8_t>(node), MeshPart::Attachment);
        }
    }

    if (smooth) {
        smooth_skinned(asset.mesh, &asset.hierarchy);
        asset.head_morph.reset();
        asset.head_sources.clear();
    }
    asset.model = model_name;
    std::vector<std::string> script_names{model_name};
    for (const std::string& overlay : overlays) script_names.push_back(to_upper_ascii(overlay));
    const bool shared = !asset.scripts.empty() && asset.scripts.front()->name == model_name;
    if (!shared) {
        asset.scripts.clear();
        for (const std::string& script_name : script_names) {
            auto script = std::make_shared<ModelScript>();
            script->name = script_name;
            const auto data = vfs.read(script_name + ".MSB");
            if (!data.empty()) {
                if (parse_model_script(data, *script)) asset.scripts.push_back(std::move(script));
            } else {
                const auto text = vfs.read(script_name + ".MDS");
                if (!text.empty() && parse_model_script_text(text, *script)) asset.scripts.push_back(std::move(script));
            }
        }
    }
    std::vector<std::string> candidates;
    if (!idle.empty()) candidates.push_back(to_upper_ascii(idle));
    for (const char* fallback : {"S_RUN", "S_FISTRUN", "S_WALK", "S_FISTWALK"}) candidates.emplace_back(fallback);
    for (const std::string& candidate : candidates) {
        if (asset.ensure_animation(vfs, candidate) == 0) {
            asset.stand_root = root_start(asset.animations[0]);
            return !asset.mesh.vertices.empty() || fail("actor mesh is empty");
        }
    }
    return fail(model_name + " has no idle animation");
}

namespace {

constexpr float kCombineInterpolateSeconds = 0.5f;

void push_fade(std::vector<AnimationFade>& fades, const AnimationFade& fade) {
    if (fades.size() >= kMaxAnimationFades) fades.erase(fades.begin());
    fades.push_back(fade);
}

void drop_fades_of(std::vector<AnimationFade>& fades, int32_t animation) {
    std::erase_if(fades, [&](const AnimationFade& fade) { return fade.animation == animation; });
}

void prepare_base_under(Actor& actor, const ActorAsset& asset) {
    if (actor.base_under_overlay.size() != asset.hierarchy.nodes.size()) {
        actor.base_under_overlay.assign(asset.hierarchy.nodes.size(), 1.0f);
    }
}

void freeze(Actor& actor, const ActorAsset& asset, uint32_t animation, float time) {
    if (actor.frozen.size() != asset.hierarchy.nodes.size()) actor.frozen.assign(asset.hierarchy.nodes.size(), {});
    for (const uint32_t node : asset.animations[animation].node_indices) {
        if (node < actor.frozen.size()) actor.frozen[node] = FrozenNode{static_cast<int32_t>(animation), time};
    }
}

void advance_fades(Actor& actor, std::vector<AnimationFade>& fades, float dt, bool base) {
    for (AnimationFade& fade : fades) {
        fade.time += dt;
        fade.weight -= dt * fade.rate;
        if (base && !(fade.weight > 0)) {
            for (FrozenNode& node : actor.frozen) {
                if (node.animation == fade.animation) node.time = fade.time;
            }
        }
    }
    std::erase_if(fades, [](const AnimationFade& fade) { return !(fade.weight > 0); });
}

}

AnimationTransition resolve_transition(ActorAsset& asset, const Vfs& vfs, const std::string& name, float scale) {
    AnimationTransition result;
    if (const ScriptAnimation* entry = asset.find_entry(name); entry && entry->blend) {
        const float blend_in = entry->blend_in;
        const float blend_out = entry->blend_out;
        result.target = asset.ensure_animation(vfs, entry->next);
        result.blend_in = blend_in;
        result.blend_out = blend_out;
        return result;
    }
    result.animation = asset.ensure_animation(vfs, name);
    if (result.animation >= 0) {
        const Animation& a = asset.animations[result.animation];
        const Vec3 from = root_position(a, 0);
        const Vec3 to = root_position(a, a.duration());
        result.travel = std::hypot(to.x - from.x, to.z - from.z) * scale;
    }
    return result;
}

int foot_window(float progress) {
    if (progress > 0.85f || progress < 0.15f) return 1;
    if (progress > 0.35f && progress < 0.65f) return 2;
    return 0;
}

void start_animation(Actor& actor, const ActorAsset& asset, uint32_t animation, float phase, bool lock_root,
                     float blend_in, float blend_out) {
    if (animation >= asset.animations.size()) return;
    if (actor.animation < asset.animations.size()) {
        freeze(actor, asset, actor.animation, actor.animation_time + actor.phase);
        const float out = blend_out >= 0 ? blend_out : asset.animations[actor.animation].blend_out;
        if (animation != actor.animation && out > 0 && actor.animation_weight > 0) {
            push_fade(actor.fades, AnimationFade{static_cast<int32_t>(actor.animation), actor.animation_time + actor.phase,
                                                 actor.animation_weight, blend_rate(out), actor.lock_root});
        }
    }
    drop_fades_of(actor.fades, static_cast<int32_t>(animation));
    const float in = blend_in >= 0 ? blend_in : asset.animations[animation].blend_in;
    actor.animation = animation;
    actor.animation_time = 0;
    actor.phase = phase;
    actor.lock_root = lock_root;
    actor.animation_rate = blend_rate(in);
    actor.animation_weight = actor.fades.empty() || in <= 0 ? 1.0f : 0.0f;
}

void start_overlay(Actor& actor, const ActorAsset& asset, int32_t overlay) {
    if (overlay < 0 || size_t(overlay) >= asset.animations.size() || overlay == actor.overlay) return;
    stop_overlay(actor, asset);
    drop_fades_of(actor.overlay_fades, overlay);
    actor.overlay = overlay;
    actor.overlay_time = 0;
    const Animation& animation = asset.animations[overlay];
    if (animation.blend_in > 0) {
        actor.overlay_weight = 0;
    } else {
        actor.overlay_weight = 1;
        prepare_base_under(actor, asset);
        for (const uint32_t node : animation.node_indices) {
            if (node < actor.base_under_overlay.size()) actor.base_under_overlay[node] = 0;
        }
    }
}

void stop_overlay(Actor& actor, const ActorAsset& asset) {
    if (actor.overlay < 0) return;
    if (size_t(actor.overlay) < asset.animations.size() && asset.animations[actor.overlay].blend_out > 0 &&
        actor.overlay_weight > 0) {
        push_fade(actor.overlay_fades, AnimationFade{actor.overlay, actor.overlay_time, actor.overlay_weight,
                                                     blend_rate(asset.animations[actor.overlay].blend_out), actor.lock_root});
    }
    actor.overlay = -1;
}

void advance_blending(Actor& actor, const ActorAsset& asset, float dt) {
    if (asset.animations.empty() || !(dt > 0)) return;
    const float base_rate = actor.animation_rate;
    actor.animation_weight = std::min(1.0f, actor.animation_weight + dt * base_rate);
    advance_fades(actor, actor.fades, dt, true);
    prepare_base_under(actor, asset);
    const Animation* overlay =
        actor.overlay >= 0 && size_t(actor.overlay) < asset.animations.size() ? &asset.animations[actor.overlay] : nullptr;
    float gain = 0;
    if (overlay) {
        const float before = actor.overlay_weight;
        actor.overlay_weight = std::min(1.0f, before + dt * blend_rate(overlay->blend_in));
        gain = actor.overlay_weight - before;
    }
    thread_local std::vector<uint8_t> covered;
    covered.assign(actor.base_under_overlay.size(), 0);
    if (overlay) {
        for (const uint32_t node : overlay->node_indices) {
            if (node < covered.size()) covered[node] = 1;
        }
    }
    for (size_t node = 0; node < covered.size(); ++node) {
        float& under = actor.base_under_overlay[node];
        under = covered[node] ? std::max(0.0f, under - gain) : std::min(1.0f, under + dt * base_rate);
    }
    advance_fades(actor, actor.overlay_fades, dt, false);
}

std::vector<Matrix4> actor_pose(const ActorAsset& asset, const Actor& actor) {
    if (asset.animations.empty()) return rest_pose(asset.hierarchy);
    const size_t current = std::min<size_t>(actor.animation, asset.animations.size() - 1);
    const Animation& main = asset.animations[current];
    Vec3 stand = asset.stand_root;
    if (actor.lock_root_height && std::isfinite(actor.root_height)) stand.y = actor.root_height;
    Vec3 anchor = actor.lock_root ? stand : root_start(main);
    if (actor.lock_root_height && std::isfinite(actor.root_height)) anchor.y = actor.root_height;
    PoseTrack base[kMaxAnimationFades + 1];
    PoseTrack overlays[kMaxAnimationFades + 1];
    size_t base_count = 0;
    size_t overlay_count = 0;
    for (const AnimationFade& fade : actor.fades) {
        if (size_t(fade.animation) >= asset.animations.size() || base_count >= kMaxAnimationFades) continue;
        base[base_count++] = PoseTrack{&asset.animations[fade.animation], fade.time, fade.weight,
                                       actor.lock_root || fade.lock_root, anchor, actor.lock_root_height};
    }
    base[base_count++] = PoseTrack{&main, actor.animation_time + actor.phase, actor.animation_weight, actor.lock_root,
                                   stand, actor.lock_root_height};
    for (const AnimationFade& fade : actor.overlay_fades) {
        if (size_t(fade.animation) >= asset.animations.size() || overlay_count >= kMaxAnimationFades) continue;
        overlays[overlay_count++] =
            PoseTrack{&asset.animations[fade.animation], fade.time, fade.weight, actor.lock_root, stand,
                      actor.lock_root_height};
    }
    if (actor.overlay >= 0 && size_t(actor.overlay) < asset.animations.size()) {
        overlays[overlay_count++] = PoseTrack{&asset.animations[actor.overlay], actor.overlay_time, actor.overlay_weight,
                                              actor.lock_root, stand, actor.lock_root_height};
    }
    thread_local std::vector<float> full;
    std::span<const float> under(actor.base_under_overlay);
    if (under.size() != asset.hierarchy.nodes.size()) {
        full.assign(asset.hierarchy.nodes.size(), 1.0f);
        under = full;
    }
    thread_local std::vector<PoseTrack> frozen;
    frozen.assign(actor.frozen.size(), PoseTrack{});
    for (size_t node = 0; node < actor.frozen.size(); ++node) {
        const FrozenNode& source = actor.frozen[node];
        if (source.animation < 0 || size_t(source.animation) >= asset.animations.size()) continue;
        frozen[node] = PoseTrack{&asset.animations[source.animation], source.time, 1.0f, actor.lock_root, stand,
                                 actor.lock_root_height};
    }
    CombinePose combines[3];
    size_t combine_count = 0;
    combines[combine_count] = row_combine_pose(asset, actor);
    if (combines[combine_count].corners[0]) ++combine_count;
    for (const ActorCombine* combine : {&actor.look, &actor.point}) {
        if (!combine->ready() || !(combine->weight > 0)) continue;
        combines[combine_count] = combine_pose(asset, *combine);
        if (combines[combine_count].corners[0]) ++combine_count;
    }
    return blended_pose(asset.hierarchy, std::span<const PoseTrack>(base, base_count),
                        std::span<const PoseTrack>(overlays, overlay_count), under, frozen,
                        std::span<const CombinePose>(combines, combine_count));
}

bool prepare_combine(ActorAsset& asset, const Vfs& vfs, const std::string& name, ActorCombine& combine) {
    if (combine.ready()) return true;
    const ScriptAnimation* entry = asset.find_entry(name);
    if (!entry || entry->combine_count != kCombinePoses || entry->combine_base.empty()) return false;
    const std::string base = entry->combine_base;
    const float blend_in = entry->blend_in;
    const float blend_out = entry->blend_out;
    std::array<int32_t, kCombinePoses> poses{};
    for (size_t i = 0; i < kCombinePoses; ++i) {
        poses[i] = asset.ensure_animation(vfs, base + std::to_string(i + 1));
        if (poses[i] < 0) return false;
    }
    combine.poses = poses;
    combine.blend_in = blend_in;
    combine.blend_out = blend_out;
    return true;
}

void aim_combine(ActorCombine& combine, float x, float y) {
    combine.target_x = std::clamp(x, 0.0f, 1.0f);
    combine.target_y = std::clamp(y, 0.0f, 1.0f);
}

void stop_combine(ActorCombine& combine) { combine.running = false; }

void advance_combine(ActorCombine& combine, float dt, bool interpolate) {
    if (!combine.ready() || !(dt > 0)) return;
    if (!combine.running && !(combine.weight > 0)) {
        combine.x = 0.5f;
        combine.y = 0.5f;
    }
    if (interpolate && (combine.x != combine.target_x || combine.y != combine.target_y)) {
        const float step = dt / kCombineInterpolateSeconds;
        auto approach = [step](float from, float to) {
            return to > from ? std::min(to, from + step) : std::max(to, from - step);
        };
        combine.x = approach(combine.x, combine.target_x);
        combine.y = approach(combine.y, combine.target_y);
        combine.running = !(combine.x == 0.5f && combine.y == 0.5f);
    }
    if (combine.running) {
        combine.weight = combine.blend_in > 0 ? std::min(1.0f, combine.weight + dt / combine.blend_in) : 1.0f;
    } else {
        combine.weight = combine.blend_out > 0 ? std::max(0.0f, combine.weight - dt / combine.blend_out) : 0.0f;
    }
}

bool start_row_combine(Actor& actor, ActorAsset& asset, const Vfs& vfs, const std::string& base, float y) {
    std::array<int32_t, kRowPoses> poses{};
    for (size_t i = 0; i < kRowPoses; ++i) {
        poses[i] = asset.ensure_animation(vfs, base + std::to_string(i + 1));
        if (poses[i] < 0) return false;
    }
    actor.body.y = std::clamp(y, 0.0f, 1.0f);
    actor.body.poses = poses;
    const size_t main = actor.body.y < 0.5f ? 0 : 1;
    start_animation(actor, asset, uint32_t(poses[main]), 0, false);
    return true;
}

void stop_row_combine(Actor& actor) { actor.body.poses = {-1, -1, -1}; }

CombinePose row_combine_pose(const ActorAsset& asset, const Actor& actor) {
    CombinePose pose;
    const ActorRowCombine& row = actor.body;
    if (row.poses[0] < 0) return pose;
    bool playing = false;
    for (const int32_t index : row.poses) {
        if (index < 0 || size_t(index) >= asset.animations.size()) return pose;
        playing = playing || uint32_t(index) == actor.animation;
    }
    if (!playing) return pose;
    const size_t low = row.y < 0.5f ? 0 : 1;
    const Animation* a = &asset.animations[size_t(row.poses[low])];
    const Animation* b = &asset.animations[size_t(row.poses[low + 1])];
    pose.corners[0] = a;
    pose.corners[1] = b;
    pose.corners[2] = a;
    pose.corners[3] = b;
    pose.u = std::clamp((row.y - 0.5f * float(low)) * 2.0f, 0.0f, 1.0f);
    pose.v = 0;
    pose.weight = actor.animation_weight;
    pose.time = actor.animation_time + actor.phase;
    return pose;
}

CombinePose combine_pose(const ActorAsset& asset, const ActorCombine& combine) {
    CombinePose pose;
    if (!combine.ready()) return pose;
    const int column = combine.x < 0.5f ? 0 : 1;
    const int row = combine.y < 0.5f ? 0 : 1;
    const int corners[4] = {row * 3 + column, row * 3 + column + 1, (row + 1) * 3 + column, (row + 1) * 3 + column + 1};
    for (int i = 0; i < 4; ++i) {
        const int32_t index = combine.poses[size_t(corners[i])];
        if (index < 0 || size_t(index) >= asset.animations.size()) return CombinePose{};
        pose.corners[i] = &asset.animations[size_t(index)];
    }
    pose.u = std::clamp((combine.x - 0.5f * float(column)) * 2.0f, 0.0f, 1.0f);
    pose.v = std::clamp((combine.y - 0.5f * float(row)) * 2.0f, 0.0f, 1.0f);
    pose.weight = combine.weight;
    return pose;
}

HeldItem ActorScene::make_held(int32_t mesh, int32_t item, const std::string& slot) const {
    HeldItem held{mesh, item, slot, nullptr};
    if (mesh >= 0 && size_t(mesh) < held_meshes.size() && held_meshes[size_t(mesh)].morph) {
        held.morph = std::make_shared<FaceAnimator>(held_meshes[size_t(mesh)].morph);
    }
    return held;
}

namespace {

void start_morph(Actor& actor, const AnimationEvent& event) {
    if (event.item.empty()) {
        if (actor.face) actor.face->start(event.slot, event.intensity, event.hold);
        return;
    }
    for (HeldItem& held : actor.held) {
        if (held.morph && held.slot == event.item) held.morph->start(event.slot, event.intensity, event.hold);
    }
}

void fire_morphs(size_t index, Actor& actor, const Animation& animation, float from, float to,
                 const MorphEvents::Handler& munition) {
    for (const AnimationEvent& event : animation.events) {
        if (event.time <= from || event.time > to) continue;
        if (event.type == "*EVENTMMSTARTANI") {
            start_morph(actor, event);
        } else if (munition && (event.type == "DEF_PLACE_MUNITION" || event.type == "DEF_REMOVE_MUNITION")) {
            munition(index, event);
        }
    }
}

}

void MorphEvents::update(ActorScene& scene, float dt, const Handler& munition) {
    if (dt <= 0) return;
    actors_.resize(scene.actors.size());
    for (size_t i = 0; i < scene.actors.size(); ++i) {
        Actor& actor = scene.actors[i];
        for (HeldItem& held : actor.held) {
            if (held.morph) held.morph->advance(dt * 1000.0f);
        }
        if (actor.asset >= scene.assets.size()) continue;
        const ActorAsset& asset = scene.assets[actor.asset];
        State& state = actors_[i];
        if (actor.animation >= asset.animations.size()) continue;
        const Animation& animation = asset.animations[actor.animation];
        const float now = actor.animation_time;
        if (state.animation != actor.animation) {
            fire_morphs(i, actor, animation, -1.0f, now, munition);
        } else if (now < state.time) {
            fire_morphs(i, actor, animation, state.time, animation.duration(), munition);
            fire_morphs(i, actor, animation, -1.0f, now, munition);
        } else {
            fire_morphs(i, actor, animation, state.time, now, munition);
        }
        state.animation = actor.animation;
        state.time = now;
    }
}

}
