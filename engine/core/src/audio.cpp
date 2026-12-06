#include "gp/audio.h"

#include "gp/binary_reader.h"
#include "gp/mapped_file.h"
#include "gp/population.h"
#include "gp/vfs.h"
#include "gp/zones.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace gp {

namespace {

constexpr float kVoiceTimeout = 60.0f;
constexpr float kMinDistanceFactor = 0.3f;
constexpr float kDaytimeFadeWindow = 0.1f;
constexpr float kFadeSeconds = 0.25f;
constexpr float kSound3DDefaultRadius = 3500.0f;
constexpr float kStealLevel = 0.05f;
constexpr float kObstructionPeriodMs = 1000.0f;
constexpr float kAmbientObstruction = 0.7f;
constexpr float kAutoEaseMs = 1000.0f;
constexpr float kPi = 3.14159265f;
constexpr float kRainDamping = 0.25f;
constexpr float kCollisionRadius = 2500.0f;
constexpr float kCollisionMinSpeed2 = 6400.0f;
constexpr float kCollisionVolumeScale = 0.005f;
constexpr float kCollisionMinVolume = 0.6f;
constexpr char kMediumLetters[] = "MIOL";
constexpr float kRainSoundRate = 0.0005f;
constexpr float kRainParticles = 1024.0f;

constexpr uint16_t kWaveFormatPcm = 0x0001;
constexpr uint16_t kWaveFormatMsAdpcm = 0x0002;
constexpr uint16_t kWaveFormatImaAdpcm = 0x0011;
constexpr uint16_t kWaveFormatExtensible = 0xFFFE;

constexpr int kMsAdaptTable[16] = {230, 230, 230, 230, 307, 409, 512, 614,
                                  768, 614, 512, 409, 307, 230, 230, 230};

constexpr int16_t kMsDefaultCoefficients[14] = {256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232};

constexpr int kImaStepTable[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

constexpr int kImaIndexTable[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

int16_t ima_sample(uint8_t nibble, int& predictor, int& index) {
    const int step = kImaStepTable[index];
    int difference = step >> 3;
    if (nibble & 1) difference += step >> 2;
    if (nibble & 2) difference += step >> 1;
    if (nibble & 4) difference += step;
    if (nibble & 8) difference = -difference;
    predictor = std::clamp(predictor + difference, -32768, 32767);
    index = std::clamp(index + kImaIndexTable[nibble & 15], 0, 88);
    return static_cast<int16_t>(predictor);
}

struct SampleSink {
    int16_t* out = nullptr;
    size_t capacity = 0;
    size_t count = 0;

    void push(int16_t value) {
        if (count < capacity) out[count++] = value;
    }
    bool full() const { return count >= capacity; }
};

bool decode_ima_adpcm(std::span<const std::byte> data, uint32_t channels, uint32_t block_align, SampleSink& sink,
                      std::string* error) {
    const uint32_t header = 4 * channels;
    if (channels == 0 || channels > 2 || block_align <= header) {
        if (error) *error = "unsupported IMA ADPCM layout";
        return false;
    }
    int predictor[2] = {};
    int index[2] = {};
    const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
    for (size_t offset = 0; offset + header <= data.size() && !sink.full(); offset += block_align) {
        const size_t end = std::min<size_t>(offset + block_align, data.size());
        for (uint32_t c = 0; c < channels; ++c) {
            predictor[c] = static_cast<int16_t>(uint16_t(bytes[offset + c * 4]) | (uint16_t(bytes[offset + c * 4 + 1]) << 8));
            index[c] = std::clamp(int(bytes[offset + c * 4 + 2]), 0, 88);
            sink.push(static_cast<int16_t>(predictor[c]));
        }
        size_t position = offset + header;
        if (channels == 1) {
            for (; position < end; ++position) {
                sink.push(ima_sample(bytes[position] & 0x0F, predictor[0], index[0]));
                sink.push(ima_sample(bytes[position] >> 4, predictor[0], index[0]));
            }
            continue;
        }
        while (position + 8 <= end) {
            int16_t left[8];
            int16_t right[8];
            for (int k = 0; k < 4; ++k) {
                const uint8_t byte = bytes[position + k];
                left[k * 2] = ima_sample(byte & 0x0F, predictor[0], index[0]);
                left[k * 2 + 1] = ima_sample(byte >> 4, predictor[0], index[0]);
            }
            for (int k = 0; k < 4; ++k) {
                const uint8_t byte = bytes[position + 4 + k];
                right[k * 2] = ima_sample(byte & 0x0F, predictor[1], index[1]);
                right[k * 2 + 1] = ima_sample(byte >> 4, predictor[1], index[1]);
            }
            for (int k = 0; k < 8; ++k) {
                sink.push(left[k]);
                sink.push(right[k]);
            }
            position += 8;
        }
    }
    return true;
}

bool decode_ms_adpcm(std::span<const std::byte> data, const WaveFormat& format, SampleSink& sink,
                     std::string* error) {
    const uint32_t channels = format.channels;
    const uint32_t header = 7 * channels;
    if (channels == 0 || channels > 2 || format.block_align <= header) {
        if (error) *error = "unsupported MS ADPCM layout";
        return false;
    }
    const int16_t* coefficients = kMsDefaultCoefficients;
    size_t pairs = 7;
    if (format.coefficients.size() >= 2) {
        coefficients = format.coefficients.data();
        pairs = format.coefficients.size() / 2;
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
    for (size_t offset = 0; offset + header <= data.size() && !sink.full(); offset += format.block_align) {
        const size_t end = std::min<size_t>(offset + format.block_align, data.size());
        int coefficient[2][2] = {};
        int delta[2] = {};
        int sample1[2] = {};
        int sample2[2] = {};
        for (uint32_t c = 0; c < channels; ++c) {
            const size_t index = std::min<size_t>(bytes[offset + c], pairs - 1);
            coefficient[c][0] = coefficients[index * 2];
            coefficient[c][1] = coefficients[index * 2 + 1];
        }
        for (uint32_t c = 0; c < channels; ++c) {
            delta[c] = static_cast<int16_t>(uint16_t(bytes[offset + channels + c * 2]) |
                                            (uint16_t(bytes[offset + channels + c * 2 + 1]) << 8));
        }
        for (uint32_t c = 0; c < channels; ++c) {
            sample1[c] = static_cast<int16_t>(uint16_t(bytes[offset + 3 * channels + c * 2]) |
                                              (uint16_t(bytes[offset + 3 * channels + c * 2 + 1]) << 8));
        }
        for (uint32_t c = 0; c < channels; ++c) {
            sample2[c] = static_cast<int16_t>(uint16_t(bytes[offset + 5 * channels + c * 2]) |
                                              (uint16_t(bytes[offset + 5 * channels + c * 2 + 1]) << 8));
        }
        for (uint32_t c = 0; c < channels; ++c) sink.push(static_cast<int16_t>(sample2[c]));
        for (uint32_t c = 0; c < channels; ++c) sink.push(static_cast<int16_t>(sample1[c]));
        uint32_t channel = 0;
        for (size_t position = offset + header; position < end; ++position) {
            for (int half = 0; half < 2; ++half) {
                const int nibble = half == 0 ? (bytes[position] >> 4) : (bytes[position] & 0x0F);
                const int signed_nibble = nibble >= 8 ? nibble - 16 : nibble;
                const uint32_t c = channels == 1 ? 0 : channel;
                int predicted = (sample1[c] * coefficient[c][0] + sample2[c] * coefficient[c][1]) / 256;
                predicted = std::clamp(predicted + signed_nibble * delta[c], -32768, 32767);
                sample2[c] = sample1[c];
                sample1[c] = predicted;
                delta[c] = std::max(kMsAdaptTable[nibble] * delta[c] / 256, 16);
                sink.push(static_cast<int16_t>(predicted));
                if (channels == 2) channel ^= 1;
            }
        }
    }
    return true;
}

uint32_t read_u32(const std::byte* p) {
    uint32_t value = 0;
    std::memcpy(&value, p, 4);
    return value;
}

uint16_t read_u16(const std::byte* p) {
    uint16_t value = 0;
    std::memcpy(&value, p, 2);
    return value;
}

std::string upper_name(std::string_view name) { return to_upper_ascii(name); }

bool is_wav_name(std::string_view name) {
    return name.size() > 4 && to_upper_ascii(name.substr(name.size() - 4)) == ".WAV";
}

bool inside_box(const Aabb& box, const Vec3& p) {
    return p.x >= box.min.x && p.x <= box.max.x && p.y >= box.min.y && p.y <= box.max.y && p.z >= box.min.z &&
           p.z <= box.max.z;
}

float wrap_hours(float hours) {
    hours = std::fmod(hours, 24.0f);
    return hours < 0 ? hours + 24.0f : hours;
}

Vec3 normalized(const Vec3& v) {
    const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return length > 1e-6f ? Vec3{v.x / length, v.y / length, v.z / length} : Vec3{0, 0, 1};
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

}

bool read_wave_format(std::span<const std::byte> chunk, WaveFormat& format, std::string* error) {
    if (chunk.size() < 16) {
        if (error) *error = "wave format chunk too short";
        return false;
    }
    format.format = read_u16(chunk.data());
    format.channels = read_u16(chunk.data() + 2);
    format.sample_rate = read_u32(chunk.data() + 4);
    format.block_align = read_u16(chunk.data() + 12);
    format.bits = read_u16(chunk.data() + 14);
    format.coefficients.clear();
    if (format.format == kWaveFormatExtensible && chunk.size() >= 26) {
        format.format = read_u16(chunk.data() + 24);
    } else if (format.format == kWaveFormatMsAdpcm && chunk.size() >= 22) {
        const size_t pairs = read_u16(chunk.data() + 20);
        const size_t available = (chunk.size() - 22) / 4;
        format.coefficients.resize(std::min(pairs, available) * 2);
        for (size_t i = 0; i < format.coefficients.size(); ++i) {
            format.coefficients[i] = static_cast<int16_t>(read_u16(chunk.data() + 22 + i * 2));
        }
    }
    return true;
}

size_t wave_frame_count(const WaveFormat& format, size_t data_size) {
    if (format.channels == 0) return 0;
    if (format.format == kWaveFormatPcm) {
        const size_t bytes = format.bits == 8 ? 1 : 2;
        return data_size / (bytes * format.channels);
    }
    if (format.block_align == 0) return 0;
    const size_t blocks = data_size / format.block_align;
    const size_t tail = data_size % format.block_align;
    if (format.format == kWaveFormatImaAdpcm) {
        const size_t header = 4 * format.channels;
        if (format.block_align <= header) return 0;
        const size_t per_block = (format.block_align - header) * 2 / format.channels + 1;
        return blocks * per_block + (tail > header ? (tail - header) * 2 / format.channels + 1 : 0);
    }
    if (format.format == kWaveFormatMsAdpcm) {
        const size_t header = 7 * format.channels;
        if (format.block_align <= header) return 0;
        const size_t per_block = (format.block_align - header) * 2 / format.channels + 2;
        return blocks * per_block + (tail > header ? (tail - header) * 2 / format.channels + 2 : 0);
    }
    return 0;
}

bool decode_wave_into(const WaveFormat& format, std::span<const std::byte> data, int16_t* out, size_t capacity,
                      size_t& written, std::string* error) {
    written = 0;
    if (format.channels == 0 || format.channels > 2 || format.sample_rate == 0) {
        if (error) *error = "unsupported wav format";
        return false;
    }
    if (!out && capacity > 0) {
        if (error) *error = "no output buffer";
        return false;
    }
    SampleSink sink{out, capacity, 0};
    bool ok = true;
    if (format.format == kWaveFormatPcm && format.bits == 16) {
        const size_t count = std::min(data.size() / 2, capacity);
        if (count > 0) std::memcpy(out, data.data(), count * 2);
        sink.count = count;
    } else if (format.format == kWaveFormatPcm && format.bits == 8) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(data.data());
        const size_t count = std::min(data.size(), capacity);
        for (size_t i = 0; i < count; ++i) out[i] = static_cast<int16_t>((int(bytes[i]) - 128) * 256);
        sink.count = count;
    } else if (format.format == kWaveFormatImaAdpcm && format.bits == 4) {
        ok = decode_ima_adpcm(data, format.channels, format.block_align, sink, error);
    } else if (format.format == kWaveFormatMsAdpcm && format.bits == 4) {
        ok = decode_ms_adpcm(data, format, sink, error);
    } else {
        if (error) *error = "unsupported wav encoding";
        return false;
    }
    written = sink.count - sink.count % format.channels;
    return ok;
}

bool decode_wave_data(const WaveFormat& format, std::span<const std::byte> data, AudioClip& clip,
                      std::string* error) {
    if (format.channels == 0 || format.channels > 2 || format.sample_rate == 0) {
        if (error) *error = "unsupported wav format";
        return false;
    }
    clip.sample_rate = format.sample_rate;
    clip.channels = format.channels;
    clip.samples.clear();
    const size_t capacity = wave_frame_count(format, data.size()) * format.channels;
    if (capacity == 0) {
        if (error) *error = "unsupported wav encoding";
        return false;
    }
    clip.samples.resize(capacity);
    size_t written = 0;
    if (!decode_wave_into(format, data, clip.samples.data(), capacity, written, error)) {
        clip.samples.clear();
        return false;
    }
    clip.samples.resize(written);
    return true;
}

bool SampleBuffer::allocate(size_t count) {
    data_.reset();
    size_ = 0;
    if (count == 0) return true;
    if (count > (size_t(1) << 40) / sizeof(int16_t)) return false;
    data_.reset(new (std::nothrow) int16_t[count]);
    if (!data_) return false;
    size_ = count;
    return true;
}

void SampleBuffer::clear() {
    data_.reset();
    size_ = 0;
}

namespace {

constexpr float kSemitoneUp = 1.05946f;
constexpr float kSemitoneDown = 0.943874f;
constexpr float kRandMax = 32767.0f;

int crt_rand(uint32_t& state) {
    state = state * 214013u + 2531011u;
    return int((state >> 16) & 0x7FFFu);
}

float semitones(float steps) {
    if (steps < 0) return std::pow(kSemitoneDown, -steps);
    if (steps > 0) return std::pow(kSemitoneUp, steps);
    return 1.0f;
}

}

namespace {

bool split_wav(std::span<const std::byte> data, WaveFormat& format, std::span<const std::byte>& payload,
               std::string* error) {
    const auto fail = [&](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (data.size() < 44) return fail("wav too short");
    if (std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "WAVE", 4) != 0) {
        return fail("not a RIFF/WAVE file");
    }
    bool have_format = false;
    size_t position = 12;
    while (position + 8 <= data.size()) {
        const uint32_t length = read_u32(data.data() + position + 4);
        const size_t body = position + 8;
        const size_t available = std::min<size_t>(length, data.size() - body);
        if (std::memcmp(data.data() + position, "fmt ", 4) == 0) {
            if (!read_wave_format(data.subspan(body, available), format, error)) return false;
            have_format = true;
        } else if (std::memcmp(data.data() + position, "data", 4) == 0) {
            payload = data.subspan(body, available);
        }
        position = body + length + (length & 1);
    }
    if (!have_format) return fail("wav has no format chunk");
    if (payload.empty()) return fail("wav has no data chunk");
    return true;
}

}

bool decode_wav(std::span<const std::byte> data, AudioClip& clip, std::string* error) {
    WaveFormat format;
    std::span<const std::byte> payload;
    if (!split_wav(data, format, payload, error)) return false;
    return decode_wave_data(format, payload, clip, error);
}

bool wav_info(std::span<const std::byte> data, WaveFormat& format, size_t& frames, std::string* error) {
    std::span<const std::byte> payload;
    if (!split_wav(data, format, payload, error)) return false;
    frames = wave_frame_count(format, payload.size());
    if (frames == 0 || format.channels == 0 || format.channels > 2) {
        if (error) *error = "unsupported wav encoding";
        return false;
    }
    return true;
}

ClipLoad load_pcm_clip(std::span<const std::byte> data, size_t max_bytes, PcmClip& clip, std::string* error) {
    clip.samples.clear();
    WaveFormat format;
    std::span<const std::byte> payload;
    if (!split_wav(data, format, payload, error)) return ClipLoad::Invalid;
    const size_t frames = wave_frame_count(format, payload.size());
    if (frames == 0 || format.channels == 0 || format.channels > 2 || format.sample_rate == 0) {
        if (error) *error = "unsupported wav encoding";
        return ClipLoad::Invalid;
    }
    const size_t count = frames * format.channels;
    if (count > max_bytes / sizeof(int16_t)) {
        if (error) *error = "clip larger than the budget allows";
        return ClipLoad::TooLarge;
    }
    if (!clip.samples.allocate(count)) {
        if (error) *error = "no memory for the clip";
        return ClipLoad::OutOfMemory;
    }
    size_t written = 0;
    if (!decode_wave_into(format, payload, clip.samples.data(), count, written, error) || written == 0) {
        clip.samples.clear();
        return ClipLoad::Invalid;
    }
    clip.samples.truncate(written);
    clip.sample_rate = format.sample_rate;
    clip.channels = format.channels;
    return ClipLoad::Loaded;
}

bool wav_duration(std::span<const std::byte> data, float& seconds, std::string* error) {
    WaveFormat format;
    std::span<const std::byte> payload;
    if (!split_wav(data, format, payload, error)) return false;
    const size_t frames = wave_frame_count(format, payload.size());
    if (format.sample_rate == 0 || frames == 0) {
        if (error) *error = "unsupported wav encoding";
        return false;
    }
    seconds = float(frames) / float(format.sample_rate);
    return true;
}

float subtitle_seconds(float clip_seconds, size_t text_length) {
    if (clip_seconds > 0.05f) return clip_seconds;
    return std::clamp(float(text_length) * 0.1f, 1.0f, 8.0f);
}

bool SfxTable::load(const std::string& game_dir, std::string* error) {
    const std::string path = find_compiled_script(game_dir, "SFX.DAT");
    if (path.empty()) {
        if (error) *error = "no SFX.DAT in " + game_dir;
        return false;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return false;
    DaedalusScript script;
    if (!script.load(file->bytes(), error)) return false;
    return load_script(script, error);
}

bool SfxTable::load_script(const DaedalusScript& script, std::string* error) {
    entries_.clear();
    variants_.clear();
    by_name_.clear();
    const int32_t klass = script.index_of("C_SFX");
    if (klass < 0) {
        if (error) *error = "no C_SFX class in the script";
        return false;
    }
    DaedalusVm vm(script);
    medium_codes_.clear();
    for (const DaedalusSymbol& symbol : script.symbols) {
        if (symbol.type != DaedalusType::String || symbol.name.size() != 5 || !symbol.name.starts_with("CS_")) continue;
        if (!symbol.strings.empty()) medium_codes_[symbol.name.substr(3)] = symbol.strings.front();
    }
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& symbol = script.symbols[i];
        if (symbol.type != DaedalusType::Instance) continue;
        const DaedalusInstance* values = vm.init_instance(i);
        if (!values || values->class_symbol != static_cast<uint32_t>(klass)) continue;
        SfxDefinition definition;
        definition.name = symbol.name;
        definition.file = upper_name(vm.get_string(*values, "C_SFX.FILE"));
        if (!definition.file.empty() && !is_wav_name(definition.file)) definition.file += ".WAV";
        definition.volume = std::clamp(float(vm.get_int(*values, "C_SFX.VOL")) / 127.0f, 0.0f, 1.0f);
        definition.loop = vm.get_int(*values, "C_SFX.LOOP") != 0;
        definition.loop_start = vm.get_int(*values, "C_SFX.LOOPSTARTOFFSET");
        definition.loop_end = vm.get_int(*values, "C_SFX.LOOPENDOFFSET");
        definition.pitch_offset = vm.get_int(*values, "C_SFX.PITCHOFF");
        definition.pitch_variance = vm.get_int(*values, "C_SFX.PITCHVAR");
        definition.reverb = vm.get_float(*values, "C_SFX.REVERBLEVEL");
        definition.pfx = vm.get_string(*values, "C_SFX.PFXNAME");
        by_name_.emplace(definition.name, static_cast<uint32_t>(entries_.size()));
        entries_.push_back(std::move(definition));
    }
    for (uint32_t i = 0; i < entries_.size(); ++i) {
        SfxDefinition& definition = entries_[i];
        if (definition.name.find("_A") != std::string::npos) {
            const size_t tail = definition.name.rfind("_A");
            if (tail + 2 < definition.name.size() &&
                definition.name.find_first_not_of("0123456789", tail + 2) == std::string::npos &&
                by_name_.count(definition.name.substr(0, tail)) > 0) {
                continue;
            }
        }
        definition.first_variant = static_cast<uint32_t>(variants_.size());
        variants_.push_back(i);
        for (int variant = 1;; ++variant) {
            const auto it = by_name_.find(definition.name + "_A" + std::to_string(variant));
            if (it == by_name_.end()) break;
            variants_.push_back(it->second);
        }
        definition.variant_count = static_cast<uint32_t>(variants_.size()) - definition.first_variant;
    }
    return !entries_.empty();
}

const SfxDefinition* SfxTable::find(std::string_view name) const {
    const auto it = by_name_.find(upper_name(name));
    return it == by_name_.end() ? nullptr : &entries_[it->second];
}

const SfxDefinition* SfxTable::pick(std::string_view name, uint32_t& random) const {
    const SfxDefinition* base = find(name);
    if (!base || base->variant_count <= 1) return base;
    const float roll = float(crt_rand(random)) * float(base->variant_count - 1) / kRandMax + 0.5f;
    const uint32_t choice = std::min(uint32_t(roll), base->variant_count - 1);
    return &entries_[variants_[base->first_variant + choice]];
}

int sound_material(MaterialGroup group) {
    switch (group) {
        case MaterialGroup::Metal: return 2;
        case MaterialGroup::Wood: return 0;
        case MaterialGroup::Earth: return 4;
        case MaterialGroup::Water: return 5;
        case MaterialGroup::Snow: return 3;
        default: return 1;
    }
}

std::string SfxTable::medium_code(std::string_view key, int index) const {
    const auto it = medium_codes_.find(std::string(key));
    if (it == medium_codes_.end() || index < 0) return {};
    const size_t at = size_t(index) * 3;
    if (at + 1 >= it->second.size()) return {};
    return it->second.substr(at, 2);
}

std::string SfxTable::collision_sound(char action, SoundMedium first, int first_material, SoundMedium second,
                                      int second_material) const {
    if (action == 'H' && uint8_t(second) < uint8_t(first)) {
        std::swap(first, second);
        std::swap(first_material, second_material);
    }
    if (action == 'A' && first != SoundMedium::Model && first != SoundMedium::Item) return {};
    const char low = kMediumLetters[uint8_t(first) & 3];
    const char high = kMediumLetters[uint8_t(second) & 3];
    const std::string triple{low, action, high};
    const std::string name = "CS_" + triple + "_" + medium_code(std::string{low, action}, first_material) + "_" +
                             medium_code(std::string{action, high}, second_material);
    if (find(name)) return name;
    if (find("CS_" + triple)) return "CS_" + triple;
    return {};
}

const char* material_group_name(MaterialGroup group) {
    switch (group) {
        case MaterialGroup::Metal: return "METAL";
        case MaterialGroup::Stone: return "STONE";
        case MaterialGroup::Wood: return "WOOD";
        case MaterialGroup::Earth: return "EARTH";
        case MaterialGroup::Water: return "WATER";
        case MaterialGroup::Snow: return "SNOW";
        default: return "UNDEF";
    }
}

std::string step_sound_name(std::string_view base, MaterialGroup group) {
    return upper_name(base) + "_" + material_group_name(group);
}

std::vector<SoundSource> collect_sound_sources(const std::vector<Vob>& vobs) {
    std::vector<SoundSource> sources;
    for (size_t index = 0; index < vobs.size(); ++index) {
        const Vob& vob = vobs[index];
        if (!vob.sound.present || vob.sound.name.empty()) continue;
        SoundSource source;
        source.vob = static_cast<int32_t>(index);
        source.name = upper_name(vob.sound.name);
        source.name_night = upper_name(vob.sound.name_night);
        source.position = vob.transform.position;
        source.forward = vob.transform.forward();
        source.radius = vob.sound.radius;
        source.volume = std::clamp(vob.sound.volume / 100.0f, 0.0f, 1.0f);
        source.mode = vob.sound.mode == 1   ? SoundMode::Once
                      : vob.sound.mode == 2 ? SoundMode::Random
                                            : SoundMode::Loop;
        source.random_delay = vob.sound.random_delay;
        source.random_delay_var = vob.sound.random_delay_var;
        source.ambient_3d = vob.sound.ambient_3d;
        source.obstruction = vob.sound.obstruction;
        source.cone_angle = vob.sound.cone_angle;
        source.volume_box = vob.sound.volume_type != 0;
        source.start_on = vob.sound.start_on;
        source.daytime = vob.sound.daytime;
        source.start_hour = vob.sound.start_time;
        source.end_hour = vob.sound.end_time;
        if (source.volume_box) {
            source.zone = vob.bbox;
        } else {
            const auto& m = vob.transform.rotation;
            const float r = source.radius;
            const Vec3 extent{r * (std::fabs(m[0]) + std::fabs(m[1]) + std::fabs(m[2])),
                              r * (std::fabs(m[3]) + std::fabs(m[4]) + std::fabs(m[5])),
                              r * (std::fabs(m[6]) + std::fabs(m[7]) + std::fabs(m[8]))};
            source.zone.min = Vec3{source.position.x - extent.x, source.position.y - extent.y,
                                   source.position.z - extent.z};
            source.zone.max = Vec3{source.position.x + extent.x, source.position.y + extent.y,
                                   source.position.z + extent.z};
        }
        sources.push_back(std::move(source));
    }
    return sources;
}

float distance_gain(const Vec3& offset, float radius) {
    if (radius <= 0) return 1.0f;
    const float approx = approx_length(offset);
    if (approx >= radius) return 0;
    const float near = kMinDistanceFactor * radius;
    float min_distance = near;
    if (approx > near) min_distance = near * (1.0f - (approx - near) / (radius - near));
    const float distance = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
    if (distance <= min_distance || distance <= 0) return 1.0f;
    return std::clamp(min_distance / distance, 0.0f, 1.0f);
}

float sound_box_volume(const Aabb& box, const Vec3& listener, float radius) {
    if (radius <= 0) return 1.0f;
    const Vec3 center = box.center();
    const float half[3] = {(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                           (box.max.z - box.min.z) * 0.5f};
    const float offset[3] = {listener.x - center.x, listener.y - center.y, listener.z - center.z};
    float weight[3];
    float sum = 0;
    for (int i = 0; i < 3; ++i) {
        if (half[i] <= 0) return 1.0f;
        weight[i] = std::fabs(offset[i] / half[i]);
        sum += weight[i];
    }
    if (sum == 0) return 1.0f;
    float reach = 0;
    for (int i = 0; i < 3; ++i) reach += weight[i] / sum * half[i];
    return reach / radius;
}

bool sound_time_fraction(float start, float end, float hours, float& fraction) {
    float length = end - start;
    if (start > end) {
        if (hours < start) hours += 24.0f;
        length = end + 24.0f - start;
    }
    if (length == 0) return false;
    fraction = (hours - start) / length;
    return fraction >= 0 && fraction <= 1.0f;
}

float sound_daytime_fade(float fraction) {
    if (fraction < kDaytimeFadeWindow) return fraction / kDaytimeFadeWindow;
    if (fraction > 1.0f - kDaytimeFadeWindow) return 1.0f - (fraction - (1.0f - kDaytimeFadeWindow)) / kDaytimeFadeWindow;
    return 1.0f;
}

SoundWorld::SoundWorld() { commands_.reserve(64); }

void SoundWorld::set_sfx(std::shared_ptr<const SfxTable> table) { sfx_ = std::move(table); }

void SoundWorld::set_sources(std::vector<SoundSource> sources) {
    stop_all();
    sources_ = std::move(sources);
    states_.assign(sources_.size(), SourceState{});
    for (size_t i = 0; i < sources_.size(); ++i) states_[i].pending_start = sources_[i].start_on;
    stats_.sources = sources_.size();
}

void SoundWorld::set_listener(const Vec3& position, const Vec3& forward, const Vec3& up) {
    listener_ = position;
    forward_ = normalized(forward);
    right_ = normalized(cross(normalized(up), forward_));
}

void SoundWorld::set_max_voices(size_t count) { max_voices_ = count > 0 ? count : 1; }

void SoundWorld::set_master_volume(float volume) { master_ = std::clamp(volume, 0.0f, 1.0f); }

void SoundWorld::set_ground_material(std::function<MaterialGroup(const Vec3&)> ground) { ground_ = std::move(ground); }

void SoundWorld::set_obstruction_test(std::function<bool(const Vec3&, const Vec3&)> test) {
    obstructed_ = std::move(test);
}

void SoundWorld::update_rain(float weight, bool damped, bool snow, float dt) {
    const int type = snow ? 0 : 1;
    if (type != rain_snow_) {
        rain_snow_ = type;
        rain_file_.clear();
    }
    const float previous = rain_weight_;
    rain_weight_ = weight;
    if (weight <= 0 && std::lround(previous * kRainParticles) <= 0) return;
    const float target = weight * (damped ? kRainDamping : 1.0f);
    const float step = std::max(dt, 0.0f) * 1000.0f * kRainSoundRate;
    if (rain_level_ < target) {
        rain_level_ += step;
    } else if (rain_level_ > target) {
        rain_level_ -= step;
    }
    rain_level_ = std::clamp(rain_level_, 0.0f, 1.0f);
    if (rain_level_ <= 0) {
        if (playing(rain_voice_)) stop(rain_voice_);
        rain_voice_ = 0;
        return;
    }
    if (rain_file_.empty()) rain_file_ = snow ? "SNOW_01.WAV" : "RAIN_01.WAV";
    if (!playing(rain_voice_)) {
        Voice voice;
        voice.no_distance = true;
        voice.positional = false;
        voice.radius = kSound3DDefaultRadius;
        voice.position = listener_;
        voice.volume = rain_level_;
        voice.sfx = rain_file_;
        voice.file = rain_file_;
        rain_voice_ = add_voice(std::move(voice));
    }
    for (Voice& voice : voices_) {
        if (voice.id == rain_voice_) voice.volume = rain_level_;
    }
}

void SoundWorld::set_seed(uint32_t seed) { random_ = seed != 0 ? seed : 1u; }

float SoundWorld::random01() { return float(crt_rand(random_)) / kRandMax; }

bool SoundWorld::resolve(std::string_view name, std::string& sfx, std::string& file, float& volume, bool& loop,
                         float& pitch) {
    if (name.empty()) return false;
    if (is_wav_name(name)) {
        sfx = upper_name(name);
        file = sfx;
        return true;
    }
    const SfxDefinition* definition = sfx_ ? sfx_->pick(name, random_) : nullptr;
    if (!definition) {
        sfx = upper_name(name);
        file = sfx + ".WAV";
        return true;
    }
    if (definition->file.empty()) return false;
    sfx = definition->name;
    file = definition->file;
    volume *= definition->volume;
    loop = loop || definition->loop;
    float rate = semitones(float(definition->pitch_offset));
    if (definition->pitch_variance != 0) {
        const float variance = float(definition->pitch_variance);
        const float low = rate * std::pow(kSemitoneDown, variance);
        const float high = rate * std::pow(kSemitoneUp, variance);
        rate = random01() * (high - low) + low;
    }
    pitch *= rate;
    return true;
}

float SoundWorld::voice_level(const Voice& voice) const {
    if (voice.no_distance || voice.ambient || !voice.positional) return voice.volume;
    const Vec3 delta{voice.position.x - listener_.x, voice.position.y - listener_.y, voice.position.z - listener_.z};
    return distance_gain(delta, voice.radius);
}

bool SoundWorld::request_channel() {
    size_t active = 0;
    for (const Voice& voice : voices_) {
        if (!voice.stopping) ++active;
    }
    if (active < max_voices_) return true;
    Voice* victim = nullptr;
    for (Voice& voice : voices_) {
        if (voice.stopping || voice.speech) continue;
        if (voice_level(voice) < kStealLevel) {
            victim = &voice;
            break;
        }
        if (!victim || voice.age <= victim->age) victim = &voice;
    }
    if (!victim) return false;
    victim->stopping = true;
    ++stats_.starved;
    return true;
}

bool reverb_preset(int preset, ReverbPreset& params) {
    if (preset != 2) return false;
    params.decay = 0.40f;
    params.hf_ratio = 0.83f;
    params.gain = 0.3162f * 1.0629f;
    return true;
}

void SoundWorld::set_reverb_preset(int preset, float level) {
    if (preset == reverb_preset_ && level == reverb_level_) return;
    reverb_preset_ = preset;
    reverb_level_ = preset != 0 ? level : 0.0f;
}

void SoundWorld::set_sector_lookup(std::function<int32_t(const Vec3&)> lookup) {
    sector_at_ = std::move(lookup);
    for (SourceState& state : states_) state.sector = -3;
}

float SoundWorld::auto_obstruction(uint32_t index, float volume, int32_t camera_sector, float milliseconds,
                                   bool starting) {
    SourceState& state = states_[index];
    if (state.sector == -3) state.sector = sector_at_ ? sector_at_(sources_[index].position) : -2;
    const bool indoor = state.sector >= 0;
    float target_volume = 1.0f;
    float target_obstruction = 0;
    if (camera_location_ == 2 && !indoor) {
        target_volume = 0.7f;
        target_obstruction = 0.3f;
    } else if (camera_location_ == 1 && !indoor) {
        target_volume = 0.5f;
        target_obstruction = 0.5f;
    } else if (camera_location_ == 0) {
        if (indoor) {
            target_volume = 0.6f;
            target_obstruction = 0.5f;
        }
    } else if (indoor && camera_sector >= -1 && camera_sector != state.sector) {
        target_volume = 0.5f;
        target_obstruction = 0.5f;
    }
    if (target_volume != state.auto_volume || target_obstruction != state.auto_target) state.auto_timer = 0;
    state.auto_volume = target_volume;
    state.auto_target = target_obstruction;
    state.auto_timer += milliseconds;
    if (state.auto_timer > kAutoEaseMs || starting) state.auto_timer = kAutoEaseMs;
    const float ease = (std::sin(state.auto_timer * 0.001f * kPi - kPi * 0.5f) + 1.0f) * 0.5f;
    state.auto_obstruction += (target_obstruction - state.auto_obstruction) * ease;
    const float scaled = (target_volume - std::min(volume, 1.0f)) * ease + std::min(volume, 1.0f);
    return scaled * (1.0f - state.auto_obstruction);
}

float SoundWorld::source_obstruction(uint32_t index, float milliseconds) {
    const SoundSource& source = sources_[index];
    SourceState& state = states_[index];
    if (!source.obstruction || !obstructed_) return 0;
    if (state.obstruction_timer > 0) {
        const float value = (state.obstruction_from - state.obstruction_to) * state.obstruction_timer * 0.001f +
                            state.obstruction_to;
        state.obstruction_timer -= milliseconds;
        return value;
    }
    state.obstruction_timer = kObstructionPeriodMs;
    state.obstruction_from = state.obstruction_to;
    state.obstruction_to = obstructed_(source.position, listener_) ? 1.0f : 0.0f;
    if (state.obstruction_from < 0) state.obstruction_from = state.obstruction_to;
    return state.obstruction_from;
}

uint32_t SoundWorld::add_voice(Voice voice) {
    place(voice);
    if (!voice.loop && !voice.no_distance && voice.target <= 0) return 0;
    if (!request_channel()) return 0;
    voice.id = next_voice_++;
    voice.gain = 0;
    if (voice.remaining <= 0) voice.remaining = kVoiceTimeout;
    voices_.push_back(std::move(voice));
    return voices_.back().id;
}

void SoundWorld::place(Voice& voice) const {
    const Vec3 delta{voice.position.x - listener_.x, voice.position.y - listener_.y, voice.position.z - listener_.z};
    const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    const bool flat = voice.no_distance || voice.ambient;
    voice.target = voice.volume * master_ * (flat ? 1.0f : distance_gain(delta, voice.radius));
    if (voice.positional && !voice.ambient && distance > 1e-3f) {
        const Vec3 direction{delta.x / distance, delta.y / distance, delta.z / distance};
        voice.pan = std::clamp(direction.x * right_.x + direction.y * right_.y + direction.z * right_.z, -1.0f, 1.0f);
    } else {
        voice.pan = 0;
    }
}

bool SoundWorld::voice_playing(uint32_t voice) const {
    if (voice == 0) return false;
    for (const Voice& v : voices_) {
        if (v.id == voice) return !v.stopping;
    }
    return false;
}

uint32_t SoundWorld::start_source(uint32_t index, const std::string& name, float volume) {
    const SoundSource& source = sources_[index];
    Voice voice;
    voice.source = index;
    voice.volume = volume;
    voice.radius = source.radius;
    voice.position = source.position;
    voice.ambient = source.ambient_3d;
    bool loop = false;
    if (!resolve(name, voice.sfx, voice.file, voice.volume, loop, voice.pitch)) return 0;
    voice.loop = source.mode == SoundMode::Loop;
    if (voice.loop) {
        place(voice);
        if (!request_channel()) return 0;
        voice.id = next_voice_++;
        voice.gain = 0;
        voice.remaining = kVoiceTimeout;
        voices_.push_back(std::move(voice));
        return voices_.back().id;
    }
    return add_voice(std::move(voice));
}

bool SoundWorld::audible(const Vec3& position, float radius) const {
    const float reach = radius > 0 ? radius : kSound3DDefaultRadius;
    const Vec3 delta{position.x - listener_.x, position.y - listener_.y, position.z - listener_.z};
    return delta.x * delta.x + delta.y * delta.y + delta.z * delta.z < reach * reach;
}

uint32_t SoundWorld::play(std::string_view name, const Vec3& position, float radius, float volume) {
    if (!audible(position, radius)) return 0;
    Voice voice;
    voice.volume = volume;
    voice.radius = radius > 0 ? radius : kSound3DDefaultRadius;
    voice.position = position;
    if (!resolve(name, voice.sfx, voice.file, voice.volume, voice.loop, voice.pitch)) return 0;
    voice.loop = false;
    return add_voice(std::move(voice));
}

uint32_t SoundWorld::play_collision(const std::string& name, const Vec3& position, float volume) {
    if (name.empty() || !audible(position, kCollisionRadius)) return 0;
    Voice voice;
    voice.volume = volume;
    voice.radius = kCollisionRadius;
    voice.position = position;
    if (!resolve(name, voice.sfx, voice.file, voice.volume, voice.loop, voice.pitch)) return 0;
    voice.loop = false;
    return add_voice(std::move(voice));
}

uint32_t SoundWorld::play_hit(const Vec3& position, const Vec3& velocity, SoundMedium medium, int material,
                              SoundMedium other_medium, int other_material, HitContact contact,
                              const Vec3& other_velocity) {
    if (!sfx_) return 0;
    const auto square = [](const Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; };
    if (contact == HitContact::Level && square(velocity) < kCollisionMinSpeed2) return 0;
    if (contact == HitContact::Object && square(velocity) < kCollisionMinSpeed2 &&
        square(other_velocity) < kCollisionMinSpeed2) {
        return 0;
    }
    const std::string name = sfx_->collision_sound('H', medium, material, other_medium, other_material);
    const Vec3 speed{std::fabs(velocity.x), std::fabs(velocity.y), std::fabs(velocity.z)};
    float volume = approx_length(speed) * kCollisionVolumeScale;
    volume = volume < kCollisionMinVolume ? kCollisionMinVolume : std::min(volume, 1.0f);
    return play_collision(name, position, volume);
}

uint32_t SoundWorld::play_attack(const Vec3& position, SoundMedium attacker, int attacker_material,
                                 SoundMedium target, int target_material) {
    if (!sfx_) return 0;
    return play_collision(sfx_->collision_sound('A', attacker, attacker_material, target, target_material), position,
                          1.0f);
}

uint32_t SoundWorld::play_step(std::string_view base, const Vec3& position, float radius, float volume) {
    if (!audible(position, radius)) return 0;
    MaterialGroup group = MaterialGroup::Undefined;
    if (ground_) group = ground_(position);
    const std::string name = step_sound_name(base, group);
    if (sfx_ && sfx_->find(name)) return play(name, position, radius, volume);
    const std::string fallback = step_sound_name(base, MaterialGroup::Undefined);
    if (sfx_ && sfx_->find(fallback)) return play(fallback, position, radius, volume);
    return play(base, position, radius, volume);
}

uint32_t SoundWorld::play_file(std::string_view file, const Vec3& position, float radius, float volume) {
    if (!audible(position, radius)) return 0;
    Voice voice;
    voice.volume = volume;
    voice.radius = radius > 0 ? radius : kSound3DDefaultRadius;
    voice.position = position;
    voice.sfx = upper_name(file);
    voice.file = is_wav_name(voice.sfx) ? voice.sfx : voice.sfx + ".WAV";
    return add_voice(std::move(voice));
}

uint32_t SoundWorld::play_speech(std::string_view file, const Vec3& position, float duration) {
    Voice voice;
    voice.no_distance = true;
    voice.speech = true;
    voice.radius = kSound3DDefaultRadius;
    voice.position = position;
    voice.sfx = upper_name(file);
    voice.file = is_wav_name(voice.sfx) ? voice.sfx : voice.sfx + ".WAV";
    voice.remaining = duration > 0 ? duration : kVoiceTimeout;
    return add_voice(std::move(voice));
}

uint32_t SoundWorld::play_interface(std::string_view name) {
    Voice voice;
    voice.no_distance = true;
    voice.positional = false;
    voice.radius = kSound3DDefaultRadius;
    voice.position = listener_;
    if (!resolve(name, voice.sfx, voice.file, voice.volume, voice.loop, voice.pitch)) return 0;
    voice.loop = false;
    return add_voice(std::move(voice));
}

bool SoundWorld::playing(uint32_t voice) const {
    for (const Voice& v : voices_) {
        if (v.id == voice) return !v.stopping;
    }
    return false;
}

void SoundWorld::stop(uint32_t voice) {
    for (Voice& v : voices_) {
        if (v.id == voice) v.stopping = true;
    }
}

void SoundWorld::stop_all() {
    for (Voice& voice : voices_) {
        voice.stopping = true;
        voice.gain = 0;
        voice.source = kNoVariant;
    }
    for (SourceState& state : states_) state.voice = 0;
}

void SoundWorld::trigger_vob(int32_t vob, bool on) {
    if (vob < 0) return;
    for (size_t i = 0; i < sources_.size(); ++i) {
        if (sources_[i].vob != vob) continue;
        sources_[i].start_on = on;
        states_[i].pending_start = on;
        if (!on && states_[i].voice != 0) {
            stop(states_[i].voice);
            states_[i].voice = 0;
        }
    }
}

void SoundWorld::finished(uint32_t voice) {
    for (size_t i = 0; i < voices_.size(); ++i) {
        if (voices_[i].id != voice || voices_[i].loop) continue;
        voices_.erase(voices_.begin() + long(i));
        return;
    }
}

void SoundWorld::update(float dt, float hours) {
    commands_.clear();
    clock_ += double(std::max(dt, 0.0f));
    const float day = wrap_hours(hours);
    stats_.audible = 0;
    stats_.starved = 0;

    const int32_t camera_sector = sector_at_ ? sector_at_(listener_) : -2;
    std::vector<bool> keep(sources_.size(), false);
    for (uint32_t i = 0; i < sources_.size(); ++i) {
        const SoundSource& source = sources_[i];
        if (!source.start_on || !inside_box(source.zone, listener_)) continue;
        keep[i] = true;
        ++stats_.audible;
    }

    for (uint32_t i = 0; i < sources_.size(); ++i) {
        SourceState& state = states_[i];
        if (!keep[i]) {
            if (state.voice != 0) {
                stop(state.voice);
                state.voice = 0;
            }
            continue;
        }
        const SoundSource& source = sources_[i];
        float factor = 1.0f;
        int section = 0;
        if (source.daytime) {
            float fraction = 0;
            bool play = sound_time_fraction(source.start_hour, source.end_hour, day, fraction);
            if (!play) {
                section = 1;
                play = !source.name_night.empty() &&
                       sound_time_fraction(source.end_hour, source.start_hour, day, fraction);
            }
            if (state.section != section && !(section == 1 && source.name_night.empty())) {
                if (state.voice != 0) stop(state.voice);
                state.voice = 0;
                state.section = section;
            }
            if (!play) {
                if (state.voice != 0) stop(state.voice);
                state.voice = 0;
                continue;
            }
            factor = sound_daytime_fade(fraction);
        }
        const std::string& name = section == 0 ? source.name : source.name_night;
        if (name.empty()) continue;
        float volume = source.volume * factor *
                       (source.volume_box ? sound_box_volume(source.zone, listener_, source.radius) : 1.0f);
        const float milliseconds = std::max(dt, 0.0f) * 1000.0f;
        const float obstruction = source_obstruction(i, milliseconds);
        if (source.ambient_3d) {
            if (obstruction > 0) {
                volume *= 1.0f - kAmbientObstruction * obstruction;
            } else {
                volume = auto_obstruction(i, volume, camera_sector, milliseconds, !voice_playing(state.voice));
            }
        }
        bool playing = voice_playing(state.voice);
        if (state.pending_start) {
            state.pending_start = false;
            if (!playing) {
                state.voice = start_source(i, name, volume);
                playing = state.voice != 0;
            }
        }
        if (source.daytime && !playing) {
            state.voice = start_source(i, name, volume);
            playing = state.voice != 0;
        }
        if (source.mode == SoundMode::Loop) {
            if (!playing) {
                state.voice = start_source(i, name, volume);
                playing = state.voice != 0;
            }
        } else if (source.mode == SoundMode::Random) {
            if (clock_ >= state.next_random) {
                if (!playing) {
                    state.voice = start_source(i, name, volume);
                    playing = state.voice != 0;
                }
                const float spread = random01() * 2.0f - 1.0f;
                state.next_random = clock_ + double(spread * source.random_delay_var + source.random_delay);
            }
        }
        if (playing) {
            for (Voice& voice : voices_) {
                if (voice.id != state.voice) continue;
                const SfxDefinition* definition = sfx_ ? sfx_->find(voice.sfx) : nullptr;
                voice.volume = volume * (definition ? definition->volume : 1.0f);
            }
        }
    }

    const float step = dt > 0 ? std::min(1.0f, dt / kFadeSeconds) : 1.0f;
    for (size_t i = 0; i < voices_.size();) {
        Voice& voice = voices_[i];
        const float previous = voice.gain;
        ++voice.age;
        place(voice);
        if (!voice.loop) {
            voice.remaining -= dt;
            if (voice.remaining <= 0) voice.stopping = true;
        }
        if (voice.stopping) voice.target = 0;
        if (voice.speech) {
            voice.gain = voice.target;
        } else {
            voice.gain = voice.gain < voice.target ? std::min(voice.target, voice.gain + step)
                                                  : std::max(voice.target, voice.gain - step);
        }
        float send = 0;
        if (reverb_preset_ != 0) {
            const SfxDefinition* definition = sfx_ ? sfx_->find(voice.sfx) : nullptr;
            const float level = definition ? definition->reverb : voice.reverb_level;
            if (voice.ambient) {
                send = level;
            } else if ((voice.positional && !voice.no_distance) || voice.speech) {
                send = reverb_level_ * level;
            }
        }
        if (previous == 0 && voice.gain > 0 && !voice.stopping) {
            commands_.push_back(SoundCommand{SoundCommandKind::Start, voice.id, voice.sfx, voice.file, voice.loop,
                                             voice.positional, voice.gain, voice.pan, voice.pitch, voice.position});
            commands_.back().reverb = send;
        } else if (voice.stopping && voice.gain < 0.001f) {
            SoundCommand command;
            command.kind = SoundCommandKind::Stop;
            command.voice = voice.id;
            command.immediate = voice.speech;
            commands_.push_back(std::move(command));
            voices_.erase(voices_.begin() + long(i));
            continue;
        } else {
            commands_.push_back(SoundCommand{SoundCommandKind::Update, voice.id, voice.sfx, voice.file, voice.loop,
                                             voice.positional, voice.gain, voice.pan, voice.pitch, voice.position});
            commands_.back().reverb = send;
        }
        ++i;
    }
    stats_.voices = voices_.size();
}

void ActorSounds::fire(const Animation& animation, const Vec3& position, float from, float to, bool inclusive_end,
                       SoundWorld& sound, bool hero) {
    for (const AnimationEvent& event : animation.events) {
        if (event.time < from || (event.time >= to && !(inclusive_end && event.time <= to))) continue;
        if (event.type == "*EVENTSFX") {
            sound.play(event.slot, position, event.range * range_scale_);
            if (hero) hero_sounds_.push_back(event.slot);
        } else if (event.type == "*EVENTSFXGRND") {
            sound.play_step(event.slot, position, event.range * range_scale_);
        }
    }
}

void ActorSounds::advance(const Animation& animation, const Vec3& position, float phase, float previous, float now,
                          SoundWorld& sound, bool hero) {
    const float duration = animation.duration();
    if (duration <= 0) return;
    const float step = std::min(now - previous, duration);
    if (step <= 0) return;
    if (animation.loops()) {
        const float from = std::fmod(previous + phase, duration);
        fire(animation, position, from, std::min(from + step, duration), false, sound, hero);
        if (from + step > duration) fire(animation, position, 0, from + step - duration, false, sound, hero);
        return;
    }
    fire(animation, position, previous, std::min(now, duration), now >= duration, sound, hero);
}

void ActorSounds::update(const ActorScene& scene, float dt, SoundWorld& sound) {
    if (dt <= 0) return;
    actors_.resize(scene.actors.size());
    for (size_t i = 0; i < scene.actors.size(); ++i) {
        const Actor& actor = scene.actors[i];
        if (actor.asset >= scene.assets.size()) continue;
        const ActorAsset& asset = scene.assets[actor.asset];
        State& state = actors_[i];
        if (actor.animation < asset.animations.size()) {
            const Animation& animation = asset.animations[actor.animation];
            const bool restarted = state.animation != actor.animation || actor.animation_time < state.time;
            const float previous = restarted ? std::max(0.0f, actor.animation_time - dt) : state.time;
            if (!animation.events.empty()) {
                advance(animation, actor.transform.position, actor.phase, previous, actor.animation_time, sound, i == hero_);
            }
            state.animation = actor.animation;
            state.time = actor.animation_time;
        }
        if (actor.overlay >= 0 && size_t(actor.overlay) < asset.animations.size()) {
            const Animation& overlay = asset.animations[size_t(actor.overlay)];
            const bool restarted = state.overlay != actor.overlay || actor.overlay_time < state.overlay_time;
            const float previous = restarted ? std::max(0.0f, actor.overlay_time - dt) : state.overlay_time;
            if (!overlay.events.empty() && !overlay.loops()) {
                advance(overlay, actor.transform.position, 0, previous, actor.overlay_time, sound, i == hero_);
            }
            state.overlay = actor.overlay;
            state.overlay_time = actor.overlay_time;
        } else {
            state.overlay = -1;
            state.overlay_time = 0;
        }
    }
}

}
