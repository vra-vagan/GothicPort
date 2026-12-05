#pragma once

#include "gp/animation.h"
#include "gp/geometry.h"
#include "gp/mesh.h"
#include "gp/mesh_lod.h"
#include "gp/model.h"
#include "gp/model_script.h"
#include "gp/morph.h"
#include "gp/vfs.h"
#include "gp/vob.h"

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <limits>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace gp {

class FaceAnimator;
struct ActorScene;

constexpr int kMaxSkinWeights = 4;

struct SkinnedVertex {
    float weighted_positions[kMaxSkinWeights][4];
    uint8_t nodes[kMaxSkinWeights];
    float uv[2];
    uint32_t normals[kMaxSkinWeights];
};

static_assert(sizeof(SkinnedVertex) == 92);

enum class MeshPart : uint8_t { Body, Head, Attachment };

struct SkinnedLodGroup {
    LodShape shape;
    uint32_t first_range = 0;
    uint32_t range_count = 0;
    uint32_t first_level = 0;
    uint32_t level_count = 0;
};

struct SkinnedMesh {
    std::vector<SkinnedVertex, PageAllocator<SkinnedVertex>> vertices;
    GeometryIndices indices;
    std::vector<DrawRange> ranges;
    std::vector<MeshPart> parts;
    std::vector<int32_t> nodes;
    std::vector<Material> materials;
    std::vector<Vec3> normals;
    std::vector<SkinnedLodGroup> lod_groups;
    std::vector<MeshLod> lods;
    std::vector<DrawRange> lod_ranges;
    GeometryIndices lod_indices;
};

void append_skinned(SkinnedMesh& out, const ModelHierarchy& hierarchy, const ModelMesh& mesh);
void append_rigid(SkinnedMesh& out, const ProtoMesh& mesh, uint8_t node, MeshPart part = MeshPart::Body);
bool parse_morph_mesh(std::span<const std::byte> data, ProtoMesh& base, std::string* error = nullptr);

class AnimationSet {
public:
    size_t size() const { return data_->list.size(); }
    bool empty() const { return data_->list.empty(); }
    Animation& operator[](size_t index) { return data_->list[index]; }
    const Animation& operator[](size_t index) const { return data_->list[index]; }
    auto begin() const { return data_->list.begin(); }
    auto end() const { return data_->list.end(); }
    void push_back(Animation animation) { data_->list.push_back(std::move(animation)); }
    std::unordered_map<std::string, int32_t>& index() { return data_->index; }
    const std::unordered_map<std::string, int32_t>& index() const { return data_->index; }
    bool same(const AnimationSet& other) const { return data_ == other.data_; }

private:
    struct Data {
        std::deque<Animation> list;
        std::unordered_map<std::string, int32_t> index;
    };
    std::shared_ptr<Data> data_ = std::make_shared<Data>();
};

struct ActorAsset {
    std::string name;
    std::shared_ptr<const MorphMesh> head_morph;
    uint32_t head_first = 0;
    std::vector<uint32_t> head_sources;
    std::string model;
    ModelHierarchy hierarchy;
    SkinnedMesh mesh;
    AnimationSet animations;
    std::vector<std::shared_ptr<const ModelScript>> scripts;
    Vec3 stand_root;

    int32_t ensure_animation(const Vfs& vfs, const std::string& name);
    int32_t find_animation(const std::string& name) const;
    const ScriptAnimation* find_entry(const std::string& name) const;
};

static_assert(std::is_nothrow_move_constructible_v<ActorAsset>);

struct HeldMesh {
    std::string key;
    SkinnedMesh mesh;
    std::vector<uint32_t> materials;
    std::shared_ptr<const MorphMesh> morph;
    std::vector<uint32_t> sources;
};

struct HeldItem {
    int32_t mesh = -1;
    int32_t item = -1;
    std::string slot;
    std::shared_ptr<FaceAnimator> morph;
};

class MorphEvents {
public:
    using Handler = std::function<void(size_t actor, const AnimationEvent& event)>;
    void update(ActorScene& scene, float dt, const Handler& munition = {});
    void reset() { actors_.clear(); }

private:
    struct State {
        uint32_t animation = 0xFFFFFFFFu;
        float time = 0;
    };
    std::vector<State> actors_;
};

struct AnimationFade {
    int32_t animation = -1;
    float time = 0;
    float weight = 0;
    float rate = 0;
    bool lock_root = false;
};

struct FrozenNode {
    int32_t animation = -1;
    float time = 0;
};

constexpr size_t kMaxAnimationFades = 4;
constexpr size_t kCombinePoses = 9;

struct ActorCombine {
    std::array<int32_t, kCombinePoses> poses{-1, -1, -1, -1, -1, -1, -1, -1, -1};
    float blend_in = 0;
    float blend_out = 0;
    float x = 0.5f;
    float y = 0.5f;
    float target_x = 0.5f;
    float target_y = 0.5f;
    float weight = 0;
    bool running = false;

    bool ready() const { return poses[0] >= 0; }
};

constexpr size_t kRowPoses = 3;

struct ActorRowCombine {
    std::array<int32_t, kRowPoses> poses{-1, -1, -1};
    float y = 0.5f;
};

struct Actor {
    uint32_t asset = 0;
    Transform transform;
    Vec3 scale{1, 1, 1};
    float fatness = 0;
    bool hidden = false;
    bool dead = false;
    int32_t hidden_node = -1;
    std::shared_ptr<FaceAnimator> face;
    float phase = 0;
    uint32_t light = kNeutralLight;
    std::vector<uint32_t> materials;
    uint32_t animation = 0;
    float animation_time = 0;
    float animation_weight = 1;
    float animation_rate = std::numeric_limits<float>::infinity();
    int32_t overlay = -1;
    float overlay_time = 0;
    float overlay_weight = 1;
    bool lock_root = false;
    bool lock_root_height = false;
    float root_height = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> base_under_overlay;
    std::vector<FrozenNode> frozen;
    std::vector<AnimationFade> fades;
    std::vector<AnimationFade> overlay_fades;
    std::vector<HeldItem> held;
    ActorCombine look;
    ActorCombine point;
    ActorRowCombine body;
};

struct ActorScene {
    std::deque<ActorAsset> assets;
    std::vector<Actor> actors;
    std::vector<Material> materials;

    std::vector<HeldMesh> held_meshes;
    bool smooth_meshes = false;
    std::unordered_map<std::string, int64_t> npc_assets;
    std::unordered_map<std::string, AnimationSet> animation_sets;
    std::unordered_map<std::string, std::vector<std::shared_ptr<const ModelScript>>> script_sets;

    uint32_t add_material(const Material& material);
    void assign_default_materials(Actor& actor);
    HeldItem make_held(int32_t mesh, int32_t item, const std::string& slot) const;
    int32_t ensure_held_mesh(const Vfs& vfs, const std::string& visual, int node);

private:
    std::unordered_map<std::string, int32_t> held_index_;
    std::unordered_map<std::string, uint32_t> material_slots_;
};

bool load_actor_asset(const Vfs& vfs, const std::string& model, const std::string& body, const std::string& head,
                      const std::string& idle, ActorAsset& asset, std::string* error = nullptr,
                      const std::vector<std::pair<std::string, std::string>>& attachments = {},
                      const std::vector<std::string>& overlays = {}, bool smooth = false);
std::string vary_texture(const std::string& texture, int variant, int color);

struct AnimationTransition {
    int32_t animation = -1;
    int32_t target = -1;
    float blend_in = -1;
    float blend_out = -1;
    float travel = 0;

    bool valid() const { return animation >= 0 || target >= 0; }
};

AnimationTransition resolve_transition(ActorAsset& asset, const Vfs& vfs, const std::string& name, float scale = 1.0f);
int foot_window(float progress);

void start_animation(Actor& actor, const ActorAsset& asset, uint32_t animation, float phase, bool lock_root,
                     float blend_in = -1, float blend_out = -1);
void start_overlay(Actor& actor, const ActorAsset& asset, int32_t overlay);
void stop_overlay(Actor& actor, const ActorAsset& asset);
void advance_blending(Actor& actor, const ActorAsset& asset, float dt);
std::vector<Matrix4> actor_pose(const ActorAsset& asset, const Actor& actor);

bool prepare_combine(ActorAsset& asset, const Vfs& vfs, const std::string& name, ActorCombine& combine);
void aim_combine(ActorCombine& combine, float x, float y);
void stop_combine(ActorCombine& combine);
void advance_combine(ActorCombine& combine, float dt, bool interpolate = true);
CombinePose combine_pose(const ActorAsset& asset, const ActorCombine& combine);
bool start_row_combine(Actor& actor, ActorAsset& asset, const Vfs& vfs, const std::string& base, float y);
void stop_row_combine(Actor& actor);
CombinePose row_combine_pose(const ActorAsset& asset, const Actor& actor);

}
