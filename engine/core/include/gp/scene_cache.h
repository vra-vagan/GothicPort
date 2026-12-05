#pragma once

#include "gp/lightbake.h"
#include "gp/scene.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace gp {

uint64_t hash_bytes(const void* data, size_t size, uint64_t seed = 0x9E3779B97F4A7C15ull);
uint64_t scene_input_hash(const SceneGeometry& scene, uint64_t seed = 0x9E3779B97F4A7C15ull);
bool write_scene_cache(const std::string& path, uint64_t key, const SceneGeometry& scene, std::string* error = nullptr);
bool read_scene_cache(const std::string& path, uint64_t key, SceneGeometry& scene, std::string* error = nullptr);
uint64_t bake_input_hash(const std::vector<BakeLight>& lights, const BakeOptions& options, uint64_t seed);
bool write_lightmap_cache(const std::string& path, uint64_t key, const BakedLightmaps& baked, std::string* error = nullptr);
bool read_lightmap_cache(const std::string& path, uint64_t key, BakedLightmaps& baked, std::string* error = nullptr);

}
