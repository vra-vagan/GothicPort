#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace gp {

class Reverb {
public:
    void configure(uint32_t sample_rate, float decay_seconds, float wet, float damp = 0.25f);
    void process(float* stereo, size_t frames);
    void process_into(const float* input, float* output, size_t frames);
    bool active() const { return wet_ > 0.001f; }

private:
    float tick(float input);

    std::vector<float> comb_[8];
    std::vector<float> allpass_[4];
    float store_[8] = {};
    float feedback_[8] = {};
    size_t comb_at_[8] = {};
    size_t allpass_at_[4] = {};
    uint32_t sample_rate_ = 0;
    float decay_ = 0;
    float damp_ = 0.25f;
    float wet_ = 0;
};

}
