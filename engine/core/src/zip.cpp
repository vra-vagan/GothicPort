#include "gp/zip.h"

#include <zlib.h>

#include <algorithm>
#include <fstream>

namespace gp {
namespace {

constexpr uint32_t kEndSignature = 0x06054b50;
constexpr uint32_t kEnd64Signature = 0x06064b50;
constexpr uint32_t kLocator64Signature = 0x07064b50;
constexpr uint32_t kCentralSignature = 0x02014b50;
constexpr uint32_t kLocalSignature = 0x04034b50;
constexpr uint64_t kSentinel = 0xffffffffu;
constexpr size_t kChunk = size_t(1) << 20;

uint16_t u16(const uint8_t* p) {
    return uint16_t(p[0] | (p[1] << 8));
}

uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint64_t u64(const uint8_t* p) {
    return uint64_t(u32(p)) | (uint64_t(u32(p + 4)) << 32);
}

bool fail(std::string* error, const std::string& message) {
    if (error) *error = message;
    return false;
}

bool read_at(std::ifstream& file, uint64_t offset, uint8_t* out, size_t size) {
    file.clear();
    file.seekg(std::streamoff(offset));
    file.read(reinterpret_cast<char*>(out), std::streamsize(size));
    return file.gcount() == std::streamsize(size);
}

std::string entry_name(const uint8_t* bytes, size_t size, bool utf8) {
    std::string name(reinterpret_cast<const char*>(bytes), size);
    for (char& c : name) {
        if (c == '\\') c = '/';
        if (!utf8 && static_cast<unsigned char>(c) >= 0x80) c = '_';
    }
    return name;
}

void read_zip64_extra(const uint8_t* extra, size_t size, ZipEntry& entry) {
    for (size_t at = 0; at + 4 <= size;) {
        const uint16_t id = u16(extra + at);
        const size_t length = u16(extra + at + 2);
        if (at + 4 + length > size) return;
        if (id == 1) {
            const uint8_t* value = extra + at + 4;
            size_t left = length;
            for (uint64_t* field : {&entry.size, &entry.compressed_size, &entry.header_offset}) {
                if (*field != kSentinel || left < 8) continue;
                *field = u64(value);
                value += 8;
                left -= 8;
            }
        }
        at += 4 + length;
    }
}

}

bool read_zip_directory(const std::string& path, std::vector<ZipEntry>& entries, std::string* error) {
    entries.clear();
    std::ifstream file(path, std::ios::binary);
    if (!file) return fail(error, path + ": cannot open");
    file.seekg(0, std::ios::end);
    const uint64_t file_size = uint64_t(file.tellg());
    if (file_size < 22) return fail(error, path + ": not a zip archive");
    const uint64_t tail_size = std::min<uint64_t>(file_size, 65535 + 22);
    const uint64_t tail_offset = file_size - tail_size;
    std::vector<uint8_t> tail(static_cast<size_t>(tail_size));
    if (!read_at(file, tail_offset, tail.data(), tail.size())) return fail(error, path + ": cannot read the archive end");
    size_t end = tail.size();
    for (size_t at = tail.size() - 22 + 1; at-- > 0;) {
        if (u32(&tail[at]) == kEndSignature) {
            end = at;
            break;
        }
    }
    if (end == tail.size()) return fail(error, path + ": not a zip archive");
    const uint8_t* record = &tail[end];
    uint64_t count = u16(record + 10);
    uint64_t directory_size = u32(record + 12);
    uint64_t directory_offset = u32(record + 16);
    const uint64_t end_offset = tail_offset + end;
    if (end_offset >= 20) {
        uint8_t locator[20];
        if (read_at(file, end_offset - 20, locator, sizeof(locator)) && u32(locator) == kLocator64Signature) {
            uint8_t record64[56];
            if (!read_at(file, u64(locator + 8), record64, sizeof(record64)) || u32(record64) != kEnd64Signature) {
                return fail(error, path + ": broken zip64 end record");
            }
            count = u64(record64 + 32);
            directory_size = u64(record64 + 40);
            directory_offset = u64(record64 + 48);
        }
    }
    if (directory_offset > file_size || directory_size > file_size - directory_offset) {
        return fail(error, path + ": broken central directory");
    }
    std::vector<uint8_t> directory(static_cast<size_t>(directory_size));
    if (!read_at(file, directory_offset, directory.data(), directory.size())) {
        return fail(error, path + ": cannot read the central directory");
    }
    entries.reserve(size_t(std::min<uint64_t>(count, directory_size / 46)));
    size_t at = 0;
    for (uint64_t index = 0; index < count; ++index) {
        if (at + 46 > directory.size() || u32(&directory[at]) != kCentralSignature) {
            return fail(error, path + ": broken central directory entry");
        }
        const uint8_t* header = &directory[at];
        const size_t name_size = u16(header + 28);
        const size_t extra_size = u16(header + 30);
        const size_t comment_size = u16(header + 32);
        if (at + 46 + name_size + extra_size + comment_size > directory.size()) {
            return fail(error, path + ": broken central directory entry");
        }
        ZipEntry entry;
        entry.flags = u16(header + 8);
        entry.method = u16(header + 10);
        entry.crc = u32(header + 16);
        entry.compressed_size = u32(header + 20);
        entry.size = u32(header + 24);
        entry.header_offset = u32(header + 42);
        entry.name = entry_name(header + 46, name_size, (entry.flags & 0x800) != 0);
        read_zip64_extra(header + 46 + name_size, extra_size, entry);
        entry.directory = !entry.name.empty() && entry.name.back() == '/';
        entries.push_back(std::move(entry));
        at += 46 + name_size + extra_size + comment_size;
    }
    return true;
}

bool extract_zip_entry(const std::string& path, const ZipEntry& entry, const std::string& destination,
                       const std::function<bool(uint64_t)>& progress, std::string* error) {
    if (entry.flags & 1) return fail(error, entry.name + ": encrypted");
    if (entry.method != 0 && entry.method != 8) return fail(error, entry.name + ": unsupported compression");
    std::ifstream file(path, std::ios::binary);
    if (!file) return fail(error, path + ": cannot open");
    uint8_t local[30];
    if (!read_at(file, entry.header_offset, local, sizeof(local)) || u32(local) != kLocalSignature) {
        return fail(error, entry.name + ": broken local header");
    }
    file.clear();
    file.seekg(std::streamoff(entry.header_offset + sizeof(local) + u16(local + 26) + u16(local + 28)));
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) return fail(error, destination + ": cannot create");

    const bool deflated = entry.method == 8;
    z_stream stream{};
    if (deflated && inflateInit2(&stream, -MAX_WBITS) != Z_OK) return fail(error, entry.name + ": cannot inflate");
    struct Inflater {
        z_stream* stream;
        bool active;
        ~Inflater() {
            if (active) inflateEnd(stream);
        }
    } inflater{&stream, deflated};

    std::vector<uint8_t> input(kChunk);
    std::vector<uint8_t> output(deflated ? kChunk : 0);
    uLong crc = crc32(0, nullptr, 0);
    uint64_t written = 0;
    uint64_t remaining = entry.compressed_size;
    bool finished = !deflated;
    while (remaining > 0 && !(deflated && finished)) {
        const size_t take = size_t(std::min<uint64_t>(remaining, kChunk));
        file.read(reinterpret_cast<char*>(input.data()), std::streamsize(take));
        if (file.gcount() != std::streamsize(take)) return fail(error, entry.name + ": truncated archive");
        remaining -= take;
        if (!deflated) {
            crc = crc32(crc, input.data(), uInt(take));
            out.write(reinterpret_cast<const char*>(input.data()), std::streamsize(take));
            written += take;
        } else {
            stream.next_in = input.data();
            stream.avail_in = uInt(take);
            while (true) {
                stream.next_out = output.data();
                stream.avail_out = uInt(output.size());
                const int status = inflate(&stream, Z_NO_FLUSH);
                if (status == Z_STREAM_END) {
                    finished = true;
                } else if (status != Z_OK && status != Z_BUF_ERROR) {
                    return fail(error, entry.name + ": corrupt data");
                }
                const size_t produced = output.size() - stream.avail_out;
                crc = crc32(crc, output.data(), uInt(produced));
                out.write(reinterpret_cast<const char*>(output.data()), std::streamsize(produced));
                written += produced;
                if (finished || status == Z_BUF_ERROR || (stream.avail_in == 0 && stream.avail_out != 0)) break;
            }
        }
        if (progress && !progress(take)) return fail(error, "cancelled");
    }
    if (!finished) return fail(error, entry.name + ": truncated data");
    out.flush();
    if (!out) return fail(error, destination + ": write failed");
    if (written != entry.size || crc != entry.crc) return fail(error, entry.name + ": checksum mismatch");
    return true;
}

}
