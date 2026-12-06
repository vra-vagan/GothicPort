#include "gp/scene.h"

#include "gp/zones.h"

#include <cmath>
#include <map>
#include <tuple>
#include <unordered_set>

namespace gp {

namespace {

std::string material_key(const Material& m) {
    std::string key = to_upper_ascii(m.texture);
    key += '|';
    key += std::to_string(static_cast<uint32_t>(m.alpha_function));
    key += m.group == MaterialGroup::Water ? "|W" : "|-";
    if (m.texture_anim_fps != 0 || m.texture_anim_map_mode != 0 || m.wave_mode != 0) {
        key += "|" + std::to_string(m.texture_anim_fps) + "|" + std::to_string(m.texture_anim_map_mode) + "|" +
               m.texture_anim_map_dir + "|" + std::to_string(m.wave_mode) + "|" + std::to_string(m.wave_speed) +
               "|" + std::to_string(m.wave_max_amplitude) + "|" + std::to_string(m.wave_grid_size);
    }
    if (m.texture.empty()) {
        key += '|';
        key += std::to_string(m.color.r) + ',' + std::to_string(m.color.g) + ',' + std::to_string(m.color.b) +
               ',' + std::to_string(m.color.a);
    }
    return key;
}

uint16_t to_unorm16(float v) { return static_cast<uint16_t>(std::clamp(v, 0.0f, 1.0f) * 65535.0f + 0.5f); }

int32_t sector_index(std::vector<std::string>& names, std::unordered_map<std::string, int32_t>& index,
                     const std::string& name) {
    if (name.empty()) return -1;
    const auto [it, inserted] = index.try_emplace(name, int32_t(names.size()));
    if (inserted) names.push_back(name);
    return it->second;
}

bool visible_polygon(const MeshPolygon& polygon) {
    return polygon.flags.portal == 0 && !polygon.flags.ghost_occluder && !polygon.flags.lod_only && polygon.index_count >= 3;
}

}

Aabb transform_bounds(const Aabb& local, const Transform& transform) {
    Aabb out;
    if (local.empty()) {
        return out;
    }
    for (int i = 0; i < 8; ++i) {
        const Vec3 corner{(i & 1) ? local.max.x : local.min.x, (i & 2) ? local.max.y : local.min.y,
                          (i & 4) ? local.max.z : local.min.z};
        out.extend(transform.apply(corner));
    }
    return out;
}

uint32_t SceneBuilder::material_slot(const Material& material) {
    const auto [it, inserted] =
        slots_.try_emplace(material_key(material), static_cast<uint32_t>(scene_.materials.size()));
    if (inserted) {
        scene_.materials.push_back(material);
    }
    return it->second;
}

void SceneBuilder::add_world_mesh(const Mesh& mesh) {
    std::vector<uint32_t> slots(mesh.materials.size());
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        slots[i] = material_slot(mesh.materials[i]);
    }

    const float origin_x = mesh.bbox_min.x;
    const float origin_z = mesh.bbox_min.z;
    const uint64_t cells_x = uint64_t((mesh.bbox_max.x - origin_x) / cell_size_) + 1;
    std::map<std::tuple<uint64_t, int32_t, uint32_t>, std::vector<uint32_t>> buckets;
    std::unordered_map<uint64_t, Aabb> cell_bounds;
    std::unordered_map<std::string, int32_t> sector_lookup;
    std::vector<int32_t> material_sector(mesh.materials.size(), -1);
    for (size_t i = 0; i < mesh.materials.size(); ++i) {
        const std::string& name = mesh.materials[i].name;
        if (name.size() > 2 && name[0] == 'S' && name[1] == ':') {
            const size_t end = name.find('_', 2);
            if (end != std::string::npos) {
                material_sector[i] = sector_index(scene_.sector_names, sector_lookup, to_upper_ascii(name.substr(2, end - 2)));
            }
        }
    }
    std::vector<std::vector<Vec3>> sector_points;
    for (const MeshPolygon& polygon : mesh.polygons) {
        if (polygon.flags.portal == 0 || polygon.index_count < 3) continue;
        const std::string& name = mesh.materials[polygon.material].name;
        if (name.size() < 3 || name[0] != 'P' || name[1] != ':') continue;
        const size_t split = name.find('_', 2);
        if (split == std::string::npos) continue;
        ScenePortal portal;
        portal.type = polygon.flags.portal;
        portal.front = sector_index(scene_.sector_names, sector_lookup, to_upper_ascii(name.substr(2, split - 2)));
        portal.back = sector_index(scene_.sector_names, sector_lookup, to_upper_ascii(name.substr(split + 1)));
        Vec3 light{0, 0, 0};
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            portal.points.push_back(mesh.vertices[mesh.vertex_indices[polygon.first_index + i]]);
            const uint32_t l = mesh.features[mesh.feature_indices[polygon.first_index + i]].light;
            light = Vec3{light.x + float((l >> 16) & 255), light.y + float((l >> 8) & 255), light.z + float(l & 255)};
        }
        const float n = float(polygon.index_count) * 255.0f / kVertexLightScale;
        const Color& c = mesh.materials[polygon.material].color;
        portal.color = Vec3{c.r / 255.0f * light.x / n, c.g / 255.0f * light.y / n, c.b / 255.0f * light.z / n};
        scene_.portals.push_back(std::move(portal));
    }
    sector_points.resize(scene_.sector_names.size());
    for (const MeshPolygon& polygon : mesh.polygons) {
        const int32_t s = material_sector[polygon.material];
        if (s < 0 || polygon.flags.portal != 0) continue;
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            sector_points[size_t(s)].push_back(mesh.vertices[mesh.vertex_indices[polygon.first_index + i]]);
        }
    }
    for (ScenePortal& portal : scene_.portals) {
        Vec3 center{0, 0, 0};
        for (const Vec3& p : portal.points) center = Vec3{center.x + p.x, center.y + p.y, center.z + p.z};
        const float k = 1.0f / float(portal.points.size());
        center = Vec3{center.x * k, center.y * k, center.z * k};
        Vec3 normal{0, 0, 0};
        for (size_t i = 0; i < portal.points.size(); ++i) {
            const Vec3& a = portal.points[i];
            const Vec3& b = portal.points[(i + 1) % portal.points.size()];
            normal = Vec3{normal.x + (a.y - b.y) * (a.z + b.z), normal.y + (a.z - b.z) * (a.x + b.x), normal.z + (a.x - b.x) * (a.y + b.y)};
        }
        const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
        if (length > 0) normal = Vec3{normal.x / length, normal.y / length, normal.z / length};
        const int32_t reference = portal.back >= 0 ? portal.back : portal.front;
        float side = 0;
        if (reference >= 0) {
            Vec3 sum{0, 0, 0};
            float count = 0;
            for (const Vec3& p : sector_points[size_t(reference)]) {
                const float dx = p.x - center.x, dy = p.y - center.y, dz = p.z - center.z;
                if (dx * dx + dy * dy + dz * dz > 1000.0f * 1000.0f) continue;
                sum = Vec3{sum.x + p.x, sum.y + p.y, sum.z + p.z};
                count += 1;
            }
            if (count > 0) {
                side = (sum.x / count - center.x) * normal.x + (sum.y / count - center.y) * normal.y + (sum.z / count - center.z) * normal.z;
            }
        }
        const bool flip = portal.back >= 0 ? side > 0 : side < 0;
        if (flip) normal = Vec3{-normal.x, -normal.y, -normal.z};
        portal.normal = normal;
        portal.distance = normal.x * center.x + normal.y * center.y + normal.z * center.z;
    }
    auto& vertices = scene_.world_vertices;
    vertices.reserve(vertices.size() + mesh.feature_indices.size());

    for (const MeshPolygon& polygon : mesh.polygons) {
        if (!visible_polygon(polygon)) {
            continue;
        }
        float cx = 0;
        float cz = 0;
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            const Vec3& p = mesh.vertices[mesh.vertex_indices[polygon.first_index + i]];
            cx += p.x;
            cz += p.z;
        }
        cx /= polygon.index_count;
        cz /= polygon.index_count;
        const uint64_t cell = uint64_t(std::max(0.0f, (cz - origin_z) / cell_size_)) * cells_x +
                              uint64_t(std::max(0.0f, (cx - origin_x) / cell_size_));
        Aabb& bounds = cell_bounds[cell];

        const Lightmap* lightmap = polygon.lightmap >= 0 ? &mesh.lightmaps[polygon.lightmap] : nullptr;
        const auto base = static_cast<uint32_t>(vertices.size());
        for (uint32_t i = 0; i < polygon.index_count; ++i) {
            const Vec3& p = mesh.vertices[mesh.vertex_indices[polygon.first_index + i]];
            const MeshFeature& f = mesh.features[mesh.feature_indices[polygon.first_index + i]];
            GeometryVertex vertex{{p.x, p.y, p.z}, {f.uv.x, f.uv.y}, f.light, {0, 0}, kNoLightmap, 0};
            if (lightmap) {
                const Vec2 uv = lightmap->uv(p);
                if (uv.x < -0.01f || uv.x > 1.01f || uv.y < -0.01f || uv.y > 1.01f) {
                    ++scene_.stats.lightmap_uv_outside;
                }
                ++scene_.stats.lightmapped_vertices;
                vertex.lightmap_uv[0] = to_unorm16(uv.x);
                vertex.lightmap_uv[1] = to_unorm16(uv.y);
                vertex.lightmap_layer = static_cast<uint16_t>(lightmap->texture);
            }
            if (!polygon.flags.sector) vertex.reserved = kOutdoorVertex;
            vertex.normal = pack_normal(f.normal);
            vertices.push_back(vertex);
            bounds.extend(p);
        }
        auto& bucket = buckets[{cell, material_sector[polygon.material], slots[polygon.material]}];
        for (uint32_t i = 1; i + 1 < polygon.index_count; ++i) {
            bucket.push_back(base);
            bucket.push_back(base + i);
            bucket.push_back(base + i + 1);
        }
    }

    uint64_t current_cell = UINT64_MAX;
    for (const auto& [key, bucket] : buckets) {
        const uint64_t cell = std::get<0>(key);
        if (cell != current_cell) {
            current_cell = cell;
            WorldCell world_cell;
            world_cell.bounds = cell_bounds[cell];
            world_cell.first_range = static_cast<uint32_t>(scene_.world_ranges.size());
            scene_.cells.push_back(world_cell);
        }
        scene_.world_range_sectors.push_back(std::get<1>(key));
        scene_.world_ranges.push_back(DrawRange{std::get<2>(key),
                                                static_cast<uint32_t>(scene_.world_indices.size()),
                                                static_cast<uint32_t>(bucket.size())});
        scene_.world_indices.insert(scene_.world_indices.end(), bucket.begin(), bucket.end());
        ++scene_.cells.back().range_count;
    }
}

uint32_t SceneBuilder::add_asset(const std::string& name, const ProtoMesh& mesh) {
    MeshAsset asset;
    asset.name = name;
    asset.base_vertex = static_cast<uint32_t>(scene_.asset_vertices.size());
    asset.first_range = static_cast<uint32_t>(scene_.asset_ranges.size());
    uint32_t local_base = 0;
    for (const ProtoSubmesh& sub : mesh.submeshes) {
        for (const ProtoWedge& wedge : sub.wedges) {
            const Vec3& p = mesh.positions[wedge.vertex];
            GeometryVertex vertex{{p.x, p.y, p.z}, {wedge.uv.x, wedge.uv.y}, kNeutralLight, {0, 0}, kNoLightmap, 0};
            vertex.normal = pack_normal(wedge.normal);
            scene_.asset_vertices.push_back(vertex);
            asset.bounds.extend(p);
        }
        DrawRange range{material_slot(sub.material), static_cast<uint32_t>(scene_.asset_indices.size()),
                        static_cast<uint32_t>(sub.triangles.size() * 3)};
        for (const auto& triangle : sub.triangles) {
            for (uint16_t index : triangle) {
                scene_.asset_indices.push_back(local_base + index);
            }
        }
        if (range.index_count > 0) {
            scene_.asset_ranges.push_back(range);
            ++asset.range_count;
        }
        local_base += static_cast<uint32_t>(sub.wedges.size());
    }
    asset.lod = lod_shape(mesh);
    if (asset.lod.vertices > 0 && local_base <= 0x10000u) add_lods(asset, mesh);
    scene_.assets.push_back(std::move(asset));
    return static_cast<uint32_t>(scene_.assets.size() - 1);
}

void SceneBuilder::add_lods(MeshAsset& asset, const ProtoMesh& mesh) {
    uint32_t previous = 0;
    for (uint32_t r = asset.first_range; r < asset.first_range + asset.range_count; ++r) {
        previous += scene_.asset_ranges[r].index_count / 3;
    }
    asset.first_lod = static_cast<uint32_t>(scene_.mesh_lods.size());
    for (uint32_t vertices : lod_level_vertices(asset.lod.vertices)) {
        const size_t index_mark = scene_.mesh_lod_indices.size();
        const size_t range_mark = scene_.mesh_lod_ranges.size();
        MeshLod level{vertices, 0, static_cast<uint32_t>(range_mark)};
        uint32_t local_base = 0;
        uint32_t range = asset.first_range;
        for (const ProtoSubmesh& sub : mesh.submeshes) {
            if (!sub.triangles.empty()) {
                if (scene_.mesh_lod_indices.size() % 2 != 0) scene_.mesh_lod_indices.push_back(0);
                const auto triangles = lod_triangles(sub, vertices);
                DrawRange lod{scene_.asset_ranges[range++].material, static_cast<uint32_t>(scene_.mesh_lod_indices.size()),
                              static_cast<uint32_t>(triangles.size() * 3)};
                for (const auto& triangle : triangles) {
                    for (uint16_t index : triangle) scene_.mesh_lod_indices.push_back(static_cast<uint16_t>(local_base + index));
                }
                scene_.mesh_lod_ranges.push_back(lod);
                level.triangles += static_cast<uint32_t>(triangles.size());
            }
            local_base += static_cast<uint32_t>(sub.wedges.size());
        }
        if (float(level.triangles) > kLodLevelGain * float(previous)) {
            scene_.mesh_lod_indices.resize(index_mark);
            scene_.mesh_lod_ranges.resize(range_mark);
            continue;
        }
        previous = level.triangles;
        scene_.mesh_lods.push_back(level);
        ++asset.lod_count;
    }
}

uint32_t asset_lod(const SceneGeometry& scene, const MeshAsset& asset, const Vec3& position, const LodView& view) {
    if (asset.lod.vertices == 0) return 0;
    const uint32_t count = lod_vertex_count(asset.lod, lod_vertex_fraction(asset.lod, position, view));
    return select_lod(std::span<const MeshLod>(scene.mesh_lods.data() + asset.first_lod, asset.lod_count), asset.lod.vertices,
                      count);
}

void SceneBuilder::add_instance(uint32_t asset, const Transform& transform, uint32_t light, bool collides,
                                uint32_t vob) {
    scene_.instance_vob.push_back(vob);
    MeshInstance instance;
    instance.asset = asset;
    const auto& m = transform.rotation;
    const Vec3& t = transform.position;
    instance.rows = {m[0], m[1], m[2], t.x, m[3], m[4], m[5], t.y, m[6], m[7], m[8], t.z};
    instance.bounds = transform_bounds(scene_.assets[asset].bounds, transform);
    instance.light = light;
    instance.collides = collides;
    scene_.instances.push_back(instance);
}

void SceneBuilder::add_morph(uint32_t asset, std::shared_ptr<const MorphMesh> mesh, uint32_t vob, bool start_on) {
    MorphAsset morph;
    morph.asset = asset;
    morph.vob = vob;
    morph.start_on = start_on;
    for (const ProtoSubmesh& sub : mesh->base.submeshes) {
        for (const ProtoWedge& wedge : sub.wedges) morph.wedge_positions.push_back(wedge.vertex);
    }
    morph.mesh = std::move(mesh);
    scene_.morph_assets.push_back(std::move(morph));
}

void SceneBuilder::set_far_clip(float size_factor, float far_scale) {
    if (scene_.instances.empty()) return;
    scene_.instances.back().size_factor = size_factor;
    scene_.instances.back().far_scale = far_scale;
}

void SceneBuilder::set_wind(uint8_t mode, float strength) {
    if (scene_.instances.empty()) return;
    scene_.instances.back().wind_mode = mode;
    scene_.instances.back().wind_strength = strength;
}

SceneGeometry SceneBuilder::finish() {
    scene_.stats.cells = scene_.cells.size();
    scene_.stats.world_ranges = scene_.world_ranges.size();
    scene_.stats.instances = scene_.instances.size();
    slots_.clear();
    return std::move(scene_);
}

std::string visual_mesh_name(const std::string& visual) {
    std::string name = to_upper_ascii(visual);
    if (name.ends_with(".MMS")) {
        name.resize(name.size() - 4);
        return name + ".MMB";
    }
    if (!name.ends_with(".3DS")) {
        return {};
    }
    name.resize(name.size() - 4);
    return name + ".MRM";
}

VisualKind visual_kind(const std::string& visual) {
    const std::string name = to_upper_ascii(visual);
    if (name.ends_with(".3DS")) return VisualKind::Mesh;
    if (name.ends_with(".ASC") || name.ends_with(".MDS")) return VisualKind::Model;
    if (name.ends_with(".MMS")) return VisualKind::Morph;
    return VisualKind::Unsupported;
}

bool load_visual_mesh(const Vfs& vfs, const std::string& visual, ProtoMesh& out) {
    const VisualKind kind = visual_kind(visual);
    if (kind == VisualKind::Mesh) {
        const auto data = vfs.read(visual_mesh_name(visual));
        return !data.empty() && parse_proto_mesh(data, out) && !out.positions.empty();
    }
    if (kind == VisualKind::Morph) {
        MorphMesh morph;
        if (!load_morph_mesh(vfs.read(visual_mesh_name(visual)), morph)) return false;
        out = std::move(morph.base);
        return !out.positions.empty();
    }
    if (kind != VisualKind::Model) {
        return false;
    }
    std::string base = to_upper_ascii(visual);
    base.resize(base.size() - 4);
    ModelHierarchy hierarchy;
    ModelMesh mesh;
    const auto combined = vfs.read(base + ".MDL");
    if (!combined.empty()) {
        if (!parse_model_chunks(combined, &hierarchy, &mesh)) return false;
    } else {
        const auto hierarchy_data = vfs.read(base + ".MDH");
        const auto mesh_data = vfs.read(base + ".MDM");
        if (hierarchy_data.empty() || mesh_data.empty()) return false;
        if (!parse_model_chunks(hierarchy_data, &hierarchy, nullptr)) return false;
        if (!parse_model_chunks(mesh_data, nullptr, &mesh)) return false;
    }
    if (hierarchy.nodes.empty() || (mesh.attachments.empty() && mesh.softskins.empty())) {
        return false;
    }
    out = bake_model(hierarchy, mesh, rest_pose(hierarchy, false));
    return !out.positions.empty();
}

bool brightest_light(const StaticLight& light, const Aabb& bounds, uint32_t& color) {
    const Vec3 center = bounds.center();
    const float drop = center.y - bounds.min.y + 500.0f;
    const float dx = (bounds.max.x - bounds.min.x) * 0.25f;
    const float dz = (bounds.max.z - bounds.min.z) * 0.25f;
    const Vec3 points[5] = {center,
                            Vec3{center.x - dx, center.y, center.z - dz},
                            Vec3{center.x + dx, center.y, center.z - dz},
                            Vec3{center.x - dx, center.y, center.z + dz},
                            Vec3{center.x + dx, center.y, center.z + dz}};
    bool found = false;
    uint32_t best = kNeutralLight;
    uint32_t brightest = 0;
    for (const Vec3& point : points) {
        uint32_t value = kNeutralLight;
        if (!light.sample(point, drop, value)) continue;
        const uint32_t sum = (value & 0xFFu) + ((value >> 8) & 0xFFu) + ((value >> 16) & 0xFFu);
        if (!found || sum > brightest) {
            best = value;
            brightest = sum;
            found = true;
        }
    }
    if (found) color = best;
    return found;
}

SceneGeometry build_scene(const World& world, const Vfs& vfs, const std::vector<Vob>& extra,
                          const std::vector<float>* undo_settle) {
    SceneBuilder builder;
    builder.add_world_mesh(world.mesh);
    const StaticLight light(world.mesh);

    size_t skipped = 0;
    size_t missing = 0;
    size_t lit = 0;
    size_t unique = 0;
    size_t models = 0;
    std::unordered_map<std::string, int64_t> assets;
    std::unordered_set<uint32_t> morphing;
    std::vector<const Vob*> all;
    all.reserve(world.vobs.size() + extra.size());
    for (const Vob& vob : world.vobs) all.push_back(&vob);
    for (const Vob& vob : extra) all.push_back(&vob);
    for (size_t entry_index = 0; entry_index < all.size(); ++entry_index) {
        const Vob& vob = *all[entry_index];
        const uint32_t vob_index = entry_index < world.vobs.size() ? static_cast<uint32_t>(entry_index) : kNoVob;
        if (!vob.show_visual || vob.visual.empty() || vob.camera_align != 0) {
            continue;
        }
        const std::string visual = to_upper_ascii(vob.visual);
        if (visual_kind(visual) == VisualKind::Unsupported || visual.starts_with("INVISIBLE_")) {
            ++skipped;
            continue;
        }
        const bool animate = visual_kind(visual) == VisualKind::Morph && vob.class_name.starts_with("zCVobAnimate") &&
                             vob_index != kNoVob;
        const std::string key = animate ? visual + "#" + std::to_string(vob_index) : visual;
        auto [it, inserted] = assets.try_emplace(key, -1);
        if (inserted) {
            ProtoMesh mesh;
            if (load_visual_mesh(vfs, visual, mesh)) {
                it->second = builder.add_asset(visual, mesh);
                ++unique;
            } else {
                ++missing;
            }
        }
        if (it->second < 0) {
            continue;
        }
        const auto asset = static_cast<uint32_t>(it->second);
        if (animate && !morphing.contains(asset)) {
            auto morph = std::make_shared<MorphMesh>();
            if (load_morph_mesh(vfs.read(visual_mesh_name(visual)), *morph) && !morph->animations.empty()) {
                builder.add_morph(asset, std::move(morph), vob_index, vob.start_on);
                morphing.insert(asset);
            }
        }
        if (visual_kind(visual) == VisualKind::Model) {
            ++models;
        }
        Transform transform = vob.transform;
        if (undo_settle && vob_index != kNoVob && vob_index < undo_settle->size()) transform.position.y -= (*undo_settle)[vob_index];
        const Aabb bounds = transform_bounds(builder.asset_bounds(asset), transform);
        uint32_t color = kNeutralLight;
        if (brightest_light(light, bounds, color)) {
            ++lit;
        }
        builder.add_instance(asset, transform, color, vob.cd_dyn, vob_index);
        builder.set_far_clip(vob_size_factor(vob.bbox.empty() ? bounds : vob.bbox), vob.far_clip_scale);
        if ((vob.visual_ani_mode == 1 || vob.visual_ani_mode == 2) && vob.visual_ani_strength != 0) {
            builder.set_wind(vob.visual_ani_mode, vob.visual_ani_strength);
        }
    }

    SceneGeometry scene = builder.finish();
    scene.stats.vobs = world.vobs.size();
    scene.stats.skipped_visuals = skipped;
    scene.stats.missing_meshes = missing;
    scene.stats.lit_instances = lit;
    scene.stats.unique_meshes = unique;
    scene.stats.model_instances = models;
    return scene;
}

}
