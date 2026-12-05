#include "gp/proto_mesh.h"

#include "gp/archive.h"
#include "gp/binary_reader.h"

#include <cmath>
#include <cstring>

namespace gp {

namespace {

constexpr uint16_t kChunkProtoMesh = 0xB100;
constexpr uint16_t kChunkEnd = 0xB1FF;
constexpr size_t kPositionSize = 12;
constexpr size_t kTriangleSize = 6;
constexpr size_t kWedgeSize = 24;
constexpr size_t kSubmeshPairs = 10;
constexpr size_t kWedgeMapSize = 2;
constexpr size_t kVertexUpdateSize = 4;
constexpr size_t kLodParamsSize = 16;
constexpr size_t kTailBeforeLod = 24 + 62;

struct Range {
    uint32_t offset = 0;
    uint32_t count = 0;
};

Range read_range(BinaryReader& r) {
    Range range;
    range.offset = r.u32();
    range.count = r.u32();
    return range;
}

bool slice(std::span<const std::byte> blob, Range range, size_t element_size, std::span<const std::byte>& out) {
    const uint64_t end = uint64_t(range.offset) + uint64_t(range.count) * element_size;
    if (end > blob.size()) {
        return false;
    }
    out = blob.subspan(range.offset, size_t(range.count) * element_size);
    return true;
}

bool parse_body(BinaryReader& r, ProtoMesh& mesh, std::string& error) {
    mesh.version = r.u16();
    if (mesh.version != kProtoMeshVersionGothic1 && mesh.version != kProtoMeshVersionGothic2) {
        error = "unknown MRM version " + std::to_string(mesh.version);
        return false;
    }
    const uint32_t blob_size = r.u32();
    const auto blob = r.bytes(blob_size);
    const uint8_t submesh_count = r.u8();
    const Range positions = read_range(r);
    read_range(r);
    std::vector<std::array<Range, kSubmeshPairs>> submesh_ranges(submesh_count);
    for (auto& ranges : submesh_ranges) {
        for (Range& range : ranges) {
            range = read_range(r);
        }
    }
    if (!r.ok()) {
        error = "MRM header is truncated";
        return false;
    }

    std::span<const std::byte> bytes;
    if (!slice(blob, positions, kPositionSize, bytes)) {
        error = "MRM positions out of range";
        return false;
    }
    mesh.positions.resize(positions.count);
    std::memcpy(mesh.positions.data(), bytes.data(), bytes.size());

    mesh.submeshes.resize(submesh_count);
    for (size_t s = 0; s < submesh_count; ++s) {
        ProtoSubmesh& sub = mesh.submeshes[s];
        const auto& ranges = submesh_ranges[s];

        if (!slice(blob, ranges[0], kTriangleSize, bytes)) {
            error = "MRM triangles out of range";
            return false;
        }
        sub.triangles.resize(ranges[0].count);
        std::memcpy(sub.triangles.data(), bytes.data(), bytes.size());

        if (!slice(blob, ranges[1], kWedgeSize, bytes)) {
            error = "MRM wedges out of range";
            return false;
        }
        sub.wedges.resize(ranges[1].count);
        BinaryReader w(bytes);
        for (ProtoWedge& wedge : sub.wedges) {
            wedge.normal.x = w.f32();
            wedge.normal.y = w.f32();
            wedge.normal.z = w.f32();
            wedge.uv.x = w.f32();
            wedge.uv.y = w.f32();
            wedge.vertex = w.u16();
            w.skip(2);
        }
        for (const ProtoWedge& wedge : sub.wedges) {
            if (wedge.vertex >= mesh.positions.size()) {
                error = "MRM wedge references a missing vertex";
                return false;
            }
        }
        for (const auto& triangle : sub.triangles) {
            for (uint16_t index : triangle) {
                if (index >= sub.wedges.size()) {
                    error = "MRM triangle references a missing wedge";
                    return false;
                }
            }
        }
        std::span<const std::byte> map_bytes;
        std::span<const std::byte> update_bytes;
        if (slice(blob, ranges[5], kWedgeMapSize, map_bytes) && slice(blob, ranges[6], kVertexUpdateSize, update_bytes)) {
            sub.wedge_map.resize(ranges[5].count);
            std::memcpy(sub.wedge_map.data(), map_bytes.data(), map_bytes.size());
            sub.vertex_updates.resize(ranges[6].count);
            std::memcpy(sub.vertex_updates.data(), update_bytes.data(), update_bytes.size());
        }
    }
    mesh.progressive = !mesh.submeshes.empty();
    for (const ProtoSubmesh& sub : mesh.submeshes) {
        mesh.progressive = mesh.progressive && sub.wedge_map.size() == sub.wedges.size() &&
                           sub.vertex_updates.size() == mesh.positions.size() + 1;
    }

    const auto rest = r.bytes(r.remaining());
    auto archive = ArchiveReader::open(rest, &error);
    if (!archive) {
        error = "MRM materials: " + error;
        return false;
    }
    for (ProtoSubmesh& sub : mesh.submeshes) {
        archive->read_string();
        ArchiveObject object;
        if (!archive->read_object_begin(object)) {
            error = "MRM material object expected";
            return false;
        }
        read_material(*archive, object.version, sub.material);
        if (!archive->read_object_end()) {
            archive->skip_object();
        }
        if (!archive->ok()) {
            error = "MRM material is truncated";
            return false;
        }
    }
    if (archive->stream().remaining() >= kTailBeforeLod + kLodParamsSize) {
        BinaryReader lod(rest.subspan(rest.size() - kLodParamsSize));
        ProtoLodParams params;
        params.strength = lod.f32();
        params.z_displace2 = lod.f32();
        params.morph_percent = lod.f32();
        params.min_vertices = static_cast<int32_t>(lod.u32());
        if (std::isfinite(params.strength) && std::isfinite(params.z_displace2) && std::isfinite(params.morph_percent)) {
            mesh.lod = params;
        }
    }
    return true;
}

}

bool parse_proto_mesh(std::span<const std::byte> data, ProtoMesh& mesh, std::string* error) {
    std::string message;
    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) {
            message = "MRM chunk extends past the data";
            break;
        }
        BinaryReader chunk(r.bytes(length));
        if (id == kChunkProtoMesh) {
            if (!parse_body(chunk, mesh, message)) {
                break;
            }
            return true;
        }
        if (id == kChunkEnd) {
            message = "MRM has no mesh chunk";
            break;
        }
    }
    if (message.empty()) {
        message = "MRM has no mesh chunk";
    }
    if (error) *error = message;
    return false;
}

bool parse_proto_mesh_chunk(std::span<const std::byte> chunk, ProtoMesh& mesh, std::string* error) {
    std::string message;
    BinaryReader r(chunk);
    if (!parse_body(r, mesh, message)) {
        if (error) *error = message;
        return false;
    }
    return true;
}

}
