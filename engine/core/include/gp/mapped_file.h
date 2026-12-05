#pragma once

#include <cstddef>
#include <memory>
#include <span>
#include <string>

namespace gp {

class MappedFile {
public:
    static std::unique_ptr<MappedFile> open(const std::string& path, std::string* error = nullptr);
    ~MappedFile();

    MappedFile(const MappedFile&) = delete;
    MappedFile& operator=(const MappedFile&) = delete;

    std::span<const std::byte> bytes() const { return {data_, size_}; }
    size_t size() const { return size_; }
    const std::string& path() const { return path_; }

private:
    MappedFile() = default;

    const std::byte* data_ = nullptr;
    size_t size_ = 0;
    std::string path_;
};

}
