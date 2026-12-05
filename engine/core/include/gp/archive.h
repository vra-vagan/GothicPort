#pragma once

#include "gp/binary_reader.h"
#include "gp/math.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gp {

enum class ArchiveFormat { Ascii, Binary, BinSafe };

struct ArchiveHeader {
    ArchiveFormat format = ArchiveFormat::Binary;
    bool save_game = false;
    uint32_t object_count = 0;
};

struct ArchiveObject {
    std::string name;
    std::string class_name;
    uint32_t version = 0;
    uint32_t index = 0;
};

enum class ArchiveValueType : uint8_t {
    String = 0x01,
    Int = 0x02,
    Float = 0x03,
    Byte = 0x04,
    Word = 0x05,
    Bool = 0x06,
    Vec3 = 0x07,
    Color = 0x08,
    Raw = 0x09,
    RawFloat = 0x10,
    Enum = 0x11,
    Hash = 0x12,
};

struct ArchiveEntry {
    enum class Kind { ObjectBegin, ObjectEnd, Value };
    Kind kind = Kind::Value;
    ArchiveObject object;
    std::string key;
    ArchiveValueType type = ArchiveValueType::Int;
    std::span<const std::byte> value;
};

bool parse_object_marker(std::string_view text, ArchiveObject& object);

class ArchiveReader {
public:
    static std::unique_ptr<ArchiveReader> open(std::span<const std::byte> data, std::string* error = nullptr);
    virtual ~ArchiveReader() = default;

    const ArchiveHeader& header() const { return header_; }
    BinaryReader& stream() { return stream_; }
    bool ok() const { return ok_ && stream_.ok(); }

    virtual bool read_object_begin(ArchiveObject& object) = 0;
    virtual bool read_object_end() = 0;
    virtual void skip_object() = 0;
    virtual bool read_entry(ArchiveEntry& entry) = 0;

    virtual std::string read_string() = 0;
    virtual int32_t read_int() = 0;
    virtual float read_float() = 0;
    virtual uint8_t read_byte() = 0;
    virtual uint16_t read_word() = 0;
    virtual uint32_t read_enum() = 0;
    virtual bool read_bool() = 0;
    virtual Color read_color() = 0;
    virtual Vec3 read_vec3() = 0;
    virtual Vec2 read_vec2() = 0;
    virtual std::span<const std::byte> read_raw(size_t size) = 0;

protected:
    explicit ArchiveReader(std::span<const std::byte> data) : stream_(data) {}
    void fail() { ok_ = false; }

    BinaryReader stream_;
    ArchiveHeader header_;
    bool ok_ = true;
};

}
