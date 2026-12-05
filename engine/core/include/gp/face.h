#pragma once

#include "gp/morph.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace gp {

class FaceAnimator {
public:
    explicit FaceAnimator(std::shared_ptr<const MorphMesh> mesh);

    void start(const std::string& name, float intensity, float hold);
    void stop(const std::string& name);
    void add_random(const std::string& name, float min, float min_variation, float max, float max_variation,
                    float probability);
    void advance(float milliseconds);
    bool active() const { return !active_.empty(); }
    void positions(std::vector<Vec3>& out) const;
    const MorphMesh& mesh() const { return *mesh_; }

private:
    struct Active {
        const MorphAnimation* animation = nullptr;
        float weight = 0;
        float target = 1;
        float hold = 0;
        int state = 0;
        MorphPlayer player;
    };
    struct Random {
        const MorphAnimation* animation = nullptr;
        float timer = 0;
        float min = 0;
        float min_variation = 0;
        float max = 0;
        float max_variation = 0;
        float probability = 0;
    };

    const MorphAnimation* find(const std::string& name) const;
    void start(const MorphAnimation* animation, float intensity, float hold);
    float random01();

    std::shared_ptr<const MorphMesh> mesh_;
    const MorphAnimation* reference_ = nullptr;
    std::vector<std::unique_ptr<Active>> active_;
    std::vector<Random> randoms_;
    uint32_t seed_ = 1;
};

}
