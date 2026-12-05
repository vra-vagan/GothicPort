#include "gp/vdf.h"

#include "gp/binary_reader.h"

#include <cstdio>
#include <cstring>

namespace gp {

namespace {

constexpr size_t kCommentSize = 256;
constexpr size_t kSignatureSize = 16;
constexpr size_t kEntrySize = 80;
constexpr size_t kNameSize = 64;
constexpr uint32_t kEntryDirectory = 0x80000000u;
constexpr uint32_t kEntryLast = 0x40000000u;
constexpr int kMaxDepth = 64;

constexpr char kSignatureGothic1[] = "PSVDSC_V2.00\r\n\r\n";
constexpr char kSignatureGothic2[] = "PSVDSC_V2.00\n\r\n\r";

struct RawEntry {
    std::string name;
    uint32_t offset = 0;
    uint32_t size = 0;
    uint32_t type = 0;
};

std::string trim_name(std::span<const std::byte> raw) {
    size_t n = raw.size();
    while (n > 0 && (raw[n - 1] == std::byte{' '} || raw[n - 1] == std::byte{0})) {
        --n;
    }
    return std::string(reinterpret_cast<const char*>(raw.data()), n);
}

bool walk(const std::vector<RawEntry>& raw, uint32_t start, const std::string& prefix, int depth,
          uint64_t file_size, std::vector<VdfEntry>& out, std::string& error) {
    if (depth > kMaxDepth) {
        error = "directory tree too deep (corrupt catalog?)";
        return false;
    }
    for (uint32_t i = start; i < raw.size(); ++i) {
        const RawEntry& e = raw[i];
        if (e.type & kEntryDirectory) {
            if (e.offset >= raw.size()) {
                error = "directory '" + e.name + "' points outside the catalog";
                return false;
            }
            if (!walk(raw, e.offset, prefix + e.name + "/", depth + 1, file_size, out, error)) {
                return false;
            }
        } else {
            if (uint64_t(e.offset) + e.size > file_size) {
                error = "file '" + e.name + "' extends past the end of the archive";
                return false;
            }
            out.push_back(VdfEntry{prefix + e.name, e.name, e.offset, e.size});
        }
        if (e.type & kEntryLast) {
            return true;
        }
    }
    return true;
}

}

std::unique_ptr<VdfArchive> VdfArchive::open(const std::string& path, std::string* error) {
    auto file = MappedFile::open(path, error);
    if (!file) {
        return nullptr;
    }
    std::unique_ptr<VdfArchive> archive(new VdfArchive());
    archive->file_ = std::move(file);
    if (!archive->parse(error)) {
        return nullptr;
    }
    return archive;
}

bool VdfArchive::parse(std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) {
            *error = file_->path() + ": " + message;
        }
        return false;
    };

    const auto bytes = file_->bytes();
    BinaryReader r(bytes);
    r.skip(kCommentSize);
    const auto signature = r.bytes(kSignatureSize);
    if (!r.ok()) {
        return fail("too small to be a VDF archive");
    }
    if (std::memcmp(signature.data(), kSignatureGothic1, kSignatureSize) == 0) {
        flavor_ = VdfFlavor::Gothic1;
    } else if (std::memcmp(signature.data(), kSignatureGothic2, kSignatureSize) == 0) {
        flavor_ = VdfFlavor::Gothic2;
    } else {
        return fail("not a VDF archive (unknown signature)");
    }

    const uint32_t entry_count = r.u32();
    declared_file_count_ = r.u32();
    timestamp_ = r.u32();
    r.u32();
    const uint32_t catalog_offset = r.u32();
    const uint32_t entry_size = r.u32();
    if (!r.ok()) {
        return fail("truncated header");
    }
    if (entry_size != kEntrySize) {
        return fail("unsupported catalog entry size " + std::to_string(entry_size));
    }
    if (uint64_t(catalog_offset) + uint64_t(entry_count) * kEntrySize > bytes.size()) {
        return fail("catalog extends past the end of the archive");
    }

    std::vector<RawEntry> raw(entry_count);
    r.seek(catalog_offset);
    for (RawEntry& e : raw) {
        e.name = trim_name(r.bytes(kNameSize));
        e.offset = r.u32();
        e.size = r.u32();
        e.type = r.u32();
        r.u32();
    }
    if (!r.ok()) {
        return fail("truncated catalog");
    }

    entries_.clear();
    entries_.reserve(declared_file_count_);
    std::string walk_error;
    if (!raw.empty() && !walk(raw, 0, "", 0, bytes.size(), entries_, walk_error)) {
        return fail(walk_error);
    }
    return true;
}

std::span<const std::byte> VdfArchive::data(const VdfEntry& entry) const {
    return file_->bytes().subspan(entry.offset, entry.size);
}

std::string format_dos_time(uint32_t dos_time) {
    const uint32_t date = dos_time >> 16;
    const uint32_t time = dos_time & 0xFFFF;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u", 1980 + (date >> 9), (date >> 5) & 15, date & 31,
                  time >> 11, (time >> 5) & 63);
    return buf;
}

}
