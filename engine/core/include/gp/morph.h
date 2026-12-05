#pragma once

#include "gp/math.h"
#include "gp/proto_mesh.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct MorphAnimation {
    enum Flags : uint8_t { kDiscontinuous = 1, kLoop = 2, kShape = 4, kReference = 8 };

    std::string name;
    float blend_in = 0;
    float blend_out = 0;
    float duration = 0;
    int32_t layer = 0;
    float speed = 0;
    uint8_t flags = 0;
    uint32_t frame_count = 0;
    std::vector<uint32_t> vertices;
    std::vector<Vec3> samples;
};

struct MorphMesh {
    ProtoMesh base;
    std::vector<Vec3> positions;
    std::vector<MorphAnimation> animations;
};

bool load_morph_mesh(std::span<const std::byte> data, MorphMesh& mesh, std::string* error = nullptr);

class MorphPlayer {
public:
    explicit MorphPlayer(const MorphAnimation& animation, uint32_t seed = 1);

    void advance(float milliseconds);
    void restart();
    void apply(const std::vector<Vec3>& base, std::vector<Vec3>& out) const;
    uint32_t frame() const { return frame_; }
    uint32_t next_frame() const { return next_; }
    float fraction() const { return fraction_; }

private:
    uint32_t random_frame();

    const MorphAnimation& animation_;
    uint32_t seed_;
    float position_ = 0;
    float fraction_ = 0;
    uint32_t frame_ = 0;
    uint32_t next_ = 1;
};

}
