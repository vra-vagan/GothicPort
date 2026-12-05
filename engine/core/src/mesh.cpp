#include "gp/mesh.h"

#include "gp/texture.h"

#include <algorithm>
#include <cstdio>

namespace gp {

namespace {

enum MeshChunk : uint16_t {
    kChunkMesh = 0xB000,
    kChunkBoundingBox = 0xB010,
    kChunkMaterials = 0xB020,
    kChunkSharedLightmaps = 0xB026,
    kChunkVertices = 0xB030,
    kChunkFeatures = 0xB040,
    kChunkPolygons = 0xB050,
    kChunkEnd = 0xB060,
};

constexpr size_t kPlaneSize = 16;
constexpr size_t kDateSize = 16;

std::string hex16(uint16_t v) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "0x%04X", v);
    return buf;
}

Vec3 read_vec3(BinaryReader& r) {
    Vec3 v;
    v.x = r.f32();
    v.y = r.f32();
    v.z = r.f32();
    return v;
}

bool parse_materials(std::span<const std::byte> chunk, std::vector<Material>& materials, std::string& error) {
    auto archive = ArchiveReader::open(chunk, &error);
    if (!archive) {
        error = "material archive: " + error;
        return false;
    }
    const uint32_t count = archive->stream().u32();
    materials.clear();
    materials.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        archive->read_string();
        ArchiveObject object;
        if (!archive->read_object_begin(object)) {
            error = "material " + std::to_string(i) + ": object expected";
            return false;
        }
        Material material;
        read_material(*archive, object.version, material);
        if (!archive->read_object_end()) {
            archive->skip_object();
        }
        if (!archive->ok()) {
            error = "material " + std::to_string(i) + " is truncated";
            return false;
        }
        materials.push_back(std::move(material));
    }
    return true;
}

void read_flags(BinaryReader& r, bool gothic2, PolygonFlags& flags) {
    const uint8_t f0 = r.u8();
    flags.portal = f0 & 3;
    flags.occluder = (f0 >> 2) & 1;
    flags.sector = (f0 >> 3) & 1;
    flags.outdoor = (f0 >> 5) & 1;
    flags.ghost_occluder = (f0 >> 6) & 1;
    if (gothic2) {
        flags.must_relight = (f0 >> 4) & 1;
        flags.no_dynamic_light = (f0 >> 7) & 1;
    } else {
        const uint8_t f1 = r.u8();
        flags.lod = (f0 >> 4) & 1;
        flags.normal_axis = static_cast<uint8_t>((f0 >> 7) | ((f1 & 1) << 1));
    }
    flags.sector_index = static_cast<int16_t>(r.u16());
}

bool parse_polygons(BinaryReader& r, Mesh& mesh, std::string& error) {
    const bool gothic2 = mesh.version == kMeshVersionGothic2;
    if (!gothic2 && mesh.version != kMeshVersionGothic1) {
        error = "unknown mesh version " + std::to_string(mesh.version);
        return false;
    }
    const uint32_t count = r.u32();
    mesh.polygons.resize(count);
    mesh.vertex_indices.clear();
    mesh.feature_indices.clear();
    for (MeshPolygon& polygon : mesh.polygons) {
        polygon.material = r.u16();
        polygon.lightmap = static_cast<int16_t>(r.u16());
        r.skip(kPlaneSize);
        read_flags(r, gothic2, polygon.flags);
        polygon.index_count = r.u8();
        polygon.first_index = static_cast<uint32_t>(mesh.vertex_indices.size());
        for (uint8_t i = 0; i < polygon.index_count; ++i) {
            mesh.vertex_indices.push_back(gothic2 ? r.u32() : r.u16());
            mesh.feature_indices.push_back(r.u32());
        }
        if (!r.ok()) {
            error = "polygon chunk is truncated";
            return false;
        }
    }
    if (r.remaining() != 0) {
        error = "polygon chunk has " + std::to_string(r.remaining()) + " unread bytes";
        return false;
    }
    return true;
}

bool validate(const Mesh& mesh, std::string& error) {
    for (uint32_t v : mesh.vertex_indices) {
        if (v >= mesh.vertices.size()) {
            error = "polygon references vertex " + std::to_string(v) + " of " + std::to_string(mesh.vertices.size());
            return false;
        }
    }
    for (uint32_t f : mesh.feature_indices) {
        if (f >= mesh.features.size()) {
            error = "polygon references feature " + std::to_string(f) + " of " + std::to_string(mesh.features.size());
            return false;
        }
    }
    for (const MeshPolygon& p : mesh.polygons) {
        if (p.material >= mesh.materials.size()) {
            error = "polygon references material " + std::to_string(p.material);
            return false;
        }
        if (p.lightmap >= 0 && static_cast<size_t>(p.lightmap) >= mesh.lightmaps.size()) {
            error = "polygon references lightmap " + std::to_string(p.lightmap);
            return false;
        }
    }
    for (const Lightmap& lightmap : mesh.lightmaps) {
        if (lightmap.texture >= mesh.lightmap_images.size()) {
            error = "lightmap references texture " + std::to_string(lightmap.texture);
            return false;
        }
    }
    return true;
}

bool parse_shared_lightmaps(std::span<const std::byte> chunk, Mesh& mesh, std::string& error) {
    BinaryReader r(chunk);
    const uint32_t texture_count = r.u32();
    if (!r.ok() || texture_count > 4096) {
        error = "bad lightmap texture count";
        return false;
    }
    mesh.lightmap_images.resize(texture_count);
    for (Image& image : mesh.lightmap_images) {
        const auto rest = chunk.subspan(r.position());
        ZTexInfo info;
        if (!read_ztex_info(rest, info, &error) || !decode_ztex(rest, image, 0, &error)) {
            error = "lightmap texture: " + error;
            return false;
        }
        r.skip(info.data_size);
    }
    const uint32_t count = r.u32();
    if (!r.ok() || uint64_t(count) * 40 > r.remaining()) {
        error = "lightmap table is truncated";
        return false;
    }
    mesh.lightmaps.resize(count);
    for (Lightmap& lightmap : mesh.lightmaps) {
        lightmap.origin = read_vec3(r);
        lightmap.axis_u = read_vec3(r);
        lightmap.axis_v = read_vec3(r);
        lightmap.texture = r.u32();
    }
    return r.ok();
}

void compute_bounds(Mesh& mesh) {
    if (mesh.vertices.empty()) {
        return;
    }
    mesh.bbox_min = mesh.bbox_max = mesh.vertices.front();
    for (const Vec3& v : mesh.vertices) {
        mesh.bbox_min = Vec3{std::min(mesh.bbox_min.x, v.x), std::min(mesh.bbox_min.y, v.y),
                             std::min(mesh.bbox_min.z, v.z)};
        mesh.bbox_max = Vec3{std::max(mesh.bbox_max.x, v.x), std::max(mesh.bbox_max.y, v.y),
                             std::max(mesh.bbox_max.z, v.z)};
    }
}

}

bool read_material(ArchiveReader& a, uint32_t version, Material& m) {
    m.name = a.read_string();
    m.group = static_cast<MaterialGroup>(a.read_enum());
    m.color = a.read_color();
    m.smooth_angle = a.read_float();
    m.texture = a.read_string();
    m.texture_scale = a.read_string();
    m.texture_anim_fps = a.read_float();
    m.texture_anim_map_mode = a.read_enum();
    m.texture_anim_map_dir = a.read_string();
    m.disable_collision = a.read_bool();
    m.disable_lightmap = a.read_bool();
    m.dont_collapse = a.read_bool();
    m.detail_object = a.read_string();
    if (version == kMaterialVersionGothic2) {
        m.detail_object_scale = a.read_float();
        m.force_occluder = a.read_bool();
        m.environment_mapping = a.read_bool();
        m.environment_mapping_strength = a.read_float();
        m.wave_mode = a.read_enum();
        m.wave_speed = a.read_enum();
        m.wave_max_amplitude = a.read_float();
        m.wave_grid_size = a.read_float();
        m.ignore_sun = a.read_bool();
        m.alpha_function = static_cast<AlphaFunction>(a.read_enum());
    }
    m.default_mapping = a.read_vec2();
    return a.ok();
}

bool parse_mesh(std::span<const std::byte> data, Mesh& mesh, std::string* error) {
    std::string message;
    auto fail = [&](const std::string& text) {
        if (error) *error = text;
        return false;
    };

    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) {
            return fail("mesh chunk " + hex16(id) + " extends past the data");
        }
        const auto chunk = r.bytes(length);
        BinaryReader c(chunk);

        switch (id) {
            case kChunkMesh: {
                mesh.version = c.u16();
                c.skip(kDateSize);
                const auto rest = c.bytes(c.remaining());
                mesh.name.assign(reinterpret_cast<const char*>(rest.data()), rest.size());
                while (!mesh.name.empty() && (mesh.name.back() == '\n' || mesh.name.back() == '\0')) {
                    mesh.name.pop_back();
                }
                break;
            }
            case kChunkBoundingBox:
                mesh.bbox_min = read_vec3(c);
                mesh.bbox_max = read_vec3(c);
                break;
            case kChunkMaterials:
                if (!parse_materials(chunk, mesh.materials, message)) return fail(message);
                break;
            case kChunkSharedLightmaps:
                if (!parse_shared_lightmaps(chunk, mesh, message)) return fail(message);
                break;
            case kChunkVertices: {
                const uint32_t count = c.u32();
                if (uint64_t(count) * 12 > c.remaining()) return fail("vertex chunk is truncated");
                mesh.vertices.resize(count);
                for (Vec3& v : mesh.vertices) v = read_vec3(c);
                break;
            }
            case kChunkFeatures: {
                const uint32_t count = c.u32();
                if (uint64_t(count) * 24 > c.remaining()) return fail("feature chunk is truncated");
                mesh.features.resize(count);
                for (MeshFeature& f : mesh.features) {
                    f.uv.x = c.f32();
                    f.uv.y = c.f32();
                    f.light = c.u32();
                    f.normal = read_vec3(c);
                }
                break;
            }
            case kChunkPolygons:
                if (!parse_polygons(c, mesh, message)) return fail(message);
                break;
            case kChunkEnd:
                mesh.consumed_bytes = r.position();
                if (!validate(mesh, message)) return fail(message);
                compute_bounds(mesh);
                return true;
            default:
                break;
        }
        if (!c.ok()) {
            return fail("mesh chunk " + hex16(id) + " is truncated");
        }
    }
    return fail("mesh has no END chunk");
}

}
