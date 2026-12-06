#pragma once

#include "gp/geometry.h"
#include "gp/light.h"
#include "gp/mesh_lod.h"
#include "gp/model.h"
#include "gp/morph.h"
#include "gp/proto_mesh.h"
#include "gp/sunlight.h"
#include "gp/vfs.h"
#include "gp/vob.h"
#include "gp/world.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr float kWorldCellSize = 8000.0f;

struct WorldCell {
    Aabb bounds;
    uint32_t first_range = 0;
    uint32_t range_count = 0;
};

struct ScenePortal {
    uint8_t type = 0;
    int32_t front = -1;
    int32_t back = -1;
    std::vector<Vec3> points;
    Vec3 normal;
    float distance = 0;
    Vec3 color{0, 0, 0};
};

struct MeshAsset {
    std::string name;
    uint32_t base_vertex = 0;
    uint32_t first_range = 0;
    uint32_t range_count = 0;
    Aabb bounds;
    LodShape lod;
    uint32_t first_lod = 0;
    uint32_t lod_count = 0;
};

struct MeshInstance {
    uint32_t asset = 0;
    std::array<float, 12> rows{};
    Aabb bounds;
    uint32_t light = kNeutralLight;
    uint32_t sunlit = kNeutralLight;
    bool collides = false;
    bool moving = false;
    uint8_t wind_mode = 0;
    float wind_strength = 0;
    float size_factor = 0.5f;
    float far_scale = 1;
};

constexpr uint32_t kNoVob = 0xFFFFFFFFu;

struct SceneStats {
    size_t vobs = 0;
    size_t instances = 0;
    size_t unique_meshes = 0;
    size_t missing_meshes = 0;
    size_t skipped_visuals = 0;
    size_t lit_instances = 0;
    size_t model_instances = 0;
    size_t cells = 0;
    size_t world_ranges = 0;
    size_t lightmapped_vertices = 0;
    size_t lightmap_uv_outside = 0;
};

struct MorphAsset {
    uint32_t asset = 0;
    uint32_t vob = 0xFFFFFFFFu;
    bool start_on = true;
    std::shared_ptr<const MorphMesh> mesh;
    std::vector<uint32_t> wedge_positions;
};

struct SurfaceSettle {
    std::vector<float> instance_shift;
    std::vector<float> vob_shift;
    std::vector<float> waypoint_shift;
};

struct TerrainLod {
    GeometryVertices vertices;
    GeometryIndices indices;
    std::vector<DrawRange> ranges;
    std::vector<uint32_t> coarse_first;
    std::vector<uint32_t> coarse_count;
    std::vector<uint32_t> coarse_skirt_first;
    std::vector<uint32_t> coarse_skirt_count;
    std::vector<uint32_t> fine_skirt_first;
    std::vector<uint32_t> fine_skirt_count;
    uint32_t skirt_vertices = 0;
};

struct SceneGeometry {
    std::vector<Material> materials;
    GeometryVertices world_vertices;
    GeometryIndices world_indices;
    std::vector<DrawRange> world_ranges;
    std::vector<WorldCell> cells;
    std::vector<int32_t> world_range_sectors;
    std::vector<std::string> sector_names;
    std::vector<ScenePortal> portals;
    GeometryVertices asset_vertices;
    GeometryIndices asset_indices;
    std::vector<DrawRange> asset_ranges;
    std::vector<MeshAsset> assets;
    std::vector<MeshLod> mesh_lods;
    std::vector<DrawRange> mesh_lod_ranges;
    std::vector<uint16_t> mesh_lod_indices;
    std::vector<MeshInstance> instances;
    std::vector<uint32_t> instance_vob;
    std::vector<MorphAsset> morph_assets;
    BakedSun baked_sun;
    SurfaceSettle settle;
    TerrainLod lod;
    SceneStats stats;
};

Aabb transform_bounds(const Aabb& local, const Transform& transform);
uint32_t asset_lod(const SceneGeometry& scene, const MeshAsset& asset, const Vec3& position, const LodView& view);

class SceneBuilder {
public:
    explicit SceneBuilder(float cell_size = kWorldCellSize) : cell_size_(cell_size) {}

    void add_world_mesh(const Mesh& mesh);
    uint32_t add_asset(const std::string& name, const ProtoMesh& mesh);
    const Aabb& asset_bounds(uint32_t asset) const { return scene_.assets[asset].bounds; }
    void add_instance(uint32_t asset, const Transform& transform, uint32_t light, bool collides = false,
                      uint32_t vob = kNoVob);
    void set_wind(uint8_t mode, float strength);
    void set_far_clip(float size_factor, float far_scale);
    void add_morph(uint32_t asset, std::shared_ptr<const MorphMesh> mesh, uint32_t vob, bool start_on);
    SceneGeometry finish();

private:
    uint32_t material_slot(const Material& material);
    void add_lods(MeshAsset& asset, const ProtoMesh& mesh);

    float cell_size_;
    SceneGeometry scene_;
    std::unordered_map<std::string, uint32_t> slots_;
};

enum class VisualKind { Mesh, Model, Morph, Unsupported };

std::string visual_mesh_name(const std::string& visual);
VisualKind visual_kind(const std::string& visual);
bool load_visual_mesh(const Vfs& vfs, const std::string& visual, ProtoMesh& out);
SceneGeometry build_scene(const World& world, const Vfs& vfs, const std::vector<Vob>& extra = {},
                          const std::vector<float>* undo_settle = nullptr);

}
