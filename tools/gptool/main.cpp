#include "script_tools.h"

#include "gp/audio.h"
#include "gp/dialogue.h"
#include "gp/effects.h"
#include "gp/fight.h"
#include "gp/geometry.h"
#include "gp/graphics.h"
#include "gp/hero.h"
#include "gp/combat.h"
#include "gp/interaction.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/journal.h"
#include "gp/progression.h"
#include "gp/trade.h"
#include "gp/hero_world.h"
#include "gp/light.h"
#include "gp/mesh_lod.h"
#include "gp/mob.h"
#include "gp/music.h"
#include "gp/model.h"
#include "gp/navigation.h"
#include "gp/output_units.h"
#include "gp/npc_ai.h"
#include "gp/population.h"
#include "gp/script_libraries.h"
#include "gp/script_screen.h"
#include "gp/track_music.h"
#include "gp/bink.h"
#include "gp/mapped_file.h"
#include "gp/menu_def.h"
#include "gp/scene.h"
#include "gp/sky.h"
#include "gp/smooth.h"
#include "gp/terrain.h"
#include "gp/texture.h"
#include "gp/steal.h"
#include "gp/ui_dialogue.h"
#include "gp/ui_state.h"
#include "gp/vfs.h"
#include "gp/world.h"
#include "gp/zones.h"
#include "png_writer.h"

#include <mach/mach.h>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <memory>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace {

int usage() {
    std::fprintf(stderr,
                 "usage:\n"
                 "  gptool info <game-dir>\n"
                 "  gptool ls <game-dir> [filter]\n"
                 "  gptool tex <game-dir> <name> <out.png> [mip]\n"
                 "  gptool relief <game-dir> <texture> <out.png>\n"
                 "  gptool relief <game-dir> <name.zen> [out-dir]\n"
                 "  gptool hero <game-dir> <name.zen> <seconds> \"run 2; jump; goto 9977 420 3035 -28; attack 1\"\n"
                 "  gptool texcheck <game-dir>\n"
                 "  gptool extract <game-dir> <name> <out-file>\n"
                 "  gptool world <game-dir> <name.zen>\n"
                 "  gptool vobs <game-dir> <name.zen> [filter] [x z radius]\n"
                 "  gptool polys <game-dir> <name.zen> <x> <z> <radius>\n"
                 "  gptool mesh <game-dir> <visual.3ds>\n"
                 "  gptool zones <game-dir> <name.zen> [x y z]\n"
                 "  gptool lod <game-dir> <name.zen> [x y z [viewport-height [view-distance]]]\n"
                 "  gptool terrain <game-dir> <name.zen> [count] [loop|pn]\n"
                 "  gptool npcs <game-dir> <name.zen> [smooth]\n"
                 "  gptool camera <game-dir> [filter]\n"
                 "  gptool fight <game-dir> [filter]\n"
                 "  gptool duel <game-dir> <name.zen> <NPC_INSTANCE> [seconds] [fist|1h|2h]\n"
                 "  gptool focus <game-dir> [filter]\n"
                 "  gptool instances <game-dir> <CLASS> [filter]\n"
                 "  gptool tracks <game-dir> [theme]\n"
                 "  gptool disasm <game-dir> <FUNCTION> [brief]\n"
                 "  gptool calls <game-dir> <FUNCTION_PREFIX>\n"
                 "  gptool externals <game-dir> [EXTERNAL ...]\n"
                 "  gptool sfx <game-dir> [filter]\n"
                 "  gptool wav <game-dir> <name.wav>\n"
                 "  gptool video <game-dir> [filter]\n"
                 "  gptool sounds <game-dir> <name.zen> [filter]\n"
                 "  gptool listen <game-dir> <name.zen> <x y z> [hours]\n"
                 "  gptool items <game-dir> [filter]\n"
                 "  gptool music <game-dir> [name.zen [x y z [hours]]]\n"
                 "  gptool music <game-dir> <THEME> <out.wav> [seconds]\n"
                 "  gptool speech <game-dir> <NPC_INSTANCE> [INFO_INSTANCE]\n"
                 "  gptool infos <game-dir> <NPC_INSTANCE> [INFO_INSTANCE [choice ...]]\n"
                 "  gptool ui <game-dir> <name.zen> [NPC_INSTANCE [choice ...]]\n"
                 "  gptool mobs <game-dir> <name.zen> [filter] [use]\n"
                 "  gptool drop <game-dir> <name.zen> <INSTANCE> <x y z>\n"
                 "  gptool journal <game-dir> [dialogues]\n"
                 "  gptool trade <game-dir> <NPC_INSTANCE>\n"
                 "  gptool talk <game-dir> <NPC_INSTANCE> [topic-index...]\n"
                 "  gptool steal <game-dir> <NPC_INSTANCE> [talent-value]\n"
                 "  gptool voice <game-dir> <NPC_INSTANCE> [INFO_INSTANCE]\n"
                 "  gptool react <game-dir> [filter]\n");
    return 2;
}

bool mount(gp::Vfs& vfs, const std::string& game_dir) {
    std::vector<std::string> errors;
    const size_t mounted = vfs.mount_game(game_dir, &errors);
    for (const auto& e : errors) {
        std::fprintf(stderr, "warning: %s\n", e.c_str());
    }
    if (mounted == 0) {
        std::fprintf(stderr, "error: no archives mounted from %s\n", game_dir.c_str());
        return false;
    }
    return true;
}

std::string extension(const std::string& name) {
    const auto dot = name.rfind('.');
    return dot == std::string::npos ? "-" : name.substr(dot + 1);
}

std::string file_name(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

int cmd_info(const gp::Vfs& vfs) {
    std::vector<const gp::VdfArchive*> archives;
    size_t total_entries = 0;
    for (const auto& a : vfs.archives()) {
        archives.push_back(a.get());
        total_entries += a->entries().size();
    }
    std::stable_sort(archives.begin(), archives.end(),
                     [](auto* a, auto* b) { return a->timestamp() < b->timestamp(); });

    std::printf("%-40s %-3s %-16s %7s %7s\n", "archive (override order)", "fmt", "date", "files", "wins");
    std::map<const gp::VdfArchive*, size_t> wins;
    for (const auto& [name, file] : vfs.index()) {
        ++wins[file.archive];
    }
    for (const auto* a : archives) {
        std::printf("%-40s %-3s %-16s %7zu %7zu\n", file_name(a->path()).c_str(),
                    a->flavor() == gp::VdfFlavor::Gothic1 ? "G1" : "G2", gp::format_dos_time(a->timestamp()).c_str(),
                    a->entries().size(), wins[a]);
    }
    std::printf("\nentries: %zu, unique names: %zu, overridden: %zu\n", total_entries, vfs.file_count(),
                total_entries - vfs.file_count());
    for (const std::string& path : vfs.unused_archives()) {
        std::error_code ec;
        const auto bytes = std::filesystem::file_size(path, ec);
        std::printf("unused: %s %.1f MiB\n", file_name(path).c_str(), ec ? 0.0 : double(bytes) / (1 << 20));
    }

    std::map<std::string, std::pair<size_t, uint64_t>> by_ext;
    for (const auto& [name, file] : vfs.index()) {
        auto& slot = by_ext[extension(name)];
        ++slot.first;
        slot.second += file.entry->size;
    }
    std::printf("\n%-6s %7s %10s\n", "ext", "count", "MiB");
    for (const auto& [ext, stat] : by_ext) {
        std::printf("%-6s %7zu %10.1f\n", ext.c_str(), stat.first, double(stat.second) / (1 << 20));
    }
    return 0;
}

int cmd_ls(const gp::Vfs& vfs, const std::string& filter) {
    const std::string needle = gp::to_upper_ascii(filter);
    std::vector<std::string> names;
    for (const auto& [name, file] : vfs.index()) {
        if (needle.empty() || name.find(needle) != std::string::npos) {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
        const auto* file = vfs.find(name);
        std::printf("%10u  %-28s %s\n", file->entry->size, file_name(file->archive->path()).c_str(),
                    file->entry->path.c_str());
    }
    std::fprintf(stderr, "%zu files\n", names.size());
    return 0;
}

int cmd_tex(const gp::Vfs& vfs, const std::string& name, const std::string& out_path, uint32_t mip) {
    auto data = vfs.read(gp::compiled_texture_name(name));
    if (data.empty()) {
        data = vfs.read(name);
    }
    if (data.empty()) {
        std::fprintf(stderr, "error: %s not found\n", name.c_str());
        return 1;
    }
    gp::ZTexInfo info;
    gp::Image image;
    std::string error;
    if (!gp::read_ztex_info(data, info, &error) || !gp::decode_ztex(data, image, mip, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("%s: %s %ux%u, %u mips, ref %ux%u -> mip %u %ux%u\n", name.c_str(), gp::to_string(info.format),
                info.width, info.height, info.mip_count, info.ref_width, info.ref_height, mip, image.width,
                image.height);
    if (!write_png_rgba(out_path, image.width, image.height, image.rgba.data(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    return 0;
}

int cmd_texcheck(const gp::Vfs& vfs) {
    std::map<std::string, size_t> formats;
    size_t total = 0, failed = 0, trailing = 0;
    std::vector<std::string> failures;
    for (const auto& [name, file] : vfs.index()) {
        if (!name.ends_with(".TEX")) continue;
        ++total;
        const auto data = file.archive->data(*file.entry);
        gp::ZTexInfo info;
        gp::Image image;
        std::string error;
        if (!gp::read_ztex_info(data, info, &error) || !gp::decode_ztex(data, image, 0, &error)) {
            ++failed;
            if (failures.size() < 20) failures.push_back(name + ": " + error);
            continue;
        }
        ++formats[gp::to_string(info.format)];
        if (info.data_size != data.size()) ++trailing;
    }
    std::printf("textures: %zu, decoded: %zu, failed: %zu, size mismatch: %zu\n", total, total - failed, failed,
                trailing);
    for (const auto& [format, count] : formats) {
        std::printf("  %-9s %6zu\n", format.c_str(), count);
    }
    for (const auto& f : failures) {
        std::printf("  FAIL %s\n", f.c_str());
    }
    return failed == 0 ? 0 : 1;
}

int cmd_triggers(const gp::Vfs& vfs, const std::string& name, const std::string& filter) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    static const char* kKinds[] = {"none", "trigger", "list", "untouch", "worldstart", "filter", "codemaster",
                                   "script", "changelevel", "mover", "touchdamage", "earthquake"};
    const std::string needle = gp::to_upper_ascii(filter);
    size_t counts[12] = {};
    size_t references = 0;
    size_t children = 0;
    float worst = 0;
    float worst_transposed = 0;
    for (const auto& vob : world.vobs) {
        if (vob.reference) ++references;
        if (vob.parent >= 0) ++children;
        const gp::TriggerInfo& t = *vob.trigger;
        if (t.kind == gp::TriggerKind::None) continue;
        ++counts[size_t(t.kind)];
        if (t.kind == gp::TriggerKind::Mover && !t.keys.empty()) {
            const auto& q = t.keys[0].rotation;
            const float x = q[0], y = q[1], z = q[2], w = q[3];
            const float m[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
                                2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                                2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
            float d = 0;
            float dt = 0;
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    d = std::max(d, std::fabs(m[r * 3 + c] - vob.transform.rotation[size_t(r * 3 + c)]));
                    dt = std::max(dt, std::fabs(m[c * 3 + r] - vob.transform.rotation[size_t(r * 3 + c)]));
                }
            }
            worst = std::max(worst, d);
            worst_transposed = std::max(worst_transposed, dt);
        }
        const std::string haystack = gp::to_upper_ascii(vob.name + " " + t.target + " " + kKinds[size_t(t.kind)]);
        if (needle.empty() || haystack.find(needle) == std::string::npos) continue;
        std::printf("%-12s %-40s -> %-40s parent %d keys %zu behav %u speed %.3f flags %02x filter %02x count %d\n",
                    kKinds[size_t(t.kind)], vob.name.c_str(), t.target.c_str(), vob.parent, t.keys.size(), t.behavior,
                    t.move_speed, t.flags, t.filter, t.can_activate);
        if (t.kind == gp::TriggerKind::ChangeLevel) {
            std::printf("             level %s start %s at %.0f %.0f %.0f\n", t.level_name.c_str(), t.start_vob.c_str(),
                        vob.transform.position.x, vob.transform.position.y, vob.transform.position.z);
        }
    }
    for (size_t k = 1; k < 12; ++k) std::printf("%s %zu\n", kKinds[k], counts[k]);
    std::printf("references %zu, vobs with a parent %zu\n", references, children);
    std::printf("mover key0 vs vob rotation: max diff %.4f, transposed %.4f\n", worst, worst_transposed);
    return 0;
}

int cmd_vobs(const gp::Vfs& vfs, const std::string& name, const std::string& filter, const float* area) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const std::string needle = gp::to_upper_ascii(filter);
    size_t shown = 0;
    for (const auto& vob : world.vobs) {
        const std::string haystack = gp::to_upper_ascii(vob.class_name + " " + vob.name + " " + vob.visual);
        if (!needle.empty() && haystack.find(needle) == std::string::npos) continue;
        if (area) {
            const float dx = vob.transform.position.x - area[0];
            const float dz = vob.transform.position.z - area[1];
            if (dx * dx + dz * dz > area[2] * area[2]) continue;
        }
        const auto f = vob.transform.forward();
        std::printf("%-28s %-28s %-36s (%.0f %.0f %.0f) fwd (%.2f %.2f %.2f) box (%.0f %.0f %.0f)-(%.0f %.0f %.0f)%s%s%s\n",
                    vob.class_name.substr(0, vob.class_name.find(':')).c_str(), vob.name.c_str(), vob.visual.c_str(),
                    vob.transform.position.x, vob.transform.position.y, vob.transform.position.z, f.x, f.y, f.z,
                    vob.bbox.min.x, vob.bbox.min.y, vob.bbox.min.z, vob.bbox.max.x, vob.bbox.max.y, vob.bbox.max.z,
                    vob.cd_static ? " cdStatic" : "", vob.cd_dyn ? " cdDyn" : "", vob.show_visual ? "" : " hidden");
        if (++shown >= (std::getenv("GP_VOBS_ALL") ? ~0u : area ? 400u : 40u)) break;
    }
    return 0;
}

int cmd_zones(const gp::Vfs& vfs, const std::string& name, const float* point) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const bool gothic1 = world.bsp_version == gp::kBspVersionGothic1;
    const gp::WorldZones zones = gp::collect_zones(world.vobs, gothic1);
    std::printf("default fog range %.0f, default vob far plane %.0f\n", zones.default_fog_range, zones.default_vob_far);
    for (const gp::FogZone& z : zones.fog) {
        std::printf("fog   (%.0f %.0f %.0f)-(%.0f %.0f %.0f) range %.0f inner %.2f color %.0f,%.0f,%.0f%s%s\n", z.box.min.x,
                    z.box.min.y, z.box.min.z, z.box.max.x, z.box.max.y, z.box.max.z, z.range, z.inner, z.color.x, z.color.y,
                    z.color.z, z.fade_sky ? " fadeOutSky" : "", z.override_color ? " overrideColor" : "");
    }
    for (const gp::FarPlaneZone& z : zones.far_planes) {
        std::printf("far   (%.0f %.0f %.0f)-(%.0f %.0f %.0f) vobFarPlaneZ %.0f inner %.2f\n", z.box.min.x, z.box.min.y,
                    z.box.min.z, z.box.max.x, z.box.max.y, z.box.max.z, z.far_z, z.inner);
    }
    if (point) {
        const gp::ZoneState state = gp::evaluate_zones(zones, gp::Vec3{point[0], point[1], point[2]}, gp::Vec3{120, 140, 180});
        std::printf("at (%.0f %.0f %.0f): fog range %.0f, vob far %.0f, sky scale %.2f%s", point[0], point[1], point[2],
                    state.fog_range, state.vob_far, state.sky_scale, state.override_color ? ", override " : "\n");
        if (state.override_color) std::printf("%.0f,%.0f,%.0f\n", state.color.x, state.color.y, state.color.z);
    }
    return 0;
}

int cmd_lod(const gp::Vfs& vfs, const std::string& game, const std::string& name, const float* point, float height,
            float view_distance) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const bool gothic1 = world.bsp_version == gp::kBspVersionGothic1;
    gp::SkySettings ini;
    gp::read_sky_settings(game, ini);
    const gp::SceneGeometry scene = gp::build_scene(world, vfs);
    std::vector<gp::ProtoMesh> protos(scene.assets.size());
    size_t progressive = 0;
    size_t with_levels = 0;
    size_t odd_params = 0;
    size_t full_indices = scene.asset_indices.size();
    for (size_t a = 0; a < scene.assets.size(); ++a) {
        const gp::MeshAsset& asset = scene.assets[a];
        if (asset.lod.vertices == 0) continue;
        ++progressive;
        if (asset.lod_count > 0) ++with_levels;
        const gp::ProtoLodParams& p = asset.lod.params;
        if (p.strength != 1.0f || p.z_displace2 != 0.0f || p.morph_percent != 0.0f || p.min_vertices != 0) {
            ++odd_params;
            std::printf("params %-40s strength %.3f zDisplace2 %.0f morph %.3f minVerts %d\n", asset.name.c_str(), p.strength,
                        p.z_displace2, p.morph_percent, p.min_vertices);
        }
        gp::load_visual_mesh(vfs, asset.name, protos[a]);
    }
    std::printf("model detail %.2f (modifier %.3f), %zu assets, %zu progressive, %zu with levels, %zu with non-default params\n",
                ini.model_detail, gp::lod_strength_modifier(ini.model_detail), scene.assets.size(), progressive, with_levels,
                odd_params);
    std::printf("level indices %zu (%zu KB, full asset indices %zu)\n", scene.mesh_lod_indices.size(),
                scene.mesh_lod_indices.size() * 2 / 1024, full_indices);
    std::vector<size_t> uses(scene.assets.size(), 0);
    for (const gp::MeshInstance& instance : scene.instances) ++uses[instance.asset];
    auto full_triangles = [&](const gp::MeshAsset& asset) {
        uint32_t t = 0;
        for (uint32_t r = asset.first_range; r < asset.first_range + asset.range_count; ++r) t += scene.asset_ranges[r].index_count / 3;
        return t;
    };
    std::vector<uint32_t> order(scene.assets.size());
    for (uint32_t a = 0; a < order.size(); ++a) order[a] = a;
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return full_triangles(scene.assets[a]) * uses[a] > full_triangles(scene.assets[b]) * uses[b];
    });
    std::printf("%-40s %5s %6s %6s %7s  levels (vertices/triangles)\n", "asset", "uses", "verts", "tris", "radius");
    for (size_t i = 0; i < std::min<size_t>(order.size(), 25); ++i) {
        const gp::MeshAsset& asset = scene.assets[order[i]];
        std::printf("%-40s %5zu %6u %6u %7.0f ", asset.name.c_str(), uses[order[i]], asset.lod.vertices, full_triangles(asset),
                    asset.lod.radius);
        for (uint32_t l = 0; l < asset.lod_count; ++l) {
            const gp::MeshLod& level = scene.mesh_lods[asset.first_lod + l];
            std::printf(" %u/%u", level.vertices, level.triangles);
        }
        std::printf("\n");
    }
    if (!point) return 0;
    const gp::WorldZones zones = gp::collect_zones(world.vobs, gothic1);
    const gp::Vec3 eye{point[0], point[1], point[2]};
    const gp::ZoneState state = gp::evaluate_zones(zones, eye, gp::Vec3{120, 140, 180});
    const float far_clip = state.fog_range * gp::sight_scale(ini.sight_value) * view_distance + gp::kCameraFarClipMargin;
    const float vob_far = state.vob_far * gp::vob_far_scale(ini.vob_far_clip_scale, gothic1) * view_distance;
    const gp::LodView view{eye, height, 60.0f, gp::lod_strength_modifier(ini.model_detail)};
    size_t visible = 0;
    size_t hidden = 0;
    uint64_t full = 0;
    uint64_t original = 0;
    uint64_t levels = 0;
    std::map<uint32_t, size_t> per_level;
    std::set<uint64_t> assets_drawn;
    std::set<uint64_t> levels_drawn;
    for (const gp::MeshInstance& instance : scene.instances) {
        const gp::Vec3 position{instance.rows[3], instance.rows[7], instance.rows[11]};
        const gp::Vec3 offset{position.x - eye.x, position.y - eye.y, position.z - eye.z};
        const float alpha = gp::vob_render_alpha(gp::approx_length(offset), instance.size_factor, instance.far_scale, far_clip,
                                                 vob_far, gothic1);
        if (alpha <= 0) continue;
        ++visible;
        const gp::MeshAsset& asset = scene.assets[instance.asset];
        const uint32_t whole = full_triangles(asset);
        full += whole;
        if (asset.lod.vertices == 0) {
            original += whole;
            levels += whole;
            ++per_level[0];
            continue;
        }
        const uint32_t count = gp::lod_vertex_count(asset.lod, gp::lod_vertex_fraction(asset.lod, position, view));
        if (count == 0) {
            ++hidden;
            continue;
        }
        uint32_t continuous = 0;
        for (const gp::ProtoSubmesh& sub : protos[instance.asset].submeshes) {
            if (count < sub.vertex_updates.size()) continuous += sub.vertex_updates[count].triangles;
        }
        original += count >= asset.lod.vertices ? whole : continuous;
        const uint32_t level = gp::asset_lod(scene, asset, position, view);
        ++per_level[level];
        assets_drawn.insert(instance.asset);
        levels_drawn.insert((uint64_t(instance.asset) << 32) | level);
        levels += level == 0 ? whole : scene.mesh_lods[asset.first_lod + level - 1].triangles;
    }
    std::printf("at (%.0f %.0f %.0f), viewport %.0f px, fov 60, far clip %.0f, vob far %.0f: %zu instances in range, %zu hidden by LOD\n",
                eye.x, eye.y, eye.z, height, far_clip, vob_far, visible, hidden);
    std::printf("triangles: full %llu, original continuous LOD %llu, precomputed levels %llu\n", (unsigned long long)full,
                (unsigned long long)original, (unsigned long long)levels);
    std::printf("instanced draws: %zu assets, %zu asset levels\n", assets_drawn.size(), levels_drawn.size());
    for (const auto& [level, count] : per_level) std::printf("  level %u: %zu instances\n", level, count);
    return 0;
}

int cmd_polys(const gp::Vfs& vfs, const std::string& name, float x, float z, float radius) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const auto& mesh = world.mesh;
    std::map<std::string, std::vector<std::string>> by_material;
    for (size_t i = 0; i < mesh.polygons.size(); ++i) {
        const auto& p = mesh.polygons[i];
        float cx = 0, cy = 0, cz = 0;
        for (uint32_t k = 0; k < p.index_count; ++k) {
            const auto& v = mesh.vertices[mesh.vertex_indices[p.first_index + k]];
            cx += v.x;
            cy += v.y;
            cz += v.z;
        }
        cx /= p.index_count;
        cy /= p.index_count;
        cz /= p.index_count;
        if ((cx - x) * (cx - x) + (cz - z) * (cz - z) > radius * radius) continue;
        const auto& material = mesh.materials[p.material];
        char line[256];
        const uint32_t light0 = mesh.features[mesh.feature_indices[p.first_index]].light;
        std::snprintf(line, sizeof(line), "poly %zu y %.0f lm %d portal %u occ %d sector %d outdoor %d light0 %08X",
                      i, cy, p.lightmap, p.flags.portal, p.flags.occluder, p.flags.sector, p.flags.outdoor, light0);
        by_material[material.name + " (" + material.texture + ", group " +
                    std::to_string(static_cast<int>(material.group)) + ", alpha " +
                    std::to_string(static_cast<int>(material.alpha_function)) + ")"]
            .push_back(line);
    }
    for (const auto& [material, lines] : by_material) {
        std::printf("%s: %zu polygons\n", material.c_str(), lines.size());
        for (size_t i = 0; i < std::min<size_t>(lines.size(), 6); ++i) std::printf("  %s\n", lines[i].c_str());
    }
    return 0;
}

int cmd_model(const gp::Vfs& vfs, const std::string& hierarchy_name, const std::string& mesh_name) {
    gp::ModelHierarchy hierarchy;
    gp::ModelMesh mesh;
    std::string error;
    if (!gp::parse_model_chunks(vfs.read(hierarchy_name), &hierarchy, nullptr, &error) ||
        !gp::parse_model_chunks(vfs.read(mesh_name), nullptr, &mesh, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::printf("nodes %zu, root translation (%.1f %.1f %.1f), checksum %08X / mesh %08X\n", hierarchy.nodes.size(),
                hierarchy.root_translation.x, hierarchy.root_translation.y, hierarchy.root_translation.z,
                hierarchy.checksum, mesh.checksum);
    for (const gp::ModelNode& node : hierarchy.nodes) {
        if (node.name.starts_with("ZS_") || node.name.starts_with("BIP01 ")) std::printf("  node %s\n", node.name.c_str());
    }
    for (const auto& [name, proto] : mesh.attachments) {
        std::printf("  attachment %-24s %zu positions, %zu submeshes\n", name.c_str(), proto.positions.size(),
                    proto.submeshes.size());
        for (const gp::ProtoSubmesh& sub : proto.submeshes) {
            std::printf("    %-28s tex %-28s alpha %d rgba %u %u %u %u%s\n", sub.material.name.c_str(),
                        sub.material.texture.c_str(), int(sub.material.alpha_function), sub.material.color.r,
                        sub.material.color.g, sub.material.color.b, sub.material.color.a,
                        sub.material.environment_mapping ? " env" : "");
        }
    }
    for (const gp::SoftSkinMesh& skin : mesh.softskins) {
        for (const gp::ProtoSubmesh& sub : skin.mesh.submeshes) {
            std::printf("    skin %-23s tex %-28s alpha %d%s\n", sub.material.name.c_str(),
                        sub.material.texture.c_str(), int(sub.material.alpha_function),
                        sub.material.environment_mapping ? " env" : "");
        }
    }
    const auto pose = gp::rest_pose(hierarchy);
    for (const auto& skin : mesh.softskins) {
        std::printf("  softskin %zu positions, %zu submeshes, %zu nodes\n", skin.mesh.positions.size(),
                    skin.mesh.submeshes.size(), skin.nodes.size());
        gp::ModelMesh single;
        single.softskins.push_back(skin);
        const auto baked = gp::bake_model(hierarchy, single, pose);
        float worst = 0;
        for (size_t i = 0; i < baked.positions.size(); ++i) {
            const auto& a = baked.positions[i];
            const auto& b = skin.mesh.positions[i];
            worst = std::max(worst, std::fabs(a.x - b.x) + std::fabs(a.y - b.y) + std::fabs(a.z - b.z));
        }
        std::printf("    rest-pose skinning vs stored positions: max deviation %.3f\n", worst);
    }
    const auto baked = gp::bake_model(hierarchy, mesh, pose);
    gp::Aabb box;
    for (const auto& p : baked.positions) box.extend(p);
    std::printf("baked bounds (%.0f %.0f %.0f) - (%.0f %.0f %.0f); hierarchy bbox (%.0f %.0f %.0f) - (%.0f %.0f %.0f)\n",
                box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z, hierarchy.bbox.min.x,
                hierarchy.bbox.min.y, hierarchy.bbox.min.z, hierarchy.bbox.max.x, hierarchy.bbox.max.y,
                hierarchy.bbox.max.z);
    return 0;
}

int cmd_mesh(const gp::Vfs& vfs, const std::string& visual) {
    gp::ProtoMesh mesh;
    if (!gp::load_visual_mesh(vfs, gp::to_upper_ascii(visual), mesh)) {
        std::fprintf(stderr, "error: cannot load %s\n", visual.c_str());
        return 1;
    }
    size_t triangles = 0;
    size_t solid = 0;
    for (const gp::ProtoSubmesh& sub : mesh.submeshes) {
        triangles += sub.triangles.size();
        if (!sub.material.disable_collision) solid += sub.triangles.size();
    }
    std::printf("%s: %zu positions, %zu submeshes, %zu triangles, %zu colliding\n", visual.c_str(),
                mesh.positions.size(), mesh.submeshes.size(), triangles, solid);
    for (const gp::ProtoSubmesh& sub : mesh.submeshes) {
        std::printf("  %-28s group %-9s alpha %d%s%s tex %-28s %zu tris\n", sub.material.name.c_str(),
                    gp::material_group_name(sub.material.group), int(sub.material.alpha_function),
                    sub.material.disable_collision ? " noCollDet" : "",
                    sub.material.disable_lightmap ? " noLightmap" : "", sub.material.texture.c_str(),
                    sub.triangles.size());
    }
    return 0;
}

std::string compiled_script_path(const std::string& game_dir) {
    return gp::find_compiled_script(game_dir, "GOTHIC.DAT");
}

int cmd_instances(const std::string& path, const char* class_name, const std::string& filter) {
    std::string error;
    auto file = gp::MappedFile::open(path, &error);
    gp::DaedalusScript script;
    if (!file || !script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(script);
    const int32_t cls = script.index_of(class_name);
    if (cls < 0) {
        std::fprintf(stderr, "error: no %s in %s\n", class_name, path.c_str());
        return 1;
    }
    std::vector<uint32_t> members;
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const gp::DaedalusSymbol& s = script.symbols[i];
        if (s.parent == cls && (s.flags & gp::kDaedalusClassVar)) members.push_back(i);
    }
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const gp::DaedalusSymbol& s = script.symbols[i];
        if (s.type != gp::DaedalusType::Instance) continue;
        if (!filter.empty() && s.name.find(filter) == std::string::npos) continue;
        gp::DaedalusInstance* instance = vm.init_instance(i);
        if (!instance || instance->class_symbol != static_cast<uint32_t>(cls)) continue;
        std::printf("%s", s.name.c_str());
        for (uint32_t m : members) {
            const gp::DaedalusSymbol& member = script.symbols[m];
            const std::string name = member.name.substr(member.name.find('.') + 1);
            if (member.type == gp::DaedalusType::Float) {
                const float value = vm.get_float(*instance, member.name);
                if (value != 0) std::printf(" %s=%g", name.c_str(), value);
            } else if (member.type == gp::DaedalusType::Int) {
                const int32_t value = vm.get_int(*instance, member.name);
                if (value != 0) std::printf(" %s=%d", name.c_str(), value);
            } else if (member.type == gp::DaedalusType::String) {
                const std::string value = vm.get_string(*instance, member.name);
                if (!value.empty()) std::printf(" %s='%s'", name.c_str(), value.c_str());
            }
        }
        std::printf("\n");
    }
    return 0;
}

int cmd_tracks(const std::string& game_dir, const std::string& theme) {
    std::string error;
    const std::string path = compiled_script_path(game_dir);
    auto file = gp::MappedFile::open(path, &error);
    gp::DaedalusScript script;
    if (!file || !script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(script);
    gp::MusicTrackTable table;
    if (!table.load(vm, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::Vfs vfs;
    vfs.mount_game(game_dir);
    auto describe = [&](const gp::MusicTrack& track) {
        if (track.file.empty()) return std::string("-");
        const std::string name = gp::MusicTrackTable::file_name(track);
        const gp::Vfs::File* found = vfs.find(name);
        std::string text = track.name + " " + name;
        if (track.loop_offset_ms) text += " loop-" + std::to_string(track.loop_offset_ms) + "ms";
        text += " in " + std::to_string(track.fade_in_ms) + " out " + std::to_string(track.fade_out_ms);
        if (!found) text += " MISSING";
        return text;
    };
    if (!theme.empty()) {
        const gp::MusicTrack* track = table.for_theme(gp::to_upper_ascii(theme), &error);
        if (!track) {
            std::printf("%s: %s\n", theme.c_str(), error.c_str());
            return 1;
        }
        std::printf("%s: %s\n", theme.c_str(), describe(*track).c_str());
        return 0;
    }
    for (const gp::MusicTrackZone& zone : table.zones()) {
        std::printf("%s\n  day %s\n  night %s\n  day fight %s\n  night fight %s\n", zone.name.c_str(),
                    describe(zone.day).c_str(), describe(zone.night).c_str(), describe(zone.day_fight).c_str(),
                    describe(zone.night_fight).c_str());
    }
    return 0;
}

int cmd_fight(const std::string& game_dir, const std::string& filter) {
    gp::FightTable table;
    std::string error;
    if (!gp::load_fight_table(game_dir, table, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::map<int32_t, std::vector<std::string>> names;
    const std::string script_path = compiled_script_path(game_dir);
    auto file = gp::MappedFile::open(script_path, &error);
    gp::DaedalusScript script;
    if (file && script.load(file->bytes(), &error)) {
        for (const gp::DaedalusSymbol& symbol : script.symbols) {
            if (!symbol.name.starts_with("FAI_") || symbol.words.size() != 1) continue;
            names[symbol.words[0]].push_back(symbol.name);
        }
    }
    size_t shown = 0;
    for (const gp::FightTactic& tactic : table.tactics()) {
        if (tactic.id == 0) continue;
        std::string title = std::to_string(tactic.id);
        const auto it = names.find(tactic.id);
        if (it != names.end()) {
            for (const std::string& name : it->second) title += " " + name;
        }
        if (!filter.empty() && title.find(filter) == std::string::npos) continue;
        std::printf("tactic %s\n", title.c_str());
        for (int i = 0; i < gp::kFightSituationCount; ++i) {
            const auto situation = static_cast<gp::FightSituation>(i);
            const gp::FightMoves* moves = table.moves(tactic.id, situation);
            if (!moves) continue;
            std::printf("  %-18s", gp::fight_situation_name(situation));
            for (uint8_t m = 0; m < moves->count; ++m) {
                std::printf(" %s", gp::fight_move_name(moves->moves[m]));
            }
            std::printf("  (1 of %u)\n", moves->count);
        }
        ++shown;
    }
    std::printf("%zu tactics\n", shown);
    return 0;
}

int cmd_camera(const std::string& game_dir, const std::string& filter) {
    std::string error;
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "CAMERA.DAT"), &error);
    gp::DaedalusScript script;
    if (!file || !script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(script);
    const int32_t cls = script.index_of("CCamSys");
    if (cls < 0) {
        std::fprintf(stderr, "error: no CCamSys in CAMERA.DAT\n");
        return 1;
    }
    std::vector<uint32_t> members;
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const gp::DaedalusSymbol& s = script.symbols[i];
        if (s.parent == cls && (s.flags & gp::kDaedalusClassVar)) members.push_back(i);
    }
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const gp::DaedalusSymbol& s = script.symbols[i];
        if (s.type != gp::DaedalusType::Instance) continue;
        if (!filter.empty() && s.name.find(filter) == std::string::npos) continue;
        gp::DaedalusInstance* instance = vm.init_instance(i);
        if (!instance || instance->class_symbol != static_cast<uint32_t>(cls)) continue;
        std::printf("%s", s.name.c_str());
        for (uint32_t m : members) {
            const gp::DaedalusSymbol& member = script.symbols[m];
            const std::string name = member.name.substr(member.name.find('.') + 1);
            if (member.type == gp::DaedalusType::Float) {
                const float value = vm.get_float(*instance, member.name);
                if (value != 0) std::printf(" %s=%g", name.c_str(), value);
            } else if (member.type == gp::DaedalusType::Int) {
                const int32_t value = vm.get_int(*instance, member.name);
                if (value != 0) std::printf(" %s=%d", name.c_str(), value);
            }
        }
        std::printf("\n");
    }
    return 0;
}

int cmd_trace(const std::string& game_dir, const std::string& instance_name) {
    std::string error;
    auto file = gp::MappedFile::open(compiled_script_path(game_dir), &error);
    gp::DaedalusScript script;
    if (!file || !script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(script);
    int marker = 0;
    for (const char* name : {"MDL_SETVISUAL", "MDL_SETVISUALBODY", "AI_EQUIPARMOR", "EQUIPITEM"}) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0) continue;
        const uint32_t params = script.symbols[symbol].count;
        vm.register_external(name, [&, name, params](gp::DaedalusVm& v) {
            std::vector<std::string> args;
            for (uint32_t i = 0; i + 1 < params; ++i) args.push_back(std::to_string(v.pop_int()));
            gp::DaedalusInstance* npc = v.pop_instance();
            std::printf("  %s npc=%s user=%p args=%zu\n", name,
                        npc ? script.symbols[npc->symbol].name.c_str() : "(null)", npc ? npc->user : nullptr,
                        args.size());
        });
    }
    const int32_t symbol = script.index_of(instance_name);
    if (symbol < 0) {
        std::fprintf(stderr, "error: no symbol %s\n", instance_name.c_str());
        return 1;
    }
    vm.init_instance(static_cast<uint32_t>(symbol), &marker);
    std::printf("error: %s\nstubbed:", vm.last_error().empty() ? "none" : vm.last_error().c_str());
    for (const auto& [name, count] : vm.stubbed_calls()) std::printf(" %s=%zu", name.c_str(), count);
    std::printf("\n");
    return 0;
}

struct ScriptSession {
    std::unique_ptr<gp::MappedFile> file;
    gp::DaedalusScript script;
    std::unique_ptr<gp::DaedalusVm> vm;
};

bool open_script(const std::string& game_dir, ScriptSession& session) {
    std::string error;
    session.file = gp::MappedFile::open(compiled_script_path(game_dir), &error);
    if (!session.file || !session.script.load(session.file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return false;
    }
    session.vm = std::make_unique<gp::DaedalusVm>(session.script);
    return true;
}

void print_item_detail(gp::ItemCatalog& catalog, const gp::ItemDef& def) {
    const gp::ItemConstants& c = catalog.constants();
    std::printf("  visual=%s", def.visual.c_str());
    if (!def.visual_change.empty()) std::printf(" body=%s", def.visual_change.c_str());
    if (!def.effect.empty()) std::printf(" effect=%s", def.effect.c_str());
    if (!def.scheme.empty()) std::printf(" scheme=%s", def.scheme.c_str());
    std::printf(" mainflag=0x%X flags=0x%X material=%d\n", unsigned(def.main_flag), unsigned(def.flags), def.material);
    const std::pair<const char*, int32_t> bits[] = {
        {"dagger", c.dagger},   {"sword", c.sword},   {"axe", c.axe},         {"2h-sword", c.two_handed_sword},
        {"2h-axe", c.two_handed_axe}, {"shield", c.shield}, {"bow", c.bow},   {"crossbow", c.crossbow},
        {"ring", c.ring},       {"amulet", c.amulet}, {"belt", c.belt},       {"mission", c.mission},
        {"multi", c.multi},     {"dropped", c.dropped}, {"nofocus", c.no_focus}, {"createammo", c.create_ammo},
        {"nosplit", c.no_split}, {"drink", c.drink},  {"torch", c.torch},     {"throw", c.throwable},
        {"active", c.active},   {"burn", c.burns}};
    std::printf("  set flags:");
    for (const auto& [name, bit] : bits) {
        if (def.has_flag(bit)) std::printf(" %s", name);
    }
    std::printf("\n");
    if (def.damage_total || def.damage_type) {
        std::printf("  damage total=%d type=0x%X", def.damage_total, unsigned(def.damage_type));
        for (size_t i = 0; i < gp::kDamageTypes; ++i) {
            if (def.damage[i]) std::printf(" %s=%d", gp::damage_type_name(i), def.damage[i]);
        }
        std::printf("\n");
    }
    bool any_protection = false;
    for (size_t i = 0; i < gp::kDamageTypes; ++i) any_protection = any_protection || def.protection[i] != 0;
    if (any_protection) {
        std::printf("  protection");
        for (size_t i = 0; i < gp::kDamageTypes; ++i) {
            if (def.protection[i]) std::printf(" %s=%d", gp::damage_type_name(i), def.protection[i]);
        }
        std::printf("\n");
    }
    const int32_t strength = def.requirement(c.atr_strength);
    const int32_t dexterity = def.requirement(c.atr_dexterity);
    if (strength || dexterity) std::printf("  needs strength=%d dexterity=%d\n", strength, dexterity);
    for (size_t i = 0; i < gp::kItemConditions; ++i) {
        if (def.change_attribute[i] || def.change_value[i]) {
            std::printf("  changes attribute %d by %d\n", def.change_attribute[i], def.change_value[i]);
        }
    }
    if (def.nutrition) std::printf("  nutrition=%d\n", def.nutrition);
    if (def.munition >= 0) std::printf("  munition=%s\n", catalog.vm().script().symbols[def.munition].name.c_str());
    if (def.spell || def.magic_circle) std::printf("  spell=%d circle=%d\n", def.spell, def.magic_circle);
    if (def.wear) std::printf("  wear=%d\n", def.wear);
    const gp::DaedalusScript& script = catalog.vm().script();
    auto function_name = [&](int32_t symbol) {
        return symbol >= 0 && static_cast<size_t>(symbol) < script.symbols.size() ? script.symbols[symbol].name.c_str()
                                                                                 : "-";
    };
    if (def.on_equip >= 0 || def.on_unequip >= 0) {
        std::printf("  on equip=%s unequip=%s\n", function_name(def.on_equip), function_name(def.on_unequip));
    }
    bool any_state = false;
    for (int32_t state : def.on_state) any_state = any_state || state >= 0;
    if (any_state) {
        std::printf("  on state:");
        for (size_t i = 0; i < def.on_state.size(); ++i) {
            if (def.on_state[i] >= 0) std::printf(" %zu=%s", i, function_name(def.on_state[i]));
        }
        std::printf("\n");
    }
    if (!def.description.empty()) std::printf("  description: %s\n", def.description.c_str());
    for (size_t i = 0; i < gp::kItemTextRows; ++i) {
        if (!def.text[i].empty() || def.count[i]) {
            std::printf("  text[%zu] %-28s count=%d\n", i, def.text[i].c_str(), def.count[i]);
        }
    }
}

int cmd_items(const std::string& game_dir, const std::string& filter) {
    ScriptSession session;
    if (!open_script(game_dir, session)) return 1;
    gp::ItemCatalog catalog(*session.vm);
    const std::string upper = gp::to_upper_ascii(filter);
    std::vector<const gp::ItemDef*> matches;
    for (int32_t symbol : catalog.symbols()) {
        const gp::ItemDef* def = catalog.def(symbol);
        if (!def) continue;
        if (!upper.empty() && def->instance.find(upper) == std::string::npos) continue;
        matches.push_back(def);
    }
    std::map<std::string, size_t> by_kind;
    for (const gp::ItemDef* def : matches) ++by_kind[gp::item_kind_name(def->kind)];
    std::printf("%zu C_ITEM instances match\n", matches.size());
    for (const gp::ItemDef* def : matches) {
        std::printf("%-36s %-9s %-9s value=%-6d weight=%-4d %s\n", def->instance.c_str(),
                    gp::item_category_name(def->category), gp::item_kind_name(def->kind), def->value, def->weight,
                    def->name.c_str());
        if (matches.size() <= 4) print_item_detail(catalog, *def);
    }
    std::printf("by kind:");
    for (const auto& [name, count] : by_kind) std::printf(" %s=%zu", name.c_str(), count);
    std::printf("\n");
    return 0;
}

void print_dialogue_events(const gp::Dialogue& dialogue, const gp::DaedalusScript& script) {
    auto name_of = [&](int32_t symbol) {
        return symbol >= 0 && static_cast<size_t>(symbol) < script.symbols.size() ? script.symbols[symbol].name
                                                                                 : std::string("-");
    };
    for (const gp::DialogueEvent& event : dialogue.events()) {
        switch (event.kind) {
            case gp::DialogueEventKind::Line:
                std::printf("    line %s -> %s [%s] %s\n", name_of(event.npc).c_str(), name_of(event.other).c_str(),
                            event.sound.c_str(), event.text.c_str());
                break;
            case gp::DialogueEventKind::GiveItem:
            case gp::DialogueEventKind::TakeItem:
                std::printf("    %s %s %d x %s (%s)\n", gp::dialogue_event_name(event.kind),
                            name_of(event.npc).c_str(), event.amount, event.name.c_str(), event.text.c_str());
                break;
            case gp::DialogueEventKind::JournalTopic:
                std::printf("    journal topic \"%s\" section=%d\n", event.name.c_str(), event.value);
                break;
            case gp::DialogueEventKind::JournalEntry:
                std::printf("    journal entry \"%s\": %s\n", event.name.c_str(), event.text.c_str());
                break;
            case gp::DialogueEventKind::JournalStatus:
                std::printf("    journal status \"%s\" = %d\n", event.name.c_str(), event.value);
                break;
            default: std::printf("    %s %s\n", gp::dialogue_event_name(event.kind), name_of(event.npc).c_str()); break;
        }
    }
    for (size_t i = 0; i < dialogue.choices().size(); ++i) {
        const gp::DialogueChoice& choice = dialogue.choices()[i];
        std::printf("    choice %zu: %-50s -> %s\n", i, choice.text.c_str(), name_of(choice.function).c_str());
    }
}

void print_ui_sections(const char* column, const std::vector<gp::UiSection>& sections) {
    for (const gp::UiSection& section : sections) {
        std::printf("  %s [%s]\n", column, section.title.c_str());
        for (const gp::UiRow& row : section.rows) {
            std::printf("    %-34s %-18s %s\n", row.label.c_str(), row.extra.c_str(), row.value.c_str());
        }
    }
}

void collect_journal(const std::vector<gp::DialogueEvent>& events, std::vector<gp::JournalTopic>& topics) {
    auto find = [&](const std::string& name) -> gp::JournalTopic& {
        for (gp::JournalTopic& topic : topics) {
            if (topic.name == name) return topic;
        }
        topics.push_back(gp::JournalTopic{name, false, gp::JournalStatus::Running, {}});
        return topics.back();
    };
    for (const gp::DialogueEvent& event : events) {
        if (event.kind == gp::DialogueEventKind::JournalTopic) {
            find(event.name).mission = event.value == 1;
        } else if (event.kind == gp::DialogueEventKind::JournalEntry) {
            find(event.name).entries.push_back(gp::JournalEntry{event.text, 1, 10, 0});
        } else if (event.kind == gp::DialogueEventKind::JournalStatus) {
            gp::JournalTopic& topic = find(event.name);
            const int32_t value = event.value;
            topic.status = value == 2   ? gp::JournalStatus::Success
                           : value == 3 ? gp::JournalStatus::Failed
                           : value == 4 ? gp::JournalStatus::Obsolete
                                        : gp::JournalStatus::Running;
        }
    }
}

gp::PopulateOptions dir_options(const std::string& game_dir) {
    gp::PopulateOptions options;
    options.game_dir = game_dir;
    return options;
}

int cmd_ui(const std::string& game_dir, const std::string& world_file, const std::string& npc_name,
           const std::vector<int>& picks) {
    ScriptSession session;
    if (!open_script(game_dir, session)) return 1;
    gp::DaedalusVm& vm = *session.vm;
    gp::Population population;
    const bool populated = gp::populate_world(vm, world_file, population, dir_options(game_dir));
    gp::DaedalusInstance* hero = population.hero != gp::kNoHero ? population.npcs[population.hero].script_instance
                                                               : nullptr;
    if (!hero) {
        const int32_t symbol = session.script.index_of("PC_HERO");
        if (symbol >= 0) hero = vm.init_instance(uint32_t(symbol));
    }
    if (!hero) {
        std::fprintf(stderr, "error: no hero instance\n");
        return 1;
    }
    gp::Inventory empty;
    const gp::Inventory& inventory =
        population.hero != gp::kNoHero ? population.npcs[population.hero].inventory : empty;

    gp::ItemCatalog catalog(vm);
    gp::MenuScript menus;
    std::string error;
    if (!menus.load(game_dir, &error)) std::fprintf(stderr, "warning: %s\n", error.c_str());

    gp::OutputUnits units;
    const bool have_units = gp::load_output_units(game_dir, units, &error);
    gp::Dialogue dialogue(vm, catalog, have_units ? &units : nullptr);
    dialogue.set_hero(hero);
    std::vector<gp::JournalTopic> journal;
    gp::UiDialogueSession talk(dialogue, catalog);

    if (!npc_name.empty()) {
        const int32_t npc_symbol = session.script.index_of(gp::to_upper_ascii(npc_name));
        gp::DaedalusInstance* npc = npc_symbol >= 0 ? vm.instance_of(uint32_t(npc_symbol)) : nullptr;
        if (!npc && npc_symbol >= 0) npc = vm.init_instance(uint32_t(npc_symbol));
        if (!npc) {
            std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
            return 1;
        }
        talk.start(npc, {});
    }

    gp::UiLinks links;
    links.vm = &vm;
    links.hero = hero;
    links.catalog = &catalog;
    links.inventory = &inventory;
    links.menus = menus.loaded() ? &menus : nullptr;
    links.journal = &journal;
    links.day = 1;
    links.minutes_of_day = 600;
    links.breath_max = population.movement.empty() ? 30.0f : population.movement_of(population.npcs.empty()
                                                                                        ? gp::Npc{}
                                                                                        : population.npcs[0])
                                                                  .dive_time;

    gp::UiState state;
    build_ui_state(links, state);
    std::printf("world %s: startup %s, %zu npcs, %zu items in the world\n", world_file.c_str(),
                populated ? "ok" : "FAILED", population.npcs.size(), population.items.size());
    std::printf("hero %s, level %d, %zu stacks\n", vm.get_string(*hero, "C_NPC.NAME", 0).c_str(),
                vm.get_int(*hero, "C_NPC.LEVEL"), inventory.size());
    std::printf("bars: health %.0f/%.0f mana %.0f/%.0f breath %.0f/%.0f\n", state.hud.bars.health,
                state.hud.bars.health_max, state.hud.bars.mana, state.hud.bars.mana_max, state.hud.bars.breath,
                state.hud.bars.breath_max);

    std::printf("\nstatus:\n");
    print_ui_sections("left ", state.status.left);
    print_ui_sections("right", state.status.right);

    std::printf("\ninventory: %zu entries, %d %s, weight %d\n", state.inventory.items.size(), state.inventory.gold,
                state.inventory.currency.empty() ? "gold" : state.inventory.currency.c_str(), state.inventory.weight);
    gp::UiItemCategory category = gp::UiItemCategory::Count;
    for (const gp::UiItem& item : state.inventory.items) {
        if (item.category != category) {
            category = item.category;
            std::printf("  [%s]\n", gp::ui_item_category_name(category));
        }
        std::printf("    %-34s x%-4d value %-6d %s%s\n", item.name.c_str(), item.amount, item.value,
                    gp::item_kind_name(item.kind), item.equipped ? " (equipped)" : "");
        for (const gp::UiRow& row : item.info) {
            std::printf("      %-28s %s\n", row.label.c_str(), row.value.c_str());
        }
    }
    static const char* slot_names[] = {"melee", "ranged", "armor", "amulet", "ring left", "ring right", "belt"};
    for (size_t i = 0; i < state.inventory.equipment.size() && i < 7; ++i) {
        if (state.inventory.equipment[i].item < 0) continue;
        std::printf("  %-10s %s\n", slot_names[i], state.inventory.equipment[i].name.c_str());
    }
    for (size_t i = 0; i < state.inventory.spells.size(); ++i) {
        if (state.inventory.spells[i].item < 0) continue;
        std::printf("  spell %-4zu %s\n", i + 1, state.inventory.spells[i].name.c_str());
    }

    if (menus.loaded()) {
        const gp::UiMenu menu = gp::build_ui_menu(menus, "MENU_MAIN", true);
        std::printf("\nmenu %s (%s, logo %s)\n", menu.name.c_str(), menu.back_pic.c_str(), menu.title_pic.c_str());
        for (const gp::UiMenuEntry& entry : menu.entries) {
            std::printf("  %s %-20s %-34s %s\n", entry.enabled ? "*" : "-", entry.label.c_str(), entry.hint.c_str(),
                        entry.target.c_str());
        }
        const std::vector<gp::UiSaveSlot> slots = gp::build_ui_save_slots(menus, true);
        std::printf("save slots: %zu", slots.size());
        if (!slots.empty()) std::printf(" (\"%s\" / \"%s\")", slots.front().name.c_str(), slots.front().hint.c_str());
        std::printf("\n");
    }
    const std::vector<std::string> loading = gp::ui_loading_images(world_file);
    std::printf("loading image:");
    for (const std::string& name : loading) std::printf(" %s", name.c_str());
    std::printf("\n");

    if (!npc_name.empty()) {
        std::printf("\ndialogue with %s:\n", talk.state().partner.c_str());
        size_t pick = 0;
        for (int step = 0; step < 64 && talk.active(); ++step) {
            const gp::UiDialogue& ui = talk.state();
            if (ui.mode == gp::UiDialogueMode::Line) {
                std::printf("  %-20s %s\n", (ui.line.speaker + ":").c_str(), ui.line.text.c_str());
                collect_journal(talk.events(), journal);
                talk.advance();
                continue;
            }
            if (talk.trading()) {
                const gp::UiTrade& trade = talk.trade();
                std::printf("  trade with %s: %zu items of his, %zu of mine, %d gold\n", trade.partner.c_str(),
                            trade.merchant.items.size(), trade.player.items.size(), trade.player.gold);
                for (size_t i = 0; i < trade.merchant.items.size() && i < 6; ++i) {
                    std::printf("    buy  %-30s %d\n", trade.merchant.items[i].name.c_str(),
                                trade.merchant.items[i].price);
                }
                for (size_t i = 0; i < trade.player.items.size() && i < 6; ++i) {
                    std::printf("    sell %-30s %d\n", trade.player.items[i].name.c_str(),
                                trade.player.items[i].price);
                }
                talk.close_trade();
                continue;
            }
            std::printf("  topics:\n");
            for (size_t i = 0; i < ui.topics.size(); ++i) {
                std::printf("    [%zu] %s\n", i, ui.topics[i].text.c_str());
            }
            if (pick >= picks.size()) break;
            const size_t choice = size_t(picks[pick++]);
            if (choice >= ui.topics.size()) break;
            std::printf("  -> %s\n", ui.topics[choice].text.c_str());
            talk.choose(choice);
            collect_journal(talk.events(), journal);
        }
        gp::Npc* npc_entry = nullptr;
        for (gp::Npc& entry : population.npcs) {
            if (entry.script_instance == talk.partner_instance()) npc_entry = &entry;
        }
        if (npc_entry && !npc_entry->inventory.empty() && population.hero != gp::kNoHero) {
            gp::Inventory& mine = population.npcs[population.hero].inventory;
            talk.open_trade(mine, npc_entry->inventory, npc_entry->name);
            const gp::UiTrade& trade = talk.trade();
            std::printf("\n  trade with %s: %zu stacks of his, %zu of mine, %d %s\n", trade.partner.c_str(),
                        trade.merchant.items.size(), trade.player.items.size(), trade.player.gold,
                        trade.player.currency.empty() ? "gold" : trade.player.currency.c_str());
            for (size_t i = 0; i < trade.merchant.items.size() && i < 8; ++i) {
                std::printf("    buy  %-34s x%-4d %d\n", trade.merchant.items[i].name.c_str(),
                            trade.merchant.items[i].amount, trade.merchant.items[i].price);
            }
            for (size_t i = 0; i < trade.player.items.size() && i < 8; ++i) {
                std::printf("    sell %-34s x%-4d %d\n", trade.player.items[i].name.c_str(),
                            trade.player.items[i].amount, trade.player.items[i].price);
            }
            talk.close_trade();
        }
        const gp::UiJournal log = gp::build_ui_journal(links);
        std::printf("\njournal: %s %d, %s %02d:%02d\n", log.day_label.c_str(), log.day, log.time_label.c_str(),
                    log.hour, log.minute);
        for (size_t i = 0; i < size_t(gp::UiLogTab::Count); ++i) {
            std::printf("  [%s] %zu\n", log.tab_titles[i].c_str(), log.tabs[i].size());
            for (const gp::UiLogEntry& entry : log.tabs[i]) {
                std::printf("    %s\n", entry.title.c_str());
                for (const std::string& note : entry.notes) std::printf("      %s\n", note.c_str());
            }
        }
    }
    return 0;
}

int cmd_infos(const std::string& game_dir, const std::string& npc_name, const std::string& info_name,
              const std::vector<int>& picks) {
    ScriptSession session;
    if (!open_script(game_dir, session)) return 1;
    gp::DaedalusVm& vm = *session.vm;
    const gp::DaedalusScript& script = session.script;
    gp::ItemCatalog catalog(vm);
    gp::OutputUnits units;
    std::string error;
    const bool have_units = gp::load_output_units(game_dir, units, &error);
    if (!have_units) std::fprintf(stderr, "warning: %s\n", error.c_str());
    gp::Dialogue dialogue(vm, catalog, have_units ? &units : nullptr);
    for (const char* startup : {"STARTUP_GLOBAL", "INIT_GLOBAL"}) {
        if (script.index_of(startup) >= 0) vm.call(startup);
    }
    const int32_t hero_symbol = script.index_of("PC_HERO");
    if (hero_symbol >= 0) dialogue.set_hero(vm.init_instance(static_cast<uint32_t>(hero_symbol)));
    const int32_t npc_symbol = script.index_of(gp::to_upper_ascii(npc_name));
    if (npc_symbol < 0) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    gp::DaedalusInstance* npc = vm.instance_of(static_cast<uint32_t>(npc_symbol));
    if (!npc) npc = vm.init_instance(static_cast<uint32_t>(npc_symbol));
    std::printf("%s: %zu infos in the script, %zu output units\n", script.symbols[npc_symbol].name.c_str(),
                dialogue.infos().size(), units.size());
    for (bool important : {true, false}) {
        const auto topics = dialogue.topics(npc, important);
        std::printf("%s topics: %zu\n", important ? "important" : "selectable", topics.size());
        for (const gp::DialogueTopic& topic : topics) {
            std::printf("  nr=%-4d %-40s %s%s%s\n", topic.nr, topic.instance.c_str(), topic.description.c_str(),
                        topic.permanent ? " [permanent]" : "", topic.trade ? " [trade]" : "");
        }
    }
    if (info_name.empty()) return 0;
    const int32_t info_symbol = script.index_of(gp::to_upper_ascii(info_name));
    if (info_symbol < 0 || !dialogue.info(info_symbol)) {
        std::fprintf(stderr, "error: no info %s\n", info_name.c_str());
        return 1;
    }
    std::printf("run %s:\n", script.symbols[info_symbol].name.c_str());
    dialogue.run(npc, info_symbol);
    print_dialogue_events(dialogue, script);
    for (int pick : picks) {
        if (pick < 0 || static_cast<size_t>(pick) >= dialogue.choices().size()) break;
        std::printf("  choice %d: %s\n", pick, dialogue.choices()[static_cast<size_t>(pick)].text.c_str());
        dialogue.run_choice(npc, static_cast<size_t>(pick));
        print_dialogue_events(dialogue, script);
    }
    if (dialogue.finished()) std::printf("dialogue ended (AI_StopProcessInfos)\n");
    if (!dialogue.last_error().empty()) std::printf("vm error: %s\n", dialogue.last_error().c_str());
    std::printf("stubbed:");
    for (const auto& [name, count] : vm.stubbed_calls()) std::printf(" %s=%zu", name.c_str(), count);
    std::printf("\n");
    return 0;
}

static size_t footprint_mb() {
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count);
    return size_t(info.phys_footprint >> 20);
}

int cmd_npcs(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file, bool smooth) {
    const auto t0 = std::chrono::steady_clock::now();
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const std::string dat_path = gp::find_compiled_script(game_dir, "GOTHIC.DAT");
    auto file = gp::MappedFile::open(dat_path, &error);
    if (!file) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const size_t footprint_world = footprint_mb();
    gp::DaedalusScript script;
    if (!script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const auto t1 = std::chrono::steady_clock::now();
    size_t footprint_scripts = 0;
    gp::Population population;
    std::vector<std::string> frame_functions;
    std::vector<std::string> native_calls;
    bool ok = false;
    {
        gp::DaedalusVm vm(script);
        if (vm.loop_count() > 0 || vm.goto_count() > 0) {
            std::printf("ikarus loops %zu (%zu without end), gotos %zu\n", vm.loop_count(), vm.unclosed_loops(),
                        vm.goto_count());
        }
        ok = gp::populate_world(vm, world_file, population, dir_options(game_dir));
        footprint_scripts = footprint_mb();
        for (gp::Npc& npc : population.npcs) npc.script_instance = nullptr;
        for (const gp::LegoFrameFunction& item : vm.libraries().frame_functions()) {
            frame_functions.push_back(script.symbols[item.function].name + (item.game_time ? " gt" : "") + " delay " +
                                      std::to_string(item.delay) + " cycles " + std::to_string(item.cycles));
        }
        for (const auto& [name, count] : vm.libraries().native_calls()) {
            native_calls.push_back(name + " x" + std::to_string(count));
        }
        std::sort(native_calls.begin(), native_calls.end());
        if (vm.libraries().km_music().serial) {
            const gp::KmMusicCommand& music = vm.libraries().km_music();
            native_calls.push_back(std::string("music ") + (music.override ? "override " : "no override ") +
                                   std::to_string(music.track));
        }
    }
    const auto t2 = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    std::printf("waypoints %zu, symbols %zu, startup %s, %zu npcs, %zu instructions, %.0f ms (+%.0f ms load)\n",
                world.waypoints.size(), script.symbols.size(), ok ? "ok" : "FAILED", population.npcs.size(),
                population.instructions, ms(t1, t2), ms(t0, t1));
    if (!population.error.empty()) std::printf("vm error: %s\n", population.error.c_str());
    if (!frame_functions.empty()) {
        std::printf("lego frame functions %zu:", frame_functions.size());
        for (const std::string& name : frame_functions) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }
    if (!native_calls.empty()) {
        std::printf("native calls %zu:", native_calls.size());
        for (const std::string& name : native_calls) std::printf(" [%s]", name.c_str());
        std::printf("\n");
    }

    size_t with_routine = 0, with_visual = 0, with_armor = 0;
    std::map<std::string, size_t> models;
    for (const auto& npc : population.npcs) {
        with_routine += !npc.routine.empty();
        with_visual += !npc.visual.model.empty() && !npc.visual.body.empty();
        with_armor += !npc.visual.armor.empty();
        ++models[npc.visual.model.empty() ? "(none)" : npc.visual.model];
    }
    size_t shown = 0;
    for (const auto& npc : population.npcs) {
        if (!npc.visual.model.empty() || shown >= 3) continue;
        ++shown;
        std::printf("no visual: %s routine %zu spawn %s\n", script.symbols[npc.instance].name.c_str(),
                    npc.routine.size(), npc.spawnpoint.c_str());
    }
    shown = 0;
    for (const auto& npc : population.npcs) {
        if (npc.routine.empty() || shown >= 2) continue;
        ++shown;
        std::printf("routine: %s first wp %s (%d-%d)\n", script.symbols[npc.instance].name.c_str(),
                    npc.routine[0].waypoint.c_str(), npc.routine[0].start, npc.routine[0].stop);
    }
    size_t armed = 0;
    for (const auto& npc : population.npcs) armed += !npc.visual.attachments.empty();
    size_t unresolved_items = 0;
    const auto items = gp::item_vobs(population, world, &unresolved_items);
    std::printf("items inserted %zu (placed %zu, unresolved %zu), npcs with weapons %zu\n", population.items.size(),
                items.size(), unresolved_items, armed);
    {
        gp::DaedalusVm inventory_vm(script);
        gp::ItemCatalog inventory_catalog(inventory_vm);
        size_t stacks = 0, pieces = 0, with_inventory = 0, equipped = 0;
        std::map<std::string, size_t> popular;
        for (const auto& npc : population.npcs) {
            stacks += npc.inventory.size();
            with_inventory += npc.inventory.size() > 0;
            equipped += npc.inventory.equipment().size();
            for (const gp::InventoryStack& stack : npc.inventory.stacks()) {
                pieces += static_cast<size_t>(stack.count);
                if (const gp::ItemDef* def = inventory_catalog.def(stack.item)) {
                    popular[def->instance] += static_cast<size_t>(stack.count);
                }
            }
        }
        std::vector<std::pair<std::string, size_t>> ranked(popular.begin(), popular.end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        ranked.resize(std::min<size_t>(ranked.size(), 8));
        std::printf("inventories: %zu npcs carry %zu stacks (%zu pieces), %zu equipped slots; top:", with_inventory,
                    stacks, pieces, equipped);
        for (const auto& [name, count] : ranked) std::printf(" %s=%zu", name.c_str(), count);
        std::printf("\n");
        if (population.hero != gp::kNoHero) {
            const gp::Npc& hero = population.npcs[population.hero];
            std::printf("hero %s: %zu stacks, %zu equipped slots;", script.symbols[hero.instance].name.c_str(),
                        hero.inventory.size(), hero.inventory.equipment().size());
            for (const gp::InventoryStack& stack : hero.inventory.stacks()) {
                const gp::ItemDef* def = inventory_catalog.def(stack.item);
                std::printf(" %s x%d", def ? def->instance.c_str() : "?", stack.count);
            }
            std::printf("\n");
        }
    }
    std::printf("with routine %zu, with visual %zu, with armor %zu\nmodels:", with_routine, with_visual, with_armor);
    for (const auto& [model, count] : models) std::printf(" %s=%zu", model.c_str(), count);
    std::printf("\nmob routines:");
    for (const auto& routine : population.mob_routines) {
        std::printf(" %02d:%02d %s=%d", routine.minutes / 60, routine.minutes % 60, routine.scheme.c_str(), routine.state);
    }
    std::printf("\nstubbed externals (top 15):");
    for (size_t i = 0; i < std::min<size_t>(15, population.stubbed.size()); ++i) {
        std::printf(" %s=%zu", population.stubbed[i].first.c_str(), population.stubbed[i].second);
    }
    std::printf("\n");

    gp::ActorScene scene;
    scene.smooth_meshes = smooth;
    gp::PlacementStats stats;
    gp::place_npcs(population, world, vfs, 10 * 60, scene, &stats);
    const size_t footprint_placed = footprint_mb();
    const auto t3 = std::chrono::steady_clock::now();
    size_t asset_triangles = 0;
    size_t actor_triangles = 0;
    size_t asset_bytes = 0;
    for (const gp::ActorAsset& asset : scene.assets) {
        asset_triangles += asset.mesh.indices.size() / 3;
        asset_bytes += asset.mesh.vertices.capacity() * sizeof(gp::SkinnedVertex) + asset.mesh.indices.capacity() * 4 +
                       asset.mesh.lod_indices.capacity() * 4 + asset.mesh.normals.capacity() * sizeof(gp::Vec3);
    }
    for (const gp::Actor& actor : scene.actors) actor_triangles += scene.assets[actor.asset].mesh.indices.size() / 3;
    std::printf("placed %zu (routine %zu, spawn %zu), unresolved %zu, missing visual %zu; %zu assets, %zu materials, %.0f ms\n",
                stats.placed, stats.on_routine, stats.at_spawn, stats.unresolved, stats.missing_visual,
                scene.assets.size(), scene.materials.size(), ms(t2, t3));
    std::printf("memory footprint: world %zu MB, scripts %zu MB, npcs %zu MB, total %zu MB\n", footprint_world,
                footprint_scripts - footprint_world, footprint_placed - footprint_scripts, footprint_placed);
    std::printf("character meshes%s: %zu triangles in %zu assets (%zu MB), %zu triangles over all %zu actors\n",
                smooth ? " (smoothed)" : "", asset_triangles, scene.assets.size(), asset_bytes >> 20, actor_triangles,
                scene.actors.size());
    return 0;
}

int cmd_effects(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "PARTICLEFX.DAT"), &error);
    gp::DaedalusScript script;
    if (!file || !script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::EffectScene scene;
    std::vector<gp::LensFlareFxDef> flares;
    if (!gp::read_lens_flares(game_dir, flares, &error)) std::fprintf(stderr, "warning: %s\n", error.c_str());
    gp::build_effects(world, vfs, &script, scene, &flares);
    std::printf("emitters %zu (%zu definitions), decals %zu, missing effects %zu, textures %zu (missing %zu)\n",
                scene.stats.emitters, scene.definitions.size(), scene.stats.decals, scene.stats.missing_effects,
                scene.textures.size(), scene.stats.missing_textures);
    std::printf("fire trees %zu (missing %zu), fire lights %zu, groups:", scene.stats.fire_trees,
                scene.stats.missing_fire_trees, scene.lights.size());
    for (const auto& group : scene.groups) std::printf(" %s", group.c_str());
    std::printf("\n");
    std::printf("lens flares %zu (missing %zu), presets %zu, used:", scene.stats.flares, scene.stats.missing_flares,
                flares.size());
    for (const auto& fx : scene.flare_fx) std::printf(" %s", fx.name.c_str());
    std::printf("\n");
    for (size_t i = 0; i < std::min<size_t>(4, scene.definitions.size()); ++i) {
        const auto& d = scene.definitions[i];
        std::printf("  %s pps %.0f shape %s dir %s vel %.0f life %.2f gravity %.0f frames %zu blend %d\n",
                    d.name.c_str(), d.pps, d.shape.c_str(), d.direction_mode.c_str(), d.velocity, d.life,
                    d.gravity.y, scene.sprite_textures[d.texture].frames.size(), int(d.blend));
    }
    std::vector<size_t> fire_uses(scene.definitions.size(), 0);
    for (const auto& emitter : scene.emitters) ++fire_uses[emitter.definition];
    std::printf("flame particles (visible height x width, cm):\n");
    for (size_t i = 0; i < scene.definitions.size(); ++i) {
        const auto& d = scene.definitions[i];
        if (!fire_uses[i] || !gp::is_flame_particle(d)) continue;
        const gp::FlameExtent extent = gp::flame_extent(d);
        std::printf("  %-28s x%-4zu %5.0f x %5.0f  vel %.0f life %.2f alpha %.0f-%.0f size %.0f x%.2f\n", d.name.c_str(),
                    fire_uses[i], extent.height, extent.width, d.velocity, d.life, d.alpha_start, d.alpha_end,
                    std::max(d.size_start.x, d.size_start.y), d.size_end_scale);
    }
    if (!scene.emitters.empty()) {
        gp::ParticleSimulator simulator(scene);
        const gp::Vec3 camera = scene.emitters[0].transform.position;
        gp::ParticleFrame frame;
        frame.dt = 1.0f / 60.0f;
        frame.camera = camera;
        frame.radius = 3000.0f;
        for (int step = 0; step < 120; ++step) simulator.update(frame);
        std::printf("after 2 s near the first emitter: %zu active emitters, %zu particles\n",
                    simulator.active_emitters().size(), simulator.particle_count());
    }
    return 0;
}

int cmd_path(const gp::Vfs& vfs, const std::string& world_file, const std::string& from, const std::string& to) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::Navigator navigator(world);
    gp::MobScene mobs;
    mobs.build(world, vfs);
    const size_t ladder_ways = navigator.attach_ladders(mobs.mobs());
    std::printf("waypoints %zu, ways %zu, edges %zu, ways with a ladder %zu\n", world.waypoints.size(),
                world.ways.size(), navigator.edge_count(), ladder_ways);
    for (size_t way = 0; way < world.ways.size(); ++way) {
        const int32_t ladder = navigator.ladder_of_way(way);
        if (ladder < 0) continue;
        const gp::Mob& mob = mobs.mobs()[size_t(ladder)];
        const auto [a, b] = world.ways[way];
        std::printf("  ladder %s (%s) at %.0f %.0f %.0f, box y %.0f..%.0f: %s (y %.0f) - %s (y %.0f)\n",
                    mob.name.empty() ? "-" : mob.name.c_str(), mob.visual.c_str(), mob.position.x, mob.position.y,
                    mob.position.z, mob.bbox.min.y, mob.bbox.max.y, world.waypoints[a].name.c_str(),
                    world.waypoints[a].position.y, world.waypoints[b].name.c_str(), world.waypoints[b].position.y);
    }
    std::vector<gp::Vec3> points;
    std::vector<int32_t> legs;
    const bool monster = std::getenv("GP_PATH_MONSTER") != nullptr;
    const bool found = navigator.path(navigator.find(from), navigator.find(to), points, true, true, monster, &legs);
    for (size_t i = 0; i < legs.size(); ++i) {
        if (legs[i] >= 0) std::printf("  leg %zu climbs ladder %d to y %.0f\n", i, legs[i], points[i].y);
    }
    float length = 0;
    for (size_t i = 1; i < points.size(); ++i) {
        const float dx = points[i].x - points[i - 1].x, dy = points[i].y - points[i - 1].y,
                    dz = points[i].z - points[i - 1].z;
        length += std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    std::printf("path %s: %zu points, %.0f m\n", found ? "found" : "NOT found", points.size(), length / 100.0f);
    return found ? 0 : 1;
}

struct PoseCheck {
    struct Window {
        uint32_t from = 0;
        uint32_t to = 0;
        int32_t overlay_from = -1;
        int32_t overlay_to = -1;
        float plain = 0;
        float blended = 0;
        int left = 0;
    };
    struct Track {
        std::vector<gp::Vec3> plain;
        std::vector<gp::Vec3> blended;
        uint32_t animation = 0;
        int32_t overlay = -1;
        Window window;
    };
    struct Worst {
        float blended = 0;
        float plain = 0;
        std::string names;
    };

    bool enabled = false;
    std::string trace;
    std::vector<Track> tracks;
    size_t steps = 0;
    size_t switches = 0;
    size_t plain_pops = 0;
    size_t blended_pops = 0;
    float plain_max = 0;
    float blended_max = 0;
    std::map<std::string, Worst> worst;
    static constexpr float kPop = 20.0f;
    static constexpr int kWindow = 12;

    static void shape(const std::vector<gp::Matrix4>& pose, std::vector<gp::Vec3>& out) {
        out.resize(pose.size());
        if (pose.empty()) return;
        const gp::Vec3 root = pose[0].translation();
        out[0] = gp::Vec3{0, root.y, 0};
        for (size_t n = 1; n < pose.size(); ++n) {
            const gp::Vec3 p = pose[n].translation();
            out[n] = gp::Vec3{p.x - root.x, p.y - root.y, p.z - root.z};
        }
    }

    static float jump(const std::vector<gp::Vec3>& a, const std::vector<gp::Vec3>& b) {
        float worst = 0;
        for (size_t n = 0; n < a.size() && n < b.size(); ++n) {
            const float dx = a[n].x - b[n].x, dy = a[n].y - b[n].y, dz = a[n].z - b[n].z;
            worst = std::max(worst, std::sqrt(dx * dx + dy * dy + dz * dz));
        }
        return worst;
    }

    static std::vector<gp::Matrix4> plain_pose(const gp::ActorAsset& asset, const gp::Actor& actor) {
        const gp::Animation& animation = asset.animations[std::min<size_t>(actor.animation, asset.animations.size() - 1)];
        const gp::Animation* overlay =
            actor.overlay >= 0 && size_t(actor.overlay) < asset.animations.size() ? &asset.animations[actor.overlay] : nullptr;
        return gp::animation_pose(asset.hierarchy, animation, actor.animation_time + actor.phase, actor.lock_root,
                                  asset.stand_root, overlay, actor.overlay_time);
    }

    void start(const gp::ActorScene& scene) {
        enabled = true;
        if (const char* value = std::getenv("GP_POSE_TRACE")) trace = value;
        tracks.resize(scene.actors.size());
        for (size_t i = 0; i < scene.actors.size(); ++i) observe(scene, i, false);
    }

    void finish(const gp::ActorScene& scene, size_t index) {
        Window& w = tracks[index].window;
        if (w.left <= 0) return;
        w.left = 0;
        ++switches;
        plain_pops += w.plain > kPop;
        blended_pops += w.blended > kPop;
        plain_max = std::max(plain_max, w.plain);
        blended_max = std::max(blended_max, w.blended);
        const gp::ActorAsset& asset = scene.assets[scene.actors[index].asset];
        auto name = [&](int64_t a) { return a >= 0 && size_t(a) < asset.animations.size() ? asset.animations[a].name : std::string("-"); };
        std::string names = w.from != w.to ? name(w.from) + " > " + name(w.to) : "";
        if (w.overlay_from != w.overlay_to) {
            names += (names.empty() ? "" : ", ") + std::string("overlay ") + name(w.overlay_from) + " > " + name(w.overlay_to);
        }
        Worst& entry = worst[asset.model + ": " + names];
        if (w.blended >= entry.blended) entry = Worst{w.blended, w.plain, names};
    }

    void observe(const gp::ActorScene& scene, size_t index, bool measure) {
        const gp::Actor& actor = scene.actors[index];
        const gp::ActorAsset& asset = scene.assets[actor.asset];
        if (asset.animations.empty()) return;
        Track& track = tracks[index];
        std::vector<gp::Vec3> plain, blended;
        shape(plain_pose(asset, actor), plain);
        shape(gp::actor_pose(asset, actor), blended);
        if (measure) {
            const float plain_jump = jump(plain, track.plain);
            const float blended_jump = jump(blended, track.blended);
            const bool switched = actor.animation != track.animation || actor.overlay != track.overlay;
            if (switched) {
                finish(scene, index);
                track.window = Window{track.animation, actor.animation, track.overlay, actor.overlay, 0, 0, kWindow};
            }
            if (track.window.left > 0 && !trace.empty()) {
                auto name = [&](int64_t a) {
                    return a >= 0 && size_t(a) < asset.animations.size() ? asset.animations[a].name : std::string("-");
                };
                const std::string here = name(actor.animation) + " " + name(actor.overlay) + " " +
                                         name(track.window.from) + " " + name(track.window.overlay_from);
                if (here.find(trace) != std::string::npos) {
                    std::printf("    actor %zu step %zu at %.0f %.0f %.0f: plain %.1f blended %.1f | %s t %.2f w %.2f | overlay %s t %.2f w %.2f |",
                                index, steps, actor.transform.position.x, actor.transform.position.y,
                                actor.transform.position.z, plain_jump, blended_jump, name(actor.animation).c_str(),
                                actor.animation_time + actor.phase, actor.animation_weight, name(actor.overlay).c_str(),
                                actor.overlay_time, actor.overlay_weight);
                    for (const auto& f : actor.fades) std::printf(" fade %s t %.2f w %.2f", name(f.animation).c_str(), f.time, f.weight);
                    for (const auto& f : actor.overlay_fades)
                        std::printf(" ofade %s t %.2f w %.2f", name(f.animation).c_str(), f.time, f.weight);
                    std::printf("\n");
                }
            }
            if (track.window.left > 0) {
                track.window.plain = std::max(track.window.plain, plain_jump);
                track.window.blended = std::max(track.window.blended, blended_jump);
                if (--track.window.left == 0) {
                    track.window.left = 1;
                    finish(scene, index);
                }
            }
        }
        track.plain = std::move(plain);
        track.blended = std::move(blended);
        track.animation = actor.animation;
        track.overlay = actor.overlay;
    }

    void step(const gp::ActorScene& scene) {
        ++steps;
        for (size_t i = 0; i < scene.actors.size(); ++i) observe(scene, i, true);
    }

    void report(const gp::ActorScene& scene) {
        for (size_t i = 0; i < tracks.size(); ++i) finish(scene, i);
        std::printf("pose check: %zu steps, %zu animation switches; largest bone step per switch (cm, %.0f-step window): "
                    "without blending max %.1f, over %.0f cm %zu; with blending max %.1f, over %.0f cm %zu\n",
                    steps, switches, float(kWindow), plain_max, kPop, plain_pops, blended_max, kPop, blended_pops);
        std::vector<std::pair<std::string, Worst>> sorted(worst.begin(), worst.end());
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second.blended > b.second.blended; });
        for (size_t i = 0; i < sorted.size() && i < 16; ++i) {
            std::printf("  %6.1f cm blended, %6.1f cm without: %s\n", sorted[i].second.blended, sorted[i].second.plain,
                        sorted[i].first.c_str());
        }
    }
};

int cmd_duel(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file,
             const std::string& instance, float seconds, const std::string& weapon_name) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    auto script = std::make_shared<gp::DaedalusScript>();
    if (!file || !script->load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto vm = std::make_unique<gp::DaedalusVm>(*script);
    gp::Population population;
    gp::populate_world(*vm, world_file, population, dir_options(game_dir));
    if (population.hero == gp::kNoHero) {
        std::fprintf(stderr, "error: no hero in %s\n", world_file.c_str());
        return 1;
    }
    const int start = 10 * 60;
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(population, world, vfs, start, scene, nullptr, &actor_npcs);
    size_t hero_actor = scene.actors.size();
    for (size_t i = 0; i < actor_npcs.size(); ++i) {
        if (actor_npcs[i] == population.hero) hero_actor = i;
    }
    if (hero_actor >= scene.actors.size()) {
        std::fprintf(stderr, "error: hero has no actor\n");
        return 1;
    }
    const gp::GuildMovement movement = population.movement_of(population.npcs[population.hero]);
    const auto items = gp::item_vobs(population, world);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(world, vfs, items));
    auto light = std::make_shared<const gp::StaticLight>(world.mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    auto surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);
    gp::NpcSimulation simulation(script, std::move(vm), std::move(population), std::move(actor_npcs), world, vfs,
                                 scene, float(start), light);
    simulation.set_collision(objects);
    if (gp::DaedalusInstance* hero_instance = simulation.player_instance()) {
        simulation.vm().set_global_instance("HERO", hero_instance);
        if (const char* health = std::getenv("GP_DUEL_HP")) {
            for (int slot = 0; slot < 2; ++slot) simulation.vm().set_int(*hero_instance, "C_NPC.ATTRIBUTE", std::atoi(health), slot);
        }
    }
    size_t agent = simulation.agent_count();
    const std::string wanted = gp::to_upper_ascii(instance);
    for (size_t i = 0; i < simulation.agent_count(); ++i) {
        if (gp::to_upper_ascii(simulation.agent_name(i)).find(wanted) == std::string::npos &&
            gp::to_upper_ascii(simulation.agent_instance(i)).find(wanted) == std::string::npos) {
            continue;
        }
        agent = i;
        break;
    }
    if (agent >= simulation.agent_count()) {
        std::fprintf(stderr, "error: no npc matching %s in %s\n", instance.c_str(), world_file.c_str());
        return 1;
    }
    const uint32_t enemy_actor = simulation.agent_actor(agent);
    gp::Actor& hero_body = scene.actors[hero_actor];
    gp::Actor& enemy_body = scene.actors[enemy_actor];
    gp::Vec3 ground_at = enemy_body.transform.position;
    if (const char* at = std::getenv("GP_HERO_AT")) {
        float x = 0, y = 0, z = 0;
        if (std::sscanf(at, "%f %f %f", &x, &y, &z) >= 3) ground_at = gp::Vec3{x, y, z};
    }
    float height = 0;
    uint32_t colour = 0;
    if (light->ground(gp::Vec3{ground_at.x, ground_at.y + 200.0f, ground_at.z}, 1000.0f, height, colour, nullptr,
                      nullptr, true)) {
        ground_at.y = height;
    }
    const float gap = std::getenv("GP_DUEL_GAP") ? std::strtof(std::getenv("GP_DUEL_GAP"), nullptr) : 600.0f;
    enemy_body.transform.position = ground_at;
    gp::Vec3 hero_at{ground_at.x, ground_at.y, ground_at.z - gap};
    if (light->ground(gp::Vec3{hero_at.x, hero_at.y + 200.0f, hero_at.z}, 1000.0f, height, colour, nullptr, nullptr,
                      true)) {
        hero_at.y = height;
    }
    hero_body.transform.position = hero_at;
    gp::ActorAsset& hero_asset = scene.assets[hero_body.asset];
    gp::HeroController hero(hero_asset, vfs, movement, hero_body.scale);
    const gp::ActorHeroWorld ground(surface, std::shared_ptr<const gp::ActorScene>(&scene, [](const gp::ActorScene*) {}),
                                    hero_actor, hero.radius());
    hero.place(hero_body, ground, 0);
    gp::WeaponMode weapon = gp::WeaponMode::Fist;
    if (weapon_name == "1h" || weapon_name == "sword") weapon = gp::WeaponMode::Melee1H;
    if (weapon_name == "2h") weapon = gp::WeaponMode::Melee2H;
    hero.set_weapons(weapon, gp::WeaponMode::Bow);
    hero.set_weapon(hero_body, weapon);
    if (const char* item = std::getenv("GP_HERO_WEAPON")) {
        if (!simulation.set_hero_weapon(gp::to_upper_ascii(item))) {
            std::fprintf(stderr, "warning: no item %s\n", item);
        }
    }
    simulation.set_hero(&hero, hero_actor);
    if (std::getenv("GP_FORCE_FIGHT")) simulation.attack_hero(agent);
    const gp::Fighter& hero_stats = simulation.hero_fighter();
    const gp::ItemDef* blade = simulation.hero_weapon();
    std::printf("duel: hero hp %d str %d weapon %s%s reach %.0f vs %s [%s] hp %d\n", hero_stats.attribute[gp::AttrHitpoints],
                hero_stats.attribute[gp::AttrStrength], gp::weapon_mode_name(weapon),
                blade ? (" " + blade->instance + " damage " + std::to_string(blade->damage_total)).c_str() : "",
                movement.fight_range_base + movement.fight_range_fist, simulation.agent_name(agent).c_str(),
                simulation.agent_instance(agent).c_str(), simulation.hitpoints_of(agent));
    const float dt = 1.0f / 60.0f;
    const int steps = int(seconds / dt);
    int hero_hp = simulation.hero_hitpoints();
    int enemy_hp = simulation.hitpoints_of(agent);
    gp::HeroState last = hero.status().state;
    std::string last_line = simulation.fight_line(agent);
    float time = 0;
    bool over = false;
    std::vector<std::string> watcher_states(simulation.agent_count());
    for (size_t k = 0; k < simulation.agent_count(); ++k) watcher_states[k] = simulation.agent_state(k);
    const bool trace = std::getenv("GP_DUEL_TRACE") != nullptr;
    const bool hold = std::getenv("GP_DUEL_HOLD") != nullptr;
    const gp::Aabb& enemy_box = scene.assets[enemy_body.asset].hierarchy.collision_bbox;
    const float enemy_radius =
        enemy_box.max.x >= enemy_box.min.x
            ? std::max(25.0f, std::max(enemy_box.max.x - enemy_box.min.x, enemy_box.max.z - enemy_box.min.z) * 0.5f *
                                  std::max(enemy_body.scale.x, enemy_body.scale.z))
            : 25.0f;
    float closest = 1e9f;
    float worst_drift = 0;
    float trace_rest = 0;
    gp::Vec3 enemy_last = enemy_body.transform.position;
    float largest_step = 0;
    std::string largest_animation;
    float largest_at = 0;
    int jumps = 0;
    int frozen = 0;
    int frozen_slides = 0;
    uint32_t enemy_animation = enemy_body.animation;
    for (int step = 0; step < steps && !over; ++step) {
        const gp::Vec3 target = enemy_body.transform.position;
        const gp::Vec3 position = hero_body.transform.position;
        const float distance = std::hypot(target.x - position.x, target.z - position.z);
        const float facing = std::atan2(target.x - position.x, target.z - position.z);
        gp::HeroInput input;
        input.run = true;
        input.facing = facing;
        input.look_yaw = facing;
        const float reach = movement.fight_range_base + movement.fight_range_fist;
        if (hold) {
        } else if (!simulation.dead(agent) && distance > reach - 20.0f) {
            input.move = gp::Vec2{std::sin(facing), std::cos(facing)};
        } else if (!simulation.dead(agent)) {
            input.attack = true;
        }
        hero.update(hero_body, input, ground, dt);
        simulation.update(dt, 1.0f);
        time += dt;
        {
            const gp::Vec3& e = enemy_body.transform.position;
            const gp::Vec3& h = hero_body.transform.position;
            const float gap = std::hypot(e.x - h.x, e.z - h.z);
            closest = std::min(closest, gap);
            const float moved = std::hypot(e.x - enemy_last.x, e.z - enemy_last.z);
            const float body_yaw = std::atan2(enemy_body.transform.rotation[2], enemy_body.transform.rotation[8]);
            float drift = 0;
            if (moved > 0.5f) {
                const float heading = std::atan2(e.x - enemy_last.x, e.z - enemy_last.z);
                drift = std::fabs(std::remainder(heading - body_yaw, 6.2831853f)) * 57.2958f;
                const std::string& anim = scene.assets[enemy_body.asset].animations[enemy_body.animation].name;
                if (anim.find("RUN") != std::string::npos && anim.find("STRAFE") == std::string::npos) {
                    worst_drift = std::max(worst_drift, drift);
                }
            }
            const std::string& now_animation = scene.assets[enemy_body.asset].animations[enemy_body.animation].name;
            if (moved > largest_step) {
                largest_step = moved;
                largest_animation = now_animation;
                largest_at = time;
            }
            if (moved > 20.0f) {
                ++jumps;
                std::printf("%5.2fs enemy jumps %.0f cm in one step (%s at %.2f s, before %s)\n", time, moved,
                            now_animation.c_str(), enemy_body.animation_time,
                            scene.assets[enemy_body.asset].animations[enemy_animation].name.c_str());
            }
            if (moved > 0.5f && enemy_body.animation_time < 2.5f * dt) {
                if (++frozen == 15) {
                    ++frozen_slides;
                    std::printf("%5.2fs enemy slides in a frozen %s\n", time, now_animation.c_str());
                }
            } else {
                frozen = 0;
            }
            enemy_animation = enemy_body.animation;
            trace_rest -= dt;
            if (trace && trace_rest <= 0) {
                trace_rest = 0.1f;
                std::printf("%5.2fs   %-22s yaw %6.1f drift %5.1f speed %4.0f gap %5.1f (bodies %.0f)\n", time,
                            scene.assets[enemy_body.asset].animations[enemy_body.animation].name.c_str(),
                            body_yaw * 57.2958f, drift, moved / dt, gap, enemy_radius + hero.radius());
                std::printf("         %s\n", simulation.describe(agent).c_str());
            }
            enemy_last = e;
        }
        if (hero.status().state != last) {
            last = hero.status().state;
            std::printf("%5.2fs hero %-8s %-20s hp %3d dist %4.0f\n", time, gp::hero_state_name(last),
                        hero_asset.animations[hero_body.animation].name.c_str(), simulation.hero_hitpoints(), distance);
        }
        if (hero.status().attack_hit) {
            std::printf("%5.2fs hero swing %d at %.0f cm\n", time, hero.status().attack_swing, distance);
        }
        const int now_enemy = simulation.hitpoints_of(agent);
        if (now_enemy != enemy_hp) {
            std::printf("%5.2fs %s takes %d, hp %d\n", time, simulation.agent_name(agent).c_str(), enemy_hp - now_enemy,
                        now_enemy);
            enemy_hp = now_enemy;
        }
        const int now_hero = simulation.hero_hitpoints();
        if (now_hero != hero_hp) {
            std::printf("%5.2fs hero takes %d, hp %d (%s)\n", time, hero_hp - now_hero, now_hero,
                        gp::hero_state_name(hero.status().state));
            hero_hp = now_hero;
            for (size_t k = 0; trace && k < simulation.agent_count(); ++k) {
                const std::string line = simulation.fight_line(k);
                if (!line.ends_with("attacking") || line.find("enemy " + std::to_string(hero_actor) + " ") == std::string::npos) continue;
                std::printf("         swinging: %s\n", simulation.describe(k).c_str());
            }
        }
        for (size_t k = 0; k < simulation.agent_count(); ++k) {
            if (k == agent) continue;
            const std::string state = simulation.agent_state(k);
            if (state == watcher_states[k]) continue;
            watcher_states[k] = state;
            if (state != "ZS_WATCHFIGHT" && state != "ZS_OBSERVEPLAYER" && state != "ZS_REACTTOWEAPON" && !std::getenv("GP_DUEL_ALL")) continue;
            const gp::Vec3& w = scene.actors[simulation.agent_actor(k)].transform.position;
            std::printf("%5.2fs %s starts %s at %.0f cm\n", time, simulation.agent_name(k).c_str(), state.c_str(),
                        std::hypot(w.x - position.x, w.z - position.z));
        }
        const std::string line = simulation.fight_line(agent);
        if (line != last_line) {
            last_line = line;
            std::printf("%5.2fs %s\n", time, line.c_str());
        }
        if (simulation.dead(agent) || hero.status().dead) {
            if (!over) {
                std::printf("%5.2fs %s\n", time, simulation.dead(agent) ? "the npc is dead" : "the hero is dead");
            }
            over = true;
        }
    }
    std::printf("after %.1f s: hero hp %d, %s hp %d%s\n", time, simulation.hero_hitpoints(),
                simulation.agent_name(agent).c_str(), simulation.hitpoints_of(agent),
                simulation.dead(agent) ? " (dead)" : "");
    std::printf("closest %.0f cm (bodies touch at %.0f), worst sideways run %.0f deg\n", closest,
                enemy_radius + hero.radius(), worst_drift);
    std::printf("largest enemy step %.1f cm at %.2f s (%s), %d jumps over 20 cm, %d frozen slides\n", largest_step,
                largest_at, largest_animation.c_str(), jumps, frozen_slides);
    return 0;
}

int cmd_simulate(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file, float hours,
                 const std::string& trace) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    auto script = std::make_shared<gp::DaedalusScript>();
    if (!file || !script->load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto vm = std::make_unique<gp::DaedalusVm>(*script);
    gp::Population population;
    gp::PopulateOptions populate_options;
    populate_options.vfs = std::shared_ptr<const gp::Vfs>(&vfs, [](const gp::Vfs*) {});
    populate_options.game_dir = game_dir;
    gp::populate_world(*vm, world_file, population, populate_options);
    int start = 7 * 60 + 50;
    if (const char* time = std::getenv("GP_GAME_TIME")) {
        int h = 0, m = 0;
        if (std::sscanf(time, "%d:%d", &h, &m) >= 1) start = h * 60 + m;
    }
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(population, world, vfs, start, scene, nullptr, &actor_npcs);
    const auto items = gp::item_vobs(population, world);
    const size_t hero_npc = population.hero;
    const gp::GuildMovement hero_movement =
        hero_npc != gp::kNoHero ? population.movement_of(population.npcs[hero_npc]) : gp::GuildMovement{};
    gp::NpcSimulation simulation(script, std::move(vm), std::move(population), std::move(actor_npcs), world, vfs,
                                 scene, float(start));
    if (gp::DaedalusInstance* hero_instance = simulation.player_instance()) {
        simulation.vm().set_global_instance("HERO", hero_instance);
    }
    std::shared_ptr<const gp::StaticCollision> objects;
    if (!std::getenv("GP_NO_COLLISION")) {
        auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(world, vfs, items));
        objects = std::make_shared<const gp::StaticCollision>(geometry);
        simulation.set_collision(objects);
    }
    gp::MobScene mob_scene;
    if (mob_scene.build(world, vfs)) {
        mob_scene.set_actors(scene, vfs);
        mob_scene.set_script(simulation.vm());
        mob_scene.register_externals(simulation.vm(), [&simulation](const gp::DaedalusInstance* instance) {
            return simulation.actor_of_instance(instance);
        });
        mob_scene.set_ground(std::make_shared<const gp::StaticLight>(world.mesh));
        const size_t states_actor = simulation.hero_actor() < scene.actors.size() ? simulation.hero_actor() : 0;
        if (states_actor < scene.actors.size()) {
            mob_scene.resolve_states(scene.assets[scene.actors[states_actor].asset], vfs);
        }
        simulation.set_mob_scene(&mob_scene);
        std::printf("ways with a ladder %zu\n", simulation.navigator().ladder_way_count());
    }
    std::unique_ptr<gp::HeroController> hero;
    std::unique_ptr<gp::ActorHeroWorld> hero_ground;
    gp::HeroInput hero_input;
    gp::Vec2 hero_pace{0, 0};
    const size_t hero_actor = simulation.hero_actor();
    if (const char* at = std::getenv("GP_HERO_AT"); at && hero_actor < scene.actors.size()) {
        float x = 0, y = 0, z = 0, yaw = 0;
        if (std::sscanf(at, "%f %f %f %f", &x, &y, &z, &yaw) >= 3) {
            auto light = std::make_shared<const gp::StaticLight>(world.mesh);
            auto surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);
            gp::Actor& body = scene.actors[hero_actor];
            body.transform.position = gp::Vec3{x, y, z};
            hero = std::make_unique<gp::HeroController>(scene.assets[body.asset], vfs, hero_movement, body.scale);
            hero_ground = std::make_unique<gp::ActorHeroWorld>(
                surface, std::shared_ptr<const gp::ActorScene>(&scene, [](const gp::ActorScene*) {}), hero_actor,
                hero->radius());
            hero->place(body, *hero_ground, yaw * 3.14159265f / 180.0f);
            simulation.set_hero(hero.get(), hero_actor);
            const std::string gait = std::getenv("GP_HERO_GAIT") ? std::getenv("GP_HERO_GAIT") : "run";
            hero_input.sneak = gait == "sneak";
            hero_input.run = gait == "run";
            if (const char* move = std::getenv("GP_HERO_MOVE")) std::sscanf(move, "%f %f", &hero_pace.x, &hero_pace.y);
        }
    }
    std::vector<std::string> last_states(simulation.agent_count());
    std::vector<char> climbing(simulation.agent_count(), 0);
    size_t climbs = 0;
    auto report = [&](const char* label) {
        const auto s = simulation.stats();
        const int minutes = static_cast<int>(simulation.minutes_of_day());
        std::printf("%s %02d:%02d agents %zu in state %zu queued %zu walking %zu turning %zu on mob %zu on spot %zu "
                    "state anims %zu holding %zu blending %zu overlapping %zu script calls %zu\n",
                    label, minutes / 60, minutes % 60, s.agents, s.in_state, s.queued, s.walking, s.turning, s.on_mob,
                    s.on_spot, s.state_animations, s.holding, s.blending, s.overlapping, s.script_calls);
    };
    PoseCheck pose_check;
    if (std::getenv("GP_POSE_CHECK")) pose_check.start(scene);
    auto find_agent = [&](const std::string& wanted) {
        const std::string upper = gp::to_upper_ascii(wanted);
        for (size_t k = 0; k < simulation.agent_count(); ++k) {
            if (gp::to_upper_ascii(simulation.agent_instance(k)).find(upper) != std::string::npos) return k;
        }
        return simulation.agent_count();
    };
    std::unique_ptr<gp::ItemCatalog> talk_catalog;
    std::unique_ptr<gp::OutputUnits> talk_units;
    std::unique_ptr<gp::Dialogue> talk_dialogue;
    std::unique_ptr<gp::UiDialogueSession> talk_session;
    std::vector<int> talk_picks;
    size_t talk_pick = 0;
    size_t talk_agent = 0;
    bool talk_stuck = false;
    bool talk_done = false;
    float talk_since = 0;
    std::string talk_shown;
    if (const char* text = std::getenv("GP_TALK")) {
        talk_catalog = std::make_unique<gp::ItemCatalog>(simulation.vm());
        talk_units = std::make_unique<gp::OutputUnits>();
        gp::load_output_units(game_dir, *talk_units);
        talk_dialogue = std::make_unique<gp::Dialogue>(simulation.vm(), *talk_catalog, talk_units.get());
        talk_dialogue->set_hero(simulation.player_instance());
        simulation.attach_dialogue(talk_dialogue.get());
        talk_session = std::make_unique<gp::UiDialogueSession>(*talk_dialogue, *talk_catalog);
        talk_session->set_speech([](const std::string&) {}, [](const std::string&, size_t) { return 1.5f; });
        talk_session->set_pacing(true);
        std::istringstream in(text);
        std::string name;
        in >> name;
        talk_agent = std::min(find_agent(name), simulation.agent_count() - 1);
        for (int value; in >> value;) talk_picks.push_back(value);
    } else if (std::getenv("GP_SCRIPT_CALL")) {
        talk_catalog = std::make_unique<gp::ItemCatalog>(simulation.vm());
        talk_dialogue = std::make_unique<gp::Dialogue>(simulation.vm(), *talk_catalog, nullptr);
        talk_dialogue->set_hero(simulation.player_instance());
        simulation.attach_dialogue(talk_dialogue.get());
    }
    std::vector<gp::Vec3> stuck_from;
    std::vector<float> stuck_reach;
    std::vector<int> stuck_goto;
    int stuck_frames = 0;
    std::vector<gp::Vec3> body_from;
    size_t through = 0;
    size_t bottomless = 0;
    std::vector<int> places;
    std::set<int> places_done;
    if (const char* text = std::getenv("GP_PLACES")) {
        std::stringstream list(text);
        std::string one;
        while (std::getline(list, one, ',')) {
            int h = 0, m = 0;
            if (std::sscanf(one.c_str(), "%d:%d", &h, &m) == 2) places.push_back(h * 60 + m);
        }
    }
    std::vector<char> falling(simulation.agent_count(), 0);
    std::vector<float> airborne_since(simulation.agent_count(), 0.0f);
    size_t falls = 0;
    size_t exchange_agent = simulation.agent_count();
    std::string exchange_routine;
    float exchange_at = 2.0f;
    bool exchange_done = false;
    if (const char* text = std::getenv("GP_EXCHANGE")) {
        char name[64] = {}, routine[64] = {};
        if (std::sscanf(text, "%63[^:]:%63[^:]:%f", name, routine, &exchange_at) >= 2) {
            exchange_agent = find_agent(name);
            exchange_routine = routine;
        }
    }
    size_t follow_agent = simulation.agent_count();
    std::vector<gp::Vec3> follow_trail;
    if (const char* text = std::getenv("GP_HERO_FOLLOW")) follow_agent = find_agent(text);
    const char* hero_pause = std::getenv("GP_HERO_STOP");
    const float hero_pause_at = hero_pause ? std::strtof(hero_pause, nullptr) : 0.0f;
    const int trace_seconds = std::getenv("GP_TRACE_SECONDS") ? std::atoi(std::getenv("GP_TRACE_SECONDS")) : 120;
    std::vector<size_t> traced;
    const bool by_state = trace.starts_with("=") || trace.starts_with("@");
    const int select_at = trace.starts_with("@") ? 15 : 600;
    float near_x = 0, near_z = 0, near_radius = 0;
    const int near_at = std::getenv("GP_TRACE_NEAR_AT") ? std::max(1, int(30.0f * std::strtof(std::getenv("GP_TRACE_NEAR_AT"), nullptr))) : 15;
    const char* near_text = std::getenv("GP_TRACE_NEAR");
    const bool by_place = near_text && std::sscanf(near_text, "%f %f %f", &near_x, &near_z, &near_radius) == 3;
    if (trace.starts_with("#")) traced.push_back(size_t(std::atoi(trace.c_str() + 1)));
    if (!trace.empty() && !by_state && traced.empty()) {
        for (size_t i = 0; i < simulation.agent_count(); ++i) {
            if (gp::to_upper_ascii(simulation.agent_name(i)).find(gp::to_upper_ascii(trace)) != std::string::npos) {
                traced.push_back(i);
                if (traced.size() >= 6) break;
            }
        }
    }
    auto light = std::make_shared<const gp::StaticLight>(world.mesh);
    auto sfx = std::make_shared<gp::SfxTable>();
    sfx->load(game_dir, &error);
    gp::SoundWorld sound;
    gp::ActorSounds actor_sounds;
    sound.set_sfx(sfx);
    sound.set_max_voices(64);
    if (const char* range = std::getenv("GP_AUDIO_RANGE")) actor_sounds.set_range_scale(std::strtof(range, nullptr));
    sound.set_ground_material([&light](const gp::Vec3& point) {
        return light->material_at(gp::Vec3{point.x, point.y + 30.0f, point.z}, 200.0f);
    });
    std::map<std::string, size_t> heard;

    report("start");
    const float dt = 1.0f / 30.0f;
    const float scale = std::getenv("GP_TIME_SCALE") ? std::strtof(std::getenv("GP_TIME_SCALE"), nullptr) : 60.0f;
    gp::Vec3 listener;
    if (const char* focus = std::getenv("GP_FOCUS")) {
        std::sscanf(focus, "%f %f %f", &listener.x, &listener.y, &listener.z);
        simulation.set_focus(listener);
    }
    const int steps = static_cast<int>(hours * 3600.0f / scale / dt);
    const auto t0 = std::chrono::steady_clock::now();
    float hero_time = 0;
    bool hero_entered = false;
    bool hero_acted = false;
    bool script_called = false;
    int32_t hero_sector = -2;
    for (int i = 1; i <= steps; ++i) {
        if (!script_called && float(i) * dt >= 4.0f) {
            script_called = true;
            if (const char* calls = std::getenv("GP_SCRIPT_CALL")) {
                gp::DaedalusVm& script_vm = simulation.vm();
                gp::DaedalusInstance* player = simulation.player_instance();
                std::string list = calls;
                size_t from = 0;
                while (from <= list.size()) {
                    const size_t comma = list.find(',', from);
                    std::string name = gp::to_upper_ascii(list.substr(from, comma == std::string::npos ? std::string::npos : comma - from));
                    std::vector<std::string> args;
                    for (size_t colon = name.find(':'); colon != std::string::npos; colon = name.find(':')) {
                        std::string rest = name.substr(colon + 1);
                        name.resize(colon);
                        const size_t next = rest.find(':');
                        args.push_back(rest.substr(0, next));
                        if (next == std::string::npos) break;
                        name += rest.substr(next);
                    }
                    if (!name.empty()) {
                        gp::DaedalusInstance* saved = script_vm.global_instance("SELF");
                        script_vm.set_global_instance("SELF", player);
                        const size_t stack = script_vm.stack_size();
                        for (const std::string& arg : args) {
                            char* end = nullptr;
                            const long number = std::strtol(arg.c_str(), &end, 10);
                            script_vm.push_int(end && *end == 0 && !arg.empty() ? int32_t(number) : script_vm.script().index_of(arg));
                        }
                        const bool ok = script_vm.call(name);
                        script_vm.truncate_stack(stack);
                        script_vm.set_global_instance("SELF", saved);
                        std::printf("  %5.1fs script %s %s%s\n", float(i) * dt, name.c_str(), ok ? "ok" : "failed ",
                                    script_vm.last_error().c_str());
                        script_vm.clear_error();
                    }
                    if (comma == std::string::npos) break;
                    from = comma + 1;
                }
                if (const char* pick = std::getenv("GP_SCRIPT_CHOICE"); pick && talk_dialogue) {
                    if (gp::ScriptScreen* screen = script_vm.libraries().screen()) {
                        gp::ScriptDialogueState state;
                        state.active = true;
                        state.npc = player;
                        state.player = player;
                        state.selected = std::atoi(pick);
                        const auto& choices = talk_dialogue->choices();
                        state.mode = choices.empty() ? 1 : 2;
                        for (const gp::DialogueChoice& choice : choices) {
                            state.lines.push_back(choice.text);
                            state.functions.push_back(choice.function);
                            if (!state.info && choice.info >= 0) state.info = talk_dialogue->instance_of(choice.info);
                        }
                        screen->set_dialogue(state);
                        std::printf("  choice window %zu lines, selected %d:", state.lines.size(), state.selected);
                        for (size_t k = 0; k < state.lines.size(); ++k) std::printf(" '%s'", screen->dialogue_line(k).c_str());
                        std::printf("\n");
                        if (const char* answer = std::getenv("GP_SCRIPT_ANSWER")) {
                            const bool entered = screen->dialogue_return();
                            screen->dialogue_type(answer);
                            screen->set_dialogue(state);
                            std::printf("  answer entered=%d line '%s'", int(entered),
                                        screen->dialogue_text(size_t(std::max(state.selected, 0)), state.lines[size_t(std::max(state.selected, 0))]).c_str());
                            const bool held = screen->dialogue_return();
                            std::printf(" held=%d\n", int(held));
                            if (!held && state.selected >= 0 && size_t(state.selected) < state.functions.size() && state.functions[size_t(state.selected)] >= 0) {
                                script_vm.call(uint32_t(state.functions[size_t(state.selected)]));
                            }
                        }
                    }
                }
                if (const char* prints = std::getenv("GP_SCRIPT_PRINT")) {
                    std::string names = prints;
                    size_t at = 0;
                    std::printf("  globals hero_actor=%zu", simulation.hero_actor());
                    if (simulation.hero_actor() < scene.actors.size()) {
                        const gp::Vec3& p = scene.actors[simulation.hero_actor()].transform.position;
                        std::printf(" hero_at=(%.0f %.0f %.0f)", p.x, p.y, p.z);
                    }
                    if (const auto is_player = script_vm.external("NPC_ISPLAYER"); is_player && player) {
                        script_vm.push_instance(player);
                        is_player(script_vm);
                        std::printf(" NPC_ISPLAYER(hero)=%d", script_vm.pop_int());
                    }
                    while (at <= names.size()) {
                        const size_t comma = names.find(',', at);
                        const std::string name = gp::to_upper_ascii(names.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
                        const int32_t symbol = script_vm.script().index_of(name);
                        if (symbol >= 0 && script_vm.script().symbols[size_t(symbol)].type == gp::DaedalusType::Instance) {
                            const gp::DaedalusInstance* bound = script_vm.instance_of(uint32_t(symbol));
                            std::printf(" %s=%s", name.c_str(),
                                        bound ? script_vm.script().symbols[bound->symbol].name.c_str() : "null");
                        } else if (symbol >= 0 && !script_vm.symbol_words(uint32_t(symbol)).empty()) {
                            const auto& words = script_vm.symbol_words(uint32_t(symbol));
                            std::printf(" %s=%d", name.c_str(), words[0]);
                            for (size_t k = 1; k < words.size(); ++k) std::printf(",%d", words[k]);
                        } else if (symbol >= 0 && script_vm.script().symbols[size_t(symbol)].type == gp::DaedalusType::String) {
                            std::printf(" %s='%s'", name.c_str(), (script_vm.symbol_strings(uint32_t(symbol)).empty() ? std::string() : script_vm.symbol_strings(uint32_t(symbol))[0]).c_str());
                        } else if (!name.empty()) {
                            std::printf(" %s=?", name.c_str());
                        }
                        if (comma == std::string::npos) break;
                        at = comma + 1;
                    }
                    std::printf("\n");
                }
            }
        }
        if (hero && !hero_entered && hero_time >= 2.0f) {
            hero_entered = true;
            float x = 0, y = 0, z = 0;
            if (const char* enter = std::getenv("GP_HERO_ENTER"); enter && std::sscanf(enter, "%f %f %f", &x, &y, &z) == 3) {
                scene.actors[hero_actor].transform.position = gp::Vec3{x, y, z};
                hero->place(scene.actors[hero_actor], *hero_ground, hero->yaw());
            }
        }
        if (hero && !hero_acted && hero_time >= 4.0f) {
            hero_acted = true;
            if (const char* take = std::getenv("GP_HERO_TAKE")) {
                const int32_t item = script->index_of(gp::to_upper_ascii(take));
                std::printf("  %5.1fs hero takes %s\n", float(i) * dt, take);
                simulation.hero_took_item(item, false);
            }
        }
        if (hero) {
            const float leg = std::getenv("GP_HERO_PACE") ? std::strtof(std::getenv("GP_HERO_PACE"), nullptr) : 4.0f;
            const float sign = std::fmod(hero_time, 2.0f * leg) < leg ? 1.0f : -1.0f;
            hero_input.move = gp::Vec2{hero_pace.x * sign, hero_pace.y * sign};
            hero->update(scene.actors[hero_actor], hero_input, *hero_ground, dt);
            hero_time += dt;
            if (std::getenv("GP_HERO_TRACE") && i % 30 == 0) {
                const gp::Vec3& h = scene.actors[hero_actor].transform.position;
                std::printf("  %5.1fs hero at %.0f %.0f %.0f %s speed %.0f\n", float(i) * dt, h.x, h.y, h.z,
                            gp::hero_state_name(hero->status().state), hero->speed());
            }
        }
        if (!exchange_done && exchange_agent < simulation.agent_count() && float(i) * dt >= exchange_at) {
            exchange_done = true;
            gp::DaedalusVm& script_vm = simulation.vm();
            gp::DaedalusInstance* npc = simulation.player_instance();
            for (gp::Npc& candidate : const_cast<gp::Population&>(simulation.population()).npcs) {
                if (candidate.script_instance &&
                    simulation.actor_of_instance(candidate.script_instance) == int32_t(simulation.agent_actor(exchange_agent))) {
                    npc = candidate.script_instance;
                }
            }
            auto invoke = [&](const char* name, const std::string* text) {
                const gp::DaedalusVm::External call = script_vm.external(name);
                if (!call) return;
                script_vm.push_instance(npc);
                if (text) script_vm.push_string(*text);
                call(script_vm);
            };
            invoke("NPC_EXCHANGEROUTINE", &exchange_routine);
            invoke("AI_CONTINUEROUTINE", nullptr);
            std::printf("  %5.1fs %s exchanges to %s\n", float(i) * dt, simulation.agent_name(exchange_agent).c_str(),
                        exchange_routine.c_str());
        }
        if (i == 90 && std::getenv("GP_ATTACK_HERO")) simulation.attack_hero(find_agent(std::getenv("GP_ATTACK_HERO")));
        if (follow_agent < simulation.agent_count() && hero_actor < scene.actors.size()) {
            const gp::Vec3& q = scene.actors[simulation.agent_actor(follow_agent)].transform.position;
            if (follow_trail.empty() || std::hypot(q.x - follow_trail.back().x, q.z - follow_trail.back().z) > 20.0f) {
                follow_trail.push_back(q);
            }
            while (follow_trail.size() > 15) follow_trail.erase(follow_trail.begin());
            if (!hero_pause || float(i) * dt < hero_pause_at) scene.actors[hero_actor].transform.position = follow_trail.front();
        }
        mob_scene.update(dt);
        for (size_t k = 0; k < simulation.agent_count(); ++k) {
            const bool now = simulation.climbing(k);
            if (now == (climbing[k] != 0)) continue;
            climbing[k] = now;
            const gp::Vec3& c = scene.actors[simulation.agent_actor(k)].transform.position;
            const int minutes = static_cast<int>(simulation.minutes_of_day());
            std::printf("  %02d:%02d %s %s a ladder at %.0f %.0f %.0f\n", minutes / 60, minutes % 60,
                        simulation.agent_name(k).c_str(), now ? "starts climbing" : "leaves", c.x, c.y, c.z);
            ++climbs;
        }
        if (talk_session && hero && i == 30 && hero_actor < scene.actors.size()) {
            const gp::Transform& there = scene.actors[simulation.agent_actor(talk_agent)].transform;
            const gp::Vec3 ahead = there.forward();
            gp::Actor& body = scene.actors[hero_actor];
            body.transform.position = gp::Vec3{there.position.x + ahead.x * 150.0f, there.position.y + 20.0f, there.position.z + ahead.z * 150.0f};
            hero->place(body, *hero_ground, std::atan2(-ahead.x, -ahead.z));
        }
        if (talk_session && i > 240 && i % 120 == 0 && !talk_session->active() && talk_shown == "closed" && !talk_done) {
            talk_done = true;
            std::printf("  %5.1fs [talk] hero talks: %d\n", float(i) * dt, int(simulation.hero_talks_to(talk_agent)));
        }
        if (talk_session) {
            talk_session->poll();
            talk_session->tick(dt, false);
            const gp::UiDialogue& state = talk_session->state();
            std::string now = !talk_session->active()                        ? std::string("closed")
                              : state.mode == gp::UiDialogueMode::Line        ? "line " + state.line.speaker + ": " + state.line.text.substr(0, 60)
                                                                              : "topics " + std::to_string(state.topics.size());
            if (now != talk_shown) {
                talk_shown = now;
                talk_since = float(i) * dt;
                std::printf("  %5.1fs [talk] %s\n", float(i) * dt, now.c_str());
                for (const gp::UiDialogueChoice& topic : state.topics) std::printf("           - %s\n", topic.text.substr(0, 70).c_str());
                std::printf("           npc %s | hero queue %s\n", simulation.describe(talk_agent).c_str(), simulation.describe_hero().c_str());
            }
            const float shown = float(i) * dt - talk_since;
            if (talk_session->active() && state.mode == gp::UiDialogueMode::Line && state.line.text.empty() && shown > 5.0f &&
                !talk_stuck) {
                talk_stuck = true;
                std::printf("  %5.1fs [talk] STUCK on an empty screen: npc %s | hero queue %s\n", float(i) * dt,
                            simulation.describe(talk_agent).c_str(), simulation.describe_hero().c_str());
            }
            if (talk_session->active() && state.mode == gp::UiDialogueMode::Topics && shown > 0.5f && !state.topics.empty()) {
                const size_t pick = talk_pick < talk_picks.size() ? size_t(std::max(talk_picks[talk_pick++], 0)) : state.topics.size() - 1;
                std::printf("  %5.1fs [talk] choose %zu\n", float(i) * dt, std::min(pick, state.topics.size() - 1));
                talk_session->choose(std::min(pick, state.topics.size() - 1));
                talk_shown.clear();
            }
        }
        simulation.update(dt, scale);
        if (hero) {
            const gp::Vec3& h = scene.actors[hero_actor].transform.position;
            if (simulation.hero_sector() != hero_sector) {
                hero_sector = simulation.hero_sector();
                std::printf("  %5.1fs hero in sector %s, room guild %d\n", float(i) * dt,
                            hero_sector >= 0 ? simulation.sector_name(hero_sector).c_str() : "(outdoors)",
                            simulation.room_guild(hero_sector));
            }
            auto watched = [](const std::string& state) {
                return state == "ZS_OBSERVEPLAYER" || state == "ZS_CLEARROOM" || state == "ZS_WATCHFIGHT" ||
                       state == "ZS_REACTTOWEAPON" || state == "ZS_ATTACK";
            };
            for (size_t k = 0; k < simulation.agent_count(); ++k) {
                const std::string state = simulation.agent_state(k);
                if (state == last_states[k]) continue;
                const bool now = watched(state);
                if (now || watched(last_states[k])) {
                    const gp::Vec3& p = scene.actors[simulation.agent_actor(k)].transform.position;
                    std::printf("  %5.1fs %s %s %s at %.0f cm, hero %s body state %d\n", float(i) * dt,
                                simulation.agent_name(k).c_str(), now ? "enters" : "leaves",
                                (now ? state : last_states[k]).c_str(), std::hypot(p.x - h.x, p.z - h.z),
                                gp::hero_state_name(hero->status().state), simulation.hero_body_state());
                }
                last_states[k] = state;
            }
        }
        sound.set_listener(simulation.hero_actor() < scene.actors.size()
                               ? scene.actors[simulation.hero_actor()].transform.position
                               : listener,
                           gp::Vec3{0, 0, 1}, gp::Vec3{0, 1, 0});
        actor_sounds.update(scene, dt, sound);
        sound.update(dt, simulation.minutes_of_day() / 60.0f);
        for (const gp::SoundCommand& command : sound.commands()) {
            if (command.kind == gp::SoundCommandKind::Start) heard[command.sfx]++;
        }
        if (pose_check.enabled) pose_check.step(scene);
        if (by_state && i == select_at) {
            for (size_t k = 0; k < simulation.agent_count() && traced.size() < 6; ++k) {
                if (simulation.describe(k).find(trace.substr(1)) != std::string::npos) traced.push_back(k);
            }
        }
        if (by_place && i == near_at) {
            for (size_t k = 0; k < simulation.agent_count(); ++k) {
                const gp::Vec3& p = scene.actors[simulation.agent_actor(k)].transform.position;
                if (std::hypot(p.x - near_x, p.z - near_z) <= near_radius) traced.push_back(k);
            }
        }
        if (!traced.empty() && i % (select_at == 15 ? 5 : 15) == 0 && i <= 30 * trace_seconds) {
            for (size_t index : traced) std::printf("  %5.1fs %s\n", float(i) * dt, simulation.describe(index).c_str());
        }
        if (std::getenv("GP_STUCK")) {
            if (i == steps - 900 || (steps <= 900 && i == 1)) {
                for (size_t k = 0; k < simulation.agent_count(); ++k) {
                    stuck_from.push_back(scene.actors[simulation.agent_actor(k)].transform.position);
                }
                stuck_reach.assign(stuck_from.size(), 0.0f);
                stuck_goto.assign(stuck_from.size(), 0);
                stuck_frames = 0;
            }
            if (!stuck_from.empty()) {
                ++stuck_frames;
                for (size_t k = 0; k < stuck_from.size() && k < simulation.agent_count(); ++k) {
                    const gp::Vec3& q = scene.actors[simulation.agent_actor(k)].transform.position;
                    stuck_reach[k] = std::max(stuck_reach[k], std::hypot(q.x - stuck_from[k].x, q.z - stuck_from[k].z));
                    stuck_goto[k] += simulation.going(k);
                }
            }
            for (size_t k = 0; k < simulation.agent_count(); ++k) {
                const bool now = simulation.jumping(k);
                if (now && !falling[k]) {
                    ++falls;
                    if (falls <= 40) std::printf("  %5.1fs airborne #%zu %s\n", float(i) * dt, k, simulation.describe(k).c_str());
                }
                if (now && !falling[k]) airborne_since[k] = float(i) * dt;
                if (!now && falling[k] && float(i) * dt - airborne_since[k] > 4.0f) {
                    std::printf("  %5.1fs long airborne %.1fs #%zu %s\n", float(i) * dt, float(i) * dt - airborne_since[k], k,
                                simulation.describe(k).c_str());
                }
                falling[k] = now;
                const gp::Vec3& q = scene.actors[simulation.agent_actor(k)].transform.position;
                if (k < body_from.size() && simulation.going(k) && !now && !simulation.climbing(k)) {
                    const gp::Vec3 a{body_from[k].x, body_from[k].y + 60.0f, body_from[k].z};
                    const gp::Vec3 b{q.x, q.y + 60.0f, q.z};
                    const float moved = std::hypot(a.x - b.x, a.z - b.z);
                    if (moved > 0.01f && moved < 60.0f && std::fabs(a.y - b.y) < 60.0f && light->segment_hits(a, b)) {
                        ++through;
                        if (through <= 20) std::printf("  %5.1fs through #%zu %s\n", float(i) * dt, k, simulation.describe(k).c_str());
                    }
                }
                if (k < body_from.size()) body_from[k] = q; else body_from.push_back(q);
                if (i % 300 == 0 && !now && !simulation.climbing(k)) {
                    float height = 0;
                    uint32_t color = 0;
                    if (!light->floor(gp::Vec3{q.x, q.y + 100.0f, q.z}, 3000.0f, height, color)) {
                        ++bottomless;
                        if (bottomless <= 10) std::printf("  %5.1fs no floor #%zu %s\n", float(i) * dt, k, simulation.describe(k).c_str());
                    }
                }
            }
            if (i == steps) {
                size_t stuck = 0;
                size_t still = 0;
                for (size_t k = 0; k < stuck_from.size() && k < simulation.agent_count(); ++k) {
                    const std::string text = simulation.describe(k);
                    if (text.find(" - t=") != std::string::npos && text.find(" q=[") == std::string::npos) {
                        std::printf("  no state %s\n", text.c_str());
                    }
                    if (stuck_reach[k] > 60.0f || stuck_goto[k] * 2 < stuck_frames) continue;
                    if (stuck_goto[k] * 10 >= stuck_frames * 9) {
                        ++stuck;
                        std::printf("  stuck #%zu %s\n", k, text.c_str());
                    } else {
                        ++still;
                        std::printf("  hardly moves #%zu %d%% %s\n", k, stuck_goto[k] * 100 / stuck_frames, text.c_str());
                    }
                }
                std::printf("%zu stuck walkers, %zu hardly move, %zu times airborne, %zu steps through walls, %zu without floor\n",
                            stuck, still, falls, through, bottomless);
            }
        }
        for (int minute : places) {
            const int now = static_cast<int>(simulation.minutes_of_day());
            if (now != minute || places_done.count(minute)) continue;
            places_done.insert(minute);
            size_t total = 0, near = 0, close = 0;
            for (size_t k = 0; k < simulation.agent_count(); ++k) {
                gp::Vec3 place;
                if (!simulation.routine_place(k, place)) continue;
                const gp::Vec3& q = scene.actors[simulation.agent_actor(k)].transform.position;
                const float d = std::hypot(q.x - place.x, q.z - place.z);
                ++total;
                near += d <= 300.0f;
                close += d <= 1000.0f;
                if (std::getenv("GP_PLACES_LIST") && d > 1000.0f) {
                    std::printf("  away #%zu %.0f %s\n", k, d, simulation.describe(k).c_str());
                }
            }
            std::printf("places %02d:%02d routines %zu within 3 m %zu within 10 m %zu\n", minute / 60, minute % 60, total, near, close);
        }
        if (i % std::max(1, steps / 6) == 0) report("     ");
    }
    const auto t1 = std::chrono::steady_clock::now();
    std::printf("%zu ladder climbs started or ended\n", climbs);
    std::printf("%d updates, %.3f ms per update\n", steps,
                std::chrono::duration<double, std::milli>(t1 - t0).count() / std::max(1, steps));
    size_t sounds = 0;
    for (const auto& [sound_name, count] : heard) sounds += count;
    std::printf("%zu animation sounds in %zu kinds", sounds, heard.size());
    size_t shown = 0;
    for (const auto& [sound_name, count] : heard) {
        std::printf(" %s x%zu", sound_name.c_str(), count);
        if (++shown >= 12) break;
    }
    std::printf("\n");
    if (pose_check.enabled) pose_check.report(scene);
    if (simulation.vm().libraries().lego()) {
        const auto& libraries = simulation.vm().libraries();
        std::printf("lego frame functions %zu active, %zu calls, %zu ai functions\n",
                    libraries.frame_functions().size(), libraries.frame_calls(), libraries.ai_function_calls());
        std::printf("native calls:");
        for (const auto& [name, count] : libraries.native_calls()) std::printf(" %s x%zu", name.c_str(), count);
        if (const gp::ScriptScreen* screen = libraries.screen()) {
            std::printf("\nscript views %zu (screen %dx%d):", screen->draw_list().size(), screen->width(), screen->height());
            for (const gp::ScriptViewDraw& view : screen->draw_list()) {
                std::printf("\n  %08X %d,%d %dx%d '%s' color %08X func %d", view.address, view.x, view.y, view.width,
                            view.height, view.texture.c_str(), view.color, view.alpha_func);
                if (view.quad) {
                    std::printf(" quad");
                    for (size_t k = 0; k < 4; ++k) {
                        std::printf(" (%.0f %.0f uv %.2f %.2f)", view.quad_x[k], view.quad_y[k], view.quad_u[k], view.quad_v[k]);
                    }
                }
                if (view.item >= 0) {
                    std::printf(" item %d '%s' rot %d %d %d zbias %d", view.item, view.item_visual.c_str(), view.item_rot_x,
                                view.item_rot_y, view.item_rot_z, view.item_zbias);
                }
                for (const gp::ScriptText& text : view.texts) {
                    std::printf("\n    '%s' %d,%d %s %08X", text.text.c_str(), text.x, text.y, text.font.c_str(), text.color);
                }
            }
        }
        std::printf("\n");
    }
    return 0;
}

struct Rgb {
    float r = 0;
    float g = 0;
    float b = 0;
};

Rgb sample_image(const gp::Image& image, float u, float v) {
    const float x = u * float(image.width) - 0.5f;
    const float y = v * float(image.height) - 0.5f;
    const int x0 = int(std::floor(x));
    const int y0 = int(std::floor(y));
    const float fx = x - float(x0);
    const float fy = y - float(y0);
    auto texel = [&](int px, int py) {
        const int w = int(image.width);
        const int h = int(image.height);
        const uint8_t* p = &image.rgba[(size_t(((py % h) + h) % h) * image.width + size_t(((px % w) + w) % w)) * 4];
        return Rgb{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f};
    };
    const Rgb a = texel(x0, y0), b = texel(x0 + 1, y0), c = texel(x0, y0 + 1), d = texel(x0 + 1, y0 + 1);
    auto mix = [](float p, float q, float t) { return p + (q - p) * t; };
    return Rgb{mix(mix(a.r, b.r, fx), mix(c.r, d.r, fx), fy), mix(mix(a.g, b.g, fx), mix(c.g, d.g, fx), fy),
               mix(mix(a.b, b.b, fx), mix(c.b, d.b, fx), fy)};
}

Rgb relief_lit(const gp::Image& albedo, const gp::Image* relief, float u, float v) {
    const Rgb color = sample_image(albedo, u, v);
    float k = 0.85f;
    if (relief) {
        const Rgb map = sample_image(*relief, u, v);
        const float tilt = 1.6f;
        float nx = (map.r * 2.0f - 1.0f) * tilt;
        float ny = (map.g * 2.0f - 1.0f) * tilt;
        const float length = std::sqrt(nx * nx + ny * ny + 1.0f);
        nx /= length;
        ny /= length;
        const float nz = 1.0f / length;
        const float lx = -0.55f, ly = -0.55f, lz = 0.63f;
        const float factor = std::max(0.0f, 1.0f + 1.1f * ((nx * lx + ny * ly + nz * lz) - lz));
        const float cavity = 1.0f - 0.5f * std::clamp((0.5f - map.b) * 4.0f, 0.0f, 1.0f);
        k *= factor * cavity;
    }
    return Rgb{color.r * k, color.g * k, color.b * k};
}

bool write_relief_sheet(const gp::Image& albedo, const gp::Image& relief, const std::string& path) {
    const uint32_t cell = std::clamp<uint32_t>(std::max(albedo.width, albedo.height), 256, 512);
    const uint32_t cw = albedo.width >= albedo.height ? cell : cell * albedo.width / albedo.height;
    const uint32_t ch = albedo.width >= albedo.height ? cell * albedo.height / albedo.width : cell;
    const uint32_t width = cw * 4 + 6;
    const uint32_t height = ch;
    std::vector<uint8_t> rgba(size_t(width) * height * 4, 255);
    auto byte = [](float f) { return static_cast<uint8_t>(std::lround(std::clamp(f, 0.0f, 1.0f) * 255.0f)); };
    for (int panel = 0; panel < 4; ++panel) {
        const uint32_t ox = uint32_t(panel) * (cw + 2);
        for (uint32_t y = 0; y < ch; ++y) {
            for (uint32_t x = 0; x < cw; ++x) {
                const float u = (float(x) + 0.5f) / float(cw);
                const float v = (float(y) + 0.5f) / float(ch);
                Rgb c;
                switch (panel) {
                    case 0: c = relief_lit(albedo, nullptr, u, v); break;
                    case 1: c = relief_lit(albedo, &relief, u, v); break;
                    case 2: c = sample_image(relief, u, v); break;
                    default: {
                        const float b = (sample_image(relief, u, v).b - 0.5f) * 2.0f + 0.5f;
                        c = Rgb{b, b, b};
                        break;
                    }
                }
                uint8_t* p = &rgba[(size_t(y) * width + ox + x) * 4];
                p[0] = byte(c.r);
                p[1] = byte(c.g);
                p[2] = byte(c.b);
                p[3] = 255;
            }
        }
    }
    std::string error;
    if (!write_png_rgba(path, width, height, rgba.data(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return false;
    }
    return true;
}

bool load_albedo(const gp::Vfs& vfs, const std::string& name, gp::Image& albedo) {
    auto data = vfs.read(gp::compiled_texture_name(name));
    if (data.empty()) data = vfs.read(name);
    return !data.empty() && gp::decode_ztex(data, albedo, 0);
}

int cmd_relief(const gp::Vfs& vfs, const std::string& target, const std::string& out) {
    if (!gp::to_upper_ascii(target).ends_with(".ZEN")) {
        gp::Image albedo;
        if (!load_albedo(vfs, target, albedo)) {
            std::fprintf(stderr, "error: %s not found\n", target.c_str());
            return 1;
        }
        const gp::Image relief = gp::relief_map(albedo);
        std::printf("%s %ux%u -> relief %ux%u\n", target.c_str(), albedo.width, albedo.height, relief.width, relief.height);
        if (!out.empty() && !write_relief_sheet(albedo, relief, out)) return 1;
        return 0;
    }
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(target), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const gp::SceneGeometry scene = gp::build_scene(world, vfs);
    std::map<std::string, char> names;
    for (const gp::Material& material : scene.materials) {
        const char group = material.group == gp::MaterialGroup::Stone  ? 'S'
                           : material.group == gp::MaterialGroup::Wood ? 'W'
                           : material.group == gp::MaterialGroup::Earth ? 'E'
                                                                        : 0;
        const bool opaque = material.alpha_function == gp::AlphaFunction::Default ||
                            material.alpha_function == gp::AlphaFunction::None;
        if (group && opaque && !material.texture.empty()) names.emplace(gp::to_upper_ascii(material.texture), group);
    }
    double decode_ms = 0, relief_ms = 0;
    size_t count = 0, bytes = 0;
    std::map<char, size_t> groups;
    for (const auto& [name, group] : names) {
        gp::Image albedo;
        const auto t0 = std::chrono::steady_clock::now();
        if (!load_albedo(vfs, name, albedo)) continue;
        const auto t1 = std::chrono::steady_clock::now();
        const gp::Image relief = gp::relief_map(albedo);
        const auto t2 = std::chrono::steady_clock::now();
        if (relief.width == 0) continue;
        decode_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
        relief_ms += std::chrono::duration<double, std::milli>(t2 - t1).count();
        ++count;
        ++groups[group];
        bytes += relief.rgba.size() * 4 / 3;
        std::printf("  %c %-40s %4ux%-4u -> %ux%u\n", group, name.c_str(), albedo.width, albedo.height, relief.width,
                    relief.height);
        if (!out.empty()) write_relief_sheet(albedo, relief, out + "/" + name + ".png");
    }
    std::printf("%zu relief maps (stone %zu, wood %zu, earth %zu), %.1f MB with mips; decode %.0f ms, relief %.0f ms\n",
                count, groups['S'], groups['W'], groups['E'], double(bytes) / 1048576.0, decode_ms, relief_ms);
    return 0;
}

struct HeroCommand {
    std::string verb;
    float value = 0;
    float extra[3] = {};
    int numbers = 0;
};

std::vector<HeroCommand> parse_hero_script(const std::string& script) {
    std::vector<HeroCommand> commands;
    size_t start = 0;
    while (start <= script.size()) {
        size_t end = script.find(';', start);
        if (end == std::string::npos) end = script.size();
        std::string part = script.substr(start, end - start);
        start = end + 1;
        char verb[32] = {};
        float value = 0;
        float extra[3] = {};
        const int read = std::sscanf(part.c_str(), "%31s %f %f %f %f", verb, &value, &extra[0], &extra[1], &extra[2]);
        if (read >= 1) {
            HeroCommand command;
            command.verb = verb;
            command.value = read >= 2 ? value : 0.0f;
            for (int i = 0; i < 3; ++i) command.extra[i] = extra[i];
            command.numbers = read >= 1 ? read - 1 : 0;
            commands.push_back(std::move(command));
        }
        if (end == script.size()) break;
    }
    return commands;
}

int cmd_hero(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file, float seconds,
             const std::string& script_text) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    auto script = std::make_shared<gp::DaedalusScript>();
    if (!file || !script->load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(*script);
    gp::Population population;
    gp::populate_world(vm, world_file, population, dir_options(game_dir));
    if (population.hero == gp::kNoHero) {
        std::fprintf(stderr, "error: no hero in %s\n", world_file.c_str());
        return 1;
    }
    gp::ActorScene scene;
    std::vector<size_t> actor_npcs;
    gp::place_npcs(population, world, vfs, 10 * 60, scene, nullptr, &actor_npcs);
    size_t hero_actor = scene.actors.size();
    for (size_t i = 0; i < actor_npcs.size(); ++i) {
        if (actor_npcs[i] == population.hero) hero_actor = i;
    }
    if (hero_actor >= scene.actors.size()) {
        std::fprintf(stderr, "error: hero has no actor\n");
        return 1;
    }
    const auto items = gp::item_vobs(population, world);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(world, vfs, items));
    auto light = std::make_shared<const gp::StaticLight>(world.mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    auto surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);
    gp::Actor& actor = scene.actors[hero_actor];
    gp::ActorAsset& asset = scene.assets[actor.asset];
    const gp::GuildMovement movement = population.movement_of(population.npcs[population.hero]);
    gp::HeroController hero(asset, vfs, movement, actor.scale);
    const gp::ActorHeroWorld ground(surface, std::shared_ptr<const gp::ActorScene>(&scene, [](const gp::ActorScene*) {}),
                                    hero_actor, hero.radius());
    float yaw = std::atan2(actor.transform.rotation[2], actor.transform.rotation[8]);
    if (const char* at = std::getenv("GP_HERO_AT")) {
        float x = 0, y = 0, z = 0, w = yaw;
        const int read = std::sscanf(at, "%f %f %f %f", &x, &y, &z, &w);
        if (read >= 3) {
            actor.transform.position = gp::Vec3{x, y, z};
            if (read >= 4) yaw = w * 3.14159265f / 180.0f;
        }
    }
    hero.place(actor, ground, yaw);
    std::printf("hero %s at %.0f %.0f %.0f yaw %.2f; step %.0f, jump low %.0f mid %.0f up %.0f, slide %.0f deg, fall "
                "down %.0f, turn %.0f deg/s, radius %.0f; loop speeds run %.0f walk %.0f sneak %.0f water %.0f cm/s\n",
                population.npcs[population.hero].name.c_str(), actor.transform.position.x, actor.transform.position.y,
                actor.transform.position.z, yaw, movement.step_height, movement.jump_low, movement.jump_mid,
                movement.jump_up, movement.slide_angle, movement.fall_down_height, movement.turn_speed, hero.radius(),
                hero.loop_speed(0), hero.loop_speed(1), hero.loop_speed(2), hero.loop_speed(3));
    std::printf("water knee %.0f chest %.0f, swim time %.0f, dive time %.0f s; swim %.0f cm/s, dive %.0f cm/s\n",
                movement.water_knee, movement.water_chest, movement.swim_time, movement.dive_time, hero.swim_speed(),
                hero.dive_speed());
    if (script_text == "drops") {
        const float dt = 1.0f / 60.0f;
        std::vector<float> heights{200, 300, 400, 450, 500, 600, 650, 700, 800, 1000, 1500};
        if (const char* list = std::getenv("GP_DROP_HEIGHTS")) {
            heights.clear();
            std::istringstream in(list);
            for (float h = 0; in >> h;) heights.push_back(h);
        }
        gp::DaedalusInstance* self = population.npcs[population.hero].script_instance;
        gp::Fighter fighter;
        if (self) {
            fighter.attribute[gp::AttrHitpoints] = vm.get_int(*self, "C_NPC.ATTRIBUTE", gp::AttrHitpoints);
            for (size_t i = 0; i < gp::kDamageIndexMax; ++i) {
                fighter.protection[i] = vm.get_int(*self, "C_NPC.PROTECTION", uint32_t(i));
            }
        }
        std::printf("FALLDOWN_HEIGHT %.0f, FALLDOWN_DAMAGE %.0f, hit points %d, fall protection %d\n",
                    movement.fall_down_height, movement.fall_down_damage, fighter.attribute[gp::AttrHitpoints],
                    fighter.protection[gp::DamageFall]);
        const gp::Vec3 base = actor.transform.position;
        for (const float height : heights) {
            gp::HeroController drop(asset, vfs, movement, actor.scale);
            actor.transform.position = base;
            drop.place(actor, ground, yaw);
            const float floor = actor.transform.position.y;
            actor.transform.position.y = floor + height;
            const uint32_t falls = drop.status().falls;
            std::string seen;
            uint32_t last = ~0u;
            for (int i = 0; i < int(6.0f / dt); ++i) {
                drop.update(actor, gp::HeroInput{}, ground, dt);
                if (actor.animation != last) {
                    last = actor.animation;
                    const std::string& name = asset.animations[actor.animation].name;
                    if (name.find("FALL") != std::string::npos) seen += (seen.empty() ? "" : " > ") + name;
                }
                if (drop.status().grounded && drop.status().state == gp::HeroState::Stand) break;
            }
            const float damage = drop.status().falls != falls ? drop.status().fall_damage : 0.0f;
            gp::Attack attack;
            attack.damage_type = 1 << gp::DamageFall;
            attack.damage[gp::DamageFall] = int32_t(damage);
            uint32_t random = 1;
            const gp::Hit hit = gp::resolve_hit(attack, fighter, random);
            const int32_t left = fighter.attribute[gp::AttrHitpoints] - hit.damage;
            std::printf("%6.0f cm: landed %5.0f, %s, damage %6.1f -> %3d after protection, hit points left %4d%s; %s\n",
                        height, drop.status().last_landing, drop.status().hard_landing ? "hard" : "soft", damage,
                        hit.damage, left, left <= 0 ? " (dead)" : "", seen.c_str());
        }
        return 0;
    }
    if (script_text == "ledges") {
        size_t counts[4] = {};
        size_t totals[4] = {};
        size_t tried = 0;
        for (const gp::Waypoint& waypoint : world.waypoints) {
            for (int k = 0; k < 8; ++k) {
                actor.transform.position = waypoint.position;
                hero.place(actor, ground, float(k) * 3.14159265f / 4.0f);
                const gp::HeroLedge ledge = hero.find_ledge(actor, ground);
                const int kind = int(ledge.kind);
                ++tried;
                ++totals[kind];
                if (kind == 0 || counts[kind] >= 4) continue;
                ++counts[kind];
                static const char* names[] = {"none", "low", "mid", "hang"};
                std::printf("%-4s %5.0f cm at %.0f cm: GP_HERO_AT=\"%.0f %.0f %.0f %d\" (%s)\n", names[kind], ledge.height,
                            ledge.distance, actor.transform.position.x, actor.transform.position.y + 50.0f,
                            actor.transform.position.z, k * 45, waypoint.name.c_str());
            }
        }
        std::printf("%zu starts: %zu low, %zu mid, %zu hang, %zu none\n", tried, totals[1], totals[2], totals[3],
                    totals[0]);
        return 0;
    }
    if (script_text == "slots") {
        gp::MobScene mobs;
        mobs.build(world, vfs);
        std::map<std::string, std::vector<float>> leans;
        for (const gp::MobSlot& slot : mobs.slots()) {
            const float lean = std::acos(std::clamp(slot.rotation[4], -1.0f, 1.0f)) * 57.2958f;
            const bool ladder = mobs.mobs()[slot.mob].kind == gp::MobKind::Ladder;
            leans[ladder ? "LADDER" : slot.scheme + (slot.distance ? "_DIST" : "")].push_back(lean);
        }
        for (auto& [scheme, values] : leans) {
            std::sort(values.begin(), values.end());
            std::printf("%-20s %4zu slots, lean median %.1f max %.1f deg, %zu over 2 deg\n", scheme.c_str(), values.size(),
                        values[values.size() / 2], values.back(),
                        size_t(std::count_if(values.begin(), values.end(), [](float v) { return v > 2.0f; })));
        }
        return 0;
    }
    if (script_text == "ladders") {
        const float dt = 1.0f / 60.0f;
        gp::MobScene mobs;
        gp::ItemCatalog catalog(vm);
        gp::Inventory bag;
        mobs.build(world, vfs);
        mobs.set_script(vm);
        mobs.set_actors(scene, vfs);
        mobs.set_catalog(catalog);
        mobs.set_ground(light);
        mobs.set_objects(objects);
        mobs.set_user(uint32_t(hero_actor), &bag, population.npcs[population.hero].script_instance);
        gp::Interaction interaction;
        interaction.set_world(std::shared_ptr<const gp::World>(&world, [](const gp::World*) {}));
        interaction.set_mobs(&mobs);
        interaction.set_hero(uint32_t(hero_actor));
        interaction.set_actors(&scene, &vfs);
        interaction.set_surface(surface);
        gp::FocusSetup setup;
        gp::read_focus_setup(vm, "FOCUS_NORMAL", setup);
        std::vector<gp::FocusCandidate> candidates;
        for (uint32_t v = 0; v < world.vobs.size(); ++v) {
            const gp::Vob& vob = world.vobs[v];
            if (vob.class_name.starts_with("oCItem")) candidates.push_back(gp::focus_candidate(vob, gp::FocusKind::Item, v));
            if (vob.class_name.starts_with("oCMob") && !vob.visual.empty() && interaction.takes_focus(v)) {
                candidates.push_back(gp::focus_candidate(vob, gp::FocusKind::Mob, v));
            }
        }
        const bool old_focus = std::getenv("GP_OLD_FOCUS") != nullptr;
        const gp::FocusSight sight = [&](const gp::Vec3& from, const gp::Vec3& to, const gp::FocusCandidate& candidate) {
            if (light->segment_hits(from, to)) return false;
            return candidate.box ? !objects->segment_hits(from, to) : !objects->segment_hits_except(from, to, candidate.index);
        };
        if (old_focus) {
            for (gp::FocusCandidate& candidate : candidates) candidate.box = false;
        }
        auto aimed = [&](const gp::Vec3& at, float yaw, uint32_t vob) {
            const gp::FocusPick pick = gp::pick_focus(setup, gp::Vec3{at.x, at.y + 100.0f, at.z},
                                                      gp::Vec3{std::sin(yaw), 0, std::cos(yaw)}, candidates, sight);
            return pick.kind == gp::FocusKind::Mob && pick.index == vob;
        };
        size_t focus_tried[2] = {};
        size_t focus_hit[2] = {};
        size_t climbed[2] = {};
        size_t climbs[2] = {};
        for (uint32_t m = 0; m < mobs.mobs().size(); ++m) {
            const gp::Mob& mob = mobs.mobs()[m];
            if (mob.kind != gp::MobKind::Ladder || mob.slots.size() < 2) continue;
            uint32_t ends[2] = {mob.slots[0], mob.slots[1]};
            if (mobs.slots()[ends[0]].position.y > mobs.slots()[ends[1]].position.y) std::swap(ends[0], ends[1]);
            std::printf("%s (%.0f %.0f %.0f):", mob.visual.c_str(), mob.position.x, mob.position.y, mob.position.z);
            for (int e = 0; e < 2; ++e) {
                const gp::MobSlot& slot = mobs.slots()[ends[e]];
                const gp::Vec3 middle = mob.bbox.center();
                int hit = 0;
                int tried = 0;
                gp::Vec3 start = slot.position;
                float start_yaw = slot.yaw;
                bool started = false;
                for (const float distance : {60.0f, 100.0f, 160.0f, 230.0f}) {
                    for (int k = 0; k < 16; ++k) {
                        const float angle = float(k) * 3.14159265f / 8.0f;
                        const gp::Vec3 at{slot.position.x + std::sin(angle) * distance, slot.position.y,
                                          slot.position.z + std::cos(angle) * distance};
                        float h = 0;
                        gp::Vec3 n{0, 1, 0};
                        if (!ground.ground(gp::Vec3{at.x, at.y + 60.0f, at.z}, 180.0f, h, n) || n.y < 0.8f) continue;
                        const gp::Vec3 feet{at.x, h, at.z};
                        const gp::Vec3 chest{feet.x, feet.y + 100.0f, feet.z};
                        if (ground.blocked(chest, gp::Vec3{feet.x, feet.y + 10.0f, feet.z})) continue;
                        if (ground.blocked(chest, gp::Vec3{feet.x + (slot.position.x - feet.x) * 0.95f, chest.y,
                                                           feet.z + (slot.position.z - feet.z) * 0.95f})) {
                            continue;
                        }
                        const float yaw = std::atan2(middle.x - feet.x, middle.z - feet.z);
                        ++tried;
                        const bool seen = aimed(feet, yaw, uint32_t(mob.vob));
                        hit += seen;
                        if (!started && seen && distance <= 100.0f) {
                            start = feet;
                            start_yaw = yaw;
                            started = true;
                        }
                    }
                }
                focus_tried[e] += size_t(tried);
                focus_hit[e] += size_t(hit);
                std::printf(" %s focus %d/%d", e == 0 ? "bottom" : "top", hit, tried);
                if (!started) continue;
                ++climbs[e];
                actor.transform.position = start;
                hero.place(actor, ground, start_yaw);
                actor.transform.position = start;
                interaction.set_user_position(start);
                gp::ActionTarget target;
                target.kind = gp::ActionKind::Use;
                target.mob = int32_t(m);
                const gp::MobUseResult result = interaction.use(target);
                if (result != gp::MobUseResult::Ok) {
                    std::printf(" (%s)", gp::mob_result_name(result));
                    continue;
                }
                float jump = 0;
                float seconds_used = 0;
                gp::Vec3 last = actor.transform.position;
                while (mobs.busy(uint32_t(hero_actor)) && seconds_used < 60.0f) {
                    mobs.ladder_input(uint32_t(hero_actor), e == 0 ? 1 : -1, false);
                    mobs.update(dt);
                    const gp::Vec3& p = actor.transform.position;
                    if (mobs.busy(uint32_t(hero_actor))) {
                        jump = std::max(jump, std::sqrt((p.x - last.x) * (p.x - last.x) + (p.y - last.y) * (p.y - last.y) +
                                                        (p.z - last.z) * (p.z - last.z)));
                    }
                    last = p;
                    seconds_used += dt;
                }
                const float goal = mobs.slots()[ends[1 - e]].position.y;
                gp::Vec3 carried;
                if (interaction.take_exit_velocity(carried)) hero.carry(carried);
                hero.adopt_heading(actor);
                for (int i = 0; i < 90; ++i) hero.update(actor, gp::HeroInput{}, ground, dt);
                last = actor.transform.position;
                float h = 0;
                gp::Vec3 n{0, 1, 0};
                const bool floored = ground.ground(gp::Vec3{last.x, last.y + 60.0f, last.z}, 120.0f, h, n);
                const gp::Vec3& other = mobs.slots()[ends[1 - e]].position;
                float floor_there = 0;
                gp::Vec3 up_there{0, 1, 0};
                const bool landing = ground.ground(gp::Vec3{other.x, other.y + 20.0f, other.z}, 220.0f, floor_there, up_there);
                const bool arrived = floored && std::fabs(last.y - (landing ? floor_there : goal)) < (landing ? 60.0f : 130.0f);
                if (!arrived) {
                    std::printf(" NOT ARRIVED at %.0f %.0f %.0f %s, floored %d (%.0f), slot %.0f %.0f %.0f, floor under the slot %s %.0f,",
                                last.x, last.y, last.z, gp::hero_state_name(hero.status().state), int(floored), h, other.x, other.y,
                                other.z, landing ? "yes" : "no", floor_there);
                }
                climbed[e] += arrived;
                std::printf(" climb %.0f s, end %+.0f of the other slot%s, largest frame %.1f cm;", seconds_used, last.y - goal,
                            floored ? "" : " NO FLOOR", jump);
                if (!floored) {
                    const float yaw = mobs.slots()[ends[e]].yaw;
                    std::printf(" at (%.0f %.0f %.0f) yaw %.0f floors:", last.x, last.y, last.z, yaw * 57.2958f);
                    for (const float ahead : {-40.0f, -20.0f, 20.0f, 40.0f, 60.0f}) {
                        const gp::Vec3 q{last.x + std::sin(yaw) * ahead, last.y + 100.0f, last.z + std::cos(yaw) * ahead};
                        std::printf(" %+.0f:%s", ahead, ground.ground(q, 300.0f, h, n) ? std::to_string(int(h - last.y)).c_str() : "-");
                    }
                }
            }
            std::printf("\n");
        }
        std::printf("focus from the bottom %zu of %zu, from the top %zu of %zu; up %zu of %zu, down %zu of %zu\n", focus_hit[0],
                    focus_tried[0], focus_hit[1], focus_tried[1], climbed[0], climbs[0], climbed[1], climbs[1]);
        return 0;
    }
    if (script_text == "climbs") {
        const float dt = 1.0f / 60.0f;
        std::vector<std::pair<gp::Vec3, std::string>> centres;
        const char* near = std::getenv("GP_CLIMB_NEAR");
        float span = 400.0f;
        float pitch = 100.0f;
        if (const char* grid = std::getenv("GP_CLIMB_GRID")) std::sscanf(grid, "%f %f", &span, &pitch);
        for (const gp::Waypoint& waypoint : world.waypoints) {
            if (near && !waypoint.name.starts_with(near)) continue;
            centres.push_back({waypoint.position, waypoint.name});
        }
        struct Tally {
            size_t tried = 0;
            size_t up = 0;
            size_t back = 0;
            size_t under = 0;
            size_t lost = 0;
            size_t stuck = 0;
        };
        Tally tally[4];
        size_t starts = 0;
        size_t shown = 0;
        std::set<std::tuple<int, int, int>> seen;
        static const char* names[] = {"none", "low", "mid", "hang"};
        for (const auto& [centre, name] : centres) {
            for (float ox = -span; ox <= span; ox += pitch) {
                for (float oz = -span; oz <= span; oz += pitch) {
                    const float gx = std::round((centre.x + ox) / pitch) * pitch;
                    const float gz = std::round((centre.z + oz) / pitch) * pitch;
                    float y = centre.y + 1500.0f;
                    for (int floor = 0; floor < 4; ++floor) {
                        float h = 0;
                        gp::Vec3 n{0, 1, 0};
                        if (!ground.ground(gp::Vec3{gx, y, gz}, y - (centre.y - 600.0f), h, n)) break;
                        y = h - 50.0f;
                        if (n.y < 0.75f) continue;
                        if (!seen.insert({int(gx), int(gz), int(h / 20.0f)}).second) continue;
                        const gp::Vec3 at{gx, h + 1.0f, gz};
                        if (ground.blocked(gp::Vec3{at.x, at.y + 20.0f, at.z}, gp::Vec3{at.x, at.y + 190.0f, at.z})) continue;
                        ++starts;
                        for (int k = 0; k < 16; ++k) {
                            const float heading = float(k) * 3.14159265f / 8.0f;
                            gp::HeroController climber(asset, vfs, movement, actor.scale);
                            actor.transform.position = at;
                            climber.place(actor, ground, heading);
                            if (climber.status().state != gp::HeroState::Stand) break;
                            const gp::HeroLedge ledge = climber.find_ledge(actor, ground);
                            if (ledge.kind == gp::HeroLedgeKind::None) continue;
                            const int kind = int(ledge.kind);
                            ++tally[kind].tried;
                            const gp::Vec3 from = actor.transform.position;
                            gp::HeroInput input;
                            input.facing = heading;
                            float time = 0;
                            float rest = 0;
                            while (time < 7.0f && rest < 0.5f) {
                                input.jump = time == 0;
                                climber.update(actor, input, ground, dt);
                                time += dt;
                                const bool calm = climber.status().state == gp::HeroState::Stand;
                                rest = time > 0.5f && calm ? rest + dt : 0.0f;
                            }
                            const gp::Vec3 to = actor.transform.position;
                            float below = 0;
                            gp::Vec3 bn{0, 1, 0};
                            const bool floored = ground.ground(gp::Vec3{to.x, to.y + 60.0f, to.z}, 100000.0f, below, bn);
                            const gp::Vec3 start_eye{from.x, from.y + 100.0f, from.z};
                            const gp::Vec3 high{from.x, std::max(from.y + ledge.height, to.y) + 120.0f, from.z};
                            const gp::Vec3 end_eye{to.x, high.y, to.z};
                            const bool open = !ground.blocked(start_eye, high) && !ground.blocked(high, end_eye) &&
                                              !ground.blocked(end_eye, gp::Vec3{to.x, to.y + 100.0f, to.z});
                            const char* verdict = nullptr;
                            if (!floored || to.y < below - 100.0f) {
                                ++tally[kind].lost;
                                verdict = "lost under the world";
                            } else if (to.y > from.y + ledge.height - 70.0f && open) {
                                ++tally[kind].up;
                            } else if (std::fabs(to.y - from.y) < 70.0f && rest >= 0.5f &&
                                       std::hypot(to.x - from.x, to.z - from.z) < 150.0f) {
                                ++tally[kind].back;
                            } else if (to.y < from.y - 150.0f || !open) {
                                ++tally[kind].under;
                                verdict = to.y < from.y - 150.0f ? "fell" : "inside";
                            } else if (rest < 0.5f) {
                                ++tally[kind].stuck;
                                verdict = "never rested";
                            } else {
                                ++tally[kind].back;
                            }
                            if (verdict && shown < (std::getenv("GP_CLIMB_ALL") ? 1000 : 30)) {
                                ++shown;
                                std::printf("%s %s %.0f cm, end %+.0f (%.0f %.0f %.0f) %s, ledge (%.0f %.0f %.0f) onward (%.2f %.2f "
                                            "%.2f) space %.0f: GP_HERO_AT=\"%.0f %.0f %.0f %.1f\" (%s)\n",
                                            names[kind], verdict, ledge.height, to.y - from.y, to.x, to.y, to.z,
                                            gp::hero_state_name(climber.status().state), ledge.point.x, ledge.point.y,
                                            ledge.point.z, ledge.onward.x, ledge.onward.y, ledge.onward.z, ledge.space, from.x,
                                            from.y + 1.0f, from.z, heading * 57.2958f, name.c_str());
                            }
                        }
                    }
                }
            }
        }
        for (int kind = 1; kind < 4; ++kind) {
            const Tally& t = tally[kind];
            std::printf("%-4s %6zu climbs: %zu up, %zu back down, %zu under or inside, %zu lost, %zu never rested\n",
                        names[kind], t.tried, t.up, t.back, t.under, t.lost, t.stuck);
        }
        std::printf("%zu standing spots\n", starts);
        return 0;
    }
    if (script_text == "floors") {
        const float dt = 1.0f / 60.0f;
        size_t tried = 0;
        size_t through = 0;
        size_t shown = 0;
        size_t hanging = 0;
        size_t shown_hang = 0;
        std::vector<std::pair<gp::Vec3, std::string>> starts;
        if (const char* grid = std::getenv("GP_FLOOR_GRID")) {
            float cx = 0, cy = 0, cz = 0, span = 600, pitch = 100;
            std::sscanf(grid, "%f %f %f %f %f", &cx, &cy, &cz, &span, &pitch);
            for (float x = cx - span; x <= cx + span; x += pitch) {
                for (float z = cz - span; z <= cz + span; z += pitch) {
                    starts.push_back({gp::Vec3{x, cy, z}, "grid"});
                }
            }
        } else {
            for (size_t w = 0; w < world.waypoints.size(); w += 7) {
                starts.push_back({world.waypoints[w].position, world.waypoints[w].name});
            }
        }
        for (const auto& [start_position, start_name] : starts) {
            const gp::Waypoint waypoint{start_name, start_position, gp::Vec3{0, 0, 1}};
            for (int k = 0; k < 8; ++k) {
                const float heading = float(k) * 3.14159265f / 4.0f;
                actor.transform.position = waypoint.position;
                hero.place(actor, ground, heading);
                if (hero.status().state == gp::HeroState::Swim) continue;
                const gp::Vec3 from = actor.transform.position;
                if (ground.blocked(gp::Vec3{from.x, from.y + 20.0f, from.z},
                                   gp::Vec3{from.x, from.y + 170.0f, from.z})) {
                    continue;
                }
                gp::HeroInput walk;
                walk.move = gp::Vec2{std::sin(heading), std::cos(heading)};
                walk.facing = heading;
                for (int i = 0; i < int(0.3f / dt); ++i) hero.update(actor, walk, ground, dt);
                const gp::HeroState before = hero.status().state;
                const bool steady = before == gp::HeroState::Stand || before == gp::HeroState::Move ||
                                    before == gp::HeroState::Turn || before == gp::HeroState::Strafe;
                if (!steady || actor.transform.position.y < from.y - 40.0f) continue;
                const gp::Vec3 launch = actor.transform.position;
                for (int i = 0; i < int(0.9f / dt); ++i) {
                    walk.jump = i == 0;
                    hero.update(actor, walk, ground, dt);
                }
                ++tried;
                const gp::Vec3 to = actor.transform.position;
                if (hero.status().state == gp::HeroState::Hang) {
                    ++hanging;
                    if (shown_hang < 10) {
                        std::printf("hangs at %.0f cm  GP_HERO_AT=\"%.0f %.0f %.0f %d\"  (%s)\n", to.y - launch.y,
                                    from.x, from.y + 50.0f, from.z, int(heading * 57.2958f), waypoint.name.c_str());
                        ++shown_hang;
                    }
                }
                if (to.y > launch.y - 100.0f) continue;
                const gp::Vec3 head{to.x, to.y + 60.0f, to.z};
                const gp::Vec3 above{to.x, launch.y + 60.0f, to.z};
                if (!ground.blocked(head, above)) continue;
                ++through;
                if (shown < 25) {
                    std::printf("through the floor %.0f cm  GP_HERO_AT=\"%.0f %.0f %.0f %d\"  (%s)\n", launch.y - to.y,
                                from.x, from.y + 50.0f, from.z, int(heading * 57.2958f), waypoint.name.c_str());
                    ++shown;
                }
            }
        }
        std::printf("%zu of %zu jumps ended below a floor (%.2f%%), %zu ended hanging\n", through, tried,
                    tried ? 100.0 * double(through) / double(tried) : 0.0, hanging);
        return 0;
    }
    if (script_text == "inside") {
        const float dt = 1.0f / 60.0f;
        auto boxed = [&](const gp::Vec3& at) {
            int around = 0;
            for (int k = 0; k < 8; ++k) {
                const float angle = float(k) * 3.14159265f / 4.0f;
                const gp::Vec3 from{at.x, at.y + 90.0f, at.z};
                const gp::Vec3 to{from.x + std::sin(angle) * 60.0f, from.y, from.z + std::cos(angle) * 60.0f};
                if (objects->segment_hits(from, to)) ++around;
            }
            return around;
        };
        size_t tried = 0;
        size_t boxed_in = 0;
        size_t shown = 0;
        for (size_t w = 0; w < world.waypoints.size(); w += 7) {
            const gp::Waypoint& waypoint = world.waypoints[w];
            for (int k = 0; k < 8; ++k) {
                const float heading = float(k) * 3.14159265f / 4.0f;
                actor.transform.position = waypoint.position;
                hero.place(actor, ground, heading);
                if (hero.status().state == gp::HeroState::Swim) continue;
                if (boxed(actor.transform.position) >= 6) continue;
                const gp::Vec3 from = actor.transform.position;
                gp::HeroInput walk;
                walk.move = gp::Vec2{std::sin(heading), std::cos(heading)};
                walk.facing = heading;
                for (int i = 0; i < int(1.5f / dt); ++i) hero.update(actor, walk, ground, dt);
                ++tried;
                const int around = boxed(actor.transform.position);
                if (around < 6) continue;
                ++boxed_in;
                if (shown < 25) {
                    std::printf("boxed in %d/8  GP_HERO_AT=\"%.0f %.0f %.0f %d\"  (%s)\n", around, from.x,
                                from.y + 50.0f, from.z, int(heading * 57.2958f), waypoint.name.c_str());
                    ++shown;
                }
            }
        }
        std::printf("%zu of %zu starts ended boxed in by objects (%.2f%%)\n", boxed_in, tried,
                    tried ? 100.0 * double(boxed_in) / double(tried) : 0.0);
        return 0;
    }
    if (script_text == "stuck") {
        const float dt = 1.0f / 60.0f;
        size_t tried = 0;
        size_t stuck = 0;
        size_t shown = 0;
        for (size_t w = 0; w < world.waypoints.size(); w += 7) {
            const gp::Waypoint& waypoint = world.waypoints[w];
            for (int k = 0; k < 8; ++k) {
                const float heading = float(k) * 3.14159265f / 4.0f;
                actor.transform.position = waypoint.position;
                hero.place(actor, ground, heading);
                if (hero.status().state == gp::HeroState::Swim) continue;
                const gp::Vec3 from = actor.transform.position;
                gp::HeroInput walk;
                walk.move = gp::Vec2{std::sin(heading), std::cos(heading)};
                walk.facing = heading;
                for (int i = 0; i < int(1.2f / dt); ++i) hero.update(actor, walk, ground, dt);
                ++tried;
                const float moved = std::hypot(actor.transform.position.x - from.x, actor.transform.position.z - from.z);
                if (moved >= 20.0f) continue;
                ++stuck;
                if (shown < 20) {
                    std::printf("stuck %5.0f cm  GP_HERO_AT=\"%.0f %.0f %.0f %d\"  (%s)\n", moved, from.x, from.y + 50.0f,
                                from.z, int(heading * 57.2958f), waypoint.name.c_str());
                    ++shown;
                }
            }
        }
        std::printf("%zu of %zu starts moved less than 20 cm in 1.2 s (%.1f%%)\n", stuck, tried,
                    tried ? 100.0 * double(stuck) / double(tried) : 0.0);
        return 0;
    }
    const std::vector<HeroCommand> commands = parse_hero_script(script_text);
    const float dt = 1.0f / 60.0f;
    float facing = yaw;
    gp::HeroInput input;
    input.facing = facing;
    size_t next = 0;
    float command_left = 0;
    bool pending_jump = false;
    bool pending_dive = false;
    float look_target = 0;
    float spin = 0;
    bool moving = false;
    gp::MobScene mob_scene;
    gp::Interaction interaction;
    gp::ItemCatalog use_catalog(vm);
    gp::Inventory use_inventory;
    gp::ActionTarget use_target;
    bool mobs_ready = false;
    bool use_pending = false;
    bool use_done = false;
    float time_now = 0;
    auto use_now = [&]() {
        use_pending = false;
        interaction.set_user_position(actor.transform.position);
        const gp::Vec3 before = actor.transform.position;
        const gp::MobUseResult result = interaction.use(use_target);
        const gp::MobUse* use = mob_scene.use_of(uint32_t(hero_actor));
        std::printf("%6.2fs use -> %s", time_now, gp::mob_result_name(result));
        if (use && use->slot >= 0) {
            const gp::MobSlot& slot = mob_scene.slots()[size_t(use->slot)];
            const float yaw_deg = std::atan2(actor.transform.rotation[2], actor.transform.rotation[8]) * 57.2958f;
            std::printf(", slot %d %s%s, placed at %.0f %.0f %.0f yaw %.0f, snapped %.0f cm", use->slot,
                        slot.scheme.c_str(), slot.distance ? " (distance)" : "", use->place.x, use->place.y, use->place.z,
                        yaw_deg, std::hypot(use->place.x - before.x, use->place.z - before.z));
            use_done = true;
        }
        std::printf("\n");
    };
    auto apply = [&](const HeroCommand& c) {
        const float s = std::sin(facing), co = std::cos(facing);
        auto move = [&](float forward, float side) {
            input.move = gp::Vec2{forward * s + side * co, forward * co - side * s};
        };
        input.run = true;
        input.sneak = false;
        input.look = false;
        input.look_yaw = facing;
        input.surface = false;
        input.attack = false;
        input.attack_left = false;
        input.attack_right = false;
        input.parry = false;
        input.draw_melee = false;
        input.draw_ranged = false;
        if (c.verb == "run") {
            move(1, 0);
        } else if (c.verb == "walk") {
            move(1, 0);
            input.run = false;
        } else if (c.verb == "sneak") {
            move(1, 0);
            input.sneak = true;
        } else if (c.verb == "back") {
            move(-1, 0);
            input.look = true;
            input.run = false;
        } else if (c.verb == "hop") {
            move(-1, 0);
            input.look = true;
        } else if (c.verb == "left") {
            move(0, -1);
            input.look = true;
        } else if (c.verb == "right") {
            move(0, 1);
            input.look = true;
        } else if (c.verb == "look") {
            move(0, 0);
            input.look = true;
        } else if (c.verb == "stop" || c.verb == "wait") {
            move(0, 0);
        } else if (c.verb == "jump") {
            pending_jump = true;
            return c.value;
        } else if (c.verb == "dive") {
            pending_dive = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "swim") {
            move(1, 0);
        } else if (c.verb == "hover") {
            move(0, 0);
        } else if (c.verb == "surface") {
            input.surface = true;
            move(0, 0);
        } else if (c.verb == "sword") {
            hero.set_weapons(gp::WeaponMode::Melee1H, gp::WeaponMode::Bow);
            move(0, 0);
            return 0.0f;
        } else if (c.verb == "twohand") {
            hero.set_weapons(gp::WeaponMode::Melee2H, gp::WeaponMode::Bow);
            move(0, 0);
            return 0.0f;
        } else if (c.verb == "draw") {
            input.draw_melee = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "bow") {
            input.draw_ranged = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "attack") {
            input.attack = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "attackl") {
            input.attack_left = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "attackr") {
            input.attack_right = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "parry") {
            input.parry = true;
            move(0, 0);
            return c.value;
        } else if (c.verb == "use") {
            if (!mobs_ready) {
                mobs_ready = true;
                mob_scene.build(world, vfs);
                mob_scene.set_script(vm);
                mob_scene.set_actors(scene, vfs);
                mob_scene.set_catalog(use_catalog);
                mob_scene.set_user(uint32_t(hero_actor), &use_inventory, population.npcs[population.hero].script_instance);
                interaction.set_world(std::shared_ptr<const gp::World>(&world, [](const gp::World*) {}));
                interaction.set_mobs(&mob_scene);
                interaction.set_hero(uint32_t(hero_actor));
                interaction.set_actors(&scene, &vfs);
                interaction.set_surface(surface);
            }
            const gp::Vec3 point{c.value, c.extra[0], c.extra[1]};
            int32_t found = -1;
            float best = 1e9f;
            for (size_t m = 0; m < mob_scene.mobs().size(); ++m) {
                const gp::Mob& mob = mob_scene.mobs()[m];
                if (!mob.interactive) continue;
                const float d = std::hypot(mob.position.x - point.x, mob.position.z - point.z) +
                                std::fabs(mob.position.y - point.y) * 0.5f;
                if (d < best) {
                    best = d;
                    found = int32_t(m);
                }
            }
            move(0, 0);
            if (found < 0) return 0.0f;
            const gp::Mob& mob = mob_scene.mobs()[size_t(found)];
            if (!mob.use_with_item.empty()) {
                if (const gp::ItemDef* def = use_catalog.def(mob.use_with_item)) use_inventory.add(def->symbol, 1);
            }
            std::printf("mob %d %s %s at %.0f %.0f %.0f:", found, mob.visual.c_str(), mob.scheme.c_str(), mob.position.x,
                        mob.position.y, mob.position.z);
            for (uint32_t index : mob.slots) {
                const gp::MobSlot& slot = mob_scene.slots()[index];
                std::printf(" slot %u%s at %.0f %.0f %.0f yaw %.0f;", index, slot.distance ? " dist" : "", slot.position.x,
                            slot.position.y, slot.position.z, slot.yaw * 57.2958f);
            }
            std::printf("\n");
            use_target = gp::ActionTarget{};
            use_target.kind = gp::ActionKind::Use;
            use_target.mob = found;
            interaction.set_user_position(actor.transform.position);
            const gp::Approach way = interaction.approach(use_target);
            const gp::SlotChoice direct = interaction.choose_slot(uint32_t(found), true);
            std::printf("approach %s: slot %d goal %.0f %.0f %.0f stop %.0f%s; usable here: %s\n",
                        way.needed ? "needed" : "not needed", way.slot, way.goal.x, way.goal.y, way.goal.z, way.stop,
                        way.sight_needed ? " with sight" : "", gp::mob_result_name(direct.result));
            if (!way.needed) {
                use_now();
                return 0.0f;
            }
            gp::HeroWalk walk;
            walk.goal = way.goal;
            walk.sight = way.sight;
            walk.sight_needed = way.sight_needed;
            walk.stop_distance = way.stop;
            walk.run = std::hypot(way.goal.x - actor.transform.position.x, way.goal.z - actor.transform.position.z) > 400.0f;
            hero.walk_to(walk);
            use_pending = true;
            return 10.0f;
        } else if (c.verb == "goto") {
            gp::HeroWalk walk;
            walk.goal = gp::Vec3{c.value, c.extra[0], c.extra[1]};
            walk.stop_distance = 60.0f;
            if (c.numbers >= 4) {
                walk.face = true;
                walk.face_yaw = c.extra[2] * 3.14159265f / 180.0f;
            }
            hero.walk_to(walk);
            move(0, 0);
            return 10.0f;
        } else if (c.verb == "pitch") {
            look_target = c.value * 3.14159265f / 180.0f;
            return 0.0f;
        } else if (c.verb == "spin") {
            spin = c.value * 3.14159265f / 180.0f;
            return 0.0f;
        } else if (c.verb == "turn") {
            facing += c.value * 3.14159265f / 180.0f;
            return 0.0f;
        } else if (c.verb == "face") {
            facing = c.value * 3.14159265f / 180.0f;
            return 0.0f;
        }
        input.facing = facing;
        moving = std::hypot(input.move.x, input.move.y) > 0.01f;
        return c.value;
    };
    auto sfx = std::make_shared<gp::SfxTable>();
    sfx->load(game_dir, &error);
    gp::SoundWorld sound;
    gp::ActorSounds actor_sounds;
    sound.set_sfx(sfx);
    sound.set_ground_material([&light](const gp::Vec3& point) {
        return light->material_at(gp::Vec3{point.x, point.y + 30.0f, point.z}, 200.0f);
    });
    std::map<std::string, size_t> heard;

    gp::HeroState last_state = hero.status().state;
    uint32_t last_animation = actor.animation;
    float report = 0;
    const gp::Vec3 origin = actor.transform.position;
    float max_fall = 0;
    double distance = 0;
    float time = 0;
    std::string animations;
    auto print = [&](const char* tag) {
        const gp::HeroStatus& st = hero.status();
        const std::string& name = actor.animation < asset.animations.size() ? asset.animations[actor.animation].name : "?";
        char overlay[72] = "";
        if (actor.overlay >= 0 && size_t(actor.overlay) < asset.animations.size()) {
            std::snprintf(overlay, sizeof(overlay), " overlay %s %.2f w %.2f",
                          asset.animations[actor.overlay].name.c_str(), actor.overlay_time, actor.overlay_weight);
        }
        char water[64] = "";
        if (st.water_depth > 0) {
            std::snprintf(water, sizeof(water), " water %.0f deep, surface %.0f, under %.0f", st.water_depth,
                          st.water_surface, st.submerged);
        }
        std::printf("%6.2fs %-6s %-8s %-22s t %4.2f pos %8.1f %7.1f %8.1f yaw %6.1f speed %5.0f vy %6.0f %s fall %5.0f%s%s%s\n", time,
                    tag, gp::hero_state_name(st.state), name.c_str(), actor.animation_time, actor.transform.position.x,
                    actor.transform.position.y,
                    actor.transform.position.z, hero.yaw() * 57.2958f, hero.speed(), st.velocity.y,
                    st.grounded ? "ground" : "air   ", st.fall_height,
                    st.last_landing > 0 && std::string(tag) == "state" ? (" landed " + std::to_string(int(st.last_landing))).c_str() : "",
                    st.hard_landing && std::string(tag) == "state" ? " hard" : "", (std::string(water) + overlay).c_str());
    };
    print("start");
    const int steps = int(seconds / dt);
    for (int i = 0; i < steps; ++i) {
        while (command_left <= 0 && next < commands.size()) command_left += apply(commands[next++]);
        if (command_left <= 0 && next >= commands.size()) input.move = gp::Vec2{};
        input.jump = pending_jump;
        input.dive = pending_dive;
        pending_dive = false;
        const float look_step = 60.0f * 3.14159265f / 180.0f * dt;
        input.look_pitch += std::clamp(look_target - input.look_pitch, -look_step, look_step);
        pending_jump = false;
        if (spin != 0) {
            facing += spin * dt;
            input.facing = facing;
            input.look_yaw = facing;
            if (moving) input.move = gp::Vec2{std::sin(facing), std::cos(facing)};
        }
        const gp::Vec3 before = actor.transform.position;
        hero.update(actor, input, ground, dt);
        time += dt;
        time_now = time;
        command_left -= dt;
        distance += std::hypot(actor.transform.position.x - before.x, actor.transform.position.z - before.z);
        max_fall = std::max(max_fall, hero.status().fall_height);
        if (actor.animation != last_animation) {
            last_animation = actor.animation;
            const std::string& name = asset.animations[actor.animation].name;
            animations += (animations.empty() ? "" : " > ") + name;
        }
        if (hero.status().state != last_state) {
            last_state = hero.status().state;
            print("state");
            report = 0;
        }
        if (hero.status().attack_hit) {
            print("hit");
            report = 0;
        }
        if (hero.status().arrived) {
            print("arrived");
            report = 0;
            if (use_pending) use_now();
        }
        if (hero.status().stuck) {
            print("stuck");
            report = 0;
            if (use_pending) use_now();
        }
        if (use_done) break;
        sound.set_listener(actor.transform.position, gp::Vec3{0, 0, 1}, gp::Vec3{0, 1, 0});
        actor_sounds.update(scene, dt, sound);
        sound.update(dt, 12.0f);
        for (const gp::SoundCommand& command : sound.commands()) {
            if (command.kind == gp::SoundCommandKind::Start) heard[command.sfx]++;
        }
        report += dt;
        if (report >= 0.25f) {
            report = 0;
            print("");
        }
    }
    print("end");
    std::printf("sounds:");
    for (const auto& [sound_name, count] : heard) std::printf(" %s x%zu", sound_name.c_str(), count);
    std::printf("%s\n", heard.empty() ? " none" : "");
    std::printf("animations: %s\n", animations.c_str());
    std::printf("travelled %.0f cm, net %.0f cm, height change %.0f cm, max fall %.0f cm\n", distance,
                std::hypot(actor.transform.position.x - origin.x, actor.transform.position.z - origin.z),
                actor.transform.position.y - origin.y, max_fall);
    return 0;
}

int cmd_extract(const gp::Vfs& vfs, const std::string& name, const std::string& out_path) {
    const auto* file = vfs.find(name);
    if (!file) {
        std::fprintf(stderr, "error: %s not found\n", name.c_str());
        return 1;
    }
    const auto data = file->archive->data(*file->entry);
    std::FILE* out = std::fopen(out_path.c_str(), "wb");
    if (!out || std::fwrite(data.data(), 1, data.size(), out) != data.size()) {
        std::fprintf(stderr, "error: cannot write %s\n", out_path.c_str());
        if (out) std::fclose(out);
        return 1;
    }
    std::fclose(out);
    std::printf("%s: %zu bytes\n", file->entry->path.c_str(), data.size());
    return 0;
}

int cmd_world(const gp::Vfs& vfs, const std::string& name) {
    const auto data = vfs.read(name);
    if (data.empty()) {
        std::fprintf(stderr, "error: %s not found\n", name.c_str());
        return 1;
    }
    const auto t0 = std::chrono::steady_clock::now();
    gp::World world;
    std::string error;
    if (!gp::load_world(data, world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const auto t1 = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    const auto& mesh = world.mesh;
    std::printf("bsp version 0x%08X, mesh version %u, consumed %zu bytes\n", world.bsp_version, mesh.version,
                mesh.consumed_bytes);
    std::printf("bbox (%.0f %.0f %.0f) - (%.0f %.0f %.0f)\n", mesh.bbox_min.x, mesh.bbox_min.y, mesh.bbox_min.z,
                mesh.bbox_max.x, mesh.bbox_max.y, mesh.bbox_max.z);
    std::printf("materials %zu, vertices %zu, features %zu, polygons %zu\n", mesh.materials.size(),
                mesh.vertices.size(), mesh.features.size(), mesh.polygons.size());

    size_t portals = 0, ghosts = 0, lightmapped = 0, outdoor = 0, lods = 0, occluders = 0, sectors = 0;
    for (const auto& p : mesh.polygons) {
        portals += p.flags.portal != 0;
        ghosts += p.flags.ghost_occluder;
        lightmapped += p.lightmap >= 0;
        outdoor += p.flags.outdoor;
        lods += p.flags.lod;
        occluders += p.flags.occluder;
        sectors += p.flags.sector;
    }
    std::printf("portal polys %zu, ghost occluders %zu, lightmapped %zu, outdoor flag %zu\n", portals, ghosts,
                lightmapped, outdoor);
    std::printf("lod flag %zu, occluder flag %zu, sector flag %zu\n", lods, occluders, sectors);

    double light_sum[2][4] = {};
    size_t light_count[2] = {};
    uint8_t light_max[2] = {};
    for (const auto& p : mesh.polygons) {
        const int kind = p.lightmap >= 0 ? 1 : 0;
        for (uint32_t i = 0; i < p.index_count; ++i) {
            const uint32_t c = mesh.features[mesh.feature_indices[p.first_index + i]].light;
            const uint8_t channels[4] = {uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c), uint8_t(c >> 24)};
            for (int k = 0; k < 4; ++k) {
                light_sum[kind][k] += channels[k];
                light_max[kind] = std::max(light_max[kind], k < 3 ? channels[k] : uint8_t(0));
            }
            ++light_count[kind];
        }
    }
    for (int kind = 0; kind < 2; ++kind) {
        const double n = std::max<size_t>(light_count[kind], 1);
        std::printf("%s vertex light avg rgba %.0f %.0f %.0f %.0f, max rgb %u\n",
                    kind ? "lightmapped" : "vertex-lit ", light_sum[kind][0] / n, light_sum[kind][1] / n,
                    light_sum[kind][2] / n, light_sum[kind][3] / n, light_max[kind]);
    }
    std::printf("lightmaps %zu, lightmap textures %zu\n", mesh.lightmaps.size(), mesh.lightmap_images.size());
    {
        double sum = 0;
        size_t count = 0;
        size_t histogram[8] = {};
        for (const auto& image : mesh.lightmap_images) {
            for (size_t i = 0; i < image.rgba.size(); i += 4) {
                const int v = (image.rgba[i] + image.rgba[i + 1] + image.rgba[i + 2]) / 3;
                sum += v;
                ++histogram[v / 32];
                ++count;
            }
        }
        std::printf("lightmap texel avg %.0f; histogram /32:", count ? sum / count : 0.0);
        for (size_t bucket : histogram) std::printf(" %.0f%%", count ? 100.0 * bucket / count : 0.0);
        std::printf("\n");

        double used_sum = 0;
        size_t used_count = 0;
        size_t used_histogram[8] = {};
        for (const auto& p : mesh.polygons) {
            if (p.lightmap < 0) continue;
            const auto& lightmap = mesh.lightmaps[p.lightmap];
            const auto& image = mesh.lightmap_images[lightmap.texture];
            for (uint32_t i = 0; i < p.index_count; ++i) {
                const auto uv = lightmap.uv(mesh.vertices[mesh.vertex_indices[p.first_index + i]]);
                const int x = std::clamp(int(uv.x * image.width), 0, int(image.width) - 1);
                const int y = std::clamp(int(uv.y * image.height), 0, int(image.height) - 1);
                const uint8_t* t = &image.rgba[(size_t(y) * image.width + x) * 4];
                const int v = (t[0] + t[1] + t[2]) / 3;
                used_sum += v;
                ++used_histogram[v / 32];
                ++used_count;
            }
        }
        std::printf("lightmap at vertices avg %.0f; histogram /32:", used_count ? used_sum / used_count : 0.0);
        for (size_t bucket : used_histogram) {
            std::printf(" %.0f%%", used_count ? 100.0 * bucket / used_count : 0.0);
        }
        std::printf("\n");
    }

    std::map<std::string, size_t> missing;
    size_t textured = 0;
    for (const auto& material : mesh.materials) {
        if (material.texture.empty()) continue;
        ++textured;
        if (!vfs.find(gp::compiled_texture_name(material.texture))) ++missing[material.texture];
    }
    std::printf("materials with textures %zu, missing textures %zu\n", textured, missing.size());
    for (const auto& m : mesh.materials) {
        const bool frames = gp::to_upper_ascii(m.texture).find("_A0") != std::string::npos;
        if (m.texture_anim_map_mode == 0 && m.wave_mode == 0 && !frames && !m.environment_mapping) continue;
        std::printf("  animated %-34s tex %-28s fps %.2f map %u dir '%s' wave %u speed %u amp %.0f grid %.0f group %u alpha %u env %d %.2f color %02x%02x%02x%02x\n",
                    m.name.c_str(), m.texture.c_str(), m.texture_anim_fps, m.texture_anim_map_mode,
                    m.texture_anim_map_dir.c_str(), m.wave_mode, m.wave_speed, m.wave_max_amplitude, m.wave_grid_size,
                    static_cast<unsigned>(m.group), static_cast<unsigned>(m.alpha_function),
                    m.environment_mapping ? 1 : 0, m.environment_mapping_strength, m.color.r, m.color.g, m.color.b,
                    m.color.a);
    }
    for (const auto& [texture, count] : missing) {
        std::printf("  missing %s\n", texture.c_str());
    }
    std::map<std::string, size_t> visual_kinds;
    std::map<std::string, size_t> classes;
    for (const auto& vob : world.vobs) {
        ++classes[vob.class_name.substr(0, vob.class_name.find(':'))];
        const auto dot = vob.visual.rfind('.');
        ++visual_kinds[vob.visual.empty() ? "(none)" : gp::to_upper_ascii(vob.visual.substr(dot + 1))];
    }
    std::printf("vobs %zu; visuals:", world.vobs.size());
    for (const auto& [kind, count] : visual_kinds) std::printf(" %s=%zu", kind.c_str(), count);
    std::printf("\ntop classes:");
    std::vector<std::pair<size_t, std::string>> sorted_classes;
    for (const auto& [name, count] : classes) sorted_classes.emplace_back(count, name);
    std::sort(sorted_classes.rbegin(), sorted_classes.rend());
    for (size_t i = 0; i < std::min<size_t>(8, sorted_classes.size()); ++i) {
        std::printf(" %s=%zu", sorted_classes[i].second.c_str(), sorted_classes[i].first);
    }
    std::printf("\n");

    const auto t3 = std::chrono::steady_clock::now();
    const auto scene = gp::build_scene(world, vfs);
    const auto t4 = std::chrono::steady_clock::now();
    const auto& s = scene.stats;
    std::printf("scene: %zu instances (%zu models, %zu lit from world), %zu unique meshes, %zu missing, %zu skipped visuals\n",
                s.instances, s.model_instances, s.lit_instances, s.unique_meshes, s.missing_meshes, s.skipped_visuals);
    std::printf("world: %zu vertices, %zu triangles, %zu cells, %zu ranges; lightmapped vertices %zu, uv outside %zu\n",
                scene.world_vertices.size(), scene.world_indices.size() / 3, s.cells, s.world_ranges,
                s.lightmapped_vertices, s.lightmap_uv_outside);
    std::printf("assets: %zu vertices, %zu triangles, %zu ranges; materials %zu; build %.0f ms\n",
                scene.asset_vertices.size(), scene.asset_indices.size() / 3, scene.asset_ranges.size(),
                scene.materials.size(), ms(t3, t4));
    size_t instanced_triangles = 0;
    for (const auto& instance : scene.instances) {
        const auto& asset = scene.assets[instance.asset];
        for (uint32_t r = 0; r < asset.range_count; ++r) {
            instanced_triangles += scene.asset_ranges[asset.first_range + r].index_count / 3;
        }
    }
    std::printf("total triangles if everything drawn: %zu\n", scene.world_indices.size() / 3 + instanced_triangles);

    if (world.start.found) {
        std::printf("start (%.0f %.0f %.0f) forward (%.2f %.2f %.2f)\n", world.start.position.x,
                    world.start.position.y, world.start.position.z, world.start.forward.x, world.start.forward.y,
                    world.start.forward.z);
    } else {
        std::printf("start point not found\n");
    }
    std::printf("load %.0f ms\n", ms(t0, t1));
    return 0;
}

int cmd_terrain(const gp::Vfs& vfs, const std::string& name, size_t count, const std::string& shape) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const gp::SceneGeometry original = gp::build_scene(world, vfs);
    gp::SceneGeometry smoothed = original;
    gp::SmoothOptions options;
    options.boundary_edge = 200.0f;
    options.loop = shape != "pn";
    const auto t0 = std::chrono::steady_clock::now();
    const gp::SmoothStats stats = gp::smooth_world(smoothed, options);
    const gp::SettleStats settled = gp::settle_on_surface(original, smoothed, world);
    const double smooth_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("smoothing: %zu -> %zu world triangles in %.0f ms; %zu edges split, %zu over the %.0f cm limit, %zu kept hard, "
                "%zu flat under large objects; %zu crease edges rounded (%zu vertices, %zu support splits)\n",
                stats.triangles_before, stats.triangles_after, smooth_ms, stats.split_edges, stats.capped_edges,
                options.max_offset, stats.hard_edges, stats.covered_edges, stats.creased_edges, stats.fillet_vertices,
                stats.fillet_splits);
    std::printf("settled: %zu objects moved (largest %.0f cm; %zu rigid on terrain, %zu on uneven ground lowered to the lowest "
                "point), %zu vobs, %zu waypoints\n",
                settled.instances, settled.largest, settled.rigid, settled.uneven, settled.vobs, settled.waypoints);
    if (options.lod) {
        std::printf("lod: %zu coarse terrain triangles, %zu skirt edges, %zu lod vertices before welding\n", stats.lod_triangles,
                    stats.lod_skirts, smoothed.lod.vertices.size());
    }
    if (options.loop) {
        std::printf("loop limit: %zu vertices moved, %zu softly limited, largest move %.0f cm\n", stats.loop_vertices,
                    stats.loop_capped, stats.loop_max);
    }

    std::map<uint32_t, double> area;
    double natural_area = 0;
    double other_area = 0;
    for (const gp::DrawRange& range : original.world_ranges) {
        for (uint32_t i = range.first_index; i + 2 < range.first_index + range.index_count; i += 3) {
            const gp::GeometryVertex& a = original.world_vertices[original.world_indices[i]];
            const gp::GeometryVertex& b = original.world_vertices[original.world_indices[i + 1]];
            const gp::GeometryVertex& c = original.world_vertices[original.world_indices[i + 2]];
            if ((a.reserved & gp::kOutdoorVertex) == 0 || a.lightmap_layer != gp::kNoLightmap) continue;
            const float e1[3] = {b.position[0] - a.position[0], b.position[1] - a.position[1], b.position[2] - a.position[2]};
            const float e2[3] = {c.position[0] - a.position[0], c.position[1] - a.position[1], c.position[2] - a.position[2]};
            const float cx = e1[1] * e2[2] - e1[2] * e2[1];
            const float cy = e1[2] * e2[0] - e1[0] * e2[2];
            const float cz = e1[0] * e2[1] - e1[1] * e2[0];
            const double m2 = 0.5 * std::sqrt(double(cx) * cx + double(cy) * cy + double(cz) * cz) / 10000.0;
            area[range.material] += m2;
            (gp::natural_ground(original.materials[range.material]) ? natural_area : other_area) += m2;
        }
    }
    std::vector<std::pair<double, uint32_t>> other;
    size_t natural_materials = 0;
    for (const auto& [material, m2] : area) {
        if (gp::natural_ground(original.materials[material])) {
            ++natural_materials;
        } else {
            other.emplace_back(m2, material);
        }
    }
    std::sort(other.rbegin(), other.rend());
    std::printf("\noutdoor surface: terrain %.0f m2 in %zu materials, not terrain %.0f m2 in %zu materials\n", natural_area,
                natural_materials, other_area, other.size());
    std::printf("largest outdoor materials not treated as terrain:\n");
    for (size_t i = 0; i < other.size() && i < count; ++i) {
        const gp::Material& m = original.materials[other[i].second];
        std::printf("  %8.0f m2  %-40s %s\n", other[i].first, m.texture.c_str(), m.name.c_str());
    }

    const gp::SceneGround before(original);
    const gp::SceneGround after(smoothed);
    struct Gap {
        float worst = 0;
        uint32_t instance = 0;
        gp::SurfaceShift shift;
    };
    std::vector<Gap> gaps;
    size_t on_terrain = 0;
    size_t histogram[3] = {};
    const float limits[3] = {3.0f, 10.0f, 30.0f};
    for (uint32_t i = 0; i < smoothed.instances.size(); ++i) {
        const gp::MeshInstance& placed = original.instances[i];
        if (placed.wind_mode != 0 || gp::flexible_object(original.assets[placed.asset].name)) continue;
        gp::SurfaceShift shift = gp::footprint_shift(before, after, placed.bounds);
        if (shift.terrain == 0) continue;
        const float applied = smoothed.settle.instance_shift.empty() ? 0.0f : smoothed.settle.instance_shift[i];
        shift.min -= applied;
        shift.max -= applied;
        shift.mean -= applied;
        ++on_terrain;
        const float worst = std::max(std::fabs(shift.min), std::fabs(shift.max));
        for (int k = 0; k < 3; ++k) histogram[k] += worst > limits[k];
        if (worst > limits[0]) gaps.push_back(Gap{worst, i, shift});
    }
    std::sort(gaps.begin(), gaps.end(), [](const Gap& a, const Gap& b) { return a.worst > b.worst; });
    std::printf("\nrigid objects standing on terrain (plants follow their trunk): %zu of %zu; ground off their base after settling > 3 cm: %zu, > 10 cm: %zu, > 30 cm: %zu\n",
                on_terrain, smoothed.instances.size(), histogram[0], histogram[1], histogram[2]);
    std::printf("worst (negative = ground dropped, object hangs; positive = ground rose into it):\n");
    for (size_t i = 0; i < gaps.size() && i < count; ++i) {
        const gp::MeshInstance& instance = smoothed.instances[gaps[i].instance];
        const gp::Vec3 c = instance.bounds.center();
        std::printf("  %+6.0f..%+5.0f cm  %-34s (%.0f %.0f %.0f)  GP_CAMERA=\"%.0f %.0f %.0f 0 -0.25\"\n", gaps[i].shift.min,
                    gaps[i].shift.max, smoothed.assets[instance.asset].name.c_str(), c.x, instance.bounds.min.y, c.z, c.x,
                    instance.bounds.min.y + 250.0f, c.z - 700.0f);
    }

    size_t points = 0;
    size_t point_histogram[3] = {};
    float point_worst = 0;
    auto check = [&](const gp::Vec3& p) {
        float delta = 0;
        if (!gp::point_shift(before, after, p, 50.0f, 250.0f, delta)) return;
        ++points;
        for (int k = 0; k < 3; ++k) point_histogram[k] += std::fabs(delta) > limits[k];
        point_worst = std::max(point_worst, std::fabs(delta));
    };
    for (const gp::Waypoint& waypoint : world.waypoints) check(waypoint.position);
    for (const gp::Vob& vob : world.vobs) {
        if (vob.class_name.rfind("zCVobSpot", 0) == 0) check(vob.transform.position);
    }
    std::printf("\nwaypoints and freepoints on terrain: %zu; ground under them moved (they move with it) > 3 cm: %zu, "
                "> 10 cm: %zu, > 30 cm: %zu, largest %.0f cm\n",
                points, point_histogram[0], point_histogram[1], point_histogram[2], point_worst);
    return 0;
}

int cmd_sfx(const std::string& game_dir, const std::string& filter) {
    gp::SfxTable table;
    std::string error;
    if (!table.load(game_dir, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const std::string needle = gp::to_upper_ascii(filter);
    size_t shown = 0;
    size_t looping = 0;
    for (const gp::SfxDefinition& sfx : table.entries()) {
        if (sfx.loop) ++looping;
        if (!needle.empty() && sfx.name.find(needle) == std::string::npos) continue;
        std::printf("%-34s %-36s vol %.2f%s", sfx.name.c_str(), sfx.file.c_str(), double(sfx.volume),
                    sfx.loop ? " loop" : "");
        if (sfx.variant_count > 1) std::printf(" variants %u", sfx.variant_count);
        if (sfx.pitch_offset || sfx.pitch_variance) {
            std::printf(" pitch %d/%d", sfx.pitch_offset, sfx.pitch_variance);
        }
        if (!sfx.pfx.empty()) std::printf(" pfx %s", sfx.pfx.c_str());
        std::printf("\n");
        ++shown;
    }
    std::printf("%zu instances, %zu looping, %zu shown\n", table.size(), looping, shown);
    return 0;
}

int cmd_video(const std::string& game_dir, const std::string& filter) {
    const std::vector<std::string> files = gp::list_video_files(game_dir);
    if (files.empty()) {
        std::fprintf(stderr, "error: no Bink videos under %s\n", game_dir.c_str());
        return 1;
    }
    const std::string needle = gp::to_upper_ascii(filter);
    for (const std::string& path : files) {
        const std::string name = std::filesystem::path(path).filename().string();
        if (!needle.empty() && gp::to_upper_ascii(name).find(needle) == std::string::npos) continue;
        std::string error;
        const auto mapped = gp::MappedFile::open(path, &error);
        gp::BinkFile bink;
        if (!mapped || !bink.open(mapped->bytes(), &error)) {
            std::printf("%-28s error: %s\n", name.c_str(), error.c_str());
            continue;
        }
        const gp::BinkHeader& header = bink.header();
        size_t keyframes = 0;
        size_t video_bytes = 0;
        size_t samples = 0;
        bool broken = false;
        for (uint32_t i = 0; i < bink.frame_count(); ++i) {
            gp::BinkFrame frame;
            if (!bink.frame(i, frame, &error)) {
                broken = true;
                break;
            }
            keyframes += frame.keyframe ? 1 : 0;
            video_bytes += frame.video.size();
            if (!frame.audio.empty()) samples += frame.audio.front().samples;
        }
        std::printf("%-28s BIK%c %4ux%-4u %6.2f fps %5u frames %6.1f s %3zu key %7.1f MB video", name.c_str(),
                    header.revision, header.width, header.height,
                    double(header.rate_numerator) / double(header.rate_denominator), header.frames,
                    double(header.frames) * header.frame_seconds(), keyframes, double(video_bytes) / 1048576.0);
        for (const gp::BinkAudioTrack& track : header.audio) {
            std::printf(" | audio %u Hz %s %s", track.sample_rate, track.stereo() ? "stereo" : "mono",
                        track.dct() ? "DCT" : "RDFT");
        }
        if (!header.audio.empty()) std::printf(" %zu samples", samples);
        std::printf("%s\n", broken ? (" broken: " + error).c_str() : "");
    }
    return 0;
}

int cmd_video_decode(const std::string& game_dir, const std::string& name, uint32_t shot, const std::string& png) {
    const std::string path = gp::find_video_file(game_dir, name);
    std::string error;
    const auto mapped = path.empty() ? nullptr : gp::MappedFile::open(path, &error);
    gp::BinkFile bink;
    if (!mapped || !bink.open(mapped->bytes(), &error)) {
        std::fprintf(stderr, "error: %s %s\n", name.c_str(), error.c_str());
        return 1;
    }
    gp::BinkVideoDecoder video;
    if (!video.configure(bink.header(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::BinkAudioDecoder audio;
    const bool has_audio = !bink.header().audio.empty() && audio.configure(bink.header().audio.front(), &error);
    const auto started = std::chrono::steady_clock::now();
    std::vector<int16_t> pcm;
    std::vector<int16_t> all;
    double sum = 0;
    int peak = 0;
    uint32_t decoded = 0;
    for (uint32_t i = 0; i < bink.frame_count(); ++i) {
        gp::BinkFrame frame;
        if (!bink.frame(i, frame, &error) || !video.decode(frame.video, &error)) {
            std::printf("frame %u: %s\n", i, error.c_str());
            break;
        }
        ++decoded;
        if (has_audio && !frame.audio.empty() && !frame.audio.front().data.empty()) {
            if (!audio.decode(frame.audio.front().data, pcm, &error)) {
                std::printf("audio frame %u: %s\n", i, error.c_str());
                break;
            }
            for (int16_t v : pcm) {
                sum += double(v) * double(v);
                peak = std::max(peak, std::abs(int(v)));
            }
            all.insert(all.end(), pcm.begin(), pcm.end());
        }
        if (i == shot && !png.empty()) {
            const gp::BinkPicture& p = video.picture();
            std::vector<uint8_t> rgba(size_t(p.width) * p.height * 4);
            for (uint32_t y = 0; y < p.height; ++y) {
                for (uint32_t x = 0; x < p.width; ++x) {
                    const float l = (float(p.y[size_t(y) * p.width + x]) - 16.0f) * 1.164f;
                    const size_t c = size_t(y / 2) * ((p.width + 1) / 2) + x / 2;
                    const float cb = float(p.u[c]) - 128.0f;
                    const float cr = float(p.v[c]) - 128.0f;
                    uint8_t* out = rgba.data() + (size_t(y) * p.width + x) * 4;
                    out[0] = uint8_t(std::clamp(l + 1.596f * cr, 0.0f, 255.0f));
                    out[1] = uint8_t(std::clamp(l - 0.392f * cb - 0.813f * cr, 0.0f, 255.0f));
                    out[2] = uint8_t(std::clamp(l + 2.017f * cb, 0.0f, 255.0f));
                    out[3] = 255;
                }
            }
            write_png_rgba(png, p.width, p.height, rgba.data(), &error);
        }
    }
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    double jump = 0;
    size_t jumps = 0;
    for (size_t i = 2; i + 2 < all.size(); i += 2) {
        jump += std::abs(double(all[i]) - double(all[i - 2]));
        ++jumps;
    }
    std::printf("%s: %u/%u frames in %.2f s, audio %zu samples peak %d rms %.0f mean step %.1f\n", name.c_str(), decoded,
                bink.frame_count(), seconds, all.size(), peak, all.empty() ? 0.0 : std::sqrt(sum / double(all.size())),
                jumps ? jump / double(jumps) : 0.0);
    return 0;
}

int cmd_wav(const gp::Vfs& vfs, const std::string& name) {
    const auto data = vfs.read(name);
    if (data.empty()) {
        std::fprintf(stderr, "error: %s not found\n", name.c_str());
        return 1;
    }
    gp::AudioClip clip;
    std::string error;
    if (!gp::decode_wav(data, clip, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    int32_t peak = 0;
    double energy = 0;
    for (int16_t sample : clip.samples) {
        peak = std::max(peak, std::abs(int32_t(sample)));
        energy += double(sample) * double(sample);
    }
    const double rms = clip.samples.empty() ? 0 : std::sqrt(energy / double(clip.samples.size()));
    std::printf("%s: %zu bytes -> %u Hz, %u channel(s), %zu frames, %.3f s, peak %.3f, rms %.4f\n", name.c_str(),
                data.size(), clip.sample_rate, clip.channels, clip.frames(), double(clip.duration()),
                double(peak) / 32768.0, rms / 32768.0);
    return 0;
}

int cmd_sounds(const gp::Vfs& vfs, const std::string& game_dir, const std::string& name, const std::string& filter) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::SfxTable table;
    const bool have_table = table.load(game_dir, &error);
    if (!have_table) std::fprintf(stderr, "warning: %s\n", error.c_str());
    const std::vector<gp::SoundSource> sources = gp::collect_sound_sources(world.vobs);
    const std::string needle = gp::to_upper_ascii(filter);
    const char* modes[] = {"loop", "once", "random"};
    std::map<std::string, size_t> missing;
    size_t shown = 0;
    for (const gp::SoundSource& source : sources) {
        if (have_table) {
            for (const std::string* n : {&source.name, &source.name_night}) {
                if (n->empty() || table.find(*n) || vfs.find(*n + ".WAV")) continue;
                missing[*n]++;
            }
        }
        if (!needle.empty() && source.name.find(needle) == std::string::npos) continue;
        if (shown >= 40) continue;
        ++shown;
        std::printf("%-30s %-7s r %6.0f vol %.2f (%.0f %.0f %.0f)%s%s", source.name.c_str(),
                    modes[size_t(source.mode)], double(source.radius), double(source.volume),
                    double(source.position.x), double(source.position.y), double(source.position.z),
                    source.ambient_3d ? " 3d" : "", source.obstruction ? " obstruct" : "");
        if (source.mode == gp::SoundMode::Random) {
            std::printf(" delay %.0f+-%.0f", double(source.random_delay), double(source.random_delay_var));
        }
        if (source.daytime) {
            std::printf(" %.0f-%.0f h night \"%s\"", double(source.start_hour), double(source.end_hour),
                        source.name_night.c_str());
        }
        std::printf("\n");
    }
    size_t loops = 0;
    size_t daytime = 0;
    for (const gp::SoundSource& source : sources) {
        loops += source.mode == gp::SoundMode::Loop;
        daytime += source.daytime;
    }
    std::printf("%zu sound vobs (%zu looping, %zu with a daytime schedule)\n", sources.size(), loops, daytime);
    for (const auto& [name_, count] : missing) {
        std::printf("no SFX instance and no file: %s (%zu vobs)\n", name_.c_str(), count);
    }
    return 0;
}

int cmd_listen(const gp::Vfs& vfs, const std::string& game_dir, const std::string& name, const float* point,
               float hours) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(name), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto table = std::make_shared<gp::SfxTable>();
    if (!table->load(game_dir, &error)) std::fprintf(stderr, "warning: %s\n", error.c_str());
    gp::SoundWorld sound;
    sound.set_sfx(table);
    sound.set_sources(gp::collect_sound_sources(world.vobs));
    sound.set_listener(gp::Vec3{point[0], point[1], point[2]}, gp::Vec3{0, 0, 1}, gp::Vec3{0, 1, 0});
    for (int frame = 0; frame < 60; ++frame) sound.update(1.0f / 60.0f, hours);
    std::map<uint32_t, gp::SoundCommand> playing;
    for (const gp::SoundCommand& command : sound.commands()) {
        if (command.kind != gp::SoundCommandKind::Stop) playing[command.voice] = command;
    }
    std::vector<gp::SoundCommand> list;
    for (const auto& [voice, command] : playing) list.push_back(command);
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.gain > b.gain; });
    std::printf("listener (%.0f %.0f %.0f) at %.1f h\n", double(point[0]), double(point[1]), double(point[2]),
                double(hours));
    for (const gp::SoundCommand& command : list) {
        std::printf("  %-30s %-28s gain %.3f pan %+.2f%s\n", command.sfx.c_str(), command.file.c_str(),
                    double(command.gain), double(command.pan), command.loop ? " loop" : "");
    }
    const gp::SoundStats stats = sound.stats();
    std::printf("%zu sources, %zu audible, %zu voices, %zu taken from other sounds\n", stats.sources, stats.audible,
                stats.voices, stats.starved);
    return 0;
}

int cmd_drop(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file,
             const std::string& instance, const gp::Vec3& at) {
    auto world = std::make_shared<gp::World>();
    std::string error;
    if (!gp::load_world(vfs.read(world_file), *world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    auto script = std::make_shared<gp::DaedalusScript>();
    if (!file || !script->load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(*script);
    gp::Population population;
    gp::populate_world(vm, world_file, population, dir_options(game_dir));
    gp::ItemCatalog catalog(vm);
    const gp::ItemDef* def = catalog.def(gp::to_upper_ascii(instance));
    if (!def) {
        std::fprintf(stderr, "error: no item %s\n", instance.c_str());
        return 1;
    }
    const auto items = gp::item_vobs(population, *world);
    auto geometry = std::make_shared<const gp::SceneGeometry>(gp::build_scene(*world, vfs, items));
    auto light = std::make_shared<const gp::StaticLight>(world->mesh);
    auto objects = std::make_shared<const gp::StaticCollision>(geometry);
    auto surface = std::make_shared<const gp::StaticHeroWorld>(light, objects);

    const gp::Vec3 hand{at.x, at.y + 95.0f, at.z};
    float mesh_height = 0;
    uint32_t sample = 0;
    const bool mesh_hit = light->ground(hand, 2000.0f, mesh_height, sample);
    float ground_height = 0;
    gp::Vec3 normal{0, 1, 0};
    const bool ground_hit = surface->ground(hand, 2000.0f, ground_height, normal);
    std::printf("%s at %.0f %.0f %.0f: world mesh %s, with objects %s\n", def->instance.c_str(), at.x, at.y, at.z,
                mesh_hit ? std::to_string(int(mesh_height)).c_str() : "none",
                ground_hit ? std::to_string(int(ground_height)).c_str() : "none");

    gp::Inventory bag;
    bag.add(def->symbol, 1);
    gp::ActorScene meshes;
    gp::Interaction interaction;
    interaction.set_actors(&meshes, &vfs);
    interaction.set_world(world);
    interaction.set_catalog(&catalog);
    interaction.set_inventory(&bag);
    interaction.set_surface(surface);
    interaction.set_user_position(at);
    if (!interaction.drop(def->symbol)) {
        std::fprintf(stderr, "error: drop refused\n");
        return 1;
    }
    const float step = 1.0f / 60.0f;
    float time = 0;
    for (int frame = 0; frame < 600; ++frame) {
        if (!interaction.dropped().empty() && interaction.dropped().front().resting) break;
        interaction.update(step);
        time += step;
    }
    if (interaction.dropped().empty()) {
        std::fprintf(stderr, "error: nothing dropped\n");
        return 1;
    }
    const gp::DroppedItem& dropped = interaction.dropped().front();
    std::printf("landed %s at %.0f %.0f %.0f after %.2f s, bag now %d\n", dropped.resting ? "yes" : "no",
                dropped.position.x, dropped.position.y, dropped.position.z, time, bag.count(def->symbol));
    gp::FocusPick pick;
    pick.kind = gp::FocusKind::Item;
    pick.index = interaction.dropped_vob(0);
    const gp::ActionTarget target = interaction.resolve(pick);
    std::printf("focus %s %s\n", gp::action_kind_name(target.kind), target.name.c_str());
    gp::TakenItem taken;
    std::printf("take %s, bag %d, left %zu\n", interaction.take(target, &taken) ? "ok" : "failed",
                bag.count(def->symbol), interaction.dropped().size());
    return 0;
}

int cmd_mobs(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file,
             const std::string& filter, bool run) {
    gp::World world;
    std::string error;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, "GOTHIC.DAT"), &error);
    auto script = std::make_shared<gp::DaedalusScript>();
    if (!file || !script->load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::DaedalusVm vm(*script);
    gp::Population population;
    gp::populate_world(vm, world_file, population, dir_options(game_dir));
    gp::ItemCatalog catalog(vm);

    gp::MobScene mobs;
    mobs.build(world, vfs);
    mobs.set_script(vm);
    mobs.set_catalog(catalog);
    const float minutes = 10 * 60;
    mobs.set_routines(population.mob_routines);
    const size_t routed = mobs.update_routines(0, minutes);

    const std::string wanted = gp::to_upper_ascii(filter);
    auto matches = [&](const gp::Mob& mob) {
        if (wanted.empty()) return true;
        return mob.name.find(wanted) != std::string::npos || mob.scheme.find(wanted) != std::string::npos ||
               mob.visual.find(wanted) != std::string::npos || mob.focus_name.find(wanted) != std::string::npos ||
               gp::to_upper_ascii(mob.on_state_func).find(wanted) != std::string::npos;
    };

    std::map<std::string, size_t> kinds;
    std::map<std::string, size_t> schemes;
    std::map<std::string, size_t> bodies;
    std::map<std::string, size_t> missing_items;
    size_t locked = 0, with_key = 0, with_pick = 0, never_open = 0, with_contents = 0, with_condition = 0;
    size_t with_state_func = 0, with_trigger = 0, with_item = 0, rewind = 0, hard = 0, no_slots = 0, no_asset = 0;
    size_t owned = 0;
    size_t items_total = 0;
    for (const gp::Mob& mob : mobs.mobs()) {
        ++kinds[gp::mob_kind_name(mob.kind)];
        if (mob.interactive) ++schemes[mob.scheme];
        ++bodies[gp::mob_body_name(mob.body)];
        locked += mob.locked;
        with_key += !mob.key_instance.empty();
        with_pick += !mob.pick_lock_str.empty();
        never_open += mob.locked && mob.key_instance.empty() && mob.pick_lock_str.empty();
        with_contents += !mob.contains.empty();
        with_condition += !mob.condition_func.empty();
        with_state_func += !mob.on_state_func.empty();
        with_trigger += !mob.trigger_target.empty();
        with_item += !mob.use_with_item.empty();
        rewind += mob.rewind;
        hard += !mob.interruptable;
        owned += !mob.owner.empty() || !mob.owner_guild.empty();
        no_slots += mob.interactive && mob.slots.empty();
        no_asset += mob.asset < 0;
        for (const auto& [instance, count] : mob.contains) {
            items_total += size_t(count);
            if (!catalog.def(instance)) ++missing_items[instance];
        }
    }

    std::printf("%s: %zu mobs, %zu slots, %zu visual assets, %zu set by mob routines at %.0f:00\n",
                world_file.c_str(), mobs.mobs().size(), mobs.slots().size(), mobs.assets().size(), routed,
                double(minutes / 60));
    std::printf("kinds:");
    for (const auto& [name, count] : kinds) std::printf(" %s %zu", name.c_str(), count);
    std::printf("\nbody states:");
    for (const auto& [name, count] : bodies) std::printf(" %s %zu", name.c_str(), count);
    std::printf("\nlocked %zu (key %zu, picklock %zu, never open %zu), contents %zu mobs / %zu items, condition %zu, "
                "state func %zu, trigger %zu, use with item %zu, rewind %zu, not interruptable %zu\n",
                locked, with_key, with_pick, never_open, with_contents, items_total, with_condition, with_state_func,
                with_trigger, with_item, rewind, hard);
    std::printf("owned by an NPC or a guild: %zu\n", owned);
    if (no_slots || no_asset) std::printf("without ZS_POS slot %zu, without MDL/MDH %zu\n", no_slots, no_asset);
    if (!missing_items.empty()) {
        std::printf("unknown item instances:");
        size_t shown = 0;
        for (const auto& [instance, count] : missing_items) {
            if (shown++ >= 8) break;
            std::printf(" %s(%zu)", instance.c_str(), count);
        }
        std::printf("\n");
    }
    std::printf("schemes of interactive mobs:");
    std::vector<std::pair<size_t, std::string>> ordered;
    for (const auto& [name, count] : schemes) ordered.emplace_back(count, name);
    std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [count, name] : ordered) std::printf(" %s %zu", name.c_str(), count);
    std::printf("\n\n");

    struct NameRow {
        size_t total = 0;
        size_t named = 0;
        size_t silent = 0;
        size_t unresolved = 0;
        size_t without = 0;
        std::set<std::string> labels;
        std::set<std::string> missing;
    };
    std::map<std::string, NameRow> names;
    std::map<std::string, size_t> missing_all;
    size_t named_total = 0, silent_total = 0, unresolved_total = 0, without_total = 0;
    for (const gp::Mob& mob : mobs.mobs()) {
        NameRow& row = names[mob.scheme];
        ++row.total;
        switch (mob.label) {
            case gp::MobLabel::Named:
                ++row.named;
                ++named_total;
                if (row.labels.size() < 4) row.labels.insert(mob.display_name);
                break;
            case gp::MobLabel::Silent:
                ++row.silent;
                ++silent_total;
                break;
            case gp::MobLabel::Unresolved:
                ++row.unresolved;
                ++unresolved_total;
                row.missing.insert(mob.focus_name);
                ++missing_all[mob.focus_name];
                break;
            case gp::MobLabel::None:
                ++row.without;
                ++without_total;
                break;
        }
    }
    std::printf("focus labels: %zu named, %zu silent (the constant is an empty string), %zu without a focusName, "
                "%zu with a focusName no constant matches\n",
                named_total, silent_total, without_total, unresolved_total);
    std::printf("%-16s %5s %6s %6s %6s %6s  labels / missing constants\n", "scheme", "mobs", "named", "silent",
                "nofocus", "unres");
    for (const auto& [scheme, row] : names) {
        std::printf("%-16s %5zu %6zu %6zu %6zu %6zu ", scheme.c_str(), row.total, row.named, row.silent, row.without,
                    row.unresolved);
        for (const std::string& label : row.labels) std::printf(" \"%s\"", label.c_str());
        for (const std::string& miss : row.missing) std::printf(" !%s", miss.c_str());
        std::printf("\n");
    }
    if (!missing_all.empty()) {
        std::printf("focusName values no constant matches:");
        for (const auto& [name, count] : missing_all) std::printf(" %s(%zu)", name.c_str(), count);
        std::printf("\n");
    }
    std::printf("\n");

    const size_t limit = wanted.empty() ? 40 : 200;
    size_t listed = 0;
    for (size_t index = 0; index < mobs.mobs().size(); ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (!matches(mob)) continue;
        if (listed++ >= limit) continue;
        std::printf("%-10s %-24s %-32s %-16s", gp::mob_kind_name(mob.kind), mob.name.empty() ? "-" : mob.name.c_str(),
                    mob.visual.c_str(), mob.scheme.c_str());
        std::printf(" mob states %d", mob.mob_states);
        if (mob.state != 0) std::printf(" at S%d", mob.state);
        if (mob.locked) std::printf(" locked");
        if (!mob.key_instance.empty()) std::printf(" key=%s", mob.key_instance.c_str());
        if (!mob.pick_lock_str.empty()) std::printf(" pick=%s", mob.pick_lock_str.c_str());
        if (!mob.use_with_item.empty()) std::printf(" with=%s", mob.use_with_item.c_str());
        if (!mob.condition_func.empty()) std::printf(" cond=%s", mob.condition_func.c_str());
        if (!mob.on_state_func.empty()) std::printf(" func=%s", mob.on_state_func.c_str());
        if (!mob.trigger_target.empty()) std::printf(" trigger=%s", mob.trigger_target.c_str());
        if (!mob.owner.empty()) std::printf(" owner=%s", mob.owner.c_str());
        if (!mob.owner_guild.empty()) std::printf(" guild=%s", mob.owner_guild.c_str());
        if (mob.label == gp::MobLabel::Named) std::printf(" \"%s\"", mob.display_name.c_str());
        if (mob.label != gp::MobLabel::Named && !mob.focus_name.empty()) {
            std::printf(" label=%s(%s)", gp::mob_label_name(mob.label), mob.focus_name.c_str());
        }
        if (!mob.contains.empty()) {
            std::printf(" [");
            for (size_t i = 0; i < mob.contains.size(); ++i) {
                std::printf("%s%s:%d", i ? " " : "", mob.contains[i].first.c_str(), mob.contains[i].second);
            }
            std::printf("]");
        }
        std::printf(" (%.0f %.0f %.0f)", double(mob.position.x), double(mob.position.y), double(mob.position.z));
        for (uint32_t slot : mob.slots) {
            std::printf(" %s@%d", mobs.slots()[slot].scheme.c_str(), mobs.slots()[slot].node);
        }
        std::printf("\n");
    }
    if (listed > limit) std::printf("... %zu more\n", listed - limit);
    if (!run) return 0;

    size_t user_npc = population.hero;
    for (size_t i = 0; i < population.npcs.size() && user_npc == gp::kNoHero; ++i) {
        if (gp::to_upper_ascii(population.npcs[i].visual.model) == "HUMANS") user_npc = i;
    }
    if (user_npc == gp::kNoHero) {
        std::fprintf(stderr, "error: no human actor in %s\n", world_file.c_str());
        return 1;
    }
    if (population.hero == gp::kNoHero) {
        std::printf("no hero in %s, using %s as the user\n", world_file.c_str(),
                    population.npcs[user_npc].name.c_str());
    }
    const gp::NpcVisual& visual = population.npcs[user_npc].visual;
    const std::string body = visual.armor.empty() ? visual.body : visual.armor;
    gp::ActorScene scene;
    gp::ActorAsset asset;
    if (!gp::load_actor_asset(vfs, visual.model, body, visual.head, "", asset, &error, visual.attachments,
                              visual.overlays)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    scene.assets.push_back(std::move(asset));
    gp::Actor user_actor;
    user_actor.asset = 0;
    user_actor.scale = visual.scale;
    scene.assign_default_materials(user_actor);
    scene.actors.push_back(user_actor);
    const uint32_t hero = 0;
    gp::Inventory inventory;
    mobs.set_actors(scene, vfs);
    mobs.set_user(hero, &inventory, population.npcs[user_npc].script_instance);
    mobs.set_talent([](uint32_t, int32_t) { return 1; });
    std::vector<std::pair<std::string, bool>> triggers;
    mobs.set_trigger([&](size_t, const std::string& target, bool on, int32_t) { triggers.emplace_back(target, on); });
    mobs.resolve_states(scene.assets[scene.actors[hero].asset], vfs);

    std::map<std::string, int> scheme_states;
    size_t without_states = 0;
    for (const gp::Mob& mob : mobs.mobs()) {
        if (!mob.interactive) continue;
        if (mob.states <= 0) ++without_states;
        scheme_states[mob.scheme] = mob.states;
    }
    std::printf("\nstates on the hero per scheme:");
    for (const auto& [name, states] : scheme_states) std::printf(" %s=%d", name.c_str(), states);
    std::printf("\n%zu interactive mobs have no state animation on the hero\n", without_states);

    std::vector<gp::FocusCandidate> candidates;
    mobs.focus_candidates(candidates);
    std::map<std::string, size_t> skipped;
    for (const gp::Mob& mob : mobs.mobs()) {
        if (!mobs.takes_focus(mob)) ++skipped[mob.scheme];
    }
    std::printf("%zu of %zu mobs take focus; %zu stay out (no label and no state animation):", candidates.size(),
                mobs.mobs().size(), mobs.mobs().size() - candidates.size());
    for (const auto& [scheme, count] : skipped) std::printf(" %s %zu", scheme.c_str(), count);
    std::printf("\n");

    std::vector<uint32_t> picks;
    std::set<std::string> seen;
    for (size_t index = 0; index < mobs.mobs().size() && picks.size() < 14; ++index) {
        const gp::Mob& mob = mobs.mobs()[index];
        if (!mob.interactive || mob.states <= 0 || !matches(mob)) continue;
        if (wanted.empty()) {
            std::string key = mob.scheme;
            key += mob.locked ? "/locked" : "/open";
            key += mob.key_instance.empty() ? "" : "/key";
            key += mob.pick_lock_str.empty() ? "" : "/pick";
            key += mob.contains.empty() ? "" : "/items";
            key += mob.trigger_target.empty() ? "" : "/trigger";
            if (!seen.insert(key).second) continue;
        }
        picks.push_back(static_cast<uint32_t>(index));
    }

    const float dt = 1.0f / 60.0f;
    for (uint32_t index : picks) {
        mobs.clear_events();
        triggers.clear();
        inventory.clear();
        gp::Mob& mob = mobs.mobs()[index];
        mob.state = 0;
        mob.pick_progress = 0;
        mob.locked = world.vobs[mob.vob].mob->locked;
        std::printf("\n== %s ==\n", mobs.describe(index).c_str());
        if (mob.locked && !mob.key_instance.empty()) {
            if (const gp::ItemDef* def = catalog.def(mob.key_instance)) {
                inventory.add(def->symbol, 1);
                std::printf("   hero carries %s\n", mob.key_instance.c_str());
            }
        } else if (mob.locked && !mob.pick_lock_str.empty()) {
            if (const gp::ItemDef* def = catalog.def(mobs.lockpick_item())) {
                inventory.add(def->symbol, 10);
                std::printf("   hero carries 10 lockpicks; %s rule, a wrong move breaks one with %d%%\n",
                            mobs.lock_rule() == gp::MobLockRule::Gothic1 ? "Gothic 1" : "Gothic 2",
                            mobs.pick_break_chance(hero));
            }
        }
        if (!mob.use_with_item.empty()) {
            if (const gp::ItemDef* def = catalog.def(mob.use_with_item)) {
                inventory.add(def->symbol, 1);
                std::printf("   hero carries %s\n", mob.use_with_item.c_str());
            }
        }
        if (mob.slots.empty()) {
            std::printf("   no slot\n");
            continue;
        }
        const gp::MobSlot& slot = mobs.slots()[mob.slots.front()];
        scene.actors[hero].transform.position = slot.position;
        {
            std::string text;
            for (const gp::InventoryStack& stack : inventory.stacks()) {
                const gp::ItemDef* def = catalog.def(stack.item);
                text += " " + (def ? def->instance : std::string("?")) + ":" + std::to_string(stack.count);
            }
            std::printf("   hero inventory before:%s\n", text.empty() ? " (empty)" : text.c_str());
        }
        std::printf("   can_use: %s\n", gp::mob_result_name(mobs.can_use(index, hero)));
        const gp::MobUseResult started = mobs.begin_use(index, hero);
        if (started != gp::MobUseResult::Ok) {
            std::printf("   begin_use: %s\n", gp::mob_result_name(started));
            continue;
        }
        auto bag = [&]() {
            std::string text;
            for (const gp::InventoryStack& stack : inventory.stacks()) {
                const gp::ItemDef* def = catalog.def(stack.item);
                text += " " + (def ? def->instance : std::string("?")) + ":" + std::to_string(stack.count);
            }
            return text.empty() ? std::string(" (empty)") : text;
        };
        std::string last = "\x01";
        bool asked_leave = false;
        bool handled = false;
        size_t lines = 0;
        for (float time = 0; time < 60.0f && mobs.busy(hero); time += dt) {
            const gp::MobUse* use = mobs.use_of(hero);
            if (use->animation_name != last) {
                last = use->animation_name;
                if (lines++ < 48) {
                    std::printf("   %6.2fs %-7s %-34s %5.2fs  mob S%d %s\n", double(time),
                                gp::mob_stage_name(use->stage), last.empty() ? "(missing)" : last.c_str(),
                                double(use->length), mob.state, mob.locked ? "locked" : "");
                }
            }
            if (use->stage == gp::MobStage::Loop) {
                if (mob.locked) {
                    const bool right = !mob.pick_lock_str.empty() && mob.pick_lock_str[mob.pick_progress] == 'R';
                    const gp::MobUseResult result = mobs.pick_lock(hero, right);
                    std::printf("   %6.2fs pick %c -> %s (%s)\n", double(time), right ? 'R' : 'L',
                                mob.locked ? "still locked" : "unlocked", gp::mob_result_name(result));
                    if (result != gp::MobUseResult::Ok) break;
                    last = "\x01";
                } else if (!asked_leave && !handled && mobs.open_container(hero) >= 0) {
                    handled = true;
                    std::printf("   %6.2fs container screen open: %zu stacks\n", double(time), mob.contents.size());
                    if (!mob.contents.stacks().empty()) {
                        const int32_t first = mob.contents.stacks().front().item;
                        const gp::ItemDef* def = catalog.def(first);
                        const int32_t one = mobs.take_item(index, first, 1, inventory);
                        std::printf("   %6.2fs take one %s -> %d\n", double(time), def ? def->instance.c_str() : "?", one);
                        const int32_t back = mobs.put_item(index, first, 1, inventory);
                        std::printf("   %6.2fs put back %s -> %d\n", double(time), def ? def->instance.c_str() : "?", back);
                        const int32_t all = mobs.take_contents(index, inventory);
                        std::printf("   %6.2fs take all -> %d items\n", double(time), all);
                    }
                    std::printf("   %6.2fs close the container screen\n", double(time));
                    asked_leave = true;
                    mobs.leave(hero);
                } else if (!asked_leave && !handled && mobs.production_of(hero) != 0) {
                    handled = true;
                    const int32_t production = mobs.production_of(hero);
                    const int32_t sleep = vm.script().index_of("MOBSI_SLEEPABIT");
                    const bool sleeping = sleep >= 0 && !vm.script().symbols[size_t(sleep)].words.empty() &&
                                          vm.script().symbols[size_t(sleep)].words[0] == production;
                    if (sleeping && vm.script().index_of("PC_SLEEP") >= 0) {
                        std::printf("   %6.2fs sleep dialogue (PLAYER_MOBSI_PRODUCTION %d): choose PC_SLEEP(8)\n",
                                    double(time), production);
                        vm.push_int(8);
                        vm.call("PC_SLEEP");
                    } else if (vm.script().index_of("B_ENDPRODUCTIONDIALOG") >= 0) {
                        std::printf("   %6.2fs production dialogue (PLAYER_MOBSI_PRODUCTION %d): B_ENDPRODUCTIONDIALOG\n",
                                    double(time), production);
                        vm.call("B_ENDPRODUCTIONDIALOG");
                    }
                    last = "\x01";
                } else if (!asked_leave && mob.state == use->target && mobs.production_of(hero) == 0) {
                    if (mob.states > 2 && mob.state + 1 < mob.states) {
                        mobs.step(hero, 1);
                    } else {
                        asked_leave = true;
                        mobs.leave(hero);
                    }
                }
            }
            mobs.update(dt);
        }
        std::printf("   hero inventory after:%s\n", bag().c_str());
        for (const std::string& event : mobs.events()) std::printf("   . %s\n", event.c_str());
        std::printf("   final state S%d, locked %s, busy %s, script calls %zu\n", mob.state,
                    mob.locked ? "yes" : "no", mobs.busy(hero) ? "yes" : "no", mobs.script_calls());
        if (mobs.busy(hero)) mobs.leave(hero);
        for (int guard = 0; guard < 600 && mobs.busy(hero); ++guard) mobs.update(dt);
    }
    if (!vm.stubbed_calls().empty()) {
        std::printf("\nstubbed externals:");
        size_t shown = 0;
        for (const auto& [name, count] : vm.stubbed_calls()) {
            if (shown++ >= 12) break;
            std::printf(" %s(%zu)", name.c_str(), count);
        }
        std::printf("\n");
    }
    return 0;
}


bool write_wav(const std::string& path, const std::vector<float>& stereo, uint32_t rate) {
    std::vector<int16_t> samples(stereo.size());
    for (size_t i = 0; i < stereo.size(); ++i) {
        samples[i] = int16_t(std::lround(std::clamp(stereo[i], -1.0f, 1.0f) * 32767.0f));
    }
    const uint32_t bytes = uint32_t(samples.size() * 2);
    FILE* out = std::fopen(path.c_str(), "wb");
    if (!out) return false;
    const auto u32 = [&](uint32_t value) { std::fwrite(&value, 4, 1, out); };
    const auto u16 = [&](uint16_t value) { std::fwrite(&value, 2, 1, out); };
    std::fwrite("RIFF", 1, 4, out);
    u32(36 + bytes);
    std::fwrite("WAVEfmt ", 1, 8, out);
    u32(16);
    u16(1);
    u16(2);
    u32(rate);
    u32(rate * 4);
    u16(4);
    u16(16);
    std::fwrite("data", 1, 4, out);
    u32(bytes);
    std::fwrite(samples.data(), 1, bytes, out);
    std::fclose(out);
    return true;
}

int cmd_music_render(const std::string& game_dir, const std::string& theme_name, const std::string& out,
                     float seconds) {
    gp::MusicDirectory directory;
    std::string error;
    if (!directory.scan(game_dir, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::MusicThemes themes;
    if (!themes.load(game_dir, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::MusicTheme theme;
    if (const gp::MusicTheme* found = themes.find(theme_name)) {
        theme = *found;
    } else {
        theme.name = theme_name;
        theme.file = theme_name;
        if (directory.resolve(theme.file).empty()) theme.file += ".sgt";
    }
    const uint32_t rate = themes.settings().sample_rate;
    gp::DlsCache cache;
    gp::MusicPerformance performance;
    const auto t0 = std::chrono::steady_clock::now();
    if (!performance.load(directory, cache, theme, rate, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const double load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const gp::MusicStats loaded = performance.stats();
    std::printf("%s (%s): %zu notes %d..%d, %zu instruments, %zu collections, %.1f MB samples, %.1f s, load %.0f ms\n",
                theme.name.c_str(), theme.file.c_str(), loaded.notes, int(loaded.low_note), int(loaded.high_note),
                loaded.instruments, loaded.collections, double(loaded.sample_bytes) / 1048576.0,
                double(loaded.length), load_ms);
    const size_t frames = size_t(double(rate) * double(seconds));
    std::vector<float> buffer(frames * 2, 0.0f);
    const auto t1 = std::chrono::steady_clock::now();
    const size_t block = 1024;
    size_t voices = 0;
    for (size_t done = 0; done < frames; done += block) {
        const size_t count = std::min(block, frames - done);
        performance.render(buffer.data() + done * 2, count, 1.0f);
        voices = std::max(voices, performance.stats().voices);
    }
    const double render_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
    float peak = 0;
    double rms = 0;
    for (float value : buffer) {
        peak = std::max(peak, std::fabs(value));
        rms += double(value) * double(value);
    }
    rms = buffer.empty() ? 0 : std::sqrt(rms / double(buffer.size()));
    std::printf("rendered %.1f s at %u Hz in %.0f ms (%.1fx real time), peak %.3f, rms %.4f, up to %zu voices\n",
                double(seconds), rate, render_ms, double(seconds) * 1000.0 / std::max(render_ms, 0.001),
                double(peak), rms, voices);
    if (!out.empty() && !write_wav(out, buffer, rate)) {
        std::fprintf(stderr, "error: cannot write %s\n", out.c_str());
        return 1;
    }
    if (!out.empty()) std::printf("wrote %s\n", out.c_str());
    return 0;
}

int cmd_music(const gp::Vfs& vfs, const std::string& game_dir, const std::string& world_file, const float* point,
              float hours) {
    gp::MusicDirectory directory;
    std::string error;
    if (!directory.scan(game_dir, &error)) std::fprintf(stderr, "warning: %s\n", error.c_str());
    auto themes = std::make_shared<gp::MusicThemes>();
    if (!themes->load(game_dir, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    const gp::MusicSettings& settings = themes->settings();
    std::printf("%zu themes, %zu music files in %s\n", themes->size(), directory.size(), directory.root().c_str());
    std::printf("config: volume %.2f, %u Hz, %u channels, reverb %s\n", double(settings.volume),
                settings.sample_rate, settings.channels, settings.reverb ? "on" : "off");
    std::map<std::string, size_t> missing;
    for (const gp::MusicTheme& theme : themes->entries()) {
        if (!theme.file.empty() && directory.resolve(theme.file).empty()) missing[theme.file]++;
    }
    if (world_file.empty()) {
        size_t shown = 0;
        for (const gp::MusicTheme& theme : themes->entries()) {
            if (shown++ >= 40) break;
            std::printf("  %-16s %-20s vol %.2f%s reverb %.0f dB %.0f ms %s/%s\n", theme.name.c_str(),
                        theme.file.c_str(), double(theme.volume), theme.loop ? " loop" : "",
                        double(theme.reverb_mix), double(theme.reverb_time),
                        gp::music_transition_name(theme.transition),
                        theme.transition_time == gp::MusicTransitionTime::Measure
                            ? "measure"
                            : (theme.transition_time == gp::MusicTransitionTime::Beat ? "beat" : "immediate"));
        }
        if (themes->size() > shown) std::printf("  ... %zu more\n", themes->size() - shown);
    }
    for (const auto& [file, count] : missing) std::printf("missing segment %s (%zu themes)\n", file.c_str(), count);
    if (world_file.empty()) return 0;

    gp::World world;
    if (!gp::load_world(vfs.read(world_file), world, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    std::vector<gp::MusicZone> zones = gp::collect_music_zones(world.vobs);
    std::printf("%s: %zu music zones\n", world_file.c_str(), zones.size());
    std::map<std::string, size_t> by_prefix;
    for (const gp::MusicZone& zone : zones) by_prefix[zone.prefix]++;
    for (const auto& [prefix, count] : by_prefix) {
        std::printf("  %-6s %2zu zone%s", prefix.c_str(), count, count == 1 ? " " : "s");
        for (bool night : {false, true}) {
            for (gp::MusicSituation situation :
                 {gp::MusicSituation::Standard, gp::MusicSituation::Threat, gp::MusicSituation::Fight}) {
                const std::string name = gp::music_theme_name(prefix, night, situation);
                if (const gp::MusicTheme* theme = themes->find(name)) {
                    std::printf(" %s=%s", name.c_str() + prefix.size() + 1, theme->file.c_str());
                }
            }
        }
        std::printf("\n");
    }
    size_t shown = 0;
    for (const gp::MusicZone& zone : zones) {
        if (shown++ >= 12) break;
        std::printf("  %-22s prio %-3d vol %.2f reverb %.2f%s%s box (%.0f %.0f %.0f)-(%.0f %.0f %.0f)\n",
                    zone.name.c_str(), zone.priority, double(zone.volume_level), double(zone.reverb_level),
                    zone.ellipsoid ? " ellipsoid" : "", zone.enabled ? "" : " disabled", double(zone.box.min.x),
                    double(zone.box.min.y), double(zone.box.min.z), double(zone.box.max.x), double(zone.box.max.y),
                    double(zone.box.max.z));
    }
    if (zones.size() > shown) std::printf("  ... %zu more zones\n", zones.size() - shown);
    if (!point) return 0;

    gp::MusicPlayer player;
    player.set_themes(themes);
    player.set_directory(std::make_shared<gp::MusicDirectory>(directory));
    player.set_zones(zones);
    player.set_listener(gp::Vec3{point[0], point[1], point[2]});
    player.set_hours(hours);
    std::printf("at (%.0f %.0f %.0f) %.1f h (%s)\n", double(point[0]), double(point[1]), double(point[2]),
                double(hours), gp::music_is_night(hours) ? "night" : "day");
    for (gp::MusicSituation situation :
         {gp::MusicSituation::Standard, gp::MusicSituation::Threat, gp::MusicSituation::Fight}) {
        player.set_situation(situation);
        player.update(0.1f);
        gp::MusicTheme theme;
        const bool pending = player.take_pending(theme);
        const gp::MusicZone* zone = player.zone();
        std::printf("  %-9s zone %-22s theme %-16s %s\n", gp::music_situation_name(situation),
                    zone ? zone->name.c_str() : "-", player.wanted().c_str(),
                    pending ? theme.file.c_str() : "(already playing)");
        if (pending) {
            auto performance = std::make_unique<gp::MusicPerformance>();
            if (!performance->load(directory, player.cache(), theme, player.sample_rate(), &error)) {
                std::printf("    load failed: %s\n", error.c_str());
                player.submit(nullptr);
                continue;
            }
            const gp::MusicStats stats = performance->stats();
            std::printf("    %zu notes, %zu instruments, %.1f s, %.1f MB samples\n", stats.notes, stats.instruments,
                        double(stats.length), double(stats.sample_bytes) / 1048576.0);
            player.submit(std::move(performance));
        }
    }
    return 0;
}

int cmd_speech(const gp::Vfs& vfs, const std::string& game_dir, const std::string& npc_name,
               const std::string& info_name) {
    ScriptSession session;
    if (!open_script(game_dir, session)) return 1;
    gp::DaedalusVm& vm = *session.vm;
    const gp::DaedalusScript& script = session.script;
    gp::ItemCatalog catalog(vm);
    gp::OutputUnits units;
    std::string error;
    if (!gp::load_output_units(game_dir, units, &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    gp::Dialogue dialogue(vm, catalog, &units);
    for (const char* startup : {"STARTUP_GLOBAL", "INIT_GLOBAL"}) {
        if (script.index_of(startup) >= 0) vm.call(startup);
    }
    const int32_t hero_symbol = script.index_of("PC_HERO");
    if (hero_symbol >= 0) dialogue.set_hero(vm.init_instance(static_cast<uint32_t>(hero_symbol)));
    const int32_t npc_symbol = script.index_of(gp::to_upper_ascii(npc_name));
    if (npc_symbol < 0) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    gp::DaedalusInstance* npc = vm.instance_of(static_cast<uint32_t>(npc_symbol));
    if (!npc) npc = vm.init_instance(static_cast<uint32_t>(npc_symbol));
    std::vector<gp::DialogueTopic> topics = dialogue.topics(npc, true);
    for (const gp::DialogueTopic& topic : dialogue.topics(npc, false)) topics.push_back(topic);
    std::printf("%s: %zu topics, %zu output units\n", script.symbols[npc_symbol].name.c_str(), topics.size(),
                units.size());
    size_t lines = 0;
    size_t with_sound = 0;
    float total = 0;
    for (const gp::DialogueTopic& topic : topics) {
        if (!info_name.empty() && gp::to_upper_ascii(info_name) != gp::to_upper_ascii(topic.instance)) continue;
        dialogue.clear_events();
        dialogue.run(npc, topic.info);
        bool header = false;
        for (const gp::DialogueEvent& event : dialogue.events()) {
            if (event.kind != gp::DialogueEventKind::Line) continue;
            if (!header) {
                std::printf("%s (%s)\n", topic.instance.c_str(), topic.description.c_str());
                header = true;
            }
            ++lines;
            float seconds = 0;
            const std::string file = event.sound.empty() ? std::string() : gp::to_upper_ascii(event.sound);
            const bool found = !file.empty() && vfs.find(file) != nullptr;
            if (found && gp::wav_duration(vfs.read(file), seconds, &error)) {
                ++with_sound;
                total += seconds;
            } else if (!file.empty() && !found) {
                seconds = 0;
            }
            const std::string speaker = event.npc >= 0 ? script.symbols[size_t(event.npc)].name : std::string("?");
            std::printf("  %-14s %-28s %5.2f s (subtitle %4.1f s) %s\n", speaker.c_str(), file.c_str(),
                        double(seconds), double(gp::subtitle_seconds(seconds, event.text.size())),
                        event.text.c_str());
        }
    }
    std::printf("%zu lines, %zu with a clip, %.1f s of speech\n", lines, with_sound, double(total));
    return 0;
}
struct GameSession {
    ScriptSession script;
    std::unique_ptr<gp::ItemCatalog> catalog;
    gp::OutputUnits units;
    std::unique_ptr<gp::Dialogue> dialogue;
    std::unique_ptr<gp::Progression> progression;
    std::unique_ptr<gp::ItemActions> actions;
    gp::Journal journal;
    gp::DaedalusInstance* hero = nullptr;

    gp::DaedalusVm& vm() const { return *script.vm; }

    gp::DaedalusInstance* instance(const std::string& name) {
        const int32_t symbol = script.script.index_of(gp::to_upper_ascii(name));
        if (symbol < 0) return nullptr;
        gp::DaedalusInstance* found = script.vm->instance_of(static_cast<uint32_t>(symbol));
        return found ? found : script.vm->init_instance(static_cast<uint32_t>(symbol));
    }
};

bool open_game(const std::string& game_dir, GameSession& game, int chapter) {
    if (!open_script(game_dir, game.script)) return false;
    gp::DaedalusVm& vm = *game.script.vm;
    game.catalog = std::make_unique<gp::ItemCatalog>(vm);
    std::string error;
    const bool have_units = gp::load_output_units(game_dir, game.units, &error);
    if (!have_units) std::fprintf(stderr, "warning: %s\n", error.c_str());
    game.dialogue = std::make_unique<gp::Dialogue>(vm, *game.catalog, have_units ? &game.units : nullptr);
    game.actions = std::make_unique<gp::ItemActions>(vm, *game.catalog);
    game.progression = std::make_unique<gp::Progression>(vm, nullptr);
    game.progression->install();
    game.journal.install(vm);
    for (const char* startup : {"STARTUP_GLOBAL", "INIT_GLOBAL"}) {
        if (game.script.script.index_of(startup) >= 0) vm.call(startup);
    }
    game.hero = game.instance("PC_HERO");
    game.dialogue->set_hero(game.hero);
    game.progression->set_hero(game.hero);
    if (chapter > 0 && game.script.script.index_of("B_KAPITELWECHSEL") >= 0) {
        vm.push_int(chapter);
        vm.push_string("NEWWORLD.ZEN");
        vm.call("B_KAPITELWECHSEL");
        vm.truncate_stack(0);
    }
    return true;
}

size_t run_all_infos(GameSession& game, size_t limit) {
    size_t ran = 0;
    const gp::DaedalusScript& script = game.script.script;
    for (const gp::InfoDef& info : game.dialogue->infos()) {
        if (info.information < 0 || info.npc < 0) continue;
        gp::DaedalusInstance* npc = game.instance(script.symbols[info.npc].name);
        if (!npc) continue;
        game.journal.set_time(1 + static_cast<int>(ran / 48), static_cast<int>((ran / 2) % 24),
                              static_cast<int>((ran * 5) % 60));
        if (!game.dialogue->run(npc, info.symbol)) continue;
        ++ran;
        if (ran >= limit) break;
    }
    return ran;
}

void print_progression(const gp::Progression& progression) {
    std::printf("hero: level %d  exp %d/%d  learn points %d\n", progression.level(), progression.experience(),
                progression.experience_next(), progression.learn_points());
    std::printf("  attributes:");
    for (size_t i = 0; i < gp::kAttributes; ++i) {
        std::printf(" %s=%d", progression.attribute_name(i).c_str(), progression.attribute(i));
    }
    std::printf("\n  hit chance:");
    for (size_t i = 1; i < gp::kHitChances; ++i) std::printf(" %zu=%d", i, progression.hit_chance(i));
    std::printf("\n  talents:");
    const auto talents = static_cast<size_t>(progression.constants().talent_count);
    for (size_t i = 1; i < talents; ++i) {
        const int skill = progression.talent(i);
        const int value = progression.talent_value(i);
        if (skill || value) std::printf(" %s=%d/%d", progression.talent_name(i).c_str(), skill, value);
    }
    std::printf("\n");
    if (!progression.spells().empty()) std::printf("  spells learned: %zu\n", progression.spells().size());
}

int cmd_journal(const std::string& game_dir, size_t limit) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    const size_t ran = run_all_infos(game, limit);
    std::printf("%zu dialogues run, %zu journal topics, %zu entries\n", ran, game.journal.size(),
                game.journal.entry_count());
    for (bool mission : {true, false}) {
        for (gp::JournalStatus status : {gp::JournalStatus::Running, gp::JournalStatus::Success,
                                        gp::JournalStatus::Failed, gp::JournalStatus::Obsolete,
                                        gp::JournalStatus::Free}) {
            const auto topics = game.journal.by_status(status, mission);
            if (topics.empty()) continue;
            std::printf("%s / %s: %zu\n", mission ? "missions" : "notes", gp::journal_status_name(status),
                        topics.size());
            for (const gp::JournalTopic* topic : topics) {
                std::printf("  %s\n", topic->name.c_str());
                for (const gp::JournalEntry& entry : topic->entries) {
                    std::printf("    day %d %02d:%02d  %s\n", entry.day, entry.hour, entry.minute,
                                entry.text.c_str());
                }
            }
        }
    }
    print_progression(*game.progression);
    game.progression->clear_messages();
    const int before = game.progression->level();
    game.progression->give_experience(5000);
    std::printf("after 5000 experience: level %d -> %d, level up %s\n", before, game.progression->level(),
                game.progression->leveled_up() ? "yes" : "no");
    const gp::ProgressionConstants& c = game.progression->constants();
    std::printf("learn cost: strength %d, one-handed %d\n", game.progression->learn_cost_attribute(c.atr_strength),
                game.progression->learn_cost_talent(c.talent_1h, 1));
    game.progression->raise_attribute(c.atr_strength, 1);
    game.progression->raise_fight_talent(c.talent_1h, 5);
    std::printf("strength %d, one-handed %d%% (skill %d)\n", game.progression->attribute(size_t(c.atr_strength)),
                game.progression->hit_chance(size_t(c.talent_1h)),
                game.progression->talent(size_t(c.talent_1h)));
    std::printf("screen messages:");
    for (const std::string& message : game.progression->messages()) std::printf(" [%s]", message.c_str());
    std::printf("\nsounds:");
    for (const std::string& sound : game.progression->sounds()) std::printf(" %s", sound.c_str());
    std::printf("\nstubbed:");
    for (const auto& [name, count] : game.vm().stubbed_calls()) std::printf(" %s=%zu", name.c_str(), count);
    std::printf("\n");
    return 0;
}

int cmd_voice(const gp::Vfs& vfs, const std::string& game_dir, const std::string& npc_name,
              const std::string& info_name) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    gp::DaedalusInstance* npc = game.instance(npc_name);
    if (!npc) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    float clock = 0;
    size_t voices = 0;
    size_t silent = 0;
    auto duration = [&vfs](const std::string& file) {
        float seconds = 0;
        if (file.empty() || vfs.find(file) == nullptr) return seconds;
        gp::wav_duration(vfs.read(file), seconds, nullptr);
        return seconds;
    };
    session.set_speech(
        [&](const std::string& file) {
            if (file.empty()) {
                std::printf("%6.2f s  stop\n", double(clock));
                return;
            }
            const float seconds = duration(file);
            voices += seconds > 0;
            silent += seconds <= 0;
            std::printf("%6.2f s  play %-30s %5.2f s  %s\n", double(clock), file.c_str(), double(seconds),
                        session.state().line.text.c_str());
        },
        [&](const std::string& file, size_t length) { return gp::subtitle_seconds(duration(file), length); });

    if (!info_name.empty()) {
        const int32_t info = game.script.script.index_of(gp::to_upper_ascii(info_name));
        if (info < 0 || !game.dialogue->info(info)) {
            std::fprintf(stderr, "error: no info %s\n", info_name.c_str());
            return 1;
        }
        session.start(npc, npc_name);
        while (session.speaking()) session.advance();
        game.dialogue->set_known(info, false);
        game.dialogue->run(npc, info);
        session.start(npc, npc_name);
    } else {
        session.start(npc, npc_name);
    }
    if (!session.active()) {
        std::printf("no dialogue to play\n");
        return 0;
    }
    size_t guard = 0;
    while (session.speaking() && guard++ < 64) {
        const float hold = session.line_seconds();
        clock += hold > 0 ? hold : 1.0f;
        if (hold > 0) {
            session.tick(hold);
        } else {
            session.advance();
        }
    }
    std::printf("%6.2f s  end (%zu clips, %zu lines without one)\n", double(clock), voices, silent);
    if (!session.speech().empty()) std::printf("still speaking: %s\n", session.speech().c_str());
    return 0;
}

int cmd_react(const gp::Vfs& vfs, const std::string& game_dir, const std::string& filter) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    const gp::DaedalusScript& script = game.script.script;
    const std::string wanted = gp::to_upper_ascii(filter);
    gp::DialogueEvent spoken;
    game.dialogue->set_bark_sink([&](const gp::DialogueEvent& line) { spoken = line; });
    std::vector<std::string> functions;
    for (const gp::DaedalusSymbol& symbol : script.symbols) {
        if (symbol.type != gp::DaedalusType::Function || symbol.name.find('.') != std::string::npos) continue;
        const std::string name = gp::to_upper_ascii(symbol.name);
        if (!name.starts_with("PLAYER_")) continue;
        if (!wanted.empty() && name.find(wanted) == std::string::npos) continue;
        functions.push_back(symbol.name);
    }
    std::printf("%zu player reaction functions\n", functions.size());
    size_t voiced = 0;
    for (const std::string& name : functions) {
        spoken = gp::DialogueEvent{};
        game.progression->clear_messages();
        const bool ok = game.dialogue->say(game.hero, name);
        std::printf("%-38s %s\n", name.c_str(), ok ? "" : game.dialogue->last_error().c_str());
        for (const std::string& message : game.progression->messages()) {
            std::printf("    print   %s\n", message.c_str());
        }
        if (spoken.name.empty()) {
            std::printf("    no voice line\n");
            continue;
        }
        float seconds = 0;
        const bool found = vfs.find(spoken.sound) != nullptr;
        if (found) gp::wav_duration(vfs.read(spoken.sound), seconds, nullptr);
        voiced += seconds > 0;
        std::printf("    says    %-30s %5.2f s%s  %s\n", spoken.sound.c_str(), double(seconds),
                    found ? "" : " (missing)", spoken.text.c_str());
    }
    std::printf("%zu of %zu reactions have a clip\n", voiced, functions.size());
    return 0;
}

int cmd_trade(const std::string& game_dir, const std::string& npc_name) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    gp::DaedalusInstance* npc = game.instance(npc_name);
    if (!npc) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    gp::Trade trade(*game.catalog);
    const gp::DaedalusScript& script = game.script.script;
    std::printf("currency %s, value multiplier %.2f\n",
                trade.currency() >= 0 ? script.symbols[trade.currency()].name.c_str() : "none (barter)",
                double(trade.multiplier()));
    int32_t opened = -1;
    for (bool flagged : {true, false}) {
        for (const gp::InfoDef& info : game.dialogue->infos()) {
            if (info.npc != static_cast<int32_t>(npc->symbol) || info.information < 0) continue;
            if (flagged ? !info.trade : info.instance.find("TRADE") == std::string::npos) continue;
            game.dialogue->run(npc, info.symbol);
            opened = info.symbol;
            break;
        }
        if (opened >= 0) break;
    }
    std::printf("trade dialogue: %s\n", opened >= 0 ? script.symbols[opened].name.c_str() : "none found");
    gp::Inventory* stock = game.dialogue->inventory_of(npc);
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    if (!stock || !bag) return 1;
    if (trade.currency() >= 0) bag->add(trade.currency(), 1000);
    std::printf("%s offers %zu stacks worth %d\n", npc_name.c_str(), stock->size(), stock->value(*game.catalog));
    for (const gp::InventoryStack& item : stock->stacks()) {
        const gp::ItemDef* def = game.catalog->def(item.item);
        if (!def) continue;
        std::printf("  %-34s x%-5d buy %-6d sell %-6d %s\n", def->instance.c_str(), item.count,
                    trade.buy_price(item.item), trade.sell_price(item.item), def->name.c_str());
    }
    trade.begin(bag, stock);
    std::printf("hero gold %d\n", trade.gold(*bag));
    int32_t pick = -1;
    for (const gp::InventoryStack& item : stock->stacks()) {
        if (item.item == trade.currency()) continue;
        const int32_t price = trade.buy_price(item.item);
        if (price <= 0 || price > trade.gold(*bag)) continue;
        pick = item.item;
        break;
    }
    if (pick >= 0) {
        const gp::ItemDef* def = game.catalog->def(pick);
        const int32_t price = trade.buy_price(pick);
        const bool bought = trade.buy(pick);
        std::printf("buy %s for %d: %s, gold %d\n", def ? def->instance.c_str() : "?", price,
                    bought ? "ok" : trade.last_error().c_str(), trade.gold(*bag));
        if (bought) {
            const int32_t back = trade.sell_price(pick);
            const bool sold = trade.sell(pick);
            std::printf("sell it back for %d: %s, gold %d\n", back, sold ? "ok" : trade.last_error().c_str(),
                        trade.gold(*bag));
        }
    }
    const std::vector<gp::InventoryStack> carried = bag->stacks();
    for (const gp::InventoryStack& item : carried) {
        if (item.item == trade.currency()) continue;
        trade.offer(true, item.item, item.count);
    }
    std::printf("offering everything the hero carries: value %d, trader offer %d, balanced %s\n",
                trade.player_offer().value, trade.trader_offer().value, trade.balanced() ? "yes" : "no");
    trade.reset();
    trade.end();
    std::printf("stubbed:");
    for (const auto& [name, count] : game.vm().stubbed_calls()) std::printf(" %s=%zu", name.c_str(), count);
    std::printf("\n");
    return 0;
}


void print_session(const gp::UiDialogueSession& session) {
    const gp::UiDialogue& state = session.state();
    if (!session.active()) {
        std::printf("  [closed]\n");
        return;
    }
    if (session.trading()) {
        std::printf("  [trade with %s: %zu stacks of his]\n", session.trade().partner.c_str(),
                    session.trade().merchant.items.size());
        return;
    }
    if (state.mode == gp::UiDialogueMode::Line) {
        std::printf("  %s: %s\n", state.line.hero ? "hero" : state.line.speaker.c_str(), state.line.text.c_str());
        return;
    }
    for (size_t i = 0; i < state.topics.size(); ++i) {
        std::printf("  (%zu) %s%s%s\n", i, state.topics[i].text.c_str(), state.topics[i].choice ? "  [choice]" : "",
                    state.topics[i].end ? "  [end]" : "");
    }
}

int cmd_talk(const std::string& game_dir, const std::string& npc_name, const std::vector<int>& picks) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    gp::DaedalusInstance* npc = game.instance(npc_name);
    if (!npc) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    if (std::getenv("GP_TALK_THIEF")) {
        const int32_t talent = game.script.script.index_of("NPC_TALENT_PICKPOCKET");
        game.vm().push_instance(game.hero);
        game.vm().push_int(talent >= 0 ? game.script.script.symbols[talent].words[0] : 6);
        game.vm().push_int(1);
        game.vm().call("NPC_SETTALENTSKILL");
        game.vm().truncate_stack(0);
        game.vm().set_int(*game.hero, "C_NPC.ATTRIBUTE", 100, 5);
    }
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    std::printf("important infos available: %zu\n", game.dialogue->topics(npc, true).size());
    gp::UiDialogueSession session(*game.dialogue, *game.catalog);
    session.start(npc, "");
    size_t pick = 0;
    for (int step = 0; step < 400 && session.active(); ++step) {
        print_session(session);
        if (session.trading()) {
            session.close_trade();
            continue;
        }
        if (session.speaking()) {
            session.advance();
            continue;
        }
        if (pick >= picks.size()) break;
        const int chosen = picks[pick++];
        std::printf("> choose %d\n", chosen);
        if (!session.choose(size_t(std::max(chosen, 0)))) std::printf("  (%s)\n", session.last_error().c_str());
    }
    if (!session.active()) std::printf("  [closed]\n");
    if (bag) {
        std::printf("hero bag:");
        for (const gp::InventoryStack& stack : bag->stacks()) {
            const gp::ItemDef* def = game.catalog->def(stack.item);
            std::printf(" %s x%d", def ? def->instance.c_str() : "?", stack.count);
        }
        std::printf("\n");
    }
    return 0;
}

int cmd_steal(const std::string& game_dir, const std::string& npc_name, int talent_value) {
    GameSession game;
    if (!open_game(game_dir, game, 1)) return 1;
    gp::DaedalusInstance* npc = game.instance(npc_name);
    if (!npc) {
        std::fprintf(stderr, "error: no instance %s\n", npc_name.c_str());
        return 1;
    }
    gp::DaedalusVm& vm = game.vm();
    const gp::DaedalusScript& script = game.script.script;
    gp::Inventory* stock = game.dialogue->inventory_of(npc);
    gp::Inventory* bag = game.dialogue->inventory_of(game.hero);
    if (!stock || !bag) return 1;
    std::printf("%s: guild %d, hp %d, %zu stacks\n", npc_name.c_str(), vm.get_int(*npc, "C_NPC.GUILD", 0),
                vm.get_int(*npc, "C_NPC.ATTRIBUTE", 0), stock->size());
    for (const gp::InventoryStack& stack : stock->stacks()) {
        const gp::ItemDef* def = game.catalog->def(stack.item);
        if (!def) continue;
        const bool can = gp::stealable_item(*def, stock->is_equipped(stack.item));
        std::printf("  %-32s x%-4d %s%s\n", def->instance.c_str(), stack.count, can ? "stealable" : "kept",
                    stock->is_equipped(stack.item) ? " (equipped)" : "");
    }
    for (const gp::InfoDef& info : game.dialogue->infos()) {
        if (info.npc != int32_t(npc->symbol) || info.instance.find("PICKPOCKET") == std::string::npos) continue;
        std::printf("dialogue pickpocket: %s \"%s\"\n", info.instance.c_str(), info.description.c_str());
    }
    const int32_t talent = script.index_of("NPC_TALENT_PICKPOCKET") >= 0
                               ? script.symbols[script.index_of("NPC_TALENT_PICKPOCKET")].words[0]
                               : 6;
    vm.push_instance(game.hero);
    vm.push_int(talent);
    vm.push_int(talent_value);
    vm.call("NPC_SETTALENTVALUE");
    vm.truncate_stack(0);
    std::printf("hero pickpocket talent value %d (caught when rand()%%100 <= value)\n",
                game.progression->talent_value_of(game.hero, size_t(talent)));
    gp::FocusSetup focus;
    gp::read_focus_setup(vm, "FOCUS_NORMAL", focus);
    std::printf("focus npc range %.0f cm\n", double(focus.npc.range_far));
    gp::Pickpocket pickpocket(*game.catalog, *game.progression);
    struct Case {
        const char* name;
        gp::StealVictimState state;
    };
    const float near = 100.0f * 100.0f;
    const Case cases[] = {
        {"standing, not seeing the hero, 1 m", {false, 0, false, near}},
        {"walking (BS_WALK), 1 m", {false, 1, false, near}},
        {"sitting, sees the hero, 1 m", {false, 11, true, near}},
        {"standing, 10 m away", {false, 0, false, 1000.0f * 1000.0f}},
    };
    for (const Case& test : cases) {
        const gp::StealAttempt attempt = pickpocket.open(game.hero, npc, bag, stock, test.state, focus.npc.range_far);
        std::printf("%-40s %s%s%s%s%s, G_CANSTEAL %d\n", test.name, attempt.opened ? "opened" : "refused: ",
                    attempt.opened ? "" : gp::steal_refusal_name(attempt.refusal),
                    attempt.reaction.empty() ? "" : (" -> " + attempt.reaction).c_str(),
                    attempt.animation.empty() ? "" : " anim ", attempt.animation.c_str(), attempt.can_steal);
        if (!attempt.opened) continue;
        std::printf("  %zu stealable stacks\n", pickpocket.items().size());
        uint32_t seed = 12345;
        pickpocket.set_random([&seed]() {
            seed = seed * 1103515245u + 12345u;
            return int32_t((seed >> 16) & 0x7fff);
        });
        for (int tries = 0; tries < 8 && pickpocket.active() && !pickpocket.items().empty(); ++tries) {
            const int32_t item = pickpocket.items().front().item;
            const gp::ItemDef* def = game.catalog->def(item);
            const gp::StealResult result = pickpocket.take(item);
            std::printf("  take %s: %s\n", def ? def->instance.c_str() : "?",
                        result == gp::StealResult::Taken    ? "taken"
                        : result == gp::StealResult::Caught ? "caught"
                                                            : pickpocket.last_error().c_str());
        }
        pickpocket.close();
    }
    std::printf("hero bag now %zu stacks\n", bag->size());
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string command = argv[1];
    if (command == "disasm" && argc >= 4) return cmd_disasm(argv[2], argv[3], argc > 4);
    if (command == "calls" && argc >= 4) return cmd_calls(argv[2], argv[3]);
    if (command == "callers" && argc >= 4) return cmd_callers(argv[2], argv[3]);
    if (command == "externals" && argc >= 3) return cmd_externals(argv[2], std::vector<std::string>(argv + 3, argv + argc));
    if (command == "items") return cmd_items(argv[2], argc > 3 ? argv[3] : "");
    if (command == "infos" && argc >= 4) {
        std::vector<int> picks;
        for (int i = 5; i < argc; ++i) picks.push_back(std::atoi(argv[i]));
        return cmd_infos(argv[2], argv[3], argc > 4 ? argv[4] : "", picks);
    }
    if (command == "journal") {
        return cmd_journal(argv[2], argc > 3 ? static_cast<size_t>(std::atoi(argv[3])) : 400);
    }
    if (command == "trade" && argc >= 4) return cmd_trade(argv[2], argv[3]);
    if (command == "talk" && argc >= 4) {
        std::vector<int> picks;
        for (int i = 4; i < argc; ++i) picks.push_back(std::atoi(argv[i]));
        return cmd_talk(argv[2], argv[3], picks);
    }
    if (command == "steal" && argc >= 4) return cmd_steal(argv[2], argv[3], argc > 4 ? std::atoi(argv[4]) : 100);
    gp::Vfs vfs;
    if (!mount(vfs, argv[2])) return 1;
    if (command == "voice" && argc >= 4) return cmd_voice(vfs, argv[2], argv[3], argc > 4 ? argv[4] : "");
    if (command == "react") return cmd_react(vfs, argv[2], argc > 3 ? argv[3] : "");

    if (command == "ui" && argc >= 4) {
        std::vector<int> picks;
        for (int i = 5; i < argc; ++i) picks.push_back(std::atoi(argv[i]));
        return cmd_ui(argv[2], argv[3], argc > 4 ? argv[4] : "", picks);
    }
    if (command == "info") return cmd_info(vfs);
    if (command == "ls") return cmd_ls(vfs, argc > 3 ? argv[3] : "");
    if (command == "tex" && argc >= 5) {
        return cmd_tex(vfs, argv[3], argv[4], argc > 5 ? static_cast<uint32_t>(std::atoi(argv[5])) : 0);
    }
    if (command == "texcheck") return cmd_texcheck(vfs);
    if (command == "relief" && argc >= 4) return cmd_relief(vfs, argv[3], argc > 4 ? argv[4] : "");
    if (command == "hero" && argc >= 6) return cmd_hero(vfs, argv[2], argv[3], std::strtof(argv[4], nullptr), argv[5]);
    if (command == "extract" && argc >= 5) return cmd_extract(vfs, argv[3], argv[4]);
    if (command == "world" && argc >= 4) return cmd_world(vfs, argv[3]);
    if (command == "triggers" && argc >= 4) return cmd_triggers(vfs, argv[3], argc > 4 ? argv[4] : "");
    if (command == "vobs" && argc >= 4) {
        float area[3] = {};
        const bool near = argc >= 8;
        if (near) {
            for (int i = 0; i < 3; ++i) area[i] = std::strtof(argv[5 + i], nullptr);
        }
        return cmd_vobs(vfs, argv[3], argc > 4 ? argv[4] : "", near ? area : nullptr);
    }
    if (command == "model" && argc >= 5) return cmd_model(vfs, argv[3], argv[4]);
    if (command == "mesh" && argc >= 4) return cmd_mesh(vfs, argv[3]);
    if (command == "npcs" && argc >= 4) {
        return cmd_npcs(vfs, argv[2], argv[3], argc > 4 && std::string(argv[4]) == "smooth");
    }
    if (command == "camera") return cmd_camera(argv[2], argc > 3 ? argv[3] : "");
    if (command == "fight" && (argc < 4 || !std::string(argv[3]).ends_with(".ZEN"))) {
        return cmd_fight(argv[2], argc > 3 ? argv[3] : "");
    }
    if (command == "focus") return cmd_instances(compiled_script_path(argv[2]), "C_Focus", argc > 3 ? argv[3] : "");
    if (command == "tracks" && argc >= 3) return cmd_tracks(argv[2], argc > 3 ? argv[3] : "");
    if (command == "instances" && argc >= 4) {
        return cmd_instances(compiled_script_path(argv[2]), argv[3], argc > 4 ? argv[4] : "");
    }
    if (command == "trace" && argc >= 4) return cmd_trace(argv[2], argv[3]);
    if (command == "effects" && argc >= 4) return cmd_effects(vfs, argv[2], argv[3]);
    if (command == "duel" && argc >= 5) {
        return cmd_duel(vfs, argv[2], argv[3], argv[4], argc > 5 ? std::strtof(argv[5], nullptr) : 20.0f,
                        argc > 6 ? argv[6] : "fist");
    }
    if (command == "simulate" && argc >= 4) {
        return cmd_simulate(vfs, argv[2], argv[3], argc > 4 ? std::strtof(argv[4], nullptr) : 4.0f,
                            argc > 5 ? argv[5] : "");
    }
    if (command == "path" && argc >= 6) return cmd_path(vfs, argv[3], argv[4], argv[5]);
    if (command == "zones" && argc >= 4) {
        float point[3] = {};
        const bool has_point = argc >= 7;
        if (has_point) {
            for (int i = 0; i < 3; ++i) point[i] = std::strtof(argv[4 + i], nullptr);
        }
        return cmd_zones(vfs, argv[3], has_point ? point : nullptr);
    }
    if (command == "terrain" && argc >= 4) {
        return cmd_terrain(vfs, argv[3], argc > 4 ? size_t(std::max(1, std::atoi(argv[4]))) : 20, argc > 5 ? argv[5] : "loop");
    }
    if (command == "lod" && argc >= 4) {
        float point[3] = {};
        const bool has_point = argc >= 7;
        if (has_point) {
            for (int i = 0; i < 3; ++i) point[i] = std::strtof(argv[4 + i], nullptr);
        }
        return cmd_lod(vfs, argv[2], argv[3], has_point ? point : nullptr, argc > 7 ? std::strtof(argv[7], nullptr) : 1290.0f,
                       argc > 8 ? std::strtof(argv[8], nullptr) : 1.0f);
    }
    if (command == "polys" && argc >= 7) {
        return cmd_polys(vfs, argv[3], std::strtof(argv[4], nullptr), std::strtof(argv[5], nullptr),
                         std::strtof(argv[6], nullptr));
    }
    if (command == "sfx") return cmd_sfx(argv[2], argc > 3 ? argv[3] : "");
    if (command == "wav" && argc >= 4) return cmd_wav(vfs, argv[3]);
    if (command == "video" && argc >= 5 && std::string(argv[3]) == "decode") {
        return cmd_video_decode(argv[2], argv[4], argc > 5 ? uint32_t(std::atoi(argv[5])) : 0, argc > 6 ? argv[6] : "");
    }
    if (command == "video") return cmd_video(argv[2], argc > 3 ? argv[3] : "");
    if (command == "sounds" && argc >= 4) return cmd_sounds(vfs, argv[2], argv[3], argc > 4 ? argv[4] : "");
    if (command == "listen" && argc >= 7) {
        float point[3] = {};
        for (int i = 0; i < 3; ++i) point[i] = std::strtof(argv[4 + i], nullptr);
        return cmd_listen(vfs, argv[2], argv[3], point, argc > 7 ? std::strtof(argv[7], nullptr) : 12.0f);
    }
    if (command == "drop" && argc >= 8) {
        float point[3] = {};
        for (int i = 0; i < 3; ++i) point[i] = std::strtof(argv[5 + i], nullptr);
        return cmd_drop(vfs, argv[2], argv[3], argv[4], gp::Vec3{point[0], point[1], point[2]});
    }
    if (command == "mobs" && argc >= 4) {
        std::string filter = argc > 4 ? argv[4] : "";
        bool run = argc > 5 && std::string(argv[5]) == "use";
        if (filter == "use") {
            filter.clear();
            run = true;
        }
        return cmd_mobs(vfs, argv[2], argv[3], filter, run);
    }
    if (command == "music") {
        if (argc >= 5 && std::string(argv[4]).size() > 4 &&
            gp::to_upper_ascii(std::string(argv[4]).substr(std::string(argv[4]).size() - 4)) == ".WAV") {
            return cmd_music_render(argv[2], argv[3], argv[4], argc > 5 ? std::strtof(argv[5], nullptr) : 30.0f);
        }
        float point[3] = {};
        const bool has_point = argc >= 7;
        if (has_point) {
            for (int i = 0; i < 3; ++i) point[i] = std::strtof(argv[4 + i], nullptr);
        }
        return cmd_music(vfs, argv[2], argc > 3 ? argv[3] : "", has_point ? point : nullptr,
                         argc > 7 ? std::strtof(argv[7], nullptr) : 12.0f);
    }
    if (command == "speech" && argc >= 4) return cmd_speech(vfs, argv[2], argv[3], argc > 4 ? argv[4] : "");
    return usage();
}
