#include "gp/morph.h"

#include "gp/binary_reader.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr uint16_t kMorphProtoMesh = 0xB100;
constexpr uint16_t kMorphPositions = 0xB1FF;
constexpr uint16_t kMorphAnimations = 0xE030;

std::string read_line(BinaryReader& r) {
    std::string text;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n') break;
        if (c != '\r') text.push_back(c);
    }
    return text;
}

Vec3 read_vec3(BinaryReader& r) {
    const float x = r.f32();
    const float y = r.f32();
    const float z = r.f32();
    return Vec3{x, y, z};
}

bool read_animations(std::span<const std::byte> chunk, std::vector<MorphAnimation>& animations) {
    BinaryReader r(chunk);
    const uint16_t count = r.u16();
    for (uint16_t i = 0; i < count && r.ok(); ++i) {
        MorphAnimation a;
        a.name = read_line(r);
        a.blend_in = r.f32();
        a.blend_out = r.f32();
        a.duration = r.f32();
        a.layer = r.i32();
        a.speed = r.f32();
        a.flags = r.u8();
        const uint32_t vertex_count = r.u32();
        a.frame_count = r.u32();
        if (uint64_t(vertex_count) * a.frame_count * 12 > r.remaining()) return false;
        a.vertices.resize(vertex_count);
        for (uint32_t& v : a.vertices) v = r.u32();
        a.samples.resize(size_t(vertex_count) * a.frame_count);
        for (Vec3& s : a.samples) s = read_vec3(r);
        animations.push_back(std::move(a));
    }
    return r.ok();
}

}

bool load_morph_mesh(std::span<const std::byte> data, MorphMesh& mesh, std::string* error) {
    BinaryReader r(data);
    bool has_base = false;
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) break;
        const auto chunk = r.bytes(length);
        if (id == kMorphProtoMesh) {
            if (!parse_proto_mesh_chunk(chunk, mesh.base, error)) return false;
            has_base = true;
        } else if (id == kMorphPositions) {
            BinaryReader p(chunk);
            mesh.positions.resize(length / 12);
            for (Vec3& v : mesh.positions) v = read_vec3(p);
        } else if (id == kMorphAnimations) {
            if (!read_animations(chunk, mesh.animations)) {
                if (error) *error = "morph animation chunk is truncated";
                return false;
            }
        }
    }
    if (!has_base) {
        if (error) *error = "morph mesh has no base mesh";
        return false;
    }
    if (mesh.positions.empty()) mesh.positions = mesh.base.positions;
    for (const MorphAnimation& a : mesh.animations) {
        for (uint32_t v : a.vertices) {
            if (v >= mesh.positions.size()) {
                if (error) *error = "morph animation vertex out of range";
                return false;
            }
        }
    }
    return true;
}

MorphPlayer::MorphPlayer(const MorphAnimation& animation, uint32_t seed) : animation_(animation), seed_(seed) {
    next_ = animation.frame_count > 1 ? 1 : 0;
}

void MorphPlayer::restart() {
    position_ = 0;
    fraction_ = 0;
    frame_ = 0;
    next_ = animation_.frame_count > 1 ? 1 : 0;
}

uint32_t MorphPlayer::random_frame() {
    seed_ = seed_ * 214013u + 2531011u;
    const uint32_t value = (seed_ >> 16) & 0x7FFF;
    return uint32_t(float(value) * float(animation_.frame_count) / 32768.0f);
}

void MorphPlayer::advance(float milliseconds) {
    const uint32_t count = animation_.frame_count;
    if (count <= 1) return;
    position_ += milliseconds * animation_.speed;
    while (position_ >= float(count)) position_ -= float(count);
    const float whole = std::floor(position_);
    const uint32_t frame = std::min(uint32_t(whole), count - 1);
    fraction_ = position_ - whole;
    if (animation_.flags & MorphAnimation::kDiscontinuous) {
        if (frame != frame_) {
            const uint32_t target = next_;
            position_ = float(target) + fraction_;
            do {
                next_ = random_frame();
            } while (next_ == target);
            frame_ = target;
        }
        return;
    }
    frame_ = frame;
    next_ = frame + 1 < count ? frame + 1 : 0;
}

void MorphPlayer::apply(const std::vector<Vec3>& base, std::vector<Vec3>& out) const {
    out = base;
    const size_t vertex_count = animation_.vertices.size();
    if (animation_.frame_count == 0 || vertex_count == 0) return;
    const Vec3* a = animation_.samples.data() + size_t(frame_) * vertex_count;
    const Vec3* b = animation_.samples.data() + size_t(next_) * vertex_count;
    for (size_t i = 0; i < vertex_count; ++i) {
        Vec3& p = out[animation_.vertices[i]];
        p.x += a[i].x + (b[i].x - a[i].x) * fraction_;
        p.y += a[i].y + (b[i].y - a[i].y) * fraction_;
        p.z += a[i].z + (b[i].z - a[i].z) * fraction_;
    }
}

}
