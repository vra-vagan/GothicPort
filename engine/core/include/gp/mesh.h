#pragma once

#include "gp/archive.h"
#include "gp/math.h"
#include "gp/texture.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

constexpr uint32_t kMaterialVersionGothic1 = 17408;
constexpr uint32_t kMaterialVersionGothic2 = 39939;
constexpr uint16_t kMeshVersionGothic1 = 9;
constexpr uint16_t kMeshVersionGothic2 = 265;

enum class MaterialGroup : uint32_t { Undefined, Metal, Stone, Wood, Earth, Water, Snow, None };
enum class AlphaFunction : uint32_t { Default, None, Blend, Add, Subtract, Multiply, Multiply2 };

struct Material {
    std::string name;
    MaterialGroup group = MaterialGroup::Undefined;
    Color color;
    float smooth_angle = 0;
    std::string texture;
    std::string texture_scale;
    float texture_anim_fps = 0;
    uint32_t texture_anim_map_mode = 0;
    std::string texture_anim_map_dir;
    bool disable_collision = false;
    bool disable_lightmap = false;
    bool dont_collapse = false;
    std::string detail_object;
    float detail_object_scale = 1;
    bool force_occluder = false;
    bool environment_mapping = false;
    float environment_mapping_strength = 1;
    uint32_t wave_mode = 0;
    uint32_t wave_speed = 0;
    float wave_max_amplitude = 0;
    float wave_grid_size = 0;
    bool ignore_sun = false;
    AlphaFunction alpha_function = AlphaFunction::Default;
    Vec2 default_mapping;
};

bool read_material(ArchiveReader& archive, uint32_t version, Material& material);

struct MeshFeature {
    Vec2 uv;
    uint32_t light = 0;
    Vec3 normal;
};

struct PolygonFlags {
    uint8_t portal = 0;
    bool occluder = false;
    bool sector = false;
    bool lod = false;
    bool outdoor = false;
    bool ghost_occluder = false;
    bool must_relight = false;
    bool no_dynamic_light = false;
    bool lod_only = false;
    uint8_t normal_axis = 0;
    int16_t sector_index = 0;
};

struct MeshPolygon {
    uint16_t material = 0;
    int16_t lightmap = -1;
    PolygonFlags flags;
    uint32_t first_index = 0;
    uint8_t index_count = 0;
};

struct Lightmap {
    Vec3 origin;
    Vec3 axis_u;
    Vec3 axis_v;
    uint32_t texture = 0;

    Vec2 uv(const Vec3& p) const {
        const Vec3 d{p.x - origin.x, p.y - origin.y, p.z - origin.z};
        return Vec2{d.x * axis_u.x + d.y * axis_u.y + d.z * axis_u.z, d.x * axis_v.x + d.y * axis_v.y + d.z * axis_v.z};
    }
};

struct Mesh {
    uint16_t version = 0;
    std::string name;
    Vec3 bbox_min;
    Vec3 bbox_max;
    std::vector<Material> materials;
    std::vector<Image> lightmap_images;
    std::vector<Lightmap> lightmaps;
    std::vector<Vec3> vertices;
    std::vector<MeshFeature> features;
    std::vector<MeshPolygon> polygons;
    std::vector<uint32_t> vertex_indices;
    std::vector<uint32_t> feature_indices;
    size_t consumed_bytes = 0;
};

bool parse_mesh(std::span<const std::byte> data, Mesh& mesh, std::string* error = nullptr);

}
