#include "gp/archive.h"

#include <charconv>
#include <cstdlib>
#include <cstring>
#include <optional>

namespace gp {

namespace {

std::optional<std::string> read_line(BinaryReader& r) {
    std::string line;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n') {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
                line.pop_back();
            }
            return line;
        }
        line.push_back(c);
    }
    return std::nullopt;
}

std::string read_cstring(BinaryReader& r) {
    std::string out;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\0') {
            return out;
        }
        out.push_back(c);
    }
    r.skip(1);
    return out;
}

bool parse_u32(std::string_view text, uint32_t& value) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

Color color_from_bgra(std::span<const std::byte> bytes) {
    if (bytes.size() < 4) {
        return {};
    }
    return Color{std::to_integer<uint8_t>(bytes[2]), std::to_integer<uint8_t>(bytes[1]),
                 std::to_integer<uint8_t>(bytes[0]), std::to_integer<uint8_t>(bytes[3])};
}

class BinaryArchiveReader final : public ArchiveReader {
public:
    explicit BinaryArchiveReader(std::span<const std::byte> data) : ArchiveReader(data) {}

    bool read_object_begin(ArchiveObject& object) override {
        if (stream_.remaining() < 12) {
            return false;
        }
        const size_t start = stream_.position();
        const uint32_t size = stream_.u32();
        object.version = stream_.u16();
        object.index = stream_.u32();
        object.name = read_cstring(stream_);
        object.class_name = read_cstring(stream_);
        if (!stream_.ok() || size < 10 || start + size > stream_.size()) {
            fail();
            return false;
        }
        object_ends_.push_back(start + size);
        return true;
    }

    bool read_object_end() override {
        if (object_ends_.empty() || stream_.position() < object_ends_.back()) {
            return false;
        }
        object_ends_.pop_back();
        return true;
    }

    void skip_object() override {
        if (object_ends_.empty()) {
            fail();
            return;
        }
        stream_.seek(object_ends_.back());
        object_ends_.pop_back();
    }

    bool read_entry(ArchiveEntry&) override { return false; }

    std::string read_string() override { return read_cstring(stream_); }
    int32_t read_int() override { return stream_.i32(); }
    float read_float() override { return stream_.f32(); }
    uint8_t read_byte() override { return stream_.u8(); }
    uint16_t read_word() override { return stream_.u16(); }
    uint32_t read_enum() override { return stream_.u8(); }
    bool read_bool() override { return stream_.u8() != 0; }
    Color read_color() override { return color_from_bgra(stream_.bytes(4)); }

    Vec3 read_vec3() override {
        Vec3 v;
        v.x = stream_.f32();
        v.y = stream_.f32();
        v.z = stream_.f32();
        return v;
    }

    Vec2 read_vec2() override {
        Vec2 v;
        v.x = stream_.f32();
        v.y = stream_.f32();
        return v;
    }

    std::span<const std::byte> read_raw(size_t size) override { return stream_.bytes(size); }

private:
    std::vector<size_t> object_ends_;
};

class BinSafeArchiveReader final : public ArchiveReader {
public:
    explicit BinSafeArchiveReader(std::span<const std::byte> data) : ArchiveReader(data) {}

    bool read_binsafe_header(std::string* error) {
        stream_.u32();
        header_.object_count = stream_.u32();
        const uint32_t table_offset = stream_.u32();
        if (!stream_.ok() || table_offset > stream_.size()) {
            if (error) *error = "bad BIN_SAFE header";
            return false;
        }
        data_end_ = table_offset;
        const size_t data_start = stream_.position();

        stream_.seek(table_offset);
        const uint32_t key_count = stream_.u32();
        for (uint32_t i = 0; i < key_count && stream_.ok(); ++i) {
            const uint16_t length = stream_.u16();
            const uint16_t insertion_index = stream_.u16();
            stream_.u32();
            const auto key = stream_.bytes(length);
            if (insertion_index >= keys_.size()) {
                keys_.resize(insertion_index + 1);
            }
            keys_[insertion_index] = std::string(reinterpret_cast<const char*>(key.data()), key.size());
        }
        if (!stream_.ok()) {
            if (error) *error = "truncated BIN_SAFE key table";
            return false;
        }
        stream_.seek(data_start);
        return true;
    }

    bool read_object_begin(ArchiveObject& object) override {
        const size_t start = stream_.position();
        std::string text;
        if (!read_marker(text) || text == "[]" || !parse_object_marker(text, object)) {
            stream_.seek(start);
            return false;
        }
        return true;
    }

    bool read_object_end() override {
        const size_t start = stream_.position();
        std::string text;
        if (read_marker(text) && text == "[]") {
            return true;
        }
        stream_.seek(start);
        return false;
    }

    void skip_object() override {
        int depth = 0;
        ArchiveEntry entry;
        while (read_entry(entry)) {
            if (entry.kind == ArchiveEntry::Kind::ObjectBegin) {
                ++depth;
            } else if (entry.kind == ArchiveEntry::Kind::ObjectEnd) {
                if (depth == 0) {
                    return;
                }
                --depth;
            }
        }
        fail();
    }

    bool read_entry(ArchiveEntry& entry) override {
        if (stream_.position() >= data_end_ || !stream_.ok()) {
            return false;
        }
        entry.key.clear();
        auto type = static_cast<ArchiveValueType>(stream_.u8());
        bool has_key = false;
        if (type == ArchiveValueType::Hash) {
            const uint32_t key_index = stream_.u32();
            entry.key = key_index < keys_.size() ? keys_[key_index] : std::string();
            type = static_cast<ArchiveValueType>(stream_.u8());
            has_key = true;
        }
        entry.type = type;
        entry.value = read_value_bytes(type);
        if (!stream_.ok()) {
            fail();
            return false;
        }
        entry.kind = ArchiveEntry::Kind::Value;
        if (!has_key && type == ArchiveValueType::String) {
            const std::string_view text(reinterpret_cast<const char*>(entry.value.data()), entry.value.size());
            if (text == "[]") {
                entry.kind = ArchiveEntry::Kind::ObjectEnd;
            } else if (parse_object_marker(text, entry.object)) {
                entry.kind = ArchiveEntry::Kind::ObjectBegin;
            }
        }
        return true;
    }

    std::string read_string() override {
        const auto bytes = expect(ArchiveValueType::String);
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

    int32_t read_int() override { return as<int32_t>(expect(ArchiveValueType::Int)); }
    float read_float() override { return as<float>(expect(ArchiveValueType::Float)); }
    uint8_t read_byte() override { return as<uint8_t>(expect(ArchiveValueType::Byte)); }
    uint16_t read_word() override { return as<uint16_t>(expect(ArchiveValueType::Word)); }
    uint32_t read_enum() override { return as<uint32_t>(expect(ArchiveValueType::Enum)); }
    bool read_bool() override { return as<uint32_t>(expect(ArchiveValueType::Bool)) != 0; }
    Color read_color() override { return color_from_bgra(expect(ArchiveValueType::Color)); }

    Vec3 read_vec3() override {
        const auto bytes = expect(ArchiveValueType::Vec3);
        Vec3 v;
        if (bytes.size() == sizeof(v)) std::memcpy(&v, bytes.data(), sizeof(v));
        return v;
    }

    Vec2 read_vec2() override {
        const auto bytes = expect(ArchiveValueType::RawFloat);
        Vec2 v;
        if (bytes.size() >= sizeof(v)) std::memcpy(&v, bytes.data(), sizeof(v));
        return v;
    }

    std::span<const std::byte> read_raw(size_t size) override {
        const auto bytes = expect(ArchiveValueType::Raw);
        if (bytes.size() < size) {
            fail();
            return {};
        }
        return bytes.first(size);
    }

private:
    template <class T>
    T as(std::span<const std::byte> bytes) {
        T value{};
        if (bytes.size() == sizeof(T)) {
            std::memcpy(&value, bytes.data(), sizeof(T));
        }
        return value;
    }

    std::span<const std::byte> read_value_bytes(ArchiveValueType type) {
        switch (type) {
            case ArchiveValueType::String:
            case ArchiveValueType::Raw:
            case ArchiveValueType::RawFloat: return stream_.bytes(stream_.u16());
            case ArchiveValueType::Int:
            case ArchiveValueType::Float:
            case ArchiveValueType::Bool:
            case ArchiveValueType::Enum:
            case ArchiveValueType::Color: return stream_.bytes(4);
            case ArchiveValueType::Byte: return stream_.bytes(1);
            case ArchiveValueType::Word: return stream_.bytes(2);
            case ArchiveValueType::Vec3: return stream_.bytes(12);
            default:
                fail();
                return {};
        }
    }

    std::span<const std::byte> expect(ArchiveValueType wanted) {
        auto type = static_cast<ArchiveValueType>(stream_.u8());
        if (type == ArchiveValueType::Hash) {
            stream_.u32();
            type = static_cast<ArchiveValueType>(stream_.u8());
        }
        if (type != wanted) {
            fail();
            return {};
        }
        return read_value_bytes(type);
    }

    bool read_marker(std::string& text) {
        if (stream_.remaining() < 3) {
            return false;
        }
        if (static_cast<ArchiveValueType>(stream_.u8()) != ArchiveValueType::String) {
            return false;
        }
        const auto bytes = stream_.bytes(stream_.u16());
        text.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return stream_.ok() && text.size() >= 2 && text.front() == '[' && text.back() == ']';
    }

    std::vector<std::string> keys_;
    size_t data_end_ = 0;
};

class AsciiArchiveReader final : public ArchiveReader {
public:
    explicit AsciiArchiveReader(std::span<const std::byte> data) : ArchiveReader(data) {}

    bool read_object_begin(ArchiveObject& object) override {
        const size_t start = stream_.position();
        ArchiveEntry entry;
        if (read_entry(entry) && entry.kind == ArchiveEntry::Kind::ObjectBegin) {
            object = entry.object;
            return true;
        }
        stream_.seek(start);
        return false;
    }

    bool read_object_end() override {
        const size_t start = stream_.position();
        ArchiveEntry entry;
        if (read_entry(entry) && entry.kind == ArchiveEntry::Kind::ObjectEnd) return true;
        stream_.seek(start);
        return false;
    }

    void skip_object() override {
        int depth = 0;
        ArchiveEntry entry;
        while (read_entry(entry)) {
            if (entry.kind == ArchiveEntry::Kind::ObjectBegin) {
                ++depth;
            } else if (entry.kind == ArchiveEntry::Kind::ObjectEnd) {
                if (depth == 0) return;
                --depth;
            }
        }
        fail();
    }

    bool read_entry(ArchiveEntry& entry) override {
        std::string line;
        while (true) {
            const auto next = read_line(stream_);
            if (!next) return false;
            const auto first = next->find_first_not_of(" \t\r");
            if (first == std::string::npos) continue;
            const auto last = next->find_last_not_of(" \t\r");
            line = next->substr(first, last - first + 1);
            break;
        }
        entry.key.clear();
        if (line.front() == '[') {
            if (line == "[]") {
                entry.kind = ArchiveEntry::Kind::ObjectEnd;
                return true;
            }
            if (!parse_object_marker(line, entry.object)) {
                fail();
                return false;
            }
            entry.kind = ArchiveEntry::Kind::ObjectBegin;
            return true;
        }
        const auto equals = line.find('=');
        const auto colon = equals == std::string::npos ? equals : line.find(':', equals);
        if (colon == std::string::npos) {
            fail();
            return false;
        }
        entry.kind = ArchiveEntry::Kind::Value;
        entry.key = line.substr(0, equals);
        const std::string type = line.substr(equals + 1, colon - equals - 1);
        const std::string text = line.substr(colon + 1);
        value_.clear();
        if (type == "string") {
            entry.type = ArchiveValueType::String;
            append_bytes(text.data(), text.size());
        } else if (type == "int") {
            entry.type = ArchiveValueType::Int;
            append(static_cast<int32_t>(std::strtol(text.c_str(), nullptr, 10)));
        } else if (type == "float") {
            entry.type = ArchiveValueType::Float;
            append(std::strtof(text.c_str(), nullptr));
        } else if (type == "bool" || type == "enum" || type.starts_with("enum;")) {
            entry.type = type == "bool" ? ArchiveValueType::Bool : ArchiveValueType::Enum;
            append(static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10)));
        } else if (type == "byte") {
            entry.type = ArchiveValueType::Byte;
            append(static_cast<uint8_t>(std::strtoul(text.c_str(), nullptr, 10)));
        } else if (type == "word") {
            entry.type = ArchiveValueType::Word;
            append(static_cast<uint16_t>(std::strtoul(text.c_str(), nullptr, 10)));
        } else if (type == "vec3" || type == "rawFloat") {
            entry.type = type == "vec3" ? ArchiveValueType::Vec3 : ArchiveValueType::RawFloat;
            const char* p = text.c_str();
            char* end = nullptr;
            for (float v = std::strtof(p, &end); end != p; v = std::strtof(p, &end)) {
                append(v);
                p = end;
            }
        } else if (type == "color") {
            entry.type = ArchiveValueType::Color;
            uint8_t rgba[4] = {0, 0, 0, 255};
            const char* p = text.c_str();
            char* end = nullptr;
            for (int i = 0; i < 4; ++i) {
                const unsigned long v = std::strtoul(p, &end, 10);
                if (end == p) break;
                rgba[i] = static_cast<uint8_t>(v);
                p = end;
            }
            const uint8_t bgra[4] = {rgba[2], rgba[1], rgba[0], rgba[3]};
            append_bytes(bgra, 4);
        } else if (type == "raw") {
            entry.type = ArchiveValueType::Raw;
            for (size_t i = 0; i + 1 < text.size(); i += 2) {
                const uint8_t byte = static_cast<uint8_t>(std::strtoul(text.substr(i, 2).c_str(), nullptr, 16));
                append(byte);
            }
        } else {
            entry.type = ArchiveValueType::String;
            append_bytes(text.data(), text.size());
        }
        entry.value = std::span<const std::byte>(value_.data(), value_.size());
        return true;
    }

    std::string read_string() override {
        const auto bytes = expect();
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }
    int32_t read_int() override { return as<int32_t>(expect()); }
    float read_float() override { return as<float>(expect()); }
    uint8_t read_byte() override { return as<uint8_t>(expect()); }
    uint16_t read_word() override { return as<uint16_t>(expect()); }
    uint32_t read_enum() override { return as<uint32_t>(expect()); }
    bool read_bool() override { return as<uint32_t>(expect()) != 0; }
    Color read_color() override { return color_from_bgra(expect()); }

    Vec3 read_vec3() override {
        const auto bytes = expect();
        Vec3 v;
        if (bytes.size() >= sizeof(v)) std::memcpy(&v, bytes.data(), sizeof(v));
        return v;
    }

    Vec2 read_vec2() override {
        const auto bytes = expect();
        Vec2 v;
        if (bytes.size() >= sizeof(v)) std::memcpy(&v, bytes.data(), sizeof(v));
        return v;
    }

    std::span<const std::byte> read_raw(size_t size) override {
        const auto bytes = expect();
        if (bytes.size() < size) {
            fail();
            return {};
        }
        return bytes.first(size);
    }

private:
    template <class T>
    void append(T value) {
        append_bytes(&value, sizeof(T));
    }

    void append_bytes(const void* data, size_t size) {
        const auto* bytes = static_cast<const std::byte*>(data);
        value_.insert(value_.end(), bytes, bytes + size);
    }

    template <class T>
    T as(std::span<const std::byte> bytes) {
        T value{};
        if (bytes.size() >= sizeof(T)) std::memcpy(&value, bytes.data(), sizeof(T));
        return value;
    }

    std::span<const std::byte> expect() {
        ArchiveEntry entry;
        if (!read_entry(entry) || entry.kind != ArchiveEntry::Kind::Value) {
            fail();
            return {};
        }
        return entry.value;
    }

    std::vector<std::byte> value_;
};

}

bool parse_object_marker(std::string_view text, ArchiveObject& object) {
    if (text.size() < 2 || text.front() != '[' || text.back() != ']') {
        return false;
    }
    text = text.substr(1, text.size() - 2);
    std::string_view parts[4];
    size_t count = 0;
    while (!text.empty() && count < 4) {
        const size_t space = text.find(' ');
        const auto token = text.substr(0, space);
        if (!token.empty()) {
            parts[count++] = token;
        }
        if (space == std::string_view::npos) {
            text = {};
        } else {
            text.remove_prefix(space + 1);
        }
    }
    if (count != 4 || !text.empty()) {
        return false;
    }
    if (!parse_u32(parts[2], object.version) || !parse_u32(parts[3], object.index)) {
        return false;
    }
    object.name = std::string(parts[0]);
    object.class_name = std::string(parts[1]);
    return true;
}

std::unique_ptr<ArchiveReader> ArchiveReader::open(std::span<const std::byte> data, std::string* error) {
    auto fail = [&](const std::string& message) -> std::unique_ptr<ArchiveReader> {
        if (error) *error = message;
        return nullptr;
    };

    BinaryReader r(data);
    const auto magic = read_line(r);
    if (!magic || *magic != "ZenGin Archive") return fail("not a ZenGin archive");
    const auto version = read_line(r);
    if (!version) return fail("truncated archive header");
    const bool legacy = *version == "ver 0";
    const auto archiver = legacy ? std::optional<std::string>(std::string()) : read_line(r);
    const auto format = read_line(r);
    if (!archiver || !format) return fail("truncated archive header");

    ArchiveHeader header;
    if (*format == "ASCII") {
        header.format = ArchiveFormat::Ascii;
    } else if (*format == "BINARY") {
        header.format = ArchiveFormat::Binary;
    } else if (*format == "BIN_SAFE") {
        header.format = ArchiveFormat::BinSafe;
    } else {
        return fail("unknown archive format '" + *format + "'");
    }

    while (true) {
        const auto line = read_line(r);
        if (!line) return fail("archive header has no END");
        if (*line == "END") break;
        if (line->starts_with("saveGame ")) header.save_game = line->substr(9) != "0";
        if (legacy && line->starts_with("objects ") && !parse_u32(line->substr(8), header.object_count)) {
            return fail("archive header has no object count");
        }
    }

    if (legacy) {
        if (header.format != ArchiveFormat::Ascii) return fail("unsupported legacy archive format");
        auto reader = std::make_unique<AsciiArchiveReader>(data);
        reader->stream().seek(r.position());
        reader->header_ = header;
        return reader;
    }

    if (header.format == ArchiveFormat::BinSafe) {
        auto reader = std::make_unique<BinSafeArchiveReader>(data);
        reader->stream().seek(r.position());
        reader->header_ = header;
        if (!reader->read_binsafe_header(error)) return nullptr;
        return reader;
    }

    const auto objects = read_line(r);
    if (!objects || !objects->starts_with("objects ") || !parse_u32(objects->substr(8), header.object_count)) {
        return fail("archive header has no object count");
    }
    const auto end = read_line(r);
    const auto blank = read_line(r);
    if (!end || *end != "END" || !blank || !blank->empty()) return fail("malformed archive header");

    if (header.format == ArchiveFormat::Ascii) {
        auto reader = std::make_unique<AsciiArchiveReader>(data);
        reader->stream().seek(r.position());
        reader->header_ = header;
        return reader;
    }
    auto reader = std::make_unique<BinaryArchiveReader>(data);
    reader->stream().seek(r.position());
    reader->header_ = header;
    return reader;
}

}
