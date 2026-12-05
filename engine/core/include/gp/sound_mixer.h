#pragma once

#include "gp/audio.h"
#include "gp/reverb.h"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace gp {

class SoundMixer {
public:
    static constexpr size_t kMaxVoices = 64;

    void set_sample_rate(uint32_t rate);
    void set_reverb(const ReverbPreset* preset);
    uint32_t sample_rate() const { return sample_rate_; }

    bool start(uint32_t voice, std::shared_ptr<const PcmClip> clip, bool loop, float gain, float pan,
               float pitch = 1.0f, float send = 0);
    void set(uint32_t voice, float gain, float pan, float send = 0);
    void stop(uint32_t voice, bool immediate = false);
    void stop_all();
    bool playing(uint32_t voice) const;
    void collect_finished(std::vector<uint32_t>& finished);
    size_t voices() const;

    void render(float* stereo, size_t frames);

private:
    struct Voice {
        uint32_t id = 0;
        std::shared_ptr<const PcmClip> clip;
        double position = 0;
        double step = 1.0;
        float gain = 0;
        float target_gain = 0;
        float pan = 0;
        float target_pan = 0;
        float send = 0;
        float target_send = 0;
        bool loop = false;
        bool stopping = false;
    };

    void retire(size_t index, bool played_out);

    mutable std::mutex mutex_;
    std::array<Voice, kMaxVoices> voices_;
    size_t count_ = 0;
    std::array<uint32_t, kMaxVoices * 2> finished_{};
    size_t finished_count_ = 0;
    std::array<std::shared_ptr<const PcmClip>, kMaxVoices * 2> retired_;
    size_t retired_count_ = 0;
    uint32_t sample_rate_ = 44100;
    Reverb reverb_;
    std::vector<float> send_;
    bool reverb_on_ = false;
};

}
