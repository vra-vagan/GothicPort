#include "gp/mapped_file.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace gp {

std::unique_ptr<MappedFile> MappedFile::open(const std::string& path, std::string* error) {
    auto fail = [&](const char* what, int err) -> std::unique_ptr<MappedFile> {
        if (error) {
            *error = path + ": " + what + " failed: " + std::strerror(err);
        }
        return nullptr;
    };

    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return fail("open", errno);
    }

    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        const int err = errno;
        ::close(fd);
        return fail("stat", err);
    }

    std::unique_ptr<MappedFile> file(new MappedFile());
    file->path_ = path;
    file->size_ = static_cast<size_t>(st.st_size);

    if (file->size_ > 0) {
        void* mapped = ::mmap(nullptr, file->size_, PROT_READ, MAP_PRIVATE, fd, 0);
        if (mapped == MAP_FAILED) {
            const int err = errno;
            ::close(fd);
            return fail("mmap", err);
        }
        file->data_ = static_cast<const std::byte*>(mapped);
    }

    ::close(fd);
    return file;
}

MappedFile::~MappedFile() {
    if (data_ != nullptr) {
        ::munmap(const_cast<std::byte*>(data_), size_);
    }
}

}
