#include "test.h"

#include "gp/actor.h"
#include "gp/mesh_lod.h"
#include "gp/scene.h"
#include "gp/vfs.h"

#include <cmath>
#include <cstdlib>

namespace {

gp::ProtoMesh strip_mesh(uint32_t vertices) {
    gp::ProtoMesh mesh;
    mesh.version = gp::kProtoMeshVersionGothic2;
    mesh.progressive = true;
    gp::ProtoSubmesh sub;
    sub.material.texture = "STRIP.TGA";
    for (uint32_t v = 0; v < vertices; ++v) {
        mesh.positions.push_back(gp::Vec3{float(v) * 10.0f, float(v % 2) * 10.0f, 0.0f});
        sub.wedges.push_back(gp::ProtoWedge{gp::Vec3{0, 0, 1}, gp::Vec2{0, 0}, uint16_t(v)});
        sub.wedge_map.push_back(v == 0 ? uint16_t(0xFFFF) : uint16_t(v - 1));
    }
    for (uint32_t v = 2; v < vertices; ++v) sub.triangles.push_back({uint16_t(v - 2), uint16_t(v - 1), uint16_t(v)});
    for (uint32_t c = 0; c <= vertices; ++c) {
        sub.vertex_updates.push_back(gp::ProtoVertexUpdate{uint16_t(c >= 2 ? c - 2 : 0), uint16_t(c)});
    }
    mesh.submeshes.push_back(sub);
    return mesh;
}

gp::ProtoSubmesh collapse_submesh() {
    gp::ProtoSubmesh sub;
    for (uint16_t w = 0; w < 4; ++w) sub.wedges.push_back(gp::ProtoWedge{gp::Vec3{0, 0, 1}, gp::Vec2{0, 0}, w});
    sub.triangles = {{0, 1, 3}, {1, 2, 3}, {0, 3, 2}};
    sub.wedge_map = {0xFFFF, 0xFFFF, 0xFFFF, 2};
    sub.vertex_updates = {{0, 0}, {0, 1}, {0, 2}, {2, 3}, {3, 4}};
    return sub;
}

}

GP_TEST(lod_strength_modifier_follows_model_detail) {
    GP_CHECK(std::fabs(gp::lod_strength_modifier(1.0f) - 0.55f) < 1e-5f);
    GP_CHECK(std::fabs(gp::lod_strength_modifier(0.5f) - 0.85f) < 1e-5f);
    GP_CHECK(std::fabs(gp::lod_strength_modifier(0.0f) - 1.15f) < 1e-5f);
    GP_CHECK(gp::lod_strength_modifier(3.0f) == gp::lod_strength_modifier(1.0f));
}

GP_TEST(lod_fraction_matches_projected_radius) {
    gp::LodShape shape;
    shape.vertices = 99;
    shape.radius = 100.0f;
    const gp::LodView view{gp::Vec3{0, 0, 0}, 600.0f, 60.0f, 1.0f};
    const float distance = 2000.0f;
    const float expected = 600.0f * 100.0f /
                           (std::sqrt(distance * distance - 100.0f * 100.0f) * 100.0f * gp::kLodVertexScale * 60.0f) * 0.25f;
    const float fraction = gp::lod_vertex_fraction(shape, gp::Vec3{0, 0, distance}, view);
    GP_CHECK(std::fabs(fraction - expected) < 1e-4f * expected);
    GP_CHECK(gp::lod_vertex_fraction(shape, gp::Vec3{50, 0, 0}, view) == gp::kLodCloseFraction);
    shape.params.z_displace2 = distance * distance;
    GP_CHECK(gp::lod_vertex_fraction(shape, gp::Vec3{0, 0, distance}, view) == gp::kLodCloseFraction);
    GP_CHECK(gp::lod_vertex_fraction(gp::LodShape{}, gp::Vec3{0, 0, distance}, view) == 0.0f);
}

GP_TEST(lod_vertex_count_rounds_clamps_and_hides) {
    gp::LodShape shape;
    shape.vertices = 100;
    GP_CHECK(gp::lod_vertex_count(shape, 0.5f) == 50);
    GP_CHECK(gp::lod_vertex_count(shape, 2.0f) == 100);
    GP_CHECK(gp::lod_vertex_count(shape, 0.02f) == 0);
    GP_CHECK(gp::lod_vertex_count(shape, 0.035f) == 4);
    shape.params.min_vertices = 70;
    GP_CHECK(gp::lod_vertex_count(shape, 0.0f) == 70);
    shape.params.min_vertices = 0;
    shape.params.morph_percent = 0.1f;
    GP_CHECK(gp::lod_vertex_count(shape, 0.47f) == 50);
    GP_CHECK(gp::lod_vertex_count(shape, 0.97f) == 100);
}

GP_TEST(lod_triangles_remap_collapsed_wedges) {
    const gp::ProtoSubmesh sub = collapse_submesh();
    const auto full = gp::lod_triangles(sub, 4);
    GP_REQUIRE(full.size() == 3);
    GP_CHECK(full[0] == (std::array<uint16_t, 3>{0, 1, 3}));
    const auto three = gp::lod_triangles(sub, 3);
    GP_REQUIRE(three.size() == 1);
    GP_CHECK(three[0] == (std::array<uint16_t, 3>{0, 1, 2}));
    GP_CHECK(gp::lod_triangles(sub, 2).empty());
    gp::ProtoSubmesh broken = sub;
    broken.wedge_map[3] = 3;
    GP_CHECK(gp::lod_triangles(broken, 3).empty());
}

GP_TEST(lod_levels_shrink_and_selection_rounds_up) {
    const auto levels = gp::lod_level_vertices(100);
    GP_REQUIRE(!levels.empty());
    GP_CHECK(levels.front() == uint32_t(std::ceil(100.0f * gp::kLodLevelRatio)));
    for (size_t i = 1; i < levels.size(); ++i) GP_CHECK(levels[i] < levels[i - 1]);
    GP_CHECK(float(levels.back()) > gp::kLodMinVertices && levels.size() <= gp::kLodMaxLevels);
    GP_CHECK(gp::lod_level_vertices(4).empty());

    const gp::MeshLod table[] = {{70, 0, 0}, {49, 0, 0}, {35, 0, 0}};
    GP_CHECK(gp::select_lod(table, 100, 100) == 0);
    GP_CHECK(gp::select_lod(table, 100, 80) == 0);
    GP_CHECK(gp::select_lod(table, 100, 70) == 1);
    GP_CHECK(gp::select_lod(table, 100, 50) == 1);
    GP_CHECK(gp::select_lod(table, 100, 49) == 2);
    GP_CHECK(gp::select_lod(table, 100, 10) == 3);
    GP_CHECK(gp::select_lod(table, 100, 0) == gp::kLodHidden);
}

GP_TEST(scene_builds_lod_levels_for_progressive_assets) {
    gp::SceneBuilder builder;
    const gp::ProtoMesh strip = strip_mesh(64);
    const uint32_t a = builder.add_asset("STRIP.3DS", strip);
    gp::ProtoMesh fixed = strip;
    fixed.progressive = false;
    const uint32_t b = builder.add_asset("FIXED.3DS", fixed);
    const gp::SceneGeometry scene = builder.finish();
    const gp::MeshAsset& asset = scene.assets[a];
    GP_CHECK(asset.lod.vertices == 64);
    GP_CHECK(std::fabs(asset.lod.radius - 315.0f) < 1e-3f);
    GP_REQUIRE(asset.lod_count >= 3);
    GP_CHECK(scene.assets[b].lod.vertices == 0 && scene.assets[b].lod_count == 0);
    uint32_t previous = 62;
    for (uint32_t l = 0; l < asset.lod_count; ++l) {
        const gp::MeshLod& level = scene.mesh_lods[asset.first_lod + l];
        GP_CHECK(level.triangles == level.vertices - 2);
        GP_CHECK(float(level.triangles) <= gp::kLodLevelGain * float(previous));
        previous = level.triangles;
        const gp::DrawRange& range = scene.mesh_lod_ranges[level.first_range];
        GP_CHECK(range.first_index % 2 == 0);
        GP_CHECK(range.index_count == level.triangles * 3);
        GP_CHECK(range.material == scene.asset_ranges[asset.first_range].material);
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            GP_CHECK(scene.mesh_lod_indices[i] < level.vertices);
        }
    }
    gp::LodView view{gp::Vec3{0, 0, 0}, 1290.0f, 60.0f, gp::lod_strength_modifier(1.0f)};
    GP_CHECK(gp::asset_lod(scene, asset, gp::Vec3{0, 0, 1000}, view) == 0);
    const uint32_t far = gp::asset_lod(scene, asset, gp::Vec3{0, 0, 200000}, view);
    GP_CHECK(far > 0 && far != gp::kLodHidden);
    GP_CHECK(gp::asset_lod(scene, asset, gp::Vec3{0, 0, 1.0e8f}, view) == gp::kLodHidden);
    GP_CHECK(gp::asset_lod(scene, scene.assets[b], gp::Vec3{0, 0, 1.0e8f}, view) == 0);
}

GP_TEST(skinned_mesh_builds_lod_groups_per_part) {
    gp::SkinnedMesh mesh;
    gp::append_rigid(mesh, strip_mesh(40), 0);
    gp::append_rigid(mesh, strip_mesh(64), 1, gp::MeshPart::Head);
    GP_REQUIRE(mesh.lod_groups.size() == 2);
    const gp::SkinnedLodGroup& head = mesh.lod_groups[1];
    GP_CHECK(head.first_range == 1 && head.range_count == 1 && head.shape.vertices == 64);
    GP_REQUIRE(head.level_count >= 3);
    for (uint32_t l = 0; l < head.level_count; ++l) {
        const gp::MeshLod& level = mesh.lods[head.first_level + l];
        const gp::DrawRange& range = mesh.lod_ranges[level.first_range];
        GP_CHECK(range.material == mesh.ranges[1].material);
        GP_CHECK(range.index_count == level.triangles * 3);
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            GP_CHECK(mesh.lod_indices[i] >= 40 && mesh.lod_indices[i] < 40 + level.vertices);
        }
    }
    gp::ProtoMesh fixed = strip_mesh(30);
    fixed.progressive = false;
    gp::append_rigid(mesh, fixed, 2);
    GP_CHECK(mesh.lod_groups.size() == 2 && mesh.ranges.size() == 3);
}

GP_TEST(lod_tables_of_gothic2_meshes_are_consistent) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    size_t meshes = 0;
    size_t progressive = 0;
    size_t dropped = 0;
    for (const auto& [name, file] : vfs.index()) {
        if (!name.ends_with(".MRM")) continue;
        gp::ProtoMesh mesh;
        if (!gp::parse_proto_mesh(vfs.read(name), mesh)) continue;
        ++meshes;
        if (!mesh.progressive) continue;
        ++progressive;
        GP_CHECK(mesh.lod.strength > 0.0f && mesh.lod.morph_percent >= 0.0f && mesh.lod.morph_percent <= 1.0f);
        const uint32_t vertices = uint32_t(mesh.positions.size());
        for (const gp::ProtoSubmesh& sub : mesh.submeshes) {
            GP_CHECK(sub.vertex_updates.back().triangles == sub.triangles.size());
            GP_CHECK(sub.vertex_updates.back().wedges == sub.wedges.size());
            GP_CHECK(gp::lod_triangles(sub, vertices).size() == sub.triangles.size());
            for (uint32_t count : {vertices / 2, vertices / 4, vertices / 8}) {
                const auto triangles = gp::lod_triangles(sub, count);
                const gp::ProtoVertexUpdate& update = sub.vertex_updates[count];
                GP_CHECK(triangles.size() <= update.triangles);
                dropped += update.triangles - triangles.size();
                for (const auto& t : triangles) GP_CHECK(t[0] < update.wedges && t[1] < update.wedges && t[2] < update.wedges);
            }
        }
    }
    GP_CHECK(meshes > 1000);
    GP_CHECK(progressive * 2 > meshes);
    GP_CHECK(dropped == 0);
}
