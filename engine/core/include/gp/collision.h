#pragma once

#include "gp/scene.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace gp {

class StaticCollision {
public:
    explicit StaticCollision(std::shared_ptr<const SceneGeometry> scene, float cell_size = 500.0f,
                             bool every_instance = false);

    bool segment_hits(const Vec3& from, const Vec3& to, const Vec3* skip_around = nullptr) const;
    bool segment_hits_except(const Vec3& from, const Vec3& to, uint32_t vob) const;
    bool first_hit(const Vec3& from, const Vec3& to, float& fraction, Vec3* normal = nullptr,
                   uint32_t* instance = nullptr) const;
    bool limb_hit(const LimbBox& box, MaterialGroup& group) const;
    void ignore_vob(uint32_t vob, bool on) const;
    size_t instance_count() const { return instances_.size(); }
    const SceneGeometry* scene() const { return scene_.get(); }

private:
    struct Entry {
        uint32_t instance = 0;
        std::array<float, 12> inverse{};
    };

    bool hits_instance(const Entry& entry, const Vec3& from, const Vec3& to) const;
    bool limb_touches_instance(uint32_t index, const LimbBox& box, MaterialGroup& group) const;
    bool segment_hits_skipping(const Vec3& from, const Vec3& to, const Vec3* skip_around, uint32_t skip_vob) const;
    bool owned_by(uint32_t instance, uint32_t vob) const;
    bool ignored(uint32_t instance) const;
    bool nearest_in_instance(const Entry& entry, const Vec3& from, const Vec3& to, float& best, Vec3& normal,
                             uint32_t* hit = nullptr) const;

    std::shared_ptr<const SceneGeometry> scene_;
    float cell_size_;
    float origin_x_ = 0;
    float origin_z_ = 0;
    int cells_x_ = 0;
    int cells_z_ = 0;
    Entry live(uint32_t index) const;

    std::vector<Entry> instances_;
    std::vector<uint32_t> moving_;
    std::vector<std::vector<uint32_t>> cells_;
    mutable std::vector<uint32_t> ignored_;
};

}
