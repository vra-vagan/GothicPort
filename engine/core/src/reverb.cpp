#include "gp/reverb.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr int kCombTuning[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
constexpr int kAllpassTuning[4] = {556, 441, 341, 225};

}

void Reverb::configure(uint32_t sample_rate, float decay_seconds, float wet, float damp) {
    wet_ = std::clamp(wet, 0.0f, 1.0f);
    damp_ = std::clamp(damp, 0.0f, 0.95f);
    if (wet_ <= 0.001f) return;
    const float decay = std::max(decay_seconds, 0.1f);
    if (sample_rate == sample_rate_ && decay == decay_) return;
    sample_rate_ = sample_rate;
    decay_ = decay;
    const float scale = float(sample_rate) / 44100.0f;
    for (int i = 0; i < 8; ++i) {
        const size_t length = std::max<size_t>(size_t(float(kCombTuning[i]) * scale), 8);
        comb_[i].assign(length, 0.0f);
        comb_at_[i] = 0;
        store_[i] = 0;
        feedback_[i] = std::clamp(std::pow(10.0f, -3.0f * float(length) / (decay * float(sample_rate))), 0.0f, 0.98f);
    }
    for (int i = 0; i < 4; ++i) {
        const size_t length = std::max<size_t>(size_t(float(kAllpassTuning[i]) * scale), 8);
        allpass_[i].assign(length, 0.0f);
        allpass_at_[i] = 0;
    }
}

float Reverb::tick(float input) {
    float sum = 0;
    for (int c = 0; c < 8; ++c) {
        float& cell = comb_[c][comb_at_[c]];
        const float output = cell;
        store_[c] = output * (1.0f - damp_) + store_[c] * damp_;
        cell = input + store_[c] * feedback_[c];
        if (++comb_at_[c] >= comb_[c].size()) comb_at_[c] = 0;
        sum += output;
    }
    sum *= 0.125f;
    for (int a = 0; a < 4; ++a) {
        float& cell = allpass_[a][allpass_at_[a]];
        const float output = cell;
        cell = sum + output * 0.5f;
        sum = output - sum;
        if (++allpass_at_[a] >= allpass_[a].size()) allpass_at_[a] = 0;
    }
    return sum;
}

void Reverb::process(float* stereo, size_t frames) {
    if (wet_ <= 0.001f || comb_[0].empty()) return;
    for (size_t i = 0; i < frames; ++i) {
        const float sum = tick((stereo[i * 2] + stereo[i * 2 + 1]) * 0.25f);
        stereo[i * 2] += sum * wet_;
        stereo[i * 2 + 1] += sum * wet_;
    }
}

void Reverb::process_into(const float* input, float* output, size_t frames) {
    if (wet_ <= 0.001f || comb_[0].empty()) return;
    for (size_t i = 0; i < frames; ++i) {
        const float sum = tick((input[i * 2] + input[i * 2 + 1]) * 0.25f);
        output[i * 2] += sum * wet_;
        output[i * 2 + 1] += sum * wet_;
    }
}

}
