#include "gp/sgt.h"

#include "gp/riff.h"

#include <algorithm>
#include <cstring>

namespace gp {

namespace {

constexpr uint32_t kDmsg = riff_tag('D', 'M', 'S', 'G');
constexpr uint32_t kDmst = riff_tag('D', 'M', 'S', 'T');
constexpr uint32_t kDmbt = riff_tag('D', 'M', 'B', 'T');
constexpr uint32_t kDmbd = riff_tag('D', 'M', 'B', 'D');
constexpr uint32_t kDmrf = riff_tag('D', 'M', 'R', 'F');
constexpr uint32_t kSegh = riff_tag('s', 'e', 'g', 'h');
constexpr uint32_t kTrkl = riff_tag('t', 'r', 'k', 'l');
constexpr uint32_t kCrdb = riff_tag('c', 'r', 'd', 'b');
constexpr uint32_t kCmnd = riff_tag('c', 'm', 'n', 'd');
constexpr uint32_t kTetr = riff_tag('t', 'e', 't', 'r');
constexpr uint32_t kLbin = riff_tag('l', 'b', 'i', 'n');
constexpr uint32_t kBins = riff_tag('b', 'i', 'n', 's');
constexpr uint32_t kStyh = riff_tag('s', 't', 'y', 'h');
constexpr uint32_t kPart = riff_tag('p', 'a', 'r', 't');
constexpr uint32_t kPrth = riff_tag('p', 'r', 't', 'h');
constexpr uint32_t kNote = riff_tag('n', 'o', 't', 'e');
constexpr uint32_t kPttn = riff_tag('p', 't', 't', 'n');
constexpr uint32_t kPtnh = riff_tag('p', 't', 'n', 'h');
constexpr uint32_t kPref = riff_tag('p', 'r', 'e', 'f');
constexpr uint32_t kPrfc = riff_tag('p', 'r', 'f', 'c');
constexpr uint32_t kUnfo = riff_tag('U', 'N', 'F', 'O');
constexpr uint32_t kUnam = riff_tag('U', 'N', 'A', 'M');
constexpr uint32_t kFile = riff_tag('f', 'i', 'l', 'e');

constexpr uint8_t kPlayModeChordRoot = 2;
constexpr uint8_t kPlayModeScaleIntervals = 4;
constexpr uint8_t kPlayModeChordIntervals = 8;
constexpr uint8_t kPlayModeNone = 16;

std::string list_name(std::span<const std::byte> body) {
    RiffReader reader(body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id != kRiffList || chunk.form != kUnfo) continue;
        RiffReader info(chunk.body);
        RiffChunk entry;
        while (info.next(entry)) {
            if (entry.id == kUnam) return riff_text(entry.body);
        }
    }
    return {};
}

bool is_style_file(const std::string& file) {
    if (file.size() < 5) return false;
    std::string tail = file.substr(file.size() - 4);
    for (char& c : tail) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return tail == ".STY";
}

std::string reference_file(std::span<const std::byte> body) {
    RiffReader reader(body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id == kFile) return riff_text(chunk.body);
    }
    return {};
}

DmTimeSignature read_time_signature(std::span<const std::byte> body, size_t offset) {
    DmTimeSignature signature;
    signature.beats_per_measure = riff_u8(body, offset);
    signature.beat = riff_u8(body, offset + 1);
    signature.grids_per_beat = riff_u16(body, offset + 2);
    if (signature.beats_per_measure == 0) signature.beats_per_measure = 4;
    if (signature.beat == 0) signature.beat = 4;
    if (signature.grids_per_beat == 0) signature.grids_per_beat = 1;
    return signature;
}

void read_chords(std::span<const std::byte> body, std::vector<DmChord>& chords) {
    const uint32_t header = riff_u32(body, 0);
    if (header < 36 || header + 8 > body.size()) return;
    DmChord chord;
    chord.time = riff_u32(body, 4 + 32);
    const size_t subs = 4 + header;
    const uint32_t count = riff_u32(body, subs);
    const uint32_t size = riff_u32(body, subs + 4);
    if (count == 0 || size < 18) {
        chords.push_back(chord);
        return;
    }
    const size_t first = subs + 8;
    if (first + size <= body.size()) {
        chord.chord_pattern = riff_u32(body, first);
        chord.scale_pattern = riff_u32(body, first + 4);
        chord.chord_root = riff_u8(body, first + 16);
        chord.scale_root = riff_u8(body, first + 17);
    }
    chords.push_back(chord);
}

void read_commands(std::span<const std::byte> body, std::vector<DmCommand>& commands) {
    const uint32_t size = riff_u32(body, 0);
    if (size < 11) return;
    for (size_t offset = 4; offset + size <= body.size(); offset += size) {
        DmCommand command;
        command.time = riff_u32(body, offset);
        command.command = riff_u8(body, offset + 7);
        command.groove = riff_u8(body, offset + 8);
        commands.push_back(command);
    }
}

double read_tempo(std::span<const std::byte> body) {
    const uint32_t size = riff_u32(body, 0);
    if (size < 12 || 4 + size > body.size()) return 0;
    return riff_f64(body, 4 + 8);
}

void read_band(std::span<const std::byte> body, std::vector<DmInstrument>& band) {
    RiffReader reader(body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.is_list() && chunk.form == kLbin) {
            DmInstrument instrument;
            RiffReader fields(chunk.body);
            RiffChunk field;
            while (fields.next(field)) {
                if (field.id == kBins && field.body.size() >= 36) {
                    instrument.patch = riff_u32(field.body, 0);
                    instrument.pchannel = riff_u32(field.body, 24);
                    const uint32_t flags = riff_u32(field.body, 28);
                    if (flags & 0x20u) instrument.pan = riff_u8(field.body, 32);
                    if (flags & 0x40u) instrument.volume = riff_u8(field.body, 33);
                    if (flags & 0x80u) instrument.transpose = riff_i16(field.body, 34);
                } else if (field.is_list() && field.form == kDmrf) {
                    instrument.collection = reference_file(field.body);
                }
            }
            band.push_back(std::move(instrument));
        } else if (chunk.is_list()) {
            read_band(chunk.body, band);
        }
    }
}

void read_tracks(std::span<const std::byte> body, DmSegment& segment) {
    RiffReader reader(body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id == kCmnd) {
            read_commands(chunk.body, segment.commands);
        } else if (chunk.id == kTetr) {
            const double tempo = read_tempo(chunk.body);
            if (tempo > 1.0) segment.tempo = tempo;
        } else if (chunk.id == kCrdb) {
            read_chords(chunk.body, segment.chords);
        } else if (chunk.is_list() && chunk.form == kDmrf) {
            const std::string file = reference_file(chunk.body);
            if (segment.style_file.empty() && is_style_file(file)) segment.style_file = file;
        } else if (chunk.is_list() && (chunk.form == kDmbt || chunk.form == kDmbd)) {
            read_band(chunk.body, segment.band);
        } else if (chunk.is_list()) {
            read_tracks(chunk.body, segment);
        }
    }
}

std::vector<int> pattern_bits(uint32_t pattern) {
    std::vector<int> bits;
    for (int i = 0; i < 24; ++i) {
        if (pattern & (1u << i)) bits.push_back(i);
    }
    return bits;
}

}

bool load_dm_style(std::span<const std::byte> data, DmStyle& style, std::string* error) {
    RiffChunk top;
    if (!riff_open(data, kDmst, top, error)) return false;
    style = DmStyle{};
    std::vector<std::array<uint8_t, 16>> ids;
    RiffReader reader(top.body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id == kStyh) {
            style.time_signature = read_time_signature(chunk.body, 0);
            style.tempo = riff_f64(chunk.body, 4);
        } else if (chunk.id == kRiffList && chunk.form == kUnfo) {
            RiffReader info(chunk.body);
            RiffChunk entry;
            while (info.next(entry)) {
                if (entry.id == kUnam) style.name = riff_text(entry.body);
            }
        } else if (chunk.is_list() && chunk.form == kPart) {
            DmPart part;
            RiffReader fields(chunk.body);
            RiffChunk field;
            while (fields.next(field)) {
                if (field.id == kPrth && field.body.size() >= 152) {
                    part.time_signature = read_time_signature(field.body, 0);
                    for (size_t i = 0; i < part.variation_choices.size(); ++i) {
                        part.variation_choices[i] = riff_u32(field.body, 4 + i * 4);
                    }
                    std::memcpy(part.id.data(), field.body.data() + 132, 16);
                    part.measures = riff_u16(field.body, 148);
                    part.play_mode = riff_u8(field.body, 150);
                    if (part.measures == 0) part.measures = 1;
                } else if (field.id == kNote) {
                    const uint32_t size = riff_u32(field.body, 0);
                    if (size < 20) continue;
                    for (size_t offset = 4; offset + size <= field.body.size(); offset += size) {
                        DmNote note;
                        note.grid = riff_u32(field.body, offset);
                        note.variation = riff_u32(field.body, offset + 4);
                        note.duration = riff_u32(field.body, offset + 8);
                        note.time_offset = riff_i16(field.body, offset + 12);
                        note.music_value = riff_u16(field.body, offset + 14);
                        note.velocity = riff_u8(field.body, offset + 16);
                        note.play_mode = riff_u8(field.body, offset + 21);
                        part.notes.push_back(note);
                    }
                }
            }
            ids.push_back(part.id);
            style.parts.push_back(std::move(part));
        } else if (chunk.is_list() && chunk.form == kPttn) {
            DmPattern pattern;
            pattern.name = list_name(chunk.body);
            RiffReader fields(chunk.body);
            RiffChunk field;
            while (fields.next(field)) {
                if (field.id == kPtnh && field.body.size() >= 10) {
                    pattern.groove_low = riff_u8(field.body, 4);
                    pattern.groove_high = riff_u8(field.body, 5);
                    pattern.embellishment = riff_u16(field.body, 6);
                    pattern.measures = riff_u16(field.body, 8);
                    if (pattern.measures == 0) pattern.measures = 1;
                    if (pattern.groove_high < pattern.groove_low) pattern.groove_high = pattern.groove_low;
                } else if (field.is_list() && field.form == kPref) {
                    RiffReader refs(field.body);
                    RiffChunk entry;
                    while (refs.next(entry)) {
                        if (entry.id != kPrfc || entry.body.size() < 22) continue;
                        std::array<uint8_t, 16> id{};
                        std::memcpy(id.data(), entry.body.data(), 16);
                        const auto found = std::find(ids.begin(), ids.end(), id);
                        if (found == ids.end()) continue;
                        DmPartRef reference;
                        reference.part = uint32_t(found - ids.begin());
                        reference.pchannel = riff_u16(entry.body, 16);
                        reference.variation_lock = riff_u8(entry.body, 18);
                        reference.random_variation = riff_u8(entry.body, 21);
                        if (entry.body.size() >= 28) reference.pchannel = riff_u32(entry.body, 24);
                        pattern.refs.push_back(reference);
                    }
                }
            }
            style.patterns.push_back(std::move(pattern));
        }
    }
    if (style.patterns.empty()) {
        if (error) *error = "style has no patterns";
        return false;
    }
    return true;
}

bool load_dm_segment(std::span<const std::byte> data, DmSegment& segment, std::string* error) {
    RiffChunk top;
    if (!riff_open(data, kDmsg, top, error)) return false;
    segment = DmSegment{};
    RiffReader reader(top.body);
    RiffChunk chunk;
    while (reader.next(chunk)) {
        if (chunk.id == kSegh && chunk.body.size() >= 24) {
            segment.repeats = riff_u32(chunk.body, 0);
            segment.length = riff_u32(chunk.body, 4);
            segment.loop_start = riff_u32(chunk.body, 12);
            segment.loop_end = riff_u32(chunk.body, 16);
        } else if (chunk.id == kRiffList && chunk.form == kUnfo) {
            RiffReader info(chunk.body);
            RiffChunk entry;
            while (info.next(entry)) {
                if (entry.id == kUnam) segment.name = riff_text(entry.body);
            }
        } else if (chunk.is_list() && chunk.form == kTrkl) {
            read_tracks(chunk.body, segment);
        }
    }
    if (segment.chords.empty()) segment.chords.push_back(DmChord{});
    if (segment.commands.empty()) segment.commands.push_back(DmCommand{});
    std::sort(segment.commands.begin(), segment.commands.end(),
              [](const DmCommand& a, const DmCommand& b) { return a.time < b.time; });
    if (segment.style_file.empty()) {
        if (error) *error = "segment has no style reference";
        return false;
    }
    return true;
}

int music_value_note(uint16_t value, uint8_t play_mode, const DmChord& chord) {
    if (play_mode == 0 || (play_mode & kPlayModeNone) != 0) return std::clamp(int(value & 0x7F), 0, 127);
    const int octave = (value >> 12) & 0xF;
    const int chord_position = (value >> 8) & 0xF;
    const int scale_position = (value >> 4) & 0xF;
    int accidental = value & 0xF;
    if (accidental > 7) accidental -= 16;
    const std::vector<int> chord_bits = pattern_bits(chord.chord_pattern);
    const std::vector<int> scale_bits = pattern_bits(chord.scale_pattern);
    const int root = (play_mode & kPlayModeChordRoot) != 0 ? chord.chord_root : chord.scale_root;
    int interval = 0;
    const std::vector<int>& steps = (play_mode & kPlayModeChordIntervals) != 0 || scale_bits.empty()
                                        ? chord_bits
                                        : scale_bits;
    if (!steps.empty()) {
        const int count = int(steps.size());
        interval = steps[chord_position % count] + 12 * (chord_position / count);
    }
    if (scale_position > 0 && (play_mode & kPlayModeScaleIntervals) != 0 && !scale_bits.empty()) {
        std::vector<int> ladder;
        ladder.reserve(scale_bits.size() * 4);
        for (int o = 0; o < 4; ++o) {
            for (int step : scale_bits) ladder.push_back(step + 24 * o);
        }
        size_t index = 0;
        while (index + 1 < ladder.size() && ladder[index] < interval) ++index;
        const size_t target = index + size_t(scale_position);
        if (target < ladder.size()) interval = ladder[target];
    }
    const int pitch_class = ((root + interval) % 12 + 12) % 12;
    return std::clamp(12 * octave + pitch_class + accidental, 0, 127);
}

const DmChord& chord_at(const DmSegment& segment, uint32_t time) {
    const DmChord* best = &segment.chords.front();
    for (const DmChord& chord : segment.chords) {
        if (chord.time <= time) best = &chord;
    }
    return *best;
}

uint8_t groove_at(const DmSegment& segment, uint32_t time) {
    uint8_t groove = segment.commands.front().groove;
    for (const DmCommand& command : segment.commands) {
        if (command.time <= time) groove = command.groove;
    }
    return groove;
}

const DmPattern* pick_dm_pattern(const DmStyle& style, uint8_t groove, uint16_t embellishment, uint32_t& random) {
    std::vector<const DmPattern*> exact;
    std::vector<const DmPattern*> wide;
    for (const DmPattern& pattern : style.patterns) {
        if (groove < pattern.groove_low || groove > pattern.groove_high) continue;
        if (embellishment == 0) {
            if (pattern.embellishment != 0 && (pattern.embellishment & uint16_t(DmEmbellishment::Groove)) == 0) {
                continue;
            }
        } else if ((pattern.embellishment & embellishment) == 0) {
            continue;
        }
        if (pattern.groove_low == pattern.groove_high) {
            exact.push_back(&pattern);
        } else {
            wide.push_back(&pattern);
        }
    }
    const std::vector<const DmPattern*>& list = !exact.empty() ? exact : wide;
    if (list.empty()) return nullptr;
    random = random * 1664525u + 1013904223u;
    return list[(random >> 16) % list.size()];
}

}
