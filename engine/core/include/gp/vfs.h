#pragma once

#include "gp/vdf.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

std::string to_upper_ascii(std::string_view text);

std::optional<std::string> find_child_ci(const std::string& dir, std::string_view name);

class Vfs {
public:
    struct File {
        const VdfArchive* archive = nullptr;
        const VdfEntry* entry = nullptr;
    };

    size_t mount_game(const std::string& game_dir, std::vector<std::string>* errors = nullptr);
    size_t mount_archives_in(const std::string& dir, std::vector<std::string>* errors = nullptr);
    bool mount_archive(const std::string& path, std::string* error = nullptr);
    size_t mount_archives(const std::vector<std::string>& paths);

    const File* find(std::string_view name) const;
    std::span<const std::byte> read(std::string_view name) const;

    size_t file_count() const { return index_.size(); }
    const std::string& game_dir() const { return game_dir_; }
    const std::vector<std::unique_ptr<VdfArchive>>& archives() const { return archives_; }
    const std::unordered_map<std::string, File>& index() const { return index_; }
    std::vector<std::string> unused_archives() const;

private:
    bool add_archive(const std::string& path, std::string* error);
    void rebuild_index();

    std::string game_dir_;
    std::vector<std::unique_ptr<VdfArchive>> archives_;
    std::unordered_map<std::string, File> index_;
};

}
