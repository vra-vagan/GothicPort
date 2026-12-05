#include "gp/animation.h"

#include "gp/binary_reader.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gp {

namespace {

constexpr uint16_t kChunkHeader = 0xA020;
constexpr uint16_t kChunkSamples = 0xA090;
constexpr float kQuaternionScale = 2.1f / 65535.0f;
constexpr float kQuaternionMiddle = 32767.0f;

std::string read_line(BinaryReader& r) {
    std::string out;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n') {
            return out;
        }
        out.push_back(c);
    }
    r.skip(1);
    return out;
}

Quaternion unpack_rotation(uint16_t a, uint16_t b, uint16_t c) {
    Quaternion q;
    q.x = (float(a) - kQuaternionMiddle) * kQuaternionScale;
    q.y = (float(b) - kQuaternionMiddle) * kQuaternionScale;
    q.z = (float(c) - kQuaternionMiddle) * kQuaternionScale;
    const float length = q.x * q.x + q.y * q.y + q.z * q.z;
    if (length > 1.0f) {
        const float inverse = 1.0f / std::sqrt(length);
        q.x *= inverse;
        q.y *= inverse;
        q.z *= inverse;
        q.w = 0;
    } else {
        q.w = std::sqrt(1.0f - length);
    }
    return q;
}

Quaternion nlerp(const Quaternion& a, Quaternion b, float t) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) {
        b = Quaternion{-b.x, -b.y, -b.z, -b.w};
    }
    Quaternion q{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t};
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (length > 0) {
        q.x /= length;
        q.y /= length;
        q.z /= length;
        q.w /= length;
    }
    return q;
}

}

bool parse_animation(std::span<const std::byte> data, Animation& animation, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    float position_min = 0;
    float position_scale = 0;
    uint32_t node_count = 0;
    bool have_header = false;
    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) return fail("animation chunk extends past the data");
        BinaryReader c(r.bytes(length));
        if (id == kChunkHeader) {
            c.u16();
            animation.name = read_line(c);
            animation.layer = c.u32();
            animation.frame_count = c.u32();
            node_count = c.u32();
            animation.fps = c.f32();
            c.f32();
            position_min = c.f32();
            position_scale = c.f32();
            c.skip(24);
            animation.next = read_line(c);
            if (!c.ok()) return fail("animation header is truncated");
            have_header = true;
        } else if (id == kChunkSamples) {
            if (!have_header) return fail("animation samples before header");
            animation.checksum = c.u32();
            animation.node_indices.resize(node_count);
            for (uint32_t& index : animation.node_indices) {
                index = c.u32();
            }
            const size_t sample_count = size_t(animation.frame_count) * node_count;
            if (c.remaining() < sample_count * 12) return fail("animation samples are truncated");
            animation.samples.resize(sample_count);
            for (AnimationSample& sample : animation.samples) {
                const uint16_t a = c.u16(), b = c.u16(), d = c.u16();
                sample.rotation = unpack_rotation(a, b, d);
                sample.position.x = c.u16() * position_scale + position_min;
                sample.position.y = c.u16() * position_scale + position_min;
                sample.position.z = c.u16() * position_scale + position_min;
            }
        }
    }
    if (!have_header || animation.samples.empty()) return fail("animation has no samples");
    return true;
}

Matrix4 rotation_matrix(const Quaternion& q, const Vec3& t) {
    const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    Matrix4 m;
    m.m = {1 - 2 * (yy + zz), 2 * (xy + wz),     2 * (xz - wy),     t.x,
           2 * (xy - wz),     1 - 2 * (xx + zz), 2 * (yz + wx),     t.y,
           2 * (xz + wy),     2 * (yz - wx),     1 - 2 * (xx + yy), t.z,
           0,                 0,                 0,                 1};
    return m;
}

float root_motion_speed(const Animation& animation) {
    const uint32_t frames = animation.frame_count;
    const size_t nodes = animation.node_indices.size();
    if (frames < 2 || nodes == 0 || animation.fps <= 0) return 0;
    for (size_t n = 0; n < nodes; ++n) {
        if (animation.node_indices[n] != 0) continue;
        const Vec3& first = animation.samples[n].position;
        const Vec3& last = animation.samples[size_t(frames - 1) * nodes + n].position;
        const float dx = last.x - first.x;
        const float dz = last.z - first.z;
        return std::sqrt(dx * dx + dz * dz) * animation.fps / float(frames - 1);
    }
    return 0;
}

Vec3 root_start(const Animation& animation) {
    const size_t nodes = animation.node_indices.size();
    if (animation.frame_count == 0 || nodes == 0) return {};
    const size_t frame = animation.reverse ? animation.frame_count - 1 : 0;
    for (size_t n = 0; n < nodes; ++n) {
        if (animation.node_indices[n] == 0) return animation.samples[frame * nodes + n].position;
    }
    return {};
}

namespace {

struct NodeSample {
    Quaternion rotation;
    Vec3 position;
    float weight = 0;
};

Vec3 lerp(const Vec3& a, const Vec3& b, float t) {
    return Vec3{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

NodeSample reduce(NodeSample* records, size_t count) {
    while (count > 1) {
        size_t out = 0;
        for (size_t i = 0; i + 1 < count; i += 2) {
            const NodeSample& a = records[i];
            const NodeSample& b = records[i + 1];
            const float sum = a.weight + b.weight;
            const float t = blend_curve(sum > 0 ? b.weight / sum : 0.5f);
            records[out++] = NodeSample{slerp(a.rotation, b.rotation, t), lerp(a.position, b.position, t), sum};
        }
        if (count % 2) records[out++] = records[count - 1];
        count = out;
    }
    return records[0];
}

struct FramePair {
    uint32_t f0 = 0;
    uint32_t f1 = 0;
    float t = 0;
};

bool frame_pair(const Animation& animation, float time, FramePair& out) {
    const uint32_t frames = animation.frame_count;
    const size_t nodes = animation.node_indices.size();
    if (frames == 0 || nodes == 0 || animation.samples.size() < size_t(frames) * nodes) return false;
    const bool loop = animation.loops();
    float frame = std::max(time, 0.0f) * animation.fps;
    frame = loop ? std::fmod(frame, float(frames)) : std::min(frame, float(frames - 1));
    if (animation.reverse) {
        frame = float(frames - 1) - frame;
        if (frame < 0) frame += float(frames);
    }
    out.f0 = std::min(static_cast<uint32_t>(frame), frames - 1);
    out.f1 = loop ? (out.f0 + 1) % frames : std::min(out.f0 + 1, frames - 1);
    out.t = frame - float(out.f0);
    return true;
}

void fill_sample(const PoseTrack& track, const FramePair& pair, size_t n, uint32_t node, NodeSample& out) {
    const Animation& animation = *track.animation;
    const size_t nodes = animation.node_indices.size();
    const AnimationSample& a = animation.samples[size_t(pair.f0) * nodes + n];
    const AnimationSample& b = animation.samples[size_t(pair.f1) * nodes + n];
    out.rotation = nlerp(a.rotation, b.rotation, pair.t);
    out.position = lerp(a.position, b.position, pair.t);
    out.weight = track.weight;
    if (track.replace_root && node == 0) {
        out.position.x = track.root.x;
        out.position.z = track.root.z;
    }
    if (track.replace_height && node == 0) out.position.y = track.root.y;
}

void sample_track(const PoseTrack& track, size_t node_count, size_t stride, std::vector<NodeSample>& records,
                  std::vector<uint8_t>& counts) {
    FramePair pair;
    if (!frame_pair(*track.animation, track.time, pair)) return;
    const std::vector<uint32_t>& indices = track.animation->node_indices;
    for (size_t n = 0; n < indices.size(); ++n) {
        const uint32_t node = indices[n];
        if (node >= node_count || counts[node] >= stride) continue;
        fill_sample(track, pair, n, node, records[node * stride + counts[node]++]);
    }
}

bool sample_node(const PoseTrack& track, size_t node, NodeSample& out) {
    FramePair pair;
    if (!frame_pair(*track.animation, track.time, pair)) return false;
    const std::vector<uint32_t>& indices = track.animation->node_indices;
    for (size_t n = 0; n < indices.size(); ++n) {
        if (indices[n] != node) continue;
        fill_sample(track, pair, n, uint32_t(node), out);
        return true;
    }
    return false;
}

Quaternion matrix_rotation(const Matrix4& matrix) {
    const auto& m = matrix.m;
    const float m00 = m[0], m01 = m[4], m02 = m[8];
    const float m10 = m[1], m11 = m[5], m12 = m[9];
    const float m20 = m[2], m21 = m[6], m22 = m[10];
    const float trace = m00 + m11 + m22;
    Quaternion q;
    if (trace > 0) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = Quaternion{(m21 - m12) / s, (m02 - m20) / s, (m10 - m01) / s, 0.25f * s};
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q = Quaternion{0.25f * s, (m01 + m10) / s, (m02 + m20) / s, (m21 - m12) / s};
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q = Quaternion{(m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m02 - m20) / s};
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q = Quaternion{(m02 + m20) / s, (m12 + m21) / s, 0.25f * s, (m10 - m01) / s};
    }
    return q;
}

void apply_combine(const CombinePose& combine, size_t node_count, std::vector<Matrix4>& local) {
    if (!(combine.weight > 0)) return;
    for (const Animation* corner : combine.corners) {
        if (!corner) return;
    }
    const float t = blend_curve(combine.weight);
    const std::vector<uint32_t>& nodes = combine.corners[0]->node_indices;
    for (const uint32_t node : nodes) {
        if (node >= node_count) continue;
        NodeSample corner[4];
        bool complete = true;
        for (int i = 0; i < 4 && complete; ++i) {
            complete = sample_node(PoseTrack{combine.corners[i], combine.time, 1.0f, false, {}, false}, node, corner[i]);
        }
        if (!complete) continue;
        const Quaternion top = slerp(corner[0].rotation, corner[1].rotation, combine.u);
        const Quaternion bottom = slerp(corner[2].rotation, corner[3].rotation, combine.u);
        const Vec3 top_position = lerp(corner[0].position, corner[1].position, combine.u);
        const Vec3 bottom_position = lerp(corner[2].position, corner[3].position, combine.u);
        const Quaternion rotation = slerp(top, bottom, combine.v);
        const Vec3 position = lerp(top_position, bottom_position, combine.v);
        const Matrix4& current = local[node];
        const Quaternion from = matrix_rotation(current);
        const Vec3 at{current.m[3], current.m[7], current.m[11]};
        local[node] = rotation_matrix(slerp(from, rotation, t), node == 0 ? at : lerp(at, position, t));
    }
}

}

Vec3 root_position(const Animation& animation, float time) {
    FramePair pair;
    if (!frame_pair(animation, time, pair)) return {};
    const std::vector<uint32_t>& indices = animation.node_indices;
    for (size_t n = 0; n < indices.size(); ++n) {
        if (indices[n] != 0) continue;
        NodeSample sample;
        fill_sample(PoseTrack{&animation, time, 1.0f, false, {}, false}, pair, n, 0, sample);
        return sample.position;
    }
    return {};
}

Vec3 root_travel(const Animation& animation, float from, float to) {
    const uint32_t frames = animation.frame_count;
    const size_t nodes = animation.node_indices.size();
    if (frames == 0 || nodes == 0 || animation.samples.size() < size_t(frames) * nodes || animation.fps <= 0) return {};
    size_t root = nodes;
    for (size_t n = 0; n < nodes; ++n) {
        if (animation.node_indices[n] == 0) root = n;
    }
    if (root == nodes) return {};
    auto sample = [&](uint32_t k) {
        const uint32_t frame = animation.reverse ? frames - 1 - k : k;
        return animation.samples[size_t(frame) * nodes + root].position;
    };
    const bool loop = animation.loops();
    const Vec3 first = sample(0);
    const Vec3 last = sample(frames - 1);
    const float steps = float(std::max(frames, 2u) - 1);
    const Vec3 step{(last.x - first.x) / steps, (last.y - first.y) / steps, (last.z - first.z) / steps};
    const Vec3 cycle{last.x - first.x + step.x, last.y - first.y + step.y, last.z - first.z + step.z};
    auto at = [&](float time) {
        float frame = std::max(time, 0.0f) * animation.fps;
        Vec3 offset;
        if (loop) {
            const float cycles = std::floor(frame / float(frames));
            frame -= cycles * float(frames);
            offset = Vec3{cycle.x * cycles, cycle.y * cycles, cycle.z * cycles};
        } else {
            frame = std::min(frame, float(frames - 1));
        }
        const auto k = std::min(static_cast<uint32_t>(frame), frames - 1);
        const float t = frame - float(k);
        const Vec3 a = sample(k);
        const Vec3 b = k + 1 < frames ? sample(k + 1) : Vec3{a.x + step.x, a.y + step.y, a.z + step.z};
        return Vec3{offset.x + a.x + (b.x - a.x) * t, offset.y + a.y + (b.y - a.y) * t, offset.z + a.z + (b.z - a.z) * t};
    };
    const Vec3 a = at(from);
    const Vec3 b = at(to);
    return Vec3{b.x - a.x, b.y - a.y, b.z - a.z};
}

Quaternion slerp(const Quaternion& a, Quaternion b, float t) {
    if (t <= 0) return a;
    if (t >= 1) return b;
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) {
        b = Quaternion{-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }
    if (d > 0.9995f) return nlerp(a, b, t);
    const float angle = std::acos(std::min(d, 1.0f));
    const float inverse = 1.0f / std::sin(angle);
    const float wa = std::sin((1.0f - t) * angle) * inverse;
    const float wb = std::sin(t * angle) * inverse;
    return Quaternion{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
}

float blend_curve(float t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    return 0.5f - 0.5f * std::cos(t * 3.14159265f);
}

float blend_rate(float seconds) { return seconds > 0 ? 1.0f / seconds : std::numeric_limits<float>::infinity(); }

std::vector<Matrix4> blended_pose(const ModelHierarchy& hierarchy, std::span<const PoseTrack> base,
                                  std::span<const PoseTrack> overlays, std::span<const float> base_under_overlays,
                                  std::span<const PoseTrack> frozen, std::span<const CombinePose> combines) {
    const size_t node_count = hierarchy.nodes.size();
    std::vector<Matrix4> local(node_count);
    for (size_t i = 0; i < node_count; ++i) local[i] = hierarchy.nodes[i].transform;
    if (node_count == 0) return local;
    local[0].m[3] += hierarchy.root_translation.x;
    local[0].m[7] += hierarchy.root_translation.y;
    local[0].m[11] += hierarchy.root_translation.z;

    thread_local std::vector<NodeSample> base_records;
    thread_local std::vector<NodeSample> overlay_records;
    thread_local std::vector<uint8_t> base_counts;
    thread_local std::vector<uint8_t> overlay_counts;
    const size_t base_stride = std::max<size_t>(base.size(), 1);
    const size_t overlay_stride = std::max<size_t>(overlays.size(), 1);
    base_records.resize(node_count * base_stride);
    overlay_records.resize(node_count * overlay_stride);
    base_counts.assign(node_count, 0);
    overlay_counts.assign(node_count, 0);
    for (const PoseTrack& track : base) {
        if (track.animation) sample_track(track, node_count, base_stride, base_records, base_counts);
    }
    for (const PoseTrack& track : overlays) {
        if (track.animation) sample_track(track, node_count, overlay_stride, overlay_records, overlay_counts);
    }
    for (size_t node = 0; node < node_count; ++node) {
        const size_t base_count = base_counts[node];
        const size_t overlay_count = overlay_counts[node];
        if (base_count == 0 && overlay_count == 0) {
            if (node < frozen.size() && frozen[node].animation) {
                NodeSample held;
                if (sample_node(frozen[node], node, held)) local[node] = rotation_matrix(held.rotation, held.position);
            }
            continue;
        }
        NodeSample result;
        bool have = false;
        if (base_count > 0) {
            result = reduce(&base_records[node * base_stride], base_count);
            have = true;
        }
        if (overlay_count > 0) {
            const NodeSample overlay = reduce(&overlay_records[node * overlay_stride], overlay_count);
            if (have) {
                const float under = node < base_under_overlays.size() ? base_under_overlays[node] : 0.0f;
                const float sum = overlay.weight + under;
                const float t = blend_curve(sum > 0 ? overlay.weight / sum : 0.5f);
                result.rotation = slerp(result.rotation, overlay.rotation, t);
                result.position = lerp(result.position, overlay.position, t);
            } else {
                result = overlay;
            }
        }
        local[node] = rotation_matrix(result.rotation, result.position);
    }
    for (const CombinePose& combine : combines) apply_combine(combine, node_count, local);

    std::vector<Matrix4> pose(node_count);
    for (size_t i = 0; i < node_count; ++i) {
        const int parent = hierarchy.nodes[i].parent;
        pose[i] = parent < 0 ? local[i] : pose[parent] * local[i];
    }
    return pose;
}

std::vector<Matrix4> animation_pose(const ModelHierarchy& hierarchy, const Animation& animation, float time,
                                    bool lock_root_motion, const Vec3& root_anchor, const Animation* overlay,
                                    float overlay_time) {
    const PoseTrack base{&animation, time, 1.0f, lock_root_motion, root_anchor};
    if (!overlay) return blended_pose(hierarchy, std::span<const PoseTrack>(&base, 1));
    const PoseTrack top{overlay, overlay_time, 1.0f, lock_root_motion, root_anchor};
    return blended_pose(hierarchy, std::span<const PoseTrack>(&base, 1), std::span<const PoseTrack>(&top, 1));
}

}
