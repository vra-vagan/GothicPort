#include "gp/vfs.h"

#include <algorithm>
#include <filesystem>

namespace gp {

namespace fs = std::filesystem;

std::string to_upper_ascii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    return out;
}

std::optional<std::string> find_child_ci(const std::string& dir, std::string_view name) {
    const std::string wanted = to_upper_ascii(name);
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (to_upper_ascii(it->path().filename().string()) == wanted) {
            return it->path().string();
        }
    }
    return std::nullopt;
}

size_t Vfs::mount_game(const std::string& game_dir, std::vector<std::string>* errors) {
    game_dir_ = game_dir;
    const auto data_dir = find_child_ci(game_dir, "Data");
    if (!data_dir) {
        if (errors) {
            errors->push_back(game_dir + ": no Data folder");
        }
        return 0;
    }
    return mount_archives_in(*data_dir, errors);
}

size_t Vfs::mount_archives_in(const std::string& dir, std::vector<std::string>* errors) {
    std::vector<fs::path> paths;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string ext = to_upper_ascii(it->path().extension().string());
        if ((ext == ".VDF" || ext == ".MOD") && it->is_regular_file(ec)) {
            paths.push_back(it->path());
        }
    }
    if (ec && errors) {
        errors->push_back(dir + ": " + ec.message());
    }

    std::sort(paths.begin(), paths.end());
    size_t mounted = 0;
    for (const auto& path : paths) {
        std::string error;
        if (add_archive(path.string(), &error)) {
            ++mounted;
        } else if (errors) {
            errors->push_back(error);
        }
    }
    rebuild_index();
    return mounted;
}

bool Vfs::mount_archive(const std::string& path, std::string* error) {
    if (!add_archive(path, error)) {
        return false;
    }
    rebuild_index();
    return true;
}

size_t Vfs::mount_archives(const std::vector<std::string>& paths) {
    size_t mounted = 0;
    for (const std::string& path : paths) {
        if (add_archive(path, nullptr)) ++mounted;
    }
    rebuild_index();
    return mounted;
}

bool Vfs::add_archive(const std::string& path, std::string* error) {
    auto archive = VdfArchive::open(path, error);
    if (!archive) {
        return false;
    }
    archives_.push_back(std::move(archive));
    return true;
}

void Vfs::rebuild_index() {
    std::vector<const VdfArchive*> order;
    order.reserve(archives_.size());
    for (const auto& archive : archives_) {
        order.push_back(archive.get());
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const VdfArchive* a, const VdfArchive* b) { return a->timestamp() < b->timestamp(); });

    index_.clear();
    for (const VdfArchive* archive : order) {
        for (const VdfEntry& entry : archive->entries()) {
            index_.insert_or_assign(to_upper_ascii(entry.name), File{archive, &entry});
        }
    }
}

std::vector<std::string> Vfs::unused_archives() const {
    std::unordered_map<const VdfArchive*, size_t> used;
    for (const auto& [name, file] : index_) ++used[file.archive];
    std::vector<std::string> unused;
    for (const auto& archive : archives_) {
        if (!archive->entries().empty() && used.find(archive.get()) == used.end()) unused.push_back(archive->path());
    }
    return unused;
}

const Vfs::File* Vfs::find(std::string_view name) const {
    const auto it = index_.find(to_upper_ascii(name));
    return it == index_.end() ? nullptr : &it->second;
}

std::span<const std::byte> Vfs::read(std::string_view name) const {
    const File* file = find(name);
    return file ? file->archive->data(*file->entry) : std::span<const std::byte>{};
}

}
