#pragma once

#include "gp/audio.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct DlsEnvelope {
    float attack = 0;
    float decay = 0;
    float sustain = 1.0f;
    float release = 0.1f;
};

struct DlsSampler {
    uint16_t unity_note = 60;
    int16_t fine_tune = 0;
    float attenuation = 0;
    bool loop = false;
    uint32_t loop_start = 0;
    uint32_t loop_length = 0;
};

struct DlsRegion {
    uint8_t key_low = 0;
    uint8_t key_high = 127;
    uint8_t velocity_low = 0;
    uint8_t velocity_high = 127;
    uint32_t wave = 0;
    bool own_sampler = false;
    DlsSampler sampler;
    bool own_envelope = false;
    DlsEnvelope envelope;
};

struct DlsInstrument {
    uint32_t bank = 0;
    uint32_t program = 0;
    bool drums = false;
    std::string name;
    DlsEnvelope envelope;
    std::vector<DlsRegion> regions;

    const DlsRegion* region_for(uint8_t note, uint8_t velocity) const;
};

struct DlsWave {
    uint32_t sample_rate = 22050;
    DlsSampler sampler;
    SampleBuffer samples;
};

class DlsCollection {
public:
    bool load(std::span<const std::byte> data, std::string* error = nullptr);

    const DlsInstrument* find(uint32_t patch) const;
    const DlsWave* wave(uint32_t index) const;

    const std::string& name() const { return name_; }
    const std::vector<DlsInstrument>& instruments() const { return instruments_; }
    size_t wave_count() const { return waves_.size(); }
    size_t sample_bytes() const { return sample_bytes_; }

private:
    std::string name_;
    std::vector<DlsInstrument> instruments_;
    std::vector<DlsWave> waves_;
    std::vector<uint32_t> pool_;
    size_t sample_bytes_ = 0;
};

float dls_time_cents(int32_t scale);
float dls_gain(float centibels);

}
