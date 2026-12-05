#pragma once

#include "gp/math.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <vector>

namespace gp {

constexpr uint32_t kNeutralLight = 0xFF808080u;
constexpr uint32_t kIndoorLightMask = 0x00FFFFFFu;
constexpr uint16_t kOutdoorVertex = 1;
constexpr uint16_t kNoLightmap = 0xFFFF;
constexpr float kVertexLightScale = 2.0f;
constexpr float kLightmapScale = 2.0f;

struct Aabb {
    Vec3 min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max()};
    Vec3 max{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
             -std::numeric_limits<float>::max()};

    void extend(const Vec3& p) {
        min = Vec3{std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = Vec3{std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }

    bool empty() const { return min.x > max.x; }
    Vec3 center() const { return Vec3{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f}; }
    Vec3 extent() const { return Vec3{max.x - min.x, max.y - min.y, max.z - min.z}; }
};

struct LimbBox {
    Aabb bounds;
    bool oriented = false;
    Vec3 center;
    Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    Vec3 half;
};

bool limb_box_touches(const LimbBox& box, const Vec3& a, const Vec3& b, const Vec3& c);
bool aabb_overlap(const Aabb& a, const Aabb& b);

struct GeometryVertex {
    float position[3];
    float uv[2];
    uint32_t color;
    uint16_t lightmap_uv[2];
    uint16_t lightmap_layer;
    uint16_t reserved;
    uint32_t normal = 0;
    float uv2[2] = {0, 0};
    uint32_t sunlit = 0;
};

static_assert(sizeof(GeometryVertex) == 48);

constexpr size_t kPageBytes = 16384;

inline size_t page_bytes(size_t bytes) { return (bytes + kPageBytes - 1) / kPageBytes * kPageBytes; }

template <typename T>
struct PageAllocator {
    using value_type = T;
    PageAllocator() = default;
    template <typename U>
    PageAllocator(const PageAllocator<U>&) {}
    T* allocate(size_t count) {
        return static_cast<T*>(::operator new(page_bytes(count * sizeof(T)), std::align_val_t{kPageBytes}));
    }
    void deallocate(T* pointer, size_t) { ::operator delete(pointer, std::align_val_t{kPageBytes}); }
    template <typename U>
    bool operator==(const PageAllocator<U>&) const { return true; }
};

using GeometryVertices = std::vector<GeometryVertex, PageAllocator<GeometryVertex>>;
using GeometryIndices = std::vector<uint32_t, PageAllocator<uint32_t>>;

inline uint32_t pack_normal(const Vec3& n) {
    auto field = [](float v) {
        const int q = int(std::clamp(v, -1.0f, 1.0f) * 511.0f + (v < 0 ? -0.5f : 0.5f));
        return uint32_t(q) & 0x3FFu;
    };
    return field(n.x) | (field(n.y) << 10) | (field(n.z) << 20);
}

inline Vec3 unpack_normal(uint32_t bits) {
    auto field = [](uint32_t v) {
        const int32_t q = static_cast<int32_t>(v << 22) >> 22;
        return std::max(float(q) / 511.0f, -1.0f);
    };
    return Vec3{field(bits), field(bits >> 10), field(bits >> 20)};
}

struct DrawRange {
    uint32_t material = 0;
    uint32_t first_index = 0;
    uint32_t index_count = 0;
    uint32_t blend_material = UINT32_MAX;
};

}
