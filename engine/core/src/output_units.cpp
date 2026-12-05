#include "gp/output_units.h"

#include "gp/archive.h"
#include "gp/mapped_file.h"
#include "gp/population.h"
#include "gp/vfs.h"

namespace gp {

namespace {

std::string entry_text(const ArchiveEntry& entry) {
    if (entry.type != ArchiveValueType::String) return {};
    return std::string(reinterpret_cast<const char*>(entry.value.data()), entry.value.size());
}

}

bool OutputUnits::load(std::span<const std::byte> data, std::string* error) {
    units_.clear();
    by_name_.clear();
    auto reader = ArchiveReader::open(data, error);
    if (!reader) return false;

    std::string block;
    std::string text;
    ArchiveEntry entry;
    while (reader->read_entry(entry)) {
        if (entry.kind == ArchiveEntry::Kind::ObjectBegin) {
            if (entry.object.class_name == "zCCSBlock") {
                block.clear();
                text.clear();
            }
            continue;
        }
        if (entry.kind != ArchiveEntry::Kind::Value) continue;
        if (entry.key == "blockName") {
            block = entry_text(entry);
        } else if (entry.key == "text") {
            text = entry_text(entry);
        } else if (entry.key == "name") {
            if (block.empty()) continue;
            OutputUnit unit;
            unit.name = block;
            unit.text = text;
            unit.sound = entry_text(entry);
            by_name_.emplace(to_upper_ascii(unit.name), units_.size());
            units_.push_back(std::move(unit));
            text.clear();
        }
    }
    if (units_.empty()) {
        if (error) *error = "no output units in the archive";
        return false;
    }
    return true;
}

const OutputUnit* OutputUnits::find(std::string_view name) const {
    const auto it = by_name_.find(to_upper_ascii(name));
    return it == by_name_.end() ? nullptr : &units_[it->second];
}

std::string find_output_units(const std::string& game_dir) {
    for (const char* name : {"OU.BIN", "OU.DAT", "OU.CSL"}) {
        if (std::string packed = find_packed_script(game_dir, name); !packed.empty()) return packed;
    }
    std::string path = game_dir;
    for (const std::string& part : {std::string("_work"), std::string("Data"), std::string("Scripts"),
                                    std::string("Content"), std::string("CUTSCENE")}) {
        const auto next = find_child_ci(path, part);
        if (!next) return {};
        path = *next;
    }
    for (const char* name : {"OU.BIN", "OU.DAT", "OU.CSL"}) {
        if (const auto file = find_child_ci(path, name)) return *file;
    }
    return {};
}

bool load_output_units(const std::string& game_dir, OutputUnits& units, std::string* error) {
    const std::string path = find_output_units(game_dir);
    if (path.empty()) {
        if (error) *error = "no OU.BIN in " + game_dir;
        return false;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return false;
    return units.load(file->bytes(), error);
}

}
