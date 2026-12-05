#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>

namespace gp {

static_assert(std::endian::native == std::endian::little, "GothicPort assumes a little-endian host");

class BinaryReader {
public:
    explicit BinaryReader(std::span<const std::byte> data) : data_(data) {}

    size_t position() const { return pos_; }
    size_t size() const { return data_.size(); }
    size_t remaining() const { return data_.size() - pos_; }
    bool ok() const { return ok_; }

    void seek(size_t pos) {
        if (pos > data_.size()) {
            fail();
        } else {
            pos_ = pos;
        }
    }

    void skip(size_t count) {
        if (count > remaining()) {
            fail();
        } else {
            pos_ += count;
        }
    }

    template <class T>
    T read() {
        static_assert(std::is_trivially_copyable_v<T>);
        T value{};
        if (remaining() < sizeof(T)) {
            fail();
            return value;
        }
        std::memcpy(&value, data_.data() + pos_, sizeof(T));
        pos_ += sizeof(T);
        return value;
    }

    uint8_t u8() { return read<uint8_t>(); }
    uint16_t u16() { return read<uint16_t>(); }
    uint32_t u32() { return read<uint32_t>(); }
    int32_t i32() { return read<int32_t>(); }
    float f32() { return read<float>(); }

    std::span<const std::byte> bytes(size_t count) {
        if (count > remaining()) {
            fail();
            return {};
        }
        auto out = data_.subspan(pos_, count);
        pos_ += count;
        return out;
    }

private:
    void fail() {
        ok_ = false;
        pos_ = data_.size();
    }

    std::span<const std::byte> data_;
    size_t pos_ = 0;
    bool ok_ = true;
};

}
