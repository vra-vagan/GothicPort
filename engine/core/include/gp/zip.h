#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gp {

struct ZipEntry {
    std::string name;
    uint64_t compressed_size = 0;
    uint64_t size = 0;
    uint64_t header_offset = 0;
    uint32_t crc = 0;
    uint16_t method = 0;
    uint16_t flags = 0;
    bool directory = false;
};

bool read_zip_directory(const std::string& path, std::vector<ZipEntry>& entries, std::string* error = nullptr);

bool extract_zip_entry(const std::string& path, const ZipEntry& entry, const std::string& destination,
                       const std::function<bool(uint64_t)>& progress = {}, std::string* error = nullptr);

}
