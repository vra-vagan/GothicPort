#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

constexpr uint32_t kMusicTicksPerQuarter = 768;

enum class DmEmbellishment : uint16_t {
    None = 0,
    Groove = 1,
    Fill = 2,
    Intro = 4,
    Break = 8,
    End = 16,
};

struct DmTimeSignature {
    uint8_t beats_per_measure = 4;
    uint8_t beat = 4;
    uint16_t grids_per_beat = 2;

    uint32_t ticks_per_beat() const { return beat > 0 ? kMusicTicksPerQuarter * 4u / beat : kMusicTicksPerQuarter; }
    uint32_t ticks_per_grid() const { return grids_per_beat > 0 ? ticks_per_beat() / grids_per_beat : ticks_per_beat(); }
    uint32_t ticks_per_measure() const { return ticks_per_beat() * (beats_per_measure > 0 ? beats_per_measure : 1); }
};

struct DmNote {
    uint32_t grid = 0;
    uint32_t duration = 0;
    uint32_t variation = 0xFFFFFFFFu;
    int16_t time_offset = 0;
    uint16_t music_value = 0;
    uint8_t velocity = 100;
    uint8_t play_mode = 16;
};

struct DmPart {
    std::array<uint8_t, 16> id{};
    DmTimeSignature time_signature;
    uint16_t measures = 1;
    uint8_t play_mode = 0;
    std::array<uint32_t, 32> variation_choices{};
    std::vector<DmNote> notes;
};

struct DmPartRef {
    uint32_t pchannel = 0;
    uint32_t part = 0;
    uint8_t variation_lock = 0;
    uint8_t random_variation = 0;
};

struct DmPattern {
    std::string name;
    uint8_t groove_low = 1;
    uint8_t groove_high = 100;
    uint16_t embellishment = 0;
    uint16_t measures = 1;
    std::vector<DmPartRef> refs;
};

struct DmStyle {
    std::string name;
    double tempo = 100;
    DmTimeSignature time_signature;
    std::vector<DmPart> parts;
    std::vector<DmPattern> patterns;
};

struct DmInstrument {
    uint32_t pchannel = 0;
    uint32_t patch = 0;
    uint8_t volume = 100;
    uint8_t pan = 64;
    int16_t transpose = 0;
    std::string collection;
};

struct DmChord {
    uint32_t time = 0;
    uint32_t chord_pattern = 0x00000091u;
    uint32_t scale_pattern = 0x00AB5AB5u;
    uint8_t chord_root = 12;
    uint8_t scale_root = 0;
};

struct DmCommand {
    uint32_t time = 0;
    uint8_t command = 0;
    uint8_t groove = 1;
};

struct DmSegment {
    std::string name;
    std::string style_file;
    double tempo = 0;
    uint32_t repeats = 0;
    uint32_t length = 0;
    uint32_t loop_start = 0;
    uint32_t loop_end = 0;
    DmTimeSignature time_signature;
    std::vector<DmInstrument> band;
    std::vector<DmChord> chords;
    std::vector<DmCommand> commands;
};

bool load_dm_segment(std::span<const std::byte> data, DmSegment& segment, std::string* error = nullptr);
bool load_dm_style(std::span<const std::byte> data, DmStyle& style, std::string* error = nullptr);

int music_value_note(uint16_t value, uint8_t play_mode, const DmChord& chord);
const DmChord& chord_at(const DmSegment& segment, uint32_t time);
const DmPattern* pick_dm_pattern(const DmStyle& style, uint8_t groove, uint16_t embellishment, uint32_t& random);
uint8_t groove_at(const DmSegment& segment, uint32_t time);

}
