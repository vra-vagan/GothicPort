#include "gp/sound_mixer.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kQuarterPi = 0.78539816f;
constexpr size_t kSendFrames = 8192;

void pan_gains(const PcmClip& clip, float pan, float& left, float& right) {
    pan = std::clamp(pan, -1.0f, 1.0f);
    if (clip.channels == 1) {
        const float angle = (pan + 1.0f) * kQuarterPi;
        left = std::cos(angle);
        right = std::sin(angle);
        return;
    }
    left = pan > 0 ? 1.0f - pan : 1.0f;
    right = pan < 0 ? 1.0f + pan : 1.0f;
}

}

void SoundMixer::set_sample_rate(uint32_t rate) {
    std::lock_guard<std::mutex> guard(mutex_);
    sample_rate_ = rate > 0 ? rate : 44100;
    send_.assign(kSendFrames * 2, 0.0f);
}

void SoundMixer::set_reverb(const ReverbPreset* preset) {
    std::lock_guard<std::mutex> guard(mutex_);
    reverb_on_ = preset != nullptr;
    if (preset) reverb_.configure(sample_rate_, preset->decay, preset->gain, 1.0f - preset->hf_ratio);
}

bool SoundMixer::start(uint32_t voice, std::shared_ptr<const PcmClip> clip, bool loop, float gain, float pan,
                       float pitch, float send) {
    if (!clip || clip->frames() < 2 || clip->channels == 0 || clip->channels > 2) return false;
    std::lock_guard<std::mutex> guard(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        if (voices_[i].id == voice) return true;
    }
    if (count_ >= voices_.size()) return false;
    Voice& slot = voices_[count_++];
    slot.id = voice;
    slot.step = double(clip->sample_rate) / double(sample_rate_) * double(pitch > 0 ? pitch : 1.0f);
    slot.clip = std::move(clip);
    slot.position = 0;
    slot.gain = gain;
    slot.target_gain = gain;
    slot.pan = pan;
    slot.target_pan = pan;
    slot.send = send;
    slot.target_send = send;
    slot.loop = loop;
    slot.stopping = false;
    return true;
}

void SoundMixer::set(uint32_t voice, float gain, float pan, float send) {
    std::lock_guard<std::mutex> guard(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        if (voices_[i].id != voice || voices_[i].stopping) continue;
        voices_[i].target_gain = gain;
        voices_[i].target_pan = pan;
        voices_[i].target_send = send;
    }
}

void SoundMixer::stop(uint32_t voice, bool immediate) {
    std::lock_guard<std::mutex> guard(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        if (voices_[i].id != voice) continue;
        voices_[i].stopping = true;
        voices_[i].target_gain = 0;
        if (immediate) voices_[i].gain = 0;
    }
}

void SoundMixer::stop_all() {
    std::lock_guard<std::mutex> guard(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        voices_[i].stopping = true;
        voices_[i].target_gain = 0;
    }
}

bool SoundMixer::playing(uint32_t voice) const {
    std::lock_guard<std::mutex> guard(mutex_);
    for (size_t i = 0; i < count_; ++i) {
        if (voices_[i].id == voice) return !voices_[i].stopping;
    }
    return false;
}

void SoundMixer::collect_finished(std::vector<uint32_t>& finished) {
    std::array<std::shared_ptr<const PcmClip>, kMaxVoices * 2> released;
    size_t released_count = 0;
    {
        std::lock_guard<std::mutex> guard(mutex_);
        finished.insert(finished.end(), finished_.begin(), finished_.begin() + long(finished_count_));
        finished_count_ = 0;
        for (size_t i = 0; i < retired_count_; ++i) released[released_count++] = std::move(retired_[i]);
        retired_count_ = 0;
    }
}

size_t SoundMixer::voices() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return count_;
}

void SoundMixer::retire(size_t index, bool played_out) {
    Voice& voice = voices_[index];
    if (played_out && finished_count_ < finished_.size()) finished_[finished_count_++] = voice.id;
    if (retired_count_ < retired_.size()) {
        retired_[retired_count_++] = std::move(voice.clip);
    } else {
        voice.clip.reset();
    }
    if (index + 1 < count_) voices_[index] = std::move(voices_[count_ - 1]);
    voices_[count_ - 1] = Voice{};
    --count_;
}

void SoundMixer::render(float* stereo, size_t frames) {
    std::fill(stereo, stereo + frames * 2, 0.0f);
    if (frames == 0) return;
    std::lock_guard<std::mutex> guard(mutex_);
    const float inverse = 1.0f / float(frames);
    const size_t send_frames = reverb_on_ ? std::min(frames, send_.size() / 2) : 0;
    if (send_frames > 0) std::fill(send_.begin(), send_.begin() + long(send_frames * 2), 0.0f);
    for (size_t v = 0; v < count_;) {
        Voice& voice = voices_[v];
        const PcmClip& clip = *voice.clip;
        const int16_t* samples = clip.samples.data();
        const size_t length = clip.frames();
        const uint32_t channels = clip.channels;
        float left_from = 0;
        float right_from = 0;
        float left_to = 0;
        float right_to = 0;
        pan_gains(clip, voice.pan, left_from, right_from);
        pan_gains(clip, voice.target_pan, left_to, right_to);
        left_from *= voice.gain;
        right_from *= voice.gain;
        left_to *= voice.target_gain;
        right_to *= voice.target_gain;
        bool ended = false;
        for (size_t i = 0; i < frames; ++i) {
            size_t index = size_t(voice.position);
            if (index + 1 >= length) {
                if (!voice.loop) {
                    ended = true;
                    break;
                }
                voice.position = std::fmod(voice.position, double(length - 1));
                index = size_t(voice.position);
            }
            const float fraction = float(voice.position - double(index));
            const float t = float(i) * inverse;
            const float left_gain = left_from + (left_to - left_from) * t;
            const float right_gain = right_from + (right_to - right_from) * t;
            float left = 0;
            float right = 0;
            if (channels == 1) {
                const float a = float(samples[index]);
                const float b = float(samples[index + 1]);
                left = right = (a + (b - a) * fraction) * (1.0f / 32768.0f);
            } else {
                const float a0 = float(samples[index * 2]);
                const float b0 = float(samples[index * 2 + 2]);
                const float a1 = float(samples[index * 2 + 1]);
                const float b1 = float(samples[index * 2 + 3]);
                left = (a0 + (b0 - a0) * fraction) * (1.0f / 32768.0f);
                right = (a1 + (b1 - a1) * fraction) * (1.0f / 32768.0f);
            }
            stereo[i * 2] += left * left_gain;
            stereo[i * 2 + 1] += right * right_gain;
            if (i < send_frames) {
                const float send = voice.send + (voice.target_send - voice.send) * t;
                send_[i * 2] += left * left_gain * send;
                send_[i * 2 + 1] += right * right_gain * send;
            }
            voice.position += voice.step;
        }
        voice.gain = voice.target_gain;
        voice.pan = voice.target_pan;
        voice.send = voice.target_send;
        if (ended) {
            retire(v, true);
            continue;
        }
        if (voice.stopping && voice.gain <= 0.0001f) {
            retire(v, false);
            continue;
        }
        ++v;
    }
    if (send_frames > 0) reverb_.process_into(send_.data(), stereo, send_frames);
    for (size_t i = 0; i < frames * 2; ++i) stereo[i] = std::clamp(stereo[i], -1.0f, 1.0f);
}

}
