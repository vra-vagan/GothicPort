#include "gp/world.h"

#include "gp/binary_reader.h"
#include "gp/vfs.h"

#include <cstring>
#include <unordered_map>

namespace gp {

namespace {

void read_bsp_sectors(std::span<const std::byte> data, std::vector<std::string>& sectors) {
    BinaryReader r(data);
    const uint32_t count = r.u32();
    for (uint32_t i = 0; i < count && r.ok() && r.remaining() > 0; ++i) {
        std::string name;
        while (r.remaining() > 0) {
            const char c = static_cast<char>(r.u8());
            if (c == '\n' || c == '\0') break;
            name.push_back(c);
        }
        const uint32_t nodes = r.u32();
        const uint32_t polygons = r.u32();
        if (!r.ok() || (uint64_t(nodes) + polygons) * 4 > r.remaining()) return;
        r.skip((size_t(nodes) + polygons) * 4);
        sectors.push_back(to_upper_ascii(name));
    }
}

bool read_bsp_leaves(std::span<const std::byte> data, bool gothic1, std::vector<uint8_t>& in_leaf,
                     std::vector<std::string>& sectors) {
    BinaryReader r(data);
    std::vector<uint32_t> list;
    std::span<const std::byte> tree;
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) return false;
        const auto chunk = r.bytes(length);
        if (id == 0xC010) {
            BinaryReader p(chunk);
            const uint32_t count = p.u32();
            if (uint64_t(count) * 4 > p.remaining()) return false;
            list.resize(count);
            for (uint32_t& index : list) index = p.u32();
        } else if (id == 0xC040) {
            tree = chunk;
        } else if (id == 0xC050) {
            read_bsp_sectors(chunk, sectors);
        }
    }
    if (list.empty() || tree.empty()) return false;
    BinaryReader t(tree);
    t.u32();
    t.u32();
    bool ok = true;
    auto read_node = [&](auto& self, bool leaf, int depth) -> void {
        if (!ok || depth > 64) {
            ok = false;
            return;
        }
        t.skip(24);
        const uint32_t first = t.u32();
        const uint32_t count = t.u32();
        if (!t.ok()) {
            ok = false;
            return;
        }
        if (leaf) {
            for (uint32_t k = 0; k < count && size_t(first) + k < list.size(); ++k) {
                const uint32_t polygon = list[first + k];
                if (polygon < in_leaf.size()) in_leaf[polygon] = 1;
            }
            return;
        }
        const uint8_t flags = t.u8();
        t.skip(16);
        if (gothic1) t.skip(1);
        if (flags & 1) self(self, (flags & 4) != 0, depth + 1);
        if (flags & 2) self(self, (flags & 8) != 0, depth + 1);
    };
    read_node(read_node, false, 0);
    return ok && t.ok();
}

void read_waynet(ArchiveReader& archive, std::vector<Waypoint>& waypoints,
                 std::vector<std::pair<uint32_t, uint32_t>>& ways) {
    int depth = 0;
    int waypoint_depth = -1;
    int64_t pending_left = -1;
    std::unordered_map<uint32_t, uint32_t> by_object;
    ArchiveEntry entry;
    while (archive.read_entry(entry)) {
        if (entry.kind == ArchiveEntry::Kind::ObjectBegin) {
            ++depth;
            const ArchiveObject& object = entry.object;
            int64_t id = -1;
            if (object.class_name == "zCWaypoint") {
                id = static_cast<int64_t>(waypoints.size());
                waypoints.emplace_back();
                by_object[object.index] = static_cast<uint32_t>(id);
                waypoint_depth = depth;
            } else if (const auto it = by_object.find(object.index); it != by_object.end()) {
                id = it->second;
            }
            if (id >= 0 && object.name.starts_with("wayl")) {
                pending_left = id;
            } else if (id >= 0 && object.name.starts_with("wayr") && pending_left >= 0) {
                ways.emplace_back(static_cast<uint32_t>(pending_left), static_cast<uint32_t>(id));
                pending_left = -1;
            }
            continue;
        }
        if (entry.kind == ArchiveEntry::Kind::ObjectEnd) {
            if (depth == 0) {
                return;
            }
            if (depth == waypoint_depth) {
                waypoint_depth = -1;
            }
            --depth;
            continue;
        }
        if (depth != waypoint_depth || waypoints.empty()) {
            continue;
        }
        Waypoint& waypoint = waypoints.back();
        if (entry.key == "wpName" && entry.type == ArchiveValueType::String) {
            waypoint.name = to_upper_ascii(
                std::string_view(reinterpret_cast<const char*>(entry.value.data()), entry.value.size()));
        } else if (entry.key == "position" && entry.value.size() == 12) {
            std::memcpy(&waypoint.position, entry.value.data(), 12);
        } else if (entry.key == "direction" && entry.value.size() == 12) {
            std::memcpy(&waypoint.direction, entry.value.data(), 12);
        } else if (entry.key == "waterDepth" && entry.value.size() >= 4) {
            std::memcpy(&waypoint.water_depth, entry.value.data(), 4);
        } else if (entry.key == "underWater" && !entry.value.empty()) {
            uint32_t flag = 0;
            std::memcpy(&flag, entry.value.data(), std::min<size_t>(entry.value.size(), 4));
            waypoint.under_water = flag != 0;
        }
    }
}

void find_start_point(const std::vector<Vob>& vobs, StartPoint& start) {
    for (const Vob& vob : vobs) {
        if (vob.class_name.starts_with("zCVobStartpoint")) {
            start.found = true;
            start.position = vob.transform.position;
            start.forward = vob.transform.forward();
            return;
        }
    }
}

}

bool load_world(std::span<const std::byte> data, World& world, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    std::string message;
    auto archive = ArchiveReader::open(data, &message);
    if (!archive) return fail(message);

    ArchiveObject object;
    if (!archive->read_object_begin(object) || object.class_name.find("zCWorld") == std::string::npos) {
        return fail("archive does not contain a world");
    }

    bool mesh_loaded = false;
    ArchiveObject chunk;
    while (archive->read_object_begin(chunk)) {
        if (chunk.name == "MeshAndBsp") {
            auto& stream = archive->stream();
            world.bsp_version = stream.u32();
            const uint32_t size = stream.u32();
            const auto blob = stream.bytes(size);
            if (!stream.ok()) return fail("MeshAndBsp block is truncated");
            if (!parse_mesh(blob, world.mesh, &message)) return fail("world mesh: " + message);
            std::vector<uint8_t> in_leaf(world.mesh.polygons.size(), 0);
            if (world.mesh.consumed_bytes < blob.size() &&
                read_bsp_leaves(blob.subspan(world.mesh.consumed_bytes), world.bsp_version == kBspVersionGothic1, in_leaf,
                                world.sectors)) {
                for (size_t p = 0; p < world.mesh.polygons.size(); ++p) world.mesh.polygons[p].flags.lod_only = !in_leaf[p];
            }
            mesh_loaded = true;
            archive->read_object_end();
        } else if (chunk.name == "VobTree") {
            if (!read_vob_tree(*archive, world.vobs, &message)) return fail(message);
        } else if (chunk.name == "WayNet") {
            read_waynet(*archive, world.waypoints, world.ways);
        } else {
            archive->skip_object();
        }
        if (!archive->ok()) return fail("world archive is corrupt near '" + chunk.name + "'");
    }
    if (!mesh_loaded) return fail("world has no mesh");
    find_start_point(world.vobs, world.start);
    return true;
}

bool load_vob_archive(std::span<const std::byte> data, std::vector<Vob>& vobs, std::string* error) {
    std::string message;
    auto archive = ArchiveReader::open(data, &message);
    if (!archive) {
        if (error) *error = message;
        return false;
    }
    ArchiveObject object;
    if (!archive->read_object_begin(object) || object.class_name.find("zCWorld") == std::string::npos) {
        if (error) *error = "archive does not contain a world";
        return false;
    }
    ArchiveObject chunk;
    while (archive->read_object_begin(chunk)) {
        if (chunk.name == "VobTree") return read_vob_tree(*archive, vobs, error);
        if (chunk.name == "MeshAndBsp") {
            if (error) *error = "vob archive has a mesh";
            return false;
        }
        archive->skip_object();
    }
    if (error) *error = "archive has no vob tree";
    return false;
}

}
