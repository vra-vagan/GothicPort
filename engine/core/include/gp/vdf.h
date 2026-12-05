#pragma once

#include "gp/mapped_file.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace gp {

enum class VdfFlavor { Gothic1, Gothic2 };

struct VdfEntry {
    std::string path;
    std::string name;
    uint32_t offset = 0;
    uint32_t size = 0;
};

class VdfArchive {
public:
    static std::unique_ptr<VdfArchive> open(const std::string& path, std::string* error = nullptr);

    const std::string& path() const { return file_->path(); }
    VdfFlavor flavor() const { return flavor_; }
    uint32_t timestamp() const { return timestamp_; }
    uint32_t declared_file_count() const { return declared_file_count_; }
    const std::vector<VdfEntry>& entries() const { return entries_; }

    std::span<const std::byte> data(const VdfEntry& entry) const;

private:
    VdfArchive() = default;
    bool parse(std::string* error);

    std::unique_ptr<MappedFile> file_;
    VdfFlavor flavor_ = VdfFlavor::Gothic2;
    uint32_t timestamp_ = 0;
    uint32_t declared_file_count_ = 0;
    std::vector<VdfEntry> entries_;
};

std::string format_dos_time(uint32_t dos_time);

}
