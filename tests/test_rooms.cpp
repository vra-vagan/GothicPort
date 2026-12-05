#include "test.h"

#include "gp/rooms.h"

namespace {

gp::GeometryVertex lit(float x, float y, float z, gp::Vec3 n) {
    gp::GeometryVertex v{{x, y, z}, {0, 0}, 0xFF808080u, {0, 0}, 0, 0};
    v.normal = gp::pack_normal(n);
    return v;
}

}

GP_TEST(rooms_split_disconnected_interiors_and_find_lights) {
    gp::SceneGeometry scene;
    const gp::Vec3 up{0, 1, 0};
    scene.world_vertices = {lit(0, 0, 0, up), lit(0, 0, 100, up), lit(100, 0, 0, up),
                            lit(1000, 0, 0, up), lit(1000, 0, 100, up), lit(1100, 0, 0, up)};
    scene.world_indices = {0, 1, 2, 3, 4, 5};
    scene.materials.resize(1);
    scene.world_ranges.push_back(gp::DrawRange{0, 0, 6});
    GP_CHECK(gp::assign_rooms(scene) == 2);
    const uint32_t first = gp::vertex_room(scene.world_vertices[0]);
    const uint32_t second = gp::vertex_room(scene.world_vertices[3]);
    GP_CHECK(first != 0 && second != 0 && first != second);
    const gp::RoomIndex index(scene);
    GP_CHECK(index.room_at(gp::Vec3{30, 150, 30}, 400) == first);
    GP_CHECK(index.room_at(gp::Vec3{1030, 150, 30}, 400) == second);
    GP_CHECK(index.room_at(gp::Vec3{30, -150, 30}, 400) == 0);
}
