#include "gp/scene_cache.h"

#include "gp/terrain.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <type_traits>

namespace gp {

namespace {

constexpr uint32_t kMagic = 0x43535047u;
constexpr uint32_t kVersion = 4;
constexpr uint32_t kLightmapMagic = 0x4D4C5047u;
constexpr uint32_t kLightmapVersion = 1;

struct File {
    std::FILE* handle = nullptr;
    ~File() {
        if (handle) std::fclose(handle);
    }
};

template <typename T>
bool write_value(std::FILE* f, const T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    return std::fwrite(&value, sizeof(T), 1, f) == 1;
}

template <typename T>
bool read_value(std::FILE* f, T& value) {
    static_assert(std::is_trivially_copyable_v<T>);
    return std::fread(&value, sizeof(T), 1, f) == 1;
}

template <typename T, typename A>
bool write_vector(std::FILE* f, const std::vector<T, A>& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    const uint64_t count = v.size();
    return write_value(f, count) && (count == 0 || std::fwrite(v.data(), sizeof(T), v.size(), f) == v.size());
}

template <typename T, typename A>
bool read_vector(std::FILE* f, std::vector<T, A>& v, uint64_t limit) {
    static_assert(std::is_trivially_copyable_v<T>);
    uint64_t count = 0;
    if (!read_value(f, count) || count > limit) return false;
    v.resize(size_t(count));
    return count == 0 || std::fread(v.data(), sizeof(T), v.size(), f) == v.size();
}

struct AssetRecord {
    uint32_t base_vertex = 0;
    uint32_t first_range = 0;
    uint32_t range_count = 0;
    Aabb bounds;
};

struct SunRecord {
    uint32_t valid = 0;
    Vec3 direction;
    Vec3 ambient;
    Vec3 sun;
    uint64_t samples = 0;
};

uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h * 0xBF58476D1CE4E5B9ull;
}

uint64_t hash_string(const std::string& s, uint64_t h) { return hash_bytes(s.data(), s.size(), mix(h, s.size())); }

template <typename T, typename A>
uint64_t hash_vector(const std::vector<T, A>& v, uint64_t h) {
    return hash_bytes(v.data(), v.size() * sizeof(T), mix(h, v.size()));
}

}

uint64_t hash_bytes(const void* data, size_t size, uint64_t seed) {
    const auto* p = static_cast<const unsigned char*>(data);
    uint64_t h = seed ^ (size * 0x9E3779B97F4A7C15ull);
    size_t i = 0;
    for (; i + 8 <= size; i += 8) {
        uint64_t w = 0;
        std::memcpy(&w, p + i, 8);
        w *= 0x87C37B91114253D5ull;
        w = (w << 31) | (w >> 33);
        h ^= w * 0x4CF5AD432745937Full;
        h = ((h << 27) | (h >> 37)) * 5 + 0x52DCE729u;
    }
    uint64_t tail = 0;
    if (i < size) std::memcpy(&tail, p + i, size - i);
    h ^= tail * 0x87C37B91114253D5ull;
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    return h;
}

uint64_t scene_input_hash(const SceneGeometry& scene, uint64_t seed) {
    uint64_t h = seed;
    h = mix(h, scene.materials.size());
    for (const Material& m : scene.materials) {
        h = hash_string(m.name, h);
        h = hash_string(m.texture, h);
        h = mix(h, uint64_t(m.group));
        h = mix(h, uint64_t(m.alpha_function));
    }
    h = hash_vector(scene.world_vertices, h);
    h = hash_vector(scene.world_indices, h);
    h = hash_vector(scene.world_ranges, h);
    h = hash_vector(scene.cells, h);
    h = hash_vector(scene.asset_vertices, h);
    h = hash_vector(scene.asset_indices, h);
    h = hash_vector(scene.asset_ranges, h);
    h = mix(h, scene.assets.size());
    for (const MeshAsset& a : scene.assets) {
        h = hash_string(a.name, h);
        h = mix(h, (uint64_t(a.base_vertex) << 32) | a.first_range);
        h = mix(h, a.range_count);
    }
    h = mix(h, scene.instances.size());
    for (const MeshInstance& instance : scene.instances) {
        h = mix(h, instance.asset);
        h = hash_bytes(instance.rows.data(), sizeof(float) * instance.rows.size(), h);
        h = mix(h, (uint64_t(instance.light) << 8) | instance.wind_mode);
    }
    h = mix(h, scene.morph_assets.size());
    for (const MorphAsset& m : scene.morph_assets) h = mix(h, m.asset);
    return h;
}

bool write_scene_cache(const std::string& path, uint64_t key, const SceneGeometry& scene, std::string* error) {
    const std::string temporary = path + ".tmp";
    bool ok = false;
    {
        File file{std::fopen(temporary.c_str(), "wb")};
        if (!file.handle) {
            if (error) *error = "cannot create " + temporary;
            return false;
        }
        std::FILE* f = file.handle;
        std::vector<AssetRecord> assets;
        assets.reserve(scene.assets.size());
        for (const MeshAsset& a : scene.assets) assets.push_back(AssetRecord{a.base_vertex, a.first_range, a.range_count, a.bounds});
        std::vector<uint32_t> sunlit;
        sunlit.reserve(scene.instances.size());
        for (const MeshInstance& instance : scene.instances) sunlit.push_back(instance.sunlit);
        const BakedSun& s = scene.baked_sun;
        const SunRecord sun{s.valid ? 1u : 0u, s.direction, s.ambient, s.sun, s.samples};
        ok = write_value(f, kMagic) && write_value(f, kVersion) && write_value(f, key) &&
             write_vector(f, scene.world_vertices) && write_vector(f, scene.world_indices) &&
             write_vector(f, scene.world_ranges) && write_vector(f, scene.world_range_sectors) && write_vector(f, scene.cells) && write_vector(f, scene.asset_vertices) &&
             write_vector(f, scene.asset_indices) && write_vector(f, scene.asset_ranges) && write_vector(f, assets) &&
             write_vector(f, sunlit) && write_value(f, sun) && write_vector(f, scene.settle.instance_shift) &&
             write_vector(f, scene.settle.vob_shift) && write_vector(f, scene.settle.waypoint_shift) &&
             write_vector(f, scene.lod.vertices) && write_vector(f, scene.lod.indices) && write_vector(f, scene.lod.ranges) &&
             write_vector(f, scene.lod.coarse_first) && write_vector(f, scene.lod.coarse_count) &&
             write_vector(f, scene.lod.coarse_skirt_first) && write_vector(f, scene.lod.coarse_skirt_count) &&
             write_vector(f, scene.lod.fine_skirt_first) && write_vector(f, scene.lod.fine_skirt_count) && write_value(f, kMagic);
        ok = std::fflush(f) == 0 && ok;
    }
    if (!ok || std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
        if (error) *error = "cannot write " + path;
        return false;
    }
    return true;
}

bool read_scene_cache(const std::string& path, uint64_t key, SceneGeometry& scene, std::string* error) {
    File file{std::fopen(path.c_str(), "rb")};
    if (!file.handle) {
        if (error) *error = "no cache";
        return false;
    }
    std::FILE* f = file.handle;
    uint32_t magic = 0;
    uint32_t version = 0;
    uint64_t stored = 0;
    if (!read_value(f, magic) || !read_value(f, version) || !read_value(f, stored) || magic != kMagic ||
        version != kVersion || stored != key) {
        if (error) *error = "stale cache";
        return false;
    }
    constexpr uint64_t kLimit = 1ull << 28;
    GeometryVertices world_vertices;
    GeometryIndices world_indices;
    std::vector<DrawRange> world_ranges;
    std::vector<int32_t> world_range_sectors;
    std::vector<WorldCell> cells;
    GeometryVertices asset_vertices;
    GeometryIndices asset_indices;
    std::vector<DrawRange> asset_ranges;
    std::vector<AssetRecord> assets;
    std::vector<uint32_t> sunlit;
    SunRecord sun;
    SurfaceSettle settle;
    TerrainLod lod;
    uint32_t end = 0;
    const bool ok = read_vector(f, world_vertices, kLimit) && read_vector(f, world_indices, kLimit) &&
                    read_vector(f, world_ranges, kLimit) && read_vector(f, world_range_sectors, kLimit) && read_vector(f, cells, kLimit) &&
                    read_vector(f, asset_vertices, kLimit) && read_vector(f, asset_indices, kLimit) &&
                    read_vector(f, asset_ranges, kLimit) && read_vector(f, assets, kLimit) &&
                    read_vector(f, sunlit, kLimit) && read_value(f, sun) && read_vector(f, settle.instance_shift, kLimit) &&
                    read_vector(f, settle.vob_shift, kLimit) && read_vector(f, settle.waypoint_shift, kLimit) &&
                    read_vector(f, lod.vertices, kLimit) && read_vector(f, lod.indices, kLimit) && read_vector(f, lod.ranges, kLimit) &&
                    read_vector(f, lod.coarse_first, kLimit) && read_vector(f, lod.coarse_count, kLimit) &&
                    read_vector(f, lod.coarse_skirt_first, kLimit) && read_vector(f, lod.coarse_skirt_count, kLimit) &&
                    read_vector(f, lod.fine_skirt_first, kLimit) && read_vector(f, lod.fine_skirt_count, kLimit) &&
                    read_value(f, end) && end == kMagic;
    if (!ok || assets.size() != scene.assets.size() || sunlit.size() != scene.instances.size() ||
        (!settle.instance_shift.empty() && settle.instance_shift.size() != scene.instances.size())) {
        if (error) *error = "broken cache";
        return false;
    }
    scene.world_vertices = std::move(world_vertices);
    scene.world_indices = std::move(world_indices);
    scene.world_ranges = std::move(world_ranges);
    scene.world_range_sectors = std::move(world_range_sectors);
    scene.cells = std::move(cells);
    scene.asset_vertices = std::move(asset_vertices);
    scene.asset_indices = std::move(asset_indices);
    scene.asset_ranges = std::move(asset_ranges);
    for (size_t i = 0; i < assets.size(); ++i) {
        MeshAsset& a = scene.assets[i];
        a.base_vertex = assets[i].base_vertex;
        a.first_range = assets[i].first_range;
        a.range_count = assets[i].range_count;
        a.bounds = assets[i].bounds;
    }
    for (size_t i = 0; i < sunlit.size(); ++i) scene.instances[i].sunlit = sunlit[i];
    for (size_t i = 0; i < settle.instance_shift.size(); ++i) {
        if (settle.instance_shift[i] != 0.0f) shift_instance(scene.instances[i], settle.instance_shift[i]);
    }
    scene.settle = std::move(settle);
    scene.lod = std::move(lod);
    scene.baked_sun.valid = sun.valid != 0;
    scene.baked_sun.direction = sun.direction;
    scene.baked_sun.ambient = sun.ambient;
    scene.baked_sun.sun = sun.sun;
    scene.baked_sun.samples = size_t(sun.samples);
    return true;
}

uint64_t bake_input_hash(const std::vector<BakeLight>& lights, const BakeOptions& options, uint64_t seed) {
    uint64_t h = mix(seed, lights.size());
    for (const BakeLight& light : lights) {
        const float values[8] = {light.position.x, light.position.y, light.position.z, light.color.x,
                                 light.color.y,    light.color.z,    light.range,      float(light.room)};
        h = hash_bytes(values, sizeof(values), mix(h, light.daylight ? 1u : 0u));
    }
    const float settings[3] = {options.ambient, options.direct, options.gutter};
    return hash_bytes(settings, sizeof(settings), mix(h, options.blocked ? 1u : 0u));
}

bool write_lightmap_cache(const std::string& path, uint64_t key, const BakedLightmaps& baked, std::string* error) {
    const std::string temporary = path + ".tmp";
    bool ok = false;
    {
        File file{std::fopen(temporary.c_str(), "wb")};
        if (!file.handle) {
            if (error) *error = "cannot create " + temporary;
            return false;
        }
        std::FILE* f = file.handle;
        const uint32_t size[3] = {baked.width, baked.height, baked.layers};
        const uint64_t counts[2] = {baked.covered_texels, baked.light_samples};
        ok = write_value(f, kLightmapMagic) && write_value(f, kLightmapVersion) && write_value(f, key) &&
             write_value(f, size) && write_value(f, counts) && write_vector(f, baked.day) &&
             write_vector(f, baked.night) && write_value(f, kLightmapMagic);
        ok = std::fflush(f) == 0 && ok;
    }
    if (!ok || std::rename(temporary.c_str(), path.c_str()) != 0) {
        std::remove(temporary.c_str());
        if (error) *error = "cannot write " + path;
        return false;
    }
    return true;
}

bool read_lightmap_cache(const std::string& path, uint64_t key, BakedLightmaps& baked, std::string* error) {
    File file{std::fopen(path.c_str(), "rb")};
    if (!file.handle) {
        if (error) *error = "no cache";
        return false;
    }
    std::FILE* f = file.handle;
    uint32_t magic = 0;
    uint32_t version = 0;
    uint64_t stored = 0;
    if (!read_value(f, magic) || !read_value(f, version) || !read_value(f, stored) || magic != kLightmapMagic ||
        version != kLightmapVersion || stored != key) {
        if (error) *error = "stale cache";
        return false;
    }
    uint32_t size[3] = {};
    uint64_t counts[2] = {};
    BakedLightmaps loaded;
    uint32_t end = 0;
    const bool ok = read_value(f, size) && read_value(f, counts) && read_vector(f, loaded.day, 1ull << 28) &&
                    read_vector(f, loaded.night, 1ull << 28) && read_value(f, end) && end == kLightmapMagic;
    const size_t texels = size_t(size[0]) * size[1] * size[2];
    if (!ok || loaded.day.size() != texels || loaded.night.size() != texels) {
        if (error) *error = "broken cache";
        return false;
    }
    loaded.width = size[0];
    loaded.height = size[1];
    loaded.layers = size[2];
    loaded.covered_texels = size_t(counts[0]);
    loaded.light_samples = size_t(counts[1]);
    baked = std::move(loaded);
    return true;
}

}
