#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <string>

namespace gp {

constexpr uint32_t riff_tag(char a, char b, char c, char d) {
    return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) |
           (uint32_t(uint8_t(d)) << 24);
}

constexpr uint32_t kRiffList = riff_tag('L', 'I', 'S', 'T');
constexpr uint32_t kRiffRiff = riff_tag('R', 'I', 'F', 'F');

struct RiffChunk {
    uint32_t id = 0;
    uint32_t form = 0;
    std::span<const std::byte> body;

    bool is_list() const { return id == kRiffList || id == kRiffRiff; }
};

class RiffReader {
public:
    explicit RiffReader(std::span<const std::byte> data) : data_(data) {}

    bool next(RiffChunk& chunk) {
        while (position_ + 8 <= data_.size()) {
            start_ = position_;
            uint32_t id = 0;
            uint32_t size = 0;
            std::memcpy(&id, data_.data() + position_, 4);
            std::memcpy(&size, data_.data() + position_ + 4, 4);
            const size_t body = position_ + 8;
            const size_t available = size <= data_.size() - body ? size : data_.size() - body;
            position_ = body + available + (available & 1);
            chunk.id = id;
            chunk.form = 0;
            chunk.body = data_.subspan(body, available);
            if (chunk.is_list()) {
                if (available < 4) continue;
                std::memcpy(&chunk.form, chunk.body.data(), 4);
                chunk.body = chunk.body.subspan(4);
            }
            return true;
        }
        return false;
    }

    size_t offset() const { return start_; }

private:
    std::span<const std::byte> data_;
    size_t position_ = 0;
    size_t start_ = 0;
};

inline bool riff_open(std::span<const std::byte> data, uint32_t form, RiffChunk& chunk, std::string* error = nullptr) {
    RiffReader reader(data);
    if (!reader.next(chunk) || chunk.id != kRiffRiff || chunk.form != form) {
        if (error) *error = "not a RIFF file of the expected form";
        return false;
    }
    return true;
}

inline uint32_t riff_u32(std::span<const std::byte> data, size_t offset) {
    uint32_t value = 0;
    if (offset + 4 <= data.size()) std::memcpy(&value, data.data() + offset, 4);
    return value;
}

inline uint16_t riff_u16(std::span<const std::byte> data, size_t offset) {
    uint16_t value = 0;
    if (offset + 2 <= data.size()) std::memcpy(&value, data.data() + offset, 2);
    return value;
}

inline uint8_t riff_u8(std::span<const std::byte> data, size_t offset) {
    return offset < data.size() ? std::to_integer<uint8_t>(data[offset]) : uint8_t(0);
}

inline int32_t riff_i32(std::span<const std::byte> data, size_t offset) {
    return static_cast<int32_t>(riff_u32(data, offset));
}

inline int16_t riff_i16(std::span<const std::byte> data, size_t offset) {
    return static_cast<int16_t>(riff_u16(data, offset));
}

inline double riff_f64(std::span<const std::byte> data, size_t offset) {
    double value = 0;
    if (offset + 8 <= data.size()) std::memcpy(&value, data.data() + offset, 8);
    return value;
}

std::string riff_text(std::span<const std::byte> data);

}
