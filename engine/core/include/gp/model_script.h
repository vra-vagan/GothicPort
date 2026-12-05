#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr float kDefaultSoundRange = 2500.0f;

struct ScriptEvent {
    int32_t frame = 0;
    std::string type;
    std::string slot;
    std::string item;
    float range = kDefaultSoundRange;
    bool empty_slot = false;
    float intensity = 1.0f;
    float hold = -2.0f;
};

struct ScriptAnimation {
    std::string name;
    uint32_t layer = 1;
    std::string next;
    float blend_in = 0;
    float blend_out = 0;
    std::string flags;
    std::string source;
    bool reverse = false;
    bool alias = false;
    bool blend = false;
    int32_t first_frame = 0;
    int32_t last_frame = 0;
    std::string combine_base;
    uint32_t combine_count = 0;
    std::vector<ScriptEvent> events;
};

struct ModelScript {
    std::string name;
    std::vector<ScriptAnimation> animations;
    std::unordered_map<std::string, size_t> index;

    const ScriptAnimation* find(const std::string& upper_name) const;
};

bool parse_model_script(std::span<const std::byte> data, ModelScript& script, std::string* error = nullptr);
bool parse_model_script_text(std::span<const std::byte> data, ModelScript& script, std::string* error = nullptr);

}
