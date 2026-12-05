#include "gp/dls.h"

#include "gp/riff.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr uint32_t kDls = riff_tag('D', 'L', 'S', ' ');
constexpr uint32_t kLins = riff_tag('l', 'i', 'n', 's');
constexpr uint32_t kIns = riff_tag('i', 'n', 's', ' ');
constexpr uint32_t kInsh = riff_tag('i', 'n', 's', 'h');
constexpr uint32_t kLrgn = riff_tag('l', 'r', 'g', 'n');
constexpr uint32_t kRgn = riff_tag('r', 'g', 'n', ' ');
constexpr uint32_t kRgn2 = riff_tag('r', 'g', 'n', '2');
constexpr uint32_t kRgnh = riff_tag('r', 'g', 'n', 'h');
constexpr uint32_t kWsmp = riff_tag('w', 's', 'm', 'p');
constexpr uint32_t kWlnk = riff_tag('w', 'l', 'n', 'k');
constexpr uint32_t kLart = riff_tag('l', 'a', 'r', 't');
constexpr uint32_t kLar2 = riff_tag('l', 'a', 'r', '2');
constexpr uint32_t kArt1 = riff_tag('a', 'r', 't', '1');
constexpr uint32_t kArt2 = riff_tag('a', 'r', 't', '2');
constexpr uint32_t kPtbl = riff_tag('p', 't', 'b', 'l');
constexpr uint32_t kWvpl = riff_tag('w', 'v', 'p', 'l');
constexpr uint32_t kWave = riff_tag('w', 'a', 'v', 'e');
constexpr uint32_t kFmt = riff_tag('f', 'm', 't', ' ');
constexpr uint32_t kData = riff_tag('d', 'a', 't', 'a');
constexpr uint32_t kInfo = riff_tag('I', 'N', 'F', 'O');
constexpr uint32_t kInam = riff_tag('I', 'N', 'A', 'M');

constexpr uint16_t kDestAttack = 0x0206;
constexpr uint16_t kDestDecay = 0x0207;
constexpr uint16_t kDestRelease = 0x0209;
constexpr uint16_t kDestSustain = 0x020A;

std::string ascii_text(std::span<const std::byte> data) {
    std::string text;
    for (std::byte b : data) {
        const char c = char(std::to_integer<uint8_t>(b));
        if (c == 0) break;
        text.push_back(c);
    }
    return text;
}

bool read_sampler(std::span<const std::byte> body, DlsSampler& sampler) {
    if (body.size() < 20) return false;
    const uint32_t header = riff_u32(body, 0);
    sampler.unity_note = riff_u16(body, 4);
    sampler.fine_tune = riff_i16(body, 6);
    sampler.attenuation = float(riff_i32(body, 8)) / 65536.0f;
    const uint32_t loops = riff_u32(body, 16);
    sampler.loop = false;
    if (loops > 0 && header + 16 <= body.size()) {
        sampler.loop = true;
        sampler.loop_start = riff_u32(body, header + 8);
        sampler.loop_length = riff_u32(body, header + 12);
    }
    return true;
}

void read_articulation(std::span<const std::byte> body, DlsEnvelope& envelope, bool& found) {
    RiffReader reader(body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id != kArt1 && chunk.id != kArt2) continue;
        const uint32_t header = riff_u32(chunk.body, 0);
        const uint32_t count = riff_u32(chunk.body, 4);
        for (uint32_t i = 0; i < count; ++i) {
            const size_t offset = header + size_t(i) * 12;
            if (offset + 12 > chunk.body.size()) break;
            if (riff_u16(chunk.body, offset) != 0 || riff_u16(chunk.body, offset + 2) != 0) continue;
            const uint16_t destination = riff_u16(chunk.body, offset + 4);
            const int32_t scale = riff_i32(chunk.body, offset + 8);
            if (destination == kDestAttack) {
                envelope.attack = dls_time_cents(scale);
                found = true;
            } else if (destination == kDestDecay) {
                envelope.decay = dls_time_cents(scale);
                found = true;
            } else if (destination == kDestRelease) {
                envelope.release = dls_time_cents(scale);
                found = true;
            } else if (destination == kDestSustain) {
                envelope.sustain = std::clamp(float(scale) / 65536.0f / 1000.0f, 0.0f, 1.0f);
                found = true;
            }
        }
    }
}

}

float dls_time_cents(int32_t scale) {
    if (scale <= -0x40000000) return 0;
    return std::pow(2.0f, (float(scale) / 65536.0f) / 1200.0f);
}

float dls_gain(float centibels) { return std::pow(10.0f, centibels / 200.0f); }

const DlsRegion* DlsInstrument::region_for(uint8_t note, uint8_t velocity) const {
    const DlsRegion* fallback = nullptr;
    for (const DlsRegion& region : regions) {
        if (note < region.key_low || note > region.key_high) continue;
        if (velocity >= region.velocity_low && velocity <= region.velocity_high) return &region;
        if (!fallback) fallback = &region;
    }
    return fallback;
}

bool DlsCollection::load(std::span<const std::byte> data, std::string* error) {
    RiffChunk top;
    if (!riff_open(data, kDls, top, error)) return false;
    instruments_.clear();
    waves_.clear();
    pool_.clear();
    sample_bytes_ = 0;
    std::vector<uint32_t> cues;
    std::vector<size_t> offsets;
    RiffReader reader(top.body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id == kPtbl) {
            const uint32_t header = riff_u32(chunk.body, 0);
            const uint32_t count = riff_u32(chunk.body, 4);
            cues.resize(count);
            for (uint32_t i = 0; i < count; ++i) cues[i] = riff_u32(chunk.body, header + size_t(i) * 4);
        } else if (chunk.id == kRiffList && chunk.form == kInfo) {
            RiffReader info(chunk.body);
            RiffChunk entry;
            while (info.next(entry)) {
                if (entry.id == kInam) name_ = ascii_text(entry.body);
            }
        } else if (chunk.id == kRiffList && chunk.form == kLins) {
            RiffReader list(chunk.body);
            RiffChunk item;
            while (list.next(item)) {
                if (!item.is_list() || item.form != kIns) continue;
                DlsInstrument instrument;
                bool envelope_found = false;
                RiffReader parts(item.body);
                RiffChunk part;
                while (parts.next(part)) {
                    if (part.id == kInsh) {
                        const uint32_t bank = riff_u32(part.body, 4);
                        instrument.bank = bank & 0x7FFFu;
                        instrument.drums = (bank & 0x80000000u) != 0;
                        instrument.program = riff_u32(part.body, 8) & 0x7Fu;
                    } else if (part.id == kRiffList && (part.form == kLart || part.form == kLar2)) {
                        read_articulation(part.body, instrument.envelope, envelope_found);
                    } else if (part.id == kRiffList && part.form == kInfo) {
                        RiffReader info(part.body);
                        RiffChunk entry;
                        while (info.next(entry)) {
                            if (entry.id == kInam) instrument.name = ascii_text(entry.body);
                        }
                    }
                }
                RiffReader again(item.body);
                while (again.next(part)) {
                    if (!part.is_list() || part.form != kLrgn) continue;
                    RiffReader list_regions(part.body);
                    RiffChunk region_chunk;
                    while (list_regions.next(region_chunk)) {
                        if (!region_chunk.is_list()) continue;
                        if (region_chunk.form != kRgn && region_chunk.form != kRgn2) continue;
                        DlsRegion region;
                        region.envelope = instrument.envelope;
                        RiffReader fields(region_chunk.body);
                        RiffChunk field;
                        while (fields.next(field)) {
                            if (field.id == kRgnh && field.body.size() >= 12) {
                                region.key_low = uint8_t(riff_u16(field.body, 0));
                                region.key_high = uint8_t(riff_u16(field.body, 2));
                                region.velocity_low = uint8_t(riff_u16(field.body, 4));
                                region.velocity_high = uint8_t(riff_u16(field.body, 6));
                            } else if (field.id == kWsmp) {
                                region.own_sampler = read_sampler(field.body, region.sampler);
                            } else if (field.id == kWlnk && field.body.size() >= 12) {
                                region.wave = riff_u32(field.body, 8);
                            } else if (field.id == kRiffList && (field.form == kLart || field.form == kLar2)) {
                                read_articulation(field.body, region.envelope, region.own_envelope);
                            }
                        }
                        instrument.regions.push_back(region);
                    }
                }
                instruments_.push_back(std::move(instrument));
            }
        } else if (chunk.id == kRiffList && chunk.form == kWvpl) {
            RiffReader list(chunk.body);
            RiffChunk item;
            while (list.next(item)) {
                if (!item.is_list() || item.form != kWave) continue;
                offsets.push_back(list.offset());
                DlsWave wave;
                WaveFormat format;
                std::span<const std::byte> payload;
                bool have_format = false;
                RiffReader fields(item.body);
                RiffChunk field;
                while (fields.next(field)) {
                    if (field.id == kFmt) {
                        have_format = read_wave_format(field.body, format, nullptr);
                    } else if (field.id == kData) {
                        payload = field.body;
                    } else if (field.id == kWsmp) {
                        read_sampler(field.body, wave.sampler);
                    }
                }
                if (have_format && !payload.empty() && format.channels >= 1 && format.channels <= 2) {
                    const size_t count = wave_frame_count(format, payload.size()) * format.channels;
                    if (count > 0 && !wave.samples.allocate(count)) {
                        if (error) *error = "no memory for the DLS waves";
                        instruments_.clear();
                        waves_.clear();
                        pool_.clear();
                        sample_bytes_ = 0;
                        return false;
                    }
                    size_t written = 0;
                    if (count > 0 && decode_wave_into(format, payload, wave.samples.data(), count, written, nullptr)) {
                        wave.sample_rate = format.sample_rate;
                        if (format.channels == 2) {
                            const size_t frames = written / 2;
                            int16_t* data = wave.samples.data();
                            for (size_t i = 0; i < frames; ++i) {
                                data[i] = int16_t((int(data[i * 2]) + int(data[i * 2 + 1])) / 2);
                            }
                            written = frames;
                        }
                        wave.samples.truncate(written);
                    } else {
                        wave.samples.clear();
                    }
                }
                sample_bytes_ += wave.samples.bytes();
                waves_.push_back(std::move(wave));
            }
        }
    }
    pool_.resize(cues.size(), 0);
    for (size_t i = 0; i < cues.size(); ++i) {
        const auto found = std::find(offsets.begin(), offsets.end(), size_t(cues[i]));
        pool_[i] = found != offsets.end() ? uint32_t(found - offsets.begin()) : uint32_t(i);
    }
    if (instruments_.empty() && waves_.empty()) {
        if (error) *error = "DLS collection has no instruments and no waves";
        return false;
    }
    return true;
}

const DlsInstrument* DlsCollection::find(uint32_t patch) const {
    const bool drums = (patch & 0x80000000u) != 0;
    const uint32_t program = patch & 0x7Fu;
    const uint32_t bank = ((patch >> 8) & 0x7Fu) | (((patch >> 16) & 0x7Fu) << 8);
    const DlsInstrument* fallback = nullptr;
    for (const DlsInstrument& instrument : instruments_) {
        if (instrument.program != program) continue;
        if (instrument.bank == bank && instrument.drums == drums) return &instrument;
        if (!fallback) fallback = &instrument;
    }
    return fallback;
}

const DlsWave* DlsCollection::wave(uint32_t index) const {
    const uint32_t resolved = index < pool_.size() ? pool_[index] : index;
    if (resolved >= waves_.size()) return nullptr;
    return &waves_[resolved];
}

}
