#include "test.h"

#include "gp/geometry.h"
#include "gp/proto_mesh.h"
#include "gp/scene.h"
#include "gp/vfs.h"
#include "gp/vob.h"
#include "gp/world.h"

#include <cstdlib>
#include <cstring>
#include <string>

namespace {

struct Bytes {
    std::string data;

    Bytes& text(const std::string& s) {
        data += s;
        return *this;
    }
    Bytes& cstr(const std::string& s) {
        data += s;
        data.push_back('\0');
        return *this;
    }
    template <class T>
    Bytes& put(T value) {
        data.append(reinterpret_cast<const char*>(&value), sizeof(T));
        return *this;
    }
    Bytes& u8(uint8_t v) { return put(v); }
    Bytes& u16(uint16_t v) { return put(v); }
    Bytes& u32(uint32_t v) { return put(v); }
    Bytes& f32(float v) { return put(v); }
    Bytes& chunk(uint16_t id, const std::string& payload) {
        u16(id);
        u32(static_cast<uint32_t>(payload.size()));
        data += payload;
        return *this;
    }
    std::span<const std::byte> span() const {
        return {reinterpret_cast<const std::byte*>(data.data()), data.size()};
    }
};

std::string binary_header(uint32_t objects) {
    return "ZenGin Archive\nver 1\nzCArchiverGeneric\nBINARY\nsaveGame 0\ndate 1.1.2002 0:0:0\nuser test\nEND\n"
           "objects " + std::to_string(objects) + "    \nEND\n\n";
}

std::string gothic1_material(const std::string& name, const std::string& texture) {
    Bytes fields;
    fields.cstr(name).u8(3).u8(10).u8(20).u8(30).u8(255).f32(60).cstr(texture).cstr("256 256").f32(0).u8(0)
        .cstr("0 0").u8(0).u8(0).u8(0).cstr("").f32(2.5f).f32(2.5f);
    Bytes object;
    const std::string head_tail = std::string("%\0zCMaterial\0", 13);
    const uint32_t size = static_cast<uint32_t>(4 + 2 + 4 + head_tail.size() + fields.data.size());
    object.u32(size).u16(gp::kMaterialVersionGothic1).u32(0).text(head_tail).text(fields.data);
    return object.data;
}

std::string triangle_mesh_g2(bool lightmapped = false) {
    Bytes header;
    header.u16(gp::kMeshVersionGothic2).text(std::string(16, '\0')).text("\n");

    Bytes materials;
    materials.text(binary_header(1)).u32(1).cstr("GROUND").text(gothic1_material("GROUND", "GROUND.TGA"));

    Bytes vertices;
    vertices.u32(3).f32(0).f32(0).f32(0).f32(100).f32(0).f32(0).f32(0).f32(0).f32(100);

    Bytes features;
    features.u32(3);
    for (int i = 0; i < 3; ++i) {
        features.f32(float(i)).f32(0).u32(0xFF808080u).f32(0).f32(1).f32(0);
    }

    Bytes polygons;
    polygons.u32(1).u16(0).u16(lightmapped ? 0 : 0xFFFF).text(std::string(16, '\0')).u8(0).u16(0).u8(3);
    for (uint32_t i = 0; i < 3; ++i) {
        polygons.u32(i).u32(i);
    }

    Bytes lightmaps;
    lightmaps.u32(1).text("ZTEX").u32(0).u32(8).u32(2).u32(2).u32(1).u32(2).u32(2).u32(0);
    for (int i = 0; i < 4; ++i) lightmaps.u16(0xF800);
    lightmaps.u32(1).f32(0).f32(0).f32(0).f32(0.01f).f32(0).f32(0).f32(0).f32(0).f32(0.01f).u32(0);

    Bytes mesh;
    mesh.chunk(0xB000, header.data).chunk(0xB010, std::string(24, '\0')).chunk(0xB020, materials.data);
    if (lightmapped) mesh.chunk(0xB026, lightmaps.data);
    mesh.chunk(0xB030, vertices.data).chunk(0xB040, features.data).chunk(0xB050, polygons.data).chunk(0xB060, "");
    return mesh.data;
}

gp::Mesh parse_test_mesh(bool lightmapped) {
    const std::string bytes = triangle_mesh_g2(lightmapped);
    gp::Mesh mesh;
    gp::parse_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh);
    return mesh;
}

}

GP_TEST(object_markers) {
    gp::ArchiveObject object;
    GP_REQUIRE(gp::parse_object_marker("[% oCWorld:zCWorld 64513 0]", object));
    GP_CHECK(object.name == "%");
    GP_CHECK(object.class_name == "oCWorld:zCWorld");
    GP_CHECK(object.version == 64513);
    GP_REQUIRE(gp::parse_object_marker("[MeshAndBsp % 0 0]", object));
    GP_CHECK(object.name == "MeshAndBsp");
    GP_CHECK(!gp::parse_object_marker("[]", object));
    GP_CHECK(!gp::parse_object_marker("[a b c]", object));
    GP_CHECK(!gp::parse_object_marker("[a b x 0]", object));
}

GP_TEST(binsafe_archive_values_and_keys) {
    Bytes body;
    const std::string marker = "[% zCVob 52224 7]";
    body.u8(0x01).u16(static_cast<uint16_t>(marker.size())).text(marker);
    body.u8(0x12).u32(0).u8(0x02).u32(42);
    body.u8(0x12).u32(1).u8(0x01).u16(5).text("HELLO");
    body.u8(0x01).u16(2).text("[]");

    const std::string head = "ZenGin Archive\nver 1\nzCArchiverBinSafe\nBIN_SAFE\nsaveGame 0\nEND\n";
    const uint32_t table_offset = static_cast<uint32_t>(head.size() + 12 + body.data.size());
    Bytes file;
    file.text(head).u32(2).u32(1).u32(table_offset).text(body.data);
    file.u32(2).u16(4).u16(0).u32(0).text("pack").u16(7).u16(1).u32(0).text("vobName");

    auto archive = gp::ArchiveReader::open(file.span());
    GP_REQUIRE(archive != nullptr);
    GP_CHECK(archive->header().format == gp::ArchiveFormat::BinSafe);
    gp::ArchiveObject object;
    GP_REQUIRE(archive->read_object_begin(object));
    GP_CHECK(object.class_name == "zCVob" && object.index == 7);
    GP_CHECK(archive->read_int() == 42);
    GP_CHECK(archive->read_string() == "HELLO");
    GP_CHECK(archive->read_object_end());
    GP_CHECK(archive->ok());

    auto walker = gp::ArchiveReader::open(file.span());
    gp::ArchiveEntry entry;
    GP_REQUIRE(walker->read_entry(entry));
    GP_CHECK(entry.kind == gp::ArchiveEntry::Kind::ObjectBegin);
    GP_REQUIRE(walker->read_entry(entry));
    GP_CHECK(entry.kind == gp::ArchiveEntry::Kind::Value && entry.key == "pack");
    GP_REQUIRE(walker->read_entry(entry));
    GP_CHECK(entry.key == "vobName" && entry.type == gp::ArchiveValueType::String);
    GP_REQUIRE(walker->read_entry(entry));
    GP_CHECK(entry.kind == gp::ArchiveEntry::Kind::ObjectEnd);
    GP_CHECK(!walker->read_entry(entry));
}

GP_TEST(binary_archive_material) {
    Bytes file;
    file.text(binary_header(1)).text(gothic1_material("WATER", "WATER.TGA"));
    auto archive = gp::ArchiveReader::open(file.span());
    GP_REQUIRE(archive != nullptr);
    gp::ArchiveObject object;
    GP_REQUIRE(archive->read_object_begin(object));
    GP_CHECK(object.class_name == "zCMaterial");
    gp::Material material;
    GP_REQUIRE(gp::read_material(*archive, object.version, material));
    GP_CHECK(material.name == "WATER");
    GP_CHECK(material.group == gp::MaterialGroup::Wood);
    GP_CHECK(material.color.r == 30 && material.color.g == 20 && material.color.b == 10 && material.color.a == 255);
    GP_CHECK(material.texture == "WATER.TGA");
    GP_CHECK(material.default_mapping.x == 2.5f);
    GP_CHECK(archive->read_object_end());
}

GP_TEST(mesh_triangle_and_geometry) {
    const std::string bytes = triangle_mesh_g2();
    gp::Mesh mesh;
    std::string error;
    GP_REQUIRE(gp::parse_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh, &error));
    GP_CHECK(mesh.version == gp::kMeshVersionGothic2);
    GP_CHECK(mesh.materials.size() == 1 && mesh.materials[0].texture == "GROUND.TGA");
    GP_CHECK(mesh.polygons.size() == 1 && mesh.polygons[0].index_count == 3);
    GP_CHECK(mesh.bbox_max.x == 100 && mesh.bbox_max.z == 100);

    gp::SceneBuilder builder;
    builder.add_world_mesh(mesh);
    const auto scene = builder.finish();
    GP_CHECK(scene.world_vertices.size() == 3);
    GP_CHECK(scene.world_indices.size() == 3);
    GP_REQUIRE(scene.cells.size() == 1 && scene.world_ranges.size() == 1);
    GP_CHECK(scene.cells[0].bounds.max.x == 100);
    GP_CHECK(scene.world_vertices[1].position[0] == 100 && scene.world_vertices[2].uv[0] == 2);
    GP_CHECK(scene.world_vertices[0].color == 0xFF808080u);
    GP_CHECK(scene.world_vertices[0].lightmap_layer == gp::kNoLightmap);
}

GP_TEST(mesh_lightmaps) {
    const gp::Mesh mesh = parse_test_mesh(true);
    GP_REQUIRE(mesh.lightmaps.size() == 1 && mesh.lightmap_images.size() == 1);
    GP_CHECK(mesh.lightmap_images[0].width == 2);
    GP_CHECK(mesh.lightmap_images[0].rgba[0] == 255 && mesh.lightmap_images[0].rgba[1] == 0);

    gp::SceneBuilder builder;
    builder.add_world_mesh(mesh);
    const auto scene = builder.finish();
    GP_REQUIRE(scene.world_vertices.size() == 3);
    GP_CHECK(scene.world_vertices[1].lightmap_layer == 0);
    GP_CHECK(scene.world_vertices[1].lightmap_uv[0] == 65535 && scene.world_vertices[1].lightmap_uv[1] == 0);
    GP_CHECK(scene.world_vertices[2].lightmap_uv[1] == 65535);
    GP_CHECK(scene.stats.lightmap_uv_outside == 0);
}

GP_TEST(static_light_samples_ground) {
    const gp::Mesh plain = parse_test_mesh(false);
    const gp::StaticLight vertex_light(plain);
    uint32_t light = 0;
    GP_REQUIRE(vertex_light.sample({10, 50, 10}, 100, light));
    GP_CHECK(light == 0xFF808080u);
    GP_CHECK(!vertex_light.sample({10, 500, 10}, 100, light));
    GP_CHECK(!vertex_light.sample({90, 50, 90}, 100, light));

    const gp::Mesh lit = parse_test_mesh(true);
    const gp::StaticLight lightmap_light(lit);
    GP_REQUIRE(lightmap_light.sample({10, 50, 10}, 100, light));
    GP_CHECK(light == 0xFFFF8080u);
}

GP_TEST(mesh_rejects_bad_polygon_index) {
    std::string bytes = triangle_mesh_g2();
    const size_t polygon_vertex = bytes.rfind(std::string("\x02\x00\x00\x00\x02\x00\x00\x00", 8));
    GP_REQUIRE(polygon_vertex != std::string::npos);
    bytes[polygon_vertex] = 9;
    gp::Mesh mesh;
    std::string error;
    GP_CHECK(!gp::parse_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh, &error));
    GP_CHECK(error.find("vertex") != std::string::npos);
}

GP_TEST(ascii_archive_vob_tree) {
    const std::string text =
        "ZenGin Archive\nver 1\nzCArchiverGeneric\nASCII\nsaveGame 0\nEND\nobjects 3\nEND\n\n"
        "[% oCWorld:zCWorld 64513 0]\n\t[VobTree % 0 0]\n\t\tchilds0=int:1\n\t\t[% zCVob 52224 1]\n"
        "\t\t\tpack=int:0\n\t\t\ttrafoOSToWSRot=raw:0000803f0000000000000000000000000000803f0000000000000000"
        "000000000000803f\n\t\t\ttrafoOSToWSPos=vec3:10 20.5 -30\n\t\t\tvisual=string:FIRE_COMPLETE_A0.TGA\n"
        "\t\t\tshowVisual=bool:1\n\t\t\tvisualCamAlign=enum:1\n\t\t\tcdStatic=bool:1\n"
        "\t\t\t[visual zCDecal 64513 2]\n\t\t\t\tdecalDim=rawFloat:20 30 \n\t\t\t\tdecalAlphaFunc=enum:3\n"
        "\t\t\t[]\n\t\t[]\n\t\tchilds1=int:1\n\t\t[% zCVobLight:zCVob 39168 3]\n\t\t\tpack=int:0\n"
        "\t\t\ttrafoOSToWSPos=vec3:1 2 3\n\t\t\tvisual=string:\n\t\t\trange=float:550\n"
        "\t\t\tcolor=color:255 119 66 255\n\t\t\tlightStatic=bool:0\n\t\t[]\n\t\tchilds2=int:0\n\t[]\n[]\n";
    std::vector<gp::Vob> vobs;
    std::string error;
    GP_REQUIRE(gp::load_vob_archive({reinterpret_cast<const std::byte*>(text.data()), text.size()}, vobs, &error));
    GP_REQUIRE(vobs.size() == 2);
    GP_CHECK(vobs[0].visual == "FIRE_COMPLETE_A0.TGA" && vobs[0].camera_align == 1 && vobs[0].cd_static);
    GP_CHECK(vobs[0].transform.position.y == 20.5f && vobs[0].transform.rotation[4] == 1.0f);
    GP_CHECK(vobs[0].decal.present && vobs[0].decal.dimension.y == 30 && vobs[0].decal.alpha_function == 3);
    GP_CHECK(vobs[1].light.present && vobs[1].light.range == 550 && !vobs[1].light.is_static);
    GP_CHECK(vobs[1].light.color.x == 255 && vobs[1].light.color.y == 119 && vobs[1].light.color.z == 66);
}

GP_TEST(integration_gothic2_worlds) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    for (const char* name : {"NEWWORLD.ZEN", "ADDONWORLD.ZEN", "OLDWORLD.ZEN", "DRAGONISLAND.ZEN"}) {
        gp::World world;
        std::string error;
        const bool loaded = gp::load_world(vfs.read(name), world, &error);
        if (!loaded) std::fprintf(stderr, "%s: %s\n", name, error.c_str());
        GP_CHECK(loaded);
        GP_CHECK(world.bsp_version == gp::kBspVersionGothic2);
        GP_CHECK(world.mesh.polygons.size() > 50000);
    }
    gp::World newworld;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), newworld));
    GP_CHECK(newworld.start.found);
}

GP_TEST(integration_gothic2_vob_wind) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    size_t trees = 0, bushes = 0, shadows = 0;
    for (const gp::Vob& vob : world.vobs) {
        if (vob.visual_ani_strength > 0 && vob.visual_ani_mode == 1) ++trees;
        if (vob.visual_ani_strength > 0 && vob.visual_ani_mode == 2) ++bushes;
        shadows += vob.dyn_shadow == 1;
    }
    GP_CHECK(trees > 100 && bushes > 100);
    GP_CHECK(shadows > 50 && shadows < 200);
}

GP_TEST(integration_gothic1_world) {
    const char* dir = std::getenv("GP_GAME_DIR_G1");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    std::string error;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world, &error));
    GP_CHECK(world.bsp_version == gp::kBspVersionGothic1);
    GP_CHECK(world.mesh.version == gp::kMeshVersionGothic1);
    GP_CHECK(world.mesh.polygons.size() > 100000);
    GP_CHECK(world.start.found);
    GP_CHECK(world.vobs.size() > 10000);
}

namespace {

std::string triangle_proto_mesh() {
    Bytes blob;
    blob.f32(0).f32(0).f32(0).f32(10).f32(0).f32(0).f32(0).f32(10).f32(0);
    blob.u16(0).u16(1).u16(2);
    for (uint16_t i = 0; i < 3; ++i) {
        blob.f32(0).f32(1).f32(0).f32(float(i)).f32(0.5f).u16(i).u16(0);
    }

    Bytes body;
    body.u16(gp::kProtoMeshVersionGothic2).u32(static_cast<uint32_t>(blob.data.size())).text(blob.data).u8(1);
    body.u32(0).u32(3).u32(36).u32(0);
    body.u32(36).u32(1).u32(42).u32(3);
    for (int i = 0; i < 8; ++i) body.u32(114).u32(0);
    body.text(binary_header(1)).cstr("WOOD").text(gothic1_material("WOOD", "WOOD.TGA"));

    Bytes file;
    file.chunk(0xB100, body.data).chunk(0xB1FF, "");
    return file.data;
}

std::string progressive_triangle_mesh(bool tail) {
    Bytes blob;
    blob.f32(0).f32(0).f32(0).f32(10).f32(0).f32(0).f32(0).f32(10).f32(0);
    blob.u16(0).u16(1).u16(2);
    for (uint16_t i = 0; i < 3; ++i) {
        blob.f32(0).f32(1).f32(0).f32(float(i)).f32(0.5f).u16(i).u16(0);
    }
    blob.u16(0xFFFF).u16(0).u16(1);
    blob.u16(0).u16(0).u16(0).u16(1).u16(0).u16(2).u16(1).u16(3);

    Bytes body;
    body.u16(gp::kProtoMeshVersionGothic2).u32(static_cast<uint32_t>(blob.data.size())).text(blob.data).u8(1);
    body.u32(0).u32(3).u32(36).u32(0);
    body.u32(36).u32(1).u32(42).u32(3);
    for (int i = 0; i < 3; ++i) body.u32(114).u32(0);
    body.u32(114).u32(3).u32(120).u32(4);
    for (int i = 0; i < 3; ++i) body.u32(136).u32(0);
    body.text(binary_header(1)).cstr("WOOD").text(gothic1_material("WOOD", "WOOD.TGA"));
    if (tail) {
        body.u8(1).text(std::string(24 + 62, '\0'));
        body.f32(0.35f).f32(100.0f).f32(0.03f).u32(5);
    }

    Bytes file;
    file.chunk(0xB100, body.data).chunk(0xB1FF, "");
    return file.data;
}

std::string packed_vob_data(gp::Vec3 position) {
    Bytes data;
    data.text(std::string(24, '\0'));
    data.f32(position.x).f32(position.y).f32(position.z);
    for (float v : {0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f}) data.f32(v);
    data.u8(1).u16(0x000C).f32(0).f32(1);
    return data.data;
}

}

GP_TEST(proto_mesh_triangle) {
    const std::string bytes = triangle_proto_mesh();
    gp::ProtoMesh mesh;
    std::string error;
    GP_REQUIRE(gp::parse_proto_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh, &error));
    GP_CHECK(mesh.version == gp::kProtoMeshVersionGothic2);
    GP_CHECK(mesh.positions.size() == 3 && mesh.positions[1].x == 10);
    GP_REQUIRE(mesh.submeshes.size() == 1);
    GP_CHECK(mesh.submeshes[0].triangles.size() == 1);
    GP_CHECK(mesh.submeshes[0].wedges[2].vertex == 2 && mesh.submeshes[0].wedges[2].uv.x == 2);
    GP_CHECK(mesh.submeshes[0].material.texture == "WOOD.TGA");
}

GP_TEST(proto_mesh_reads_progressive_tables) {
    for (bool tail : {true, false}) {
        const std::string bytes = progressive_triangle_mesh(tail);
        gp::ProtoMesh mesh;
        std::string error;
        GP_REQUIRE(gp::parse_proto_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh, &error));
        GP_CHECK(mesh.progressive);
        GP_REQUIRE(mesh.submeshes.size() == 1);
        const gp::ProtoSubmesh& sub = mesh.submeshes[0];
        GP_REQUIRE(sub.wedge_map.size() == 3 && sub.vertex_updates.size() == 4);
        GP_CHECK(sub.wedge_map[0] == 0xFFFF && sub.wedge_map[2] == 1);
        GP_CHECK(sub.vertex_updates[3].triangles == 1 && sub.vertex_updates[3].wedges == 3);
        GP_CHECK(sub.material.texture == "WOOD.TGA");
        if (tail) {
            GP_CHECK(std::fabs(mesh.lod.strength - 0.35f) < 1e-6f && mesh.lod.z_displace2 == 100.0f);
            GP_CHECK(std::fabs(mesh.lod.morph_percent - 0.03f) < 1e-6f && mesh.lod.min_vertices == 5);
        } else {
            GP_CHECK(mesh.lod.strength == 1.0f && mesh.lod.min_vertices == 0);
        }
    }
    const std::string plain = triangle_proto_mesh();
    gp::ProtoMesh mesh;
    GP_REQUIRE(gp::parse_proto_mesh({reinterpret_cast<const std::byte*>(plain.data()), plain.size()}, mesh));
    GP_CHECK(!mesh.progressive);
}

GP_TEST(proto_mesh_rejects_bad_wedge) {
    std::string bytes = triangle_proto_mesh();
    const size_t wedge_vertex = 6 + 2 + 4 + 36 + 6 + 2 * 24 + 20;
    bytes[wedge_vertex] = 7;
    gp::ProtoMesh mesh;
    std::string error;
    GP_CHECK(!gp::parse_proto_mesh({reinterpret_cast<const std::byte*>(bytes.data()), bytes.size()}, mesh, &error));
    GP_CHECK(error.find("vertex") != std::string::npos);
}

GP_TEST(vob_tree_packed_vob) {
    const std::string vob_marker = "[% zCVob 52224 5]";
    const std::string visual_marker = "[visual zCProgMeshProto 64513 6]";
    const std::string raw = packed_vob_data({100, 200, 300});
    Bytes body;
    body.u8(0x12).u32(0).u8(0x02).u32(1);
    body.u8(0x01).u16(static_cast<uint16_t>(vob_marker.size())).text(vob_marker);
    body.u8(0x12).u32(1).u8(0x09).u16(static_cast<uint16_t>(raw.size())).text(raw);
    body.u8(0x12).u32(2).u8(0x01).u16(9).text("CHAIR.3DS");
    body.u8(0x01).u16(static_cast<uint16_t>(visual_marker.size())).text(visual_marker);
    body.u8(0x01).u16(2).text("[]");
    body.u8(0x01).u16(2).text("[]");
    body.u8(0x12).u32(3).u8(0x02).u32(0);
    body.u8(0x01).u16(2).text("[]");

    const std::string head = "ZenGin Archive\nver 1\nzCArchiverBinSafe\nBIN_SAFE\nsaveGame 0\nEND\n";
    const uint32_t table_offset = static_cast<uint32_t>(head.size() + 12 + body.data.size());
    Bytes file;
    file.text(head).u32(2).u32(2).u32(table_offset).text(body.data);
    file.u32(4);
    const char* keys[] = {"childs0", "dataRaw", "visual", "childs1"};
    for (uint16_t i = 0; i < 4; ++i) {
        file.u16(static_cast<uint16_t>(std::strlen(keys[i]))).u16(i).u32(0).text(keys[i]);
    }

    auto archive = gp::ArchiveReader::open(file.span());
    GP_REQUIRE(archive != nullptr);
    std::vector<gp::Vob> vobs;
    std::string error;
    GP_REQUIRE(gp::read_vob_tree(*archive, vobs, &error));
    GP_REQUIRE(vobs.size() == 1);
    GP_CHECK(vobs[0].class_name == "zCVob");
    GP_CHECK(vobs[0].visual == "CHAIR.3DS");
    GP_CHECK(vobs[0].show_visual);
    GP_CHECK(vobs[0].transform.position.y == 200);
    const gp::Vec3 moved = vobs[0].transform.apply({1, 0, 0});
    GP_CHECK(moved.x == 100 && moved.z == 299);
    GP_CHECK(vobs[0].transform.forward().x == 1);
}

GP_TEST(visual_mesh_names) {
    GP_CHECK(gp::visual_mesh_name("nw_city_bench_01.3ds") == "NW_CITY_BENCH_01.MRM");
    GP_CHECK(gp::visual_mesh_name("HUMANS.MDS").empty());
    GP_CHECK(gp::visual_mesh_name("FIRE.PFX").empty());
}

GP_TEST(integration_gothic2_scene) {
    const char* dir = std::getenv("GP_GAME_DIR_G2");
    if (!dir) GP_SKIP("set GP_GAME_DIR_G2 to a Gothic II installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(dir) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("NEWWORLD.ZEN"), world));
    GP_CHECK(world.vobs.size() > 20000);
    const auto scene = gp::build_scene(world, vfs);
    GP_CHECK(scene.stats.missing_meshes == 0);
    GP_CHECK(scene.stats.instances > 10000);
    GP_CHECK(scene.stats.lit_instances > scene.stats.instances * 9 / 10);
    GP_CHECK(scene.stats.lightmapped_vertices > 100000);
    GP_CHECK(scene.stats.lightmap_uv_outside < scene.stats.lightmapped_vertices / 100);
    for (const auto& range : scene.world_ranges) {
        GP_CHECK(range.material < scene.materials.size());
    }
    for (const auto& range : scene.asset_ranges) {
        GP_CHECK(range.material < scene.materials.size());
    }
}

GP_TEST(integration_bsp_lod_polygons) {
    const char* g1 = std::getenv("GP_GAME_DIR_G1");
    if (!g1) GP_SKIP("set GP_GAME_DIR_G1 to a Gothic installation");
    gp::Vfs vfs;
    GP_REQUIRE(vfs.mount_game(g1) > 0);
    gp::World world;
    GP_REQUIRE(gp::load_world(vfs.read("WORLD.ZEN"), world));
    size_t lod_only = 0;
    for (const gp::MeshPolygon& p : world.mesh.polygons) lod_only += p.flags.lod_only;
    GP_CHECK(lod_only == 31617 + 948);
    GP_CHECK(world.mesh.polygons[118735].flags.lod_only && !world.mesh.polygons[115926].flags.lod_only);
    const char* g2 = std::getenv("GP_GAME_DIR_G2");
    if (!g2) return;
    gp::Vfs vfs2;
    GP_REQUIRE(vfs2.mount_game(g2) > 0);
    gp::World newworld;
    GP_REQUIRE(gp::load_world(vfs2.read("NEWWORLD.ZEN"), newworld));
    for (const gp::MeshPolygon& p : newworld.mesh.polygons) GP_CHECK(!p.flags.lod_only);
}
