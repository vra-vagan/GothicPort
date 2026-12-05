#pragma once

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

struct OutputUnit {
    std::string name;
    std::string text;
    std::string sound;
};

class OutputUnits {
public:
    bool load(std::span<const std::byte> data, std::string* error = nullptr);
    const OutputUnit* find(std::string_view name) const;
    const std::vector<OutputUnit>& units() const { return units_; }
    size_t size() const { return units_.size(); }

private:
    std::vector<OutputUnit> units_;
    std::unordered_map<std::string, size_t> by_name_;
};

std::string find_output_units(const std::string& game_dir);
bool load_output_units(const std::string& game_dir, OutputUnits& units, std::string* error = nullptr);

}
