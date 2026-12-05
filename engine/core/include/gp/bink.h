#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

struct BinkAudioTrack {
    uint16_t sample_rate = 0;
    uint16_t flags = 0;
    uint32_t id = 0;
    bool stereo() const { return (flags & 0x2000) != 0; }
    bool dct() const { return (flags & 0x1000) != 0; }
};

struct BinkHeader {
    char revision = 0;
    uint32_t frames = 0;
    uint32_t largest_frame = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t rate_numerator = 0;
    uint32_t rate_denominator = 1;
    uint32_t flags = 0;
    std::vector<BinkAudioTrack> audio;
    bool alpha() const { return (flags & 0x00100000u) != 0; }
    bool grayscale() const { return (flags & 0x00020000u) != 0; }
    double frame_seconds() const { return rate_numerator ? double(rate_denominator) / double(rate_numerator) : 0.0; }
};

struct BinkAudioPacket {
    std::span<const std::byte> data;
    uint32_t samples = 0;
};

struct BinkFrame {
    bool keyframe = false;
    std::vector<BinkAudioPacket> audio;
    std::span<const std::byte> video;
};

std::string find_video_directory(const std::string& game_dir);
std::vector<std::string> list_video_files(const std::string& game_dir);
std::string find_video_file(const std::string& game_dir, const std::string& name);

struct BinkPicture {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> y;
    std::vector<uint8_t> u;
    std::vector<uint8_t> v;
};

class BinkBitReader;

struct BinkPlane {
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride = 0;
    uint32_t rows = 0;
    std::vector<uint8_t> pixels;
};

class BinkVideoDecoder {
public:
    bool configure(const BinkHeader& header, std::string* error = nullptr);
    bool decode(std::span<const std::byte> packet, std::string* error = nullptr);
    const BinkPicture& picture() const { return picture_; }

private:
    BinkHeader header_;
    BinkPicture picture_;
    BinkPlane current_[4];
    BinkPlane previous_[4];
    bool have_previous_ = false;
};

class BinkAudioDecoder {
public:
    bool configure(const BinkAudioTrack& track, std::string* error = nullptr);
    bool decode(std::span<const std::byte> packet, std::vector<int16_t>& interleaved, std::string* error = nullptr);
    uint32_t channels() const { return channels_; }
    uint32_t sample_rate() const { return sample_rate_; }

private:
    bool decode_block(BinkBitReader& reader, std::vector<int16_t>& interleaved, std::string* error);

    uint32_t channels_ = 0;
    uint32_t sample_rate_ = 0;
    uint32_t transform_channels_ = 0;
    uint32_t frame_length_ = 0;
    uint32_t overlap_ = 0;
    bool dct_ = false;
    bool first_ = true;
    float root_ = 0;
    uint32_t band_count_ = 0;
    uint32_t bands_[26] = {};
    float quant_table_[96] = {};
    std::vector<float> previous_[2];
    std::vector<float> coefficients_;
    std::vector<float> output_[2];
    std::vector<float> fft_real_;
    std::vector<float> fft_imag_;
};

class BinkFile {
public:
    bool open(std::span<const std::byte> data, std::string* error = nullptr);
    const BinkHeader& header() const { return header_; }
    uint32_t frame_count() const { return header_.frames; }
    bool frame(uint32_t index, BinkFrame& frame, std::string* error = nullptr) const;

private:
    std::span<const std::byte> data_;
    BinkHeader header_;
    std::vector<uint32_t> offsets_;
};

}
