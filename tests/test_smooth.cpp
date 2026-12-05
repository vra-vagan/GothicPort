#include "test.h"

#include "gp/smooth.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace {

gp::GeometryVertex vertex(float x, float y, float z, gp::Vec3 n) {
    gp::GeometryVertex v{{x, y, z}, {0, 0}, 0xFF808080u, {0, 0}, gp::kNoLightmap, gp::kOutdoorVertex};
    const float l = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    v.normal = gp::pack_normal(gp::Vec3{n.x / l, n.y / l, n.z / l});
    return v;
}

gp::SceneGeometry make_scene(std::vector<gp::GeometryVertex> vertices) {
    gp::SceneGeometry scene;
    gp::Material ground;
    ground.group = gp::MaterialGroup::Earth;
    ground.texture = "NW_NATURE_GRASS_01.TGA";
    scene.materials.push_back(ground);
    scene.world_vertices.assign(vertices.begin(), vertices.end());
    for (uint32_t i = 0; i < scene.world_vertices.size(); ++i) scene.world_indices.push_back(i);
    scene.world_ranges.push_back(gp::DrawRange{0, 0, static_cast<uint32_t>(scene.world_indices.size())});
    gp::WorldCell cell;
    cell.range_count = 1;
    scene.cells.push_back(cell);
    return scene;
}

gp::SceneGeometry pyramid(float height) {
    const gp::Vec3 up{0, 1, 0};
    const float corners[4][2] = {{1000, 0}, {0, 1000}, {-1000, 0}, {0, -1000}};
    std::vector<gp::GeometryVertex> vertices;
    for (int i = 0; i < 4; ++i) {
        const float* a = corners[i];
        const float* b = corners[(i + 1) % 4];
        vertices.push_back(vertex(0, height, 0, up));
        vertices.push_back(vertex(b[0], 0, b[1], up));
        vertices.push_back(vertex(a[0], 0, a[1], up));
    }
    return make_scene(std::move(vertices));
}

}

GP_TEST(pn_midpoint_bulges_only_on_curves) {
    const gp::Vec3 flat = gp::pn_edge_midpoint(gp::Vec3{0, 0, 0}, gp::Vec3{0, 1, 0}, gp::Vec3{1000, 0, 0}, gp::Vec3{0, 1, 0});
    GP_CHECK(std::abs(flat.x - 500) < 0.01f && std::abs(flat.y) < 0.01f);
    const float s = std::sqrt(0.5f);
    const gp::Vec3 curved =
        gp::pn_edge_midpoint(gp::Vec3{0, 0, 0}, gp::Vec3{-s, s, 0}, gp::Vec3{1000, 0, 0}, gp::Vec3{s, s, 0});
    GP_CHECK(curved.y > 50.0f && std::abs(curved.x - 500) < 0.01f);
}

GP_TEST(smoothing_splits_shared_edges_identically) {
    gp::SceneGeometry scene = pyramid(300);
    gp::SmoothOptions options;
    options.loop = false;
    const gp::SmoothStats stats = gp::smooth_world(scene, options);
    GP_CHECK(stats.split_edges > 0 && stats.triangles_after > stats.triangles_before);
    std::map<std::pair<long, long>, int> uses;
    bool bulged = false;
    for (uint32_t index : scene.world_indices) {
        const gp::GeometryVertex& v = scene.world_vertices[index];
        const bool on_ridge = std::abs(v.position[0]) < 0.01f || std::abs(v.position[2]) < 0.01f;
        const float r = std::abs(v.position[0]) + std::abs(v.position[2]);
        if (on_ridge && r > 1.0f && r < 999.0f) {
            ++uses[{std::lround(v.position[0] * 100 + v.position[2] * 37), std::lround(v.position[1] * 100)}];
            if (v.position[1] > 300.0f * (1.0f - r / 1000.0f) + 0.5f) bulged = true;
        }
    }
    GP_REQUIRE(!uses.empty());
    for (const auto& [where, count] : uses) GP_CHECK(count >= 2);
    GP_CHECK(bulged);
}

GP_TEST(smoothing_leaves_architecture_alone) {
    gp::SceneGeometry scene = pyramid(300);
    scene.materials[0].texture = "NW_CITY_WALL_01.TGA";
    gp::smooth_world(scene, gp::SmoothOptions{});
    GP_CHECK(scene.world_indices.size() == 12);
    for (uint32_t index : scene.world_indices) {
        const gp::GeometryVertex& v = scene.world_vertices[index];
        const float r = std::abs(v.position[0]) + std::abs(v.position[2]);
        GP_CHECK(std::abs(v.position[1] - 300.0f * (1.0f - r / 1000.0f)) < 0.5f);
    }
}

GP_TEST(ground_blend_marks_both_sides_of_a_material_border) {
    const gp::Vec3 up{0, 1, 0};
    gp::SceneGeometry scene = make_scene({vertex(0, 0, 0, up), vertex(0, 0, 100, up), vertex(-100, 0, 50, up),
                                          vertex(0, 0, 0, up), vertex(100, 0, 50, up), vertex(0, 0, 100, up)});
    scene.materials[0].texture = "NW_NATURE_GRASS_01.TGA";
    gp::Material rock;
    rock.group = gp::MaterialGroup::Stone;
    rock.texture = "NW_NATURE_STEIN_01.TGA";
    scene.materials.push_back(rock);
    scene.world_ranges = {gp::DrawRange{0, 0, 3}, gp::DrawRange{1, 3, 3}};
    scene.cells[0].range_count = 2;
    GP_CHECK(gp::blend_ground(scene) == 2);
    GP_REQUIRE(scene.world_ranges.size() == 2);
    GP_CHECK(scene.world_ranges[0].material == 0 && scene.world_ranges[0].blend_material == 1);
    GP_CHECK(scene.world_ranges[1].material == 1 && scene.world_ranges[1].blend_material == 0);
    for (const gp::DrawRange& range : scene.world_ranges) {
        int edge = 0;
        for (uint32_t i = range.first_index; i < range.first_index + range.index_count; ++i) {
            const gp::GeometryVertex& v = scene.world_vertices[scene.world_indices[i]];
            const bool on_border = v.position[0] == 0.0f;
            GP_CHECK(v.lightmap_uv[0] == (on_border ? 32768 : 0));
            edge += on_border;
        }
        GP_CHECK(edge == 2);
    }
}

GP_TEST(boundary_edges_split_without_bending_flat_ground) {
    const gp::Vec3 up{0, 1, 0};
    gp::SceneGeometry scene = make_scene({vertex(0, 0, 0, up), vertex(0, 0, 1000, up), vertex(-1000, 0, 500, up),
                                          vertex(0, 0, 0, up), vertex(1000, 0, 500, up), vertex(0, 0, 1000, up)});
    scene.materials[0].texture = "NW_NATURE_GRASS_01.TGA";
    gp::Material rock;
    rock.group = gp::MaterialGroup::Stone;
    rock.texture = "NW_NATURE_STEIN_01.TGA";
    scene.materials.push_back(rock);
    scene.world_ranges = {gp::DrawRange{0, 0, 3}, gp::DrawRange{1, 3, 3}};
    scene.cells[0].range_count = 2;
    gp::SmoothOptions options;
    options.boundary_edge = 200.0f;
    const gp::SmoothStats stats = gp::smooth_world(scene, options);
    GP_CHECK(stats.triangles_after > 2);
    for (const gp::GeometryVertex& v : scene.world_vertices) GP_CHECK(v.position[1] == 0.0f);
}

GP_TEST(integration_gothic2_terrain_smoothing) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    gp::SceneGeometry scene = gp::build_scene(world, vfs);
    const gp::SmoothStats stats = gp::smooth_world(scene);
    std::printf("terrain smoothing: %zu -> %zu triangles (%zu candidates, %zu edges split), %zu objects smoothed of %zu triangles\n",
                stats.triangles_before, stats.triangles_after, stats.candidate_triangles, stats.split_edges,
                stats.smoothed_objects, stats.candidate_object_triangles);
    std::printf("object rounding: %zu meshes, object triangles %zu -> %zu\n", stats.rounded_objects,
                stats.object_triangles_before, stats.object_triangles_after);
    GP_CHECK(stats.triangles_after > stats.triangles_before);
    GP_CHECK(stats.triangles_after < stats.triangles_before * 3);
    gp::SmoothOptions blend_options;
    blend_options.boundary_edge = 200.0f;
    gp::SceneGeometry blended = gp::build_scene(world, vfs);
    const gp::SmoothStats blend_stats = gp::smooth_world(blended, blend_options);
    const size_t ranges = blended.world_ranges.size();
    const size_t triangles = gp::blend_ground(blended);
    std::printf("ground blend: %zu triangles after splitting, %zu blended, ranges %zu -> %zu, vertices %zu\n",
                blend_stats.triangles_after, triangles, ranges, blended.world_ranges.size(), blended.world_vertices.size());
    GP_CHECK(triangles > 0);
}

GP_TEST(loop_limit_lowers_a_peak_and_keeps_the_border) {
    gp::SceneGeometry scene = pyramid(300);
    const gp::SmoothStats stats = gp::smooth_world(scene);
    GP_CHECK(stats.loop_vertices == 1);
    float apex = 0;
    for (const gp::GeometryVertex& v : scene.world_vertices) {
        if (std::abs(v.position[0]) < 0.01f && std::abs(v.position[2]) < 0.01f) apex = v.position[1];
        const float r = std::abs(v.position[0]) + std::abs(v.position[2]);
        if (std::abs(r - 1000.0f) < 0.01f) GP_CHECK(std::abs(v.position[1]) < 0.01f);
    }
    GP_CHECK(apex < 300.0f && apex > 150.0f);
}

GP_TEST(right_angle_ledges_keep_their_corner_with_a_rounded_edge) {
    const gp::Vec3 up{0, 1, 0};
    const gp::Vec3 front{0, 0, 1};
    std::vector<gp::GeometryVertex> vertices = {
        vertex(0, 0, 0, up),      vertex(0, 0, 1000, up),    vertex(1000, 0, 1000, up),
        vertex(0, 0, 0, up),      vertex(1000, 0, 1000, up), vertex(1000, 0, 0, up),
        vertex(0, 0, 1000, front), vertex(0, -1000, 1000, front), vertex(1000, -1000, 1000, front),
        vertex(0, 0, 1000, front), vertex(1000, -1000, 1000, front), vertex(1000, 0, 1000, front)};
    gp::SceneGeometry scene = make_scene(std::move(vertices));
    scene.materials[0].group = gp::MaterialGroup::Stone;
    scene.materials[0].texture = "NW_NATURE_FELS_01.TGA";
    const gp::SmoothStats stats = gp::smooth_world(scene);
    GP_CHECK(stats.creased_edges > 0 && stats.fillet_splits > 0);
    const float inward = 0.5f * 25.0f * (std::sqrt(2.0f) - 1.0f) / std::sqrt(2.0f);
    bool moved = false;
    bool support_top = false;
    bool support_wall = false;
    for (const gp::GeometryVertex& v : scene.world_vertices) {
        const float y = v.position[1];
        const float z = v.position[2];
        if (std::abs(y + inward) < 0.5f && std::abs(z - (1000.0f - inward)) < 0.5f) moved = true;
        if (y == 0.0f && z > 960.0f && z < 990.0f) support_top = true;
        if (z == 1000.0f && y < -10.0f && y > -40.0f) support_wall = true;
        GP_CHECK(!(y > 0.01f || z > 1000.01f));
    }
    GP_CHECK(moved && support_top && support_wall);
    std::map<std::pair<long, long>, int> uses;
    auto key = [](const gp::GeometryVertex& v) {
        return std::lround(v.position[0] * 10) * 1000003L + std::lround(v.position[1] * 10) * 7919L + std::lround(v.position[2] * 10);
    };
    for (size_t t = 0; t + 2 < scene.world_indices.size(); t += 3) {
        for (int k = 0; k < 3; ++k) {
            long a = key(scene.world_vertices[scene.world_indices[t + k]]);
            long b = key(scene.world_vertices[scene.world_indices[t + (k + 1) % 3]]);
            if (a > b) std::swap(a, b);
            ++uses[{a, b}];
        }
    }
    size_t open = 0;
    for (const auto& [edge, count] : uses) open += count == 1;
    GP_CHECK(open <= 12);
}

GP_TEST(lod_keeps_a_coarse_copy_per_cell_and_skirts_between_cells) {
    gp::SceneGeometry scene = pyramid(300);
    gp::WorldCell second;
    second.first_range = 1;
    second.range_count = 1;
    scene.world_ranges = {gp::DrawRange{0, 0, 6}, gp::DrawRange{0, 6, 6}};
    scene.cells[0].range_count = 1;
    scene.cells.push_back(second);
    gp::SmoothOptions options;
    options.loop = false;
    const gp::SmoothStats stats = gp::smooth_world(scene, options);
    const gp::TerrainLod& lod = scene.lod;
    GP_REQUIRE(lod.coarse_first.size() == 2 && lod.fine_skirt_first.size() == 2);
    GP_CHECK(stats.lod_triangles == 4);
    GP_CHECK(lod.coarse_count[0] == 1 && lod.coarse_count[1] == 1);
    GP_CHECK(lod.coarse_skirt_count[0] == 1 && lod.coarse_skirt_count[1] == 1);
    GP_CHECK(lod.fine_skirt_count[0] == 1 && lod.fine_skirt_count[1] == 1);
    GP_CHECK(stats.lod_skirts >= 4);
    for (uint32_t index : lod.indices) GP_CHECK(index < lod.vertices.size());
    const gp::DrawRange& skirt = lod.ranges[lod.coarse_skirt_first[0]];
    GP_CHECK(skirt.index_count % 12 == 0);
    float lowest = 1e9f;
    for (uint32_t i = skirt.first_index; i < skirt.first_index + skirt.index_count; ++i) {
        lowest = std::min(lowest, lod.vertices[lod.indices[i]].position[1]);
    }
    GP_CHECK(lowest <= -150.0f + 0.01f);
}
