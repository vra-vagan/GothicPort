#include "gp/bink.h"

#include "gp/vfs.h"

#include "bink_tables.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace gp {

namespace {

constexpr size_t kHeaderSize = 44;
constexpr uint32_t kMaxDimension = 32767;
constexpr uint32_t kMaxAudioTracks = 256;

uint32_t read32(std::span<const std::byte> data, size_t at) {
    uint32_t value = 0;
    std::memcpy(&value, data.data() + at, 4);
    return value;
}

uint16_t read16(std::span<const std::byte> data, size_t at) {
    uint16_t value = 0;
    std::memcpy(&value, data.data() + at, 2);
    return value;
}

bool fail(std::string* error, const char* text) {
    if (error) *error = text;
    return false;
}

std::filesystem::path child_named(const std::filesystem::path& parent, const std::string& name) {
    std::error_code code;
    if (!std::filesystem::is_directory(parent, code)) return {};
    const std::string wanted = to_upper_ascii(name);
    for (const auto& entry : std::filesystem::directory_iterator(parent, code)) {
        if (to_upper_ascii(entry.path().filename().string()) == wanted) return entry.path();
    }
    return {};
}

std::string base_name(const std::string& name) {
    std::string base = to_upper_ascii(name);
    const size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base.erase(0, slash + 1);
    const size_t dot = base.find('.');
    if (dot != std::string::npos) base.erase(dot);
    return base;
}

}

std::string find_video_directory(const std::string& game_dir) {
    std::filesystem::path path = child_named(game_dir, "_work");
    if (!path.empty()) path = child_named(path, "data");
    if (!path.empty()) path = child_named(path, "video");
    return path.string();
}

std::vector<std::string> list_video_files(const std::string& game_dir) {
    std::vector<std::string> files;
    const std::string directory = find_video_directory(game_dir);
    if (directory.empty()) return files;
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(directory, code)) {
        if (!entry.is_regular_file(code)) continue;
        if (to_upper_ascii(entry.path().extension().string()) == ".BIK") files.push_back(entry.path().string());
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string find_video_file(const std::string& game_dir, const std::string& name) {
    const std::string wanted = base_name(name);
    for (const std::string& file : list_video_files(game_dir)) {
        if (base_name(std::filesystem::path(file).filename().string()) == wanted) return file;
    }
    return {};
}

bool BinkFile::open(std::span<const std::byte> data, std::string* error) {
    data_ = {};
    header_ = {};
    offsets_.clear();
    if (data.size() < kHeaderSize) return fail(error, "file too small for a Bink header");
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    if (bytes[0] != 'B' || bytes[1] != 'I' || bytes[2] != 'K') return fail(error, "not a Bink 1 file");
    header_.revision = char(bytes[3]);
    header_.frames = read32(data, 8);
    header_.largest_frame = read32(data, 12);
    header_.width = read32(data, 20);
    header_.height = read32(data, 24);
    header_.rate_numerator = read32(data, 28);
    header_.rate_denominator = read32(data, 32);
    header_.flags = read32(data, 36);
    const uint32_t tracks = read32(data, 40);
    if (header_.width == 0 || header_.height == 0 || header_.width > kMaxDimension || header_.height > kMaxDimension) {
        return fail(error, "bad Bink frame size");
    }
    if (tracks > kMaxAudioTracks) return fail(error, "too many Bink audio tracks");
    if (header_.rate_numerator == 0 || header_.rate_denominator == 0) return fail(error, "bad Bink frame rate");
    size_t at = kHeaderSize;
    if (data.size() < at + size_t(tracks) * 12) return fail(error, "truncated Bink audio headers");
    header_.audio.resize(tracks);
    at += size_t(tracks) * 4;
    for (BinkAudioTrack& track : header_.audio) {
        track.sample_rate = read16(data, at);
        track.flags = read16(data, at + 2);
        at += 4;
    }
    for (BinkAudioTrack& track : header_.audio) {
        track.id = read32(data, at);
        at += 4;
    }
    const size_t entries = size_t(header_.frames) + 1;
    if (data.size() < at + entries * 4) return fail(error, "truncated Bink frame index");
    offsets_.resize(entries);
    for (size_t i = 0; i < entries; ++i) offsets_[i] = read32(data, at + i * 4);
    for (size_t i = 0; i + 1 < entries; ++i) {
        const uint32_t from = offsets_[i] & ~1u;
        const uint32_t to = offsets_[i + 1] & ~1u;
        if (from > to || to > data.size()) return fail(error, "bad Bink frame index");
    }
    data_ = data;
    return true;
}

bool BinkFile::frame(uint32_t index, BinkFrame& frame, std::string* error) const {
    frame = {};
    if (index >= header_.frames) return fail(error, "Bink frame out of range");
    const size_t from = offsets_[index] & ~1u;
    const size_t to = offsets_[index + 1] & ~1u;
    frame.keyframe = (offsets_[index] & 1u) != 0;
    size_t at = from;
    frame.audio.resize(header_.audio.size());
    for (BinkAudioPacket& packet : frame.audio) {
        if (at + 4 > to) return fail(error, "truncated Bink audio packet");
        const uint32_t length = read32(data_, at);
        at += 4;
        if (length == 0) continue;
        if (length < 4 || at + length > to) return fail(error, "bad Bink audio packet length");
        packet.samples = read32(data_, at);
        packet.data = data_.subspan(at + 4, length - 4);
        at += length;
    }
    frame.video = data_.subspan(at, to - at);
    return true;
}

class BinkBitReader {
public:
    explicit BinkBitReader(std::span<const std::byte> data) : data_(data), size_(data.size() * 8) {}

    uint32_t peek(int count) const {
        const size_t byte = position_ >> 3;
        uint64_t window = 0;
        const size_t available = byte < data_.size() ? std::min<size_t>(8, data_.size() - byte) : 0;
        if (available > 0) std::memcpy(&window, data_.data() + byte, available);
        window >>= (position_ & 7);
        return uint32_t(window & ((uint64_t(1) << count) - 1));
    }
    uint32_t read(int count) {
        if (count == 0) return 0;
        const uint32_t value = peek(count);
        position_ += size_t(count);
        return value;
    }
    bool bit() { return read(1) != 0; }
    void skip(size_t count) { position_ += count; }
    void align32() { position_ = (position_ + 31) & ~size_t(31); }
    size_t position() const { return position_; }
    size_t left() const { return position_ < size_ ? size_ - position_ : 0; }
    bool overrun() const { return position_ > size_; }

private:
    std::span<const std::byte> data_;
    size_t size_ = 0;
    size_t position_ = 0;
};

namespace {

struct TreeEntry {
    uint8_t leaf = 0;
    uint8_t length = 0;
};

struct TreeTables {
    std::array<std::vector<TreeEntry>, 16> entries;
    std::array<int, 16> bits{};
};

const TreeTables& tree_tables() {
    static const TreeTables tables = [] {
        TreeTables result;
        for (int t = 0; t < 16; ++t) {
            const int bits = kBinkTreeLengths[t][15];
            result.bits[size_t(t)] = bits;
            std::vector<TreeEntry>& entries = result.entries[size_t(t)];
            entries.assign(size_t(1) << bits, TreeEntry{});
            for (int leaf = 0; leaf < 16; ++leaf) {
                const int length = kBinkTreeLengths[t][leaf];
                const uint32_t code = kBinkTreeCodes[t][leaf];
                for (uint32_t high = 0; high < (1u << (bits - length)); ++high) {
                    entries[code | (high << length)] = TreeEntry{uint8_t(leaf), uint8_t(length)};
                }
            }
        }
        return result;
    }();
    return tables;
}

struct Tree {
    int index = 0;
    std::array<uint8_t, 16> symbols{};
};

int read_symbol(BinkBitReader& reader, const Tree& tree) {
    const TreeTables& tables = tree_tables();
    const int bits = tables.bits[size_t(tree.index)];
    const TreeEntry& entry = tables.entries[size_t(tree.index)][reader.peek(bits)];
    reader.skip(entry.length);
    return tree.symbols[entry.leaf];
}

void read_tree(BinkBitReader& reader, Tree& tree) {
    tree.index = int(reader.read(4));
    if (tree.index == 0) {
        for (int i = 0; i < 16; ++i) tree.symbols[size_t(i)] = uint8_t(i);
        return;
    }
    if (reader.bit()) {
        const int listed = int(reader.read(3)) + 1;
        std::array<bool, 16> used{};
        int count = 0;
        for (; count < listed; ++count) {
            const uint8_t symbol = uint8_t(reader.read(4));
            tree.symbols[size_t(count)] = symbol;
            used[symbol] = true;
        }
        for (int symbol = 0; symbol < 16 && count < 16; ++symbol) {
            if (!used[size_t(symbol)]) tree.symbols[size_t(count++)] = uint8_t(symbol);
        }
        return;
    }
    const int depth = int(reader.read(2));
    std::array<uint8_t, 16> from{};
    std::array<uint8_t, 16> to{};
    for (int i = 0; i < 16; ++i) from[size_t(i)] = uint8_t(i);
    for (int level = 0; level <= depth; ++level) {
        const int size = 1 << level;
        for (int start = 0; start < 16; start += size * 2) {
            int a = start;
            int b = start + size;
            const int a_end = start + size;
            const int b_end = start + size * 2;
            int out = start;
            while (a < a_end && b < b_end) to[size_t(out++)] = reader.bit() ? from[size_t(b++)] : from[size_t(a++)];
            while (a < a_end) to[size_t(out++)] = from[size_t(a++)];
            while (b < b_end) to[size_t(out++)] = from[size_t(b++)];
        }
        from = to;
    }
    tree.symbols = from;
}

enum BundleKind { kBlockTypes, kSubBlockTypes, kColors, kPattern, kXOffset, kYOffset, kIntraDc, kInterDc, kRuns, kBundleCount };

struct Bundle {
    int length_bits = 0;
    Tree tree;
    std::vector<int16_t> values;
    size_t written = 0;
    size_t read = 0;
    bool active = true;

    bool begin_chunk(BinkBitReader& reader, int& count) {
        if (!active || written > read) return false;
        count = int(reader.read(length_bits));
        if (count == 0) {
            active = false;
            return false;
        }
        return true;
    }
    int next() { return read < written ? values[read++] : 0; }
};

constexpr int kRunLengths[4] = {4, 8, 12, 32};
constexpr int kDcStartBits = 11;

int bit_length(uint32_t value) {
    int length = 0;
    while (value) {
        ++length;
        value >>= 1;
    }
    return length;
}

struct PlaneState {
    std::array<Bundle, kBundleCount> bundles;
    std::array<Tree, 16> color_high;
    int color_last = 0;
};

bool fill_values(Bundle& bundle, int count, int value) {
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    std::fill(bundle.values.begin() + long(bundle.written), bundle.values.begin() + long(bundle.written + size_t(count)),
              int16_t(value));
    bundle.written += size_t(count);
    return true;
}

bool read_block_types(BinkBitReader& reader, Bundle& bundle) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    if (reader.bit()) return fill_values(bundle, count, int(reader.read(4)));
    const size_t end = bundle.written + size_t(count);
    int last = 0;
    while (bundle.written < end) {
        const int value = read_symbol(reader, bundle.tree);
        if (value < 12) {
            last = value;
            bundle.values[bundle.written++] = int16_t(value);
        } else {
            const int run = kRunLengths[value - 12];
            if (end - bundle.written < size_t(run)) return false;
            fill_values(bundle, run, last);
        }
    }
    return true;
}

bool read_colors(BinkBitReader& reader, Bundle& bundle, PlaneState& state) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    const auto next_color = [&] {
        state.color_last = read_symbol(reader, state.color_high[size_t(state.color_last)]);
        return (state.color_last << 4) | read_symbol(reader, bundle.tree);
    };
    if (reader.bit()) return fill_values(bundle, count, next_color());
    for (int i = 0; i < count; ++i) bundle.values[bundle.written++] = int16_t(next_color());
    return true;
}

bool read_patterns(BinkBitReader& reader, Bundle& bundle) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    for (int i = 0; i < count; ++i) {
        const int low = read_symbol(reader, bundle.tree);
        const int high = read_symbol(reader, bundle.tree);
        bundle.values[bundle.written++] = int16_t(low | (high << 4));
    }
    return true;
}

int signed_value(BinkBitReader& reader, int value) {
    if (value != 0 && reader.bit()) return -value;
    return value;
}

bool read_motion(BinkBitReader& reader, Bundle& bundle) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    if (reader.bit()) return fill_values(bundle, count, signed_value(reader, int(reader.read(4))));
    for (int i = 0; i < count; ++i) {
        bundle.values[bundle.written++] = int16_t(signed_value(reader, read_symbol(reader, bundle.tree)));
    }
    return true;
}

bool read_runs(BinkBitReader& reader, Bundle& bundle) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    if (reader.bit()) return fill_values(bundle, count, int(reader.read(4)));
    for (int i = 0; i < count; ++i) bundle.values[bundle.written++] = int16_t(read_symbol(reader, bundle.tree));
    return true;
}

bool read_dcs(BinkBitReader& reader, Bundle& bundle, bool has_sign) {
    int count = 0;
    if (!bundle.begin_chunk(reader, count)) return true;
    if (bundle.written + size_t(count) > bundle.values.size()) return false;
    int value = int(reader.read(kDcStartBits - (has_sign ? 1 : 0)));
    if (has_sign) value = signed_value(reader, value);
    bundle.values[bundle.written++] = int16_t(value);
    --count;
    for (int i = 0; i < count; i += 8) {
        const int group = std::min(count - i, 8);
        const int bits = int(reader.read(4));
        for (int j = 0; j < group; ++j) {
            if (bits) value += signed_value(reader, int(reader.read(bits)));
            if (value < -32768 || value > 32767) return false;
            bundle.values[bundle.written++] = int16_t(value);
        }
    }
    return true;
}

int coefficient_value(BinkBitReader& reader, int bits) {
    if (bits == 0) return reader.bit() ? -1 : 1;
    const int value = int(reader.read(bits)) | (1 << bits);
    return reader.bit() ? -value : value;
}

int read_dct_coefficients(BinkBitReader& reader, int32_t block[64], int indices[64], int& count) {
    int coefficients[128];
    int modes[128];
    int start = 64;
    int end = 64;
    const int seeds[6][2] = {{4, 0}, {24, 0}, {44, 0}, {1, 3}, {2, 3}, {3, 3}};
    for (const auto& seed : seeds) {
        coefficients[end] = seed[0];
        modes[end++] = seed[1];
    }
    count = 0;
    for (int bits = int(reader.read(4)) - 1; bits >= 0; --bits) {
        int at = start;
        while (at < end) {
            if (!(modes[at] | coefficients[at]) || !reader.bit()) {
                ++at;
                continue;
            }
            int coefficient = coefficients[at];
            const int mode = modes[at];
            if (mode == 1) {
                modes[at] = 2;
                for (int i = 0; i < 3; ++i) {
                    coefficient += 4;
                    coefficients[end] = coefficient;
                    modes[end++] = 2;
                }
                continue;
            }
            if (mode == 3) {
                block[kBinkScan[coefficient]] = coefficient_value(reader, bits);
                indices[count++] = coefficient;
                coefficients[at] = 0;
                modes[at++] = 0;
                continue;
            }
            if (mode == 0) {
                coefficients[at] = coefficient + 4;
                modes[at] = 1;
            } else {
                coefficients[at] = 0;
                modes[at++] = 0;
            }
            for (int i = 0; i < 4; ++i, ++coefficient) {
                if (reader.bit()) {
                    coefficients[--start] = coefficient;
                    modes[start] = 3;
                } else {
                    block[kBinkScan[coefficient]] = coefficient_value(reader, bits);
                    indices[count++] = coefficient;
                }
            }
        }
    }
    return int(reader.read(4));
}

void dequantize(int32_t block[64], const int32_t quant[64], int count, const int indices[64]) {
    block[0] = int32_t((int64_t(block[0]) * quant[0]) >> 11);
    for (int i = 0; i < count; ++i) {
        const int at = kBinkScan[indices[i]];
        block[at] = int32_t((int64_t(block[at]) * quant[indices[i]]) >> 11);
    }
}

void read_residue(BinkBitReader& reader, int16_t block[64], int budget) {
    int coefficients[128];
    int modes[128];
    int start = 64;
    int end = 64;
    int nonzero[64];
    int nonzero_count = 0;
    const int seeds[4][2] = {{4, 0}, {24, 0}, {44, 0}, {0, 2}};
    for (const auto& seed : seeds) {
        coefficients[end] = seed[0];
        modes[end++] = seed[1];
    }
    for (int mask = 1 << reader.read(3); mask; mask >>= 1) {
        for (int i = 0; i < nonzero_count; ++i) {
            if (!reader.bit()) continue;
            block[nonzero[i]] = int16_t(block[nonzero[i]] < 0 ? block[nonzero[i]] - mask : block[nonzero[i]] + mask);
            if (--budget < 0) return;
        }
        int at = start;
        while (at < end) {
            if (!(coefficients[at] | modes[at]) || !reader.bit()) {
                ++at;
                continue;
            }
            int coefficient = coefficients[at];
            const int mode = modes[at];
            if (mode == 1) {
                modes[at] = 2;
                for (int i = 0; i < 3; ++i) {
                    coefficient += 4;
                    coefficients[end] = coefficient;
                    modes[end++] = 2;
                }
                continue;
            }
            if (mode == 3) {
                const int position = kBinkScan[coefficient];
                nonzero[nonzero_count++] = position;
                block[position] = int16_t(reader.bit() ? -mask : mask);
                coefficients[at] = 0;
                modes[at++] = 0;
                if (--budget < 0) return;
                continue;
            }
            if (mode == 0) {
                coefficients[at] = coefficient + 4;
                modes[at] = 1;
            } else {
                coefficients[at] = 0;
                modes[at++] = 0;
            }
            for (int i = 0; i < 4; ++i, ++coefficient) {
                if (reader.bit()) {
                    coefficients[--start] = coefficient;
                    modes[start] = 3;
                } else {
                    const int position = kBinkScan[coefficient];
                    nonzero[nonzero_count++] = position;
                    block[position] = int16_t(reader.bit() ? -mask : mask);
                    if (--budget < 0) return;
                }
            }
        }
    }
}

constexpr int kA1 = 2896;
constexpr int kA2 = 2217;
constexpr int kA3 = 3784;
constexpr int kA4 = -5352;

int multiply(int a, int b) { return int(uint32_t(a) * uint32_t(b)) >> 11; }

template <typename Read, typename Write>
void idct_line(Read in, Write out) {
    const int a0 = in(0) + in(4);
    const int a1 = in(0) - in(4);
    const int a2 = in(2) + in(6);
    const int a3 = multiply(kA1, in(2) - in(6));
    const int a4 = in(5) + in(3);
    const int a5 = in(5) - in(3);
    const int a6 = in(1) + in(7);
    const int a7 = in(1) - in(7);
    const int b0 = a4 + a6;
    const int b1 = multiply(kA3, a5 + a7);
    const int b2 = multiply(kA4, a5) - b0 + b1;
    const int b3 = multiply(kA1, a6 - a4) - b2;
    const int b4 = multiply(kA2, a7) + b3 - b1;
    out(0, a0 + a2 + b0);
    out(1, a1 + a3 - a2 + b2);
    out(2, a1 - a3 + a2 + b3);
    out(3, a0 - a2 - b4);
    out(4, a0 - a2 + b4);
    out(5, a1 - a3 + a2 - b3);
    out(6, a1 + a3 - a2 - b2);
    out(7, a0 + a2 - b0);
}

void idct(const int32_t block[64], int result[64]) {
    int columns[64];
    for (int c = 0; c < 8; ++c) {
        const int32_t* column = block + c;
        if ((column[8] | column[16] | column[24] | column[32] | column[40] | column[48] | column[56]) == 0) {
            for (int r = 0; r < 8; ++r) columns[r * 8 + c] = column[0];
            continue;
        }
        idct_line([&](int i) { return int(column[i * 8]); }, [&](int i, int v) { columns[i * 8 + c] = v; });
    }
    for (int r = 0; r < 8; ++r) {
        const int* row = columns + r * 8;
        idct_line([&](int i) { return row[i]; }, [&](int i, int v) { result[r * 8 + i] = (v + 0x7F) >> 8; });
    }
}

void put_block(uint8_t* dst, uint32_t stride, const int values[64], bool add) {
    for (int r = 0; r < 8; ++r) {
        for (int c = 0; c < 8; ++c) {
            uint8_t& pixel = dst[size_t(r) * stride + size_t(c)];
            pixel = add ? uint8_t(pixel + values[r * 8 + c]) : uint8_t(values[r * 8 + c]);
        }
    }
}

void copy_block(uint8_t* dst, const uint8_t* src, uint32_t stride) {
    uint8_t buffer[64];
    for (int r = 0; r < 8; ++r) std::memcpy(buffer + r * 8, src + size_t(r) * stride, 8);
    for (int r = 0; r < 8; ++r) std::memcpy(dst + size_t(r) * stride, buffer + r * 8, 8);
}

void scale_block(const uint8_t src[64], uint8_t* dst, uint32_t stride) {
    for (int r = 0; r < 8; ++r) {
        uint8_t* top = dst + size_t(r) * 2 * stride;
        uint8_t* bottom = top + stride;
        for (int c = 0; c < 8; ++c) {
            const uint8_t v = src[r * 8 + c];
            top[c * 2] = top[c * 2 + 1] = bottom[c * 2] = bottom[c * 2 + 1] = v;
        }
    }
}

void fill_block(uint8_t* dst, uint32_t stride, int size, uint8_t value) {
    for (int r = 0; r < size; ++r) std::memset(dst + size_t(r) * stride, value, size_t(size));
}

void prepare_plane(BinkPlane& plane, uint32_t width, uint32_t height, uint32_t blocks_x, uint32_t blocks_y,
                   uint8_t fill) {
    plane.width = width;
    plane.height = height;
    plane.stride = blocks_x * 8;
    plane.rows = blocks_y * 8;
    plane.pixels.assign(size_t(plane.stride) * plane.rows, fill);
}

bool decode_plane(BinkBitReader& reader, PlaneState& state, BinkPlane& plane, const BinkPlane& reference,
                  bool chroma, uint32_t frame_width, uint32_t frame_height, std::string* error) {
    const uint32_t blocks_x = chroma ? (frame_width + 15) >> 4 : (frame_width + 7) >> 3;
    const uint32_t blocks_y = chroma ? (frame_height + 15) >> 4 : (frame_height + 7) >> 3;
    const uint32_t width = std::max<uint32_t>(frame_width >> (chroma ? 1 : 0), 8);
    const uint32_t aligned = (width + 7) & ~7u;
    const uint32_t lengths[kBundleCount] = {
        uint32_t(bit_length((aligned >> 3) + 511)), uint32_t(bit_length((aligned >> 4) + 511)),
        uint32_t(bit_length(blocks_x * 64 + 511)),  uint32_t(bit_length((blocks_x << 3) + 511)),
        uint32_t(bit_length((aligned >> 3) + 511)), uint32_t(bit_length((aligned >> 3) + 511)),
        uint32_t(bit_length((aligned >> 3) + 511)), uint32_t(bit_length((aligned >> 3) + 511)),
        uint32_t(bit_length(blocks_x * 48 + 511)),
    };
    for (int b = 0; b < kBundleCount; ++b) {
        Bundle& bundle = state.bundles[size_t(b)];
        bundle.length_bits = int(lengths[b]);
        if (b == kColors) {
            for (Tree& tree : state.color_high) read_tree(reader, tree);
            state.color_last = 0;
        }
        if (b != kIntraDc && b != kInterDc) read_tree(reader, bundle.tree);
        bundle.written = 0;
        bundle.read = 0;
        bundle.active = true;
    }
    const uint32_t stride = plane.stride;
    const uint8_t* ref_base = reference.pixels.empty() ? plane.pixels.data() : reference.pixels.data();
    const ptrdiff_t ref_limit = ptrdiff_t((blocks_x - 1) + size_t(stride) * (blocks_y - 1)) * 8;
    int32_t dct[64];
    int16_t residue[64];
    int values[64];
    int indices[64];
    uint8_t small[64];
    auto& bundles = state.bundles;
    const auto motion_copy = [&](uint8_t* dst, ptrdiff_t at) {
        const int x = int(int8_t(bundles[kXOffset].next()));
        const int y = int(int8_t(bundles[kYOffset].next()));
        const ptrdiff_t source = at + x + ptrdiff_t(y) * ptrdiff_t(stride);
        if (source < 0 || source > ref_limit) return false;
        copy_block(dst, ref_base + source, stride);
        return true;
    };
    const auto run_fill = [&](const auto& put) {
        const uint8_t* scan = kBinkPatterns[reader.read(4)];
        int i = 0;
        do {
            const int run = bundles[kRuns].next() + 1;
            i += run;
            if (i > 64) return false;
            if (reader.bit()) {
                const int v = bundles[kColors].next();
                for (int j = 0; j < run; ++j) put(*scan++, v);
            } else {
                for (int j = 0; j < run; ++j) put(*scan++, bundles[kColors].next());
            }
        } while (i < 63);
        if (i == 63) put(*scan++, bundles[kColors].next());
        return true;
    };
    for (uint32_t by = 0; by < blocks_y; ++by) {
        if (!read_block_types(reader, bundles[kBlockTypes]) || !read_block_types(reader, bundles[kSubBlockTypes]) ||
            !read_colors(reader, bundles[kColors], state) || !read_patterns(reader, bundles[kPattern]) ||
            !read_motion(reader, bundles[kXOffset]) || !read_motion(reader, bundles[kYOffset]) ||
            !read_dcs(reader, bundles[kIntraDc], false) || !read_dcs(reader, bundles[kInterDc], true) ||
            !read_runs(reader, bundles[kRuns])) {
            return fail(error, "bad Bink bundle data");
        }
        for (uint32_t bx = 0; bx < blocks_x; ++bx) {
            const ptrdiff_t at = ptrdiff_t(by) * 8 * stride + ptrdiff_t(bx) * 8;
            uint8_t* dst = plane.pixels.data() + at;
            const int type = bundles[kBlockTypes].next();
            if (type == 1 && ((by & 1) || (bx & 1))) {
                ++bx;
                continue;
            }
            switch (type) {
                case 0:
                    copy_block(dst, ref_base + at, stride);
                    break;
                case 1: {
                    const int sub = bundles[kSubBlockTypes].next();
                    switch (sub) {
                        case 3:
                            if (!run_fill([&](int index, int v) { small[index] = uint8_t(v); })) {
                                return fail(error, "Bink run out of range");
                            }
                            break;
                        case 5:
                            std::fill(dct, dct + 64, 0);
                            dct[0] = bundles[kIntraDc].next();
                            {
                                int count = 0;
                                const int q = read_dct_coefficients(reader, dct, indices, count);
                                dequantize(dct, kBinkIntraQuant[q], count, indices);
                                idct(dct, values);
                                for (int i = 0; i < 64; ++i) small[i] = uint8_t(values[i]);
                            }
                            break;
                        case 6:
                            fill_block(dst, stride, 16, uint8_t(bundles[kColors].next()));
                            break;
                        case 8: {
                            const int colors[2] = {bundles[kColors].next(), bundles[kColors].next()};
                            for (int r = 0; r < 8; ++r) {
                                int v = bundles[kPattern].next();
                                for (int c = 0; c < 8; ++c, v >>= 1) small[r * 8 + c] = uint8_t(colors[v & 1]);
                            }
                            break;
                        }
                        case 9:
                            for (int i = 0; i < 64; ++i) small[i] = uint8_t(bundles[kColors].next());
                            break;
                        default:
                            return fail(error, "bad Bink 16x16 block type");
                    }
                    if (sub != 6) scale_block(small, dst, stride);
                    ++bx;
                    break;
                }
                case 2:
                    if (!motion_copy(dst, at)) return fail(error, "Bink motion out of range");
                    break;
                case 3:
                    if (!run_fill([&](int index, int v) { dst[size_t(index >> 3) * stride + size_t(index & 7)] = uint8_t(v); })) {
                        return fail(error, "Bink run out of range");
                    }
                    break;
                case 4: {
                    if (!motion_copy(dst, at)) return fail(error, "Bink motion out of range");
                    std::fill(residue, residue + 64, int16_t(0));
                    read_residue(reader, residue, int(reader.read(7)));
                    for (int i = 0; i < 64; ++i) values[i] = residue[i];
                    put_block(dst, stride, values, true);
                    break;
                }
                case 5: {
                    std::fill(dct, dct + 64, 0);
                    dct[0] = bundles[kIntraDc].next();
                    int count = 0;
                    const int q = read_dct_coefficients(reader, dct, indices, count);
                    dequantize(dct, kBinkIntraQuant[q], count, indices);
                    idct(dct, values);
                    put_block(dst, stride, values, false);
                    break;
                }
                case 6:
                    fill_block(dst, stride, 8, uint8_t(bundles[kColors].next()));
                    break;
                case 7: {
                    if (!motion_copy(dst, at)) return fail(error, "Bink motion out of range");
                    std::fill(dct, dct + 64, 0);
                    dct[0] = bundles[kInterDc].next();
                    int count = 0;
                    const int q = read_dct_coefficients(reader, dct, indices, count);
                    dequantize(dct, kBinkInterQuant[q], count, indices);
                    idct(dct, values);
                    put_block(dst, stride, values, true);
                    break;
                }
                case 8: {
                    const int colors[2] = {bundles[kColors].next(), bundles[kColors].next()};
                    for (int r = 0; r < 8; ++r) {
                        int v = bundles[kPattern].next();
                        for (int c = 0; c < 8; ++c, v >>= 1) dst[size_t(r) * stride + size_t(c)] = uint8_t(colors[v & 1]);
                    }
                    break;
                }
                case 9:
                    for (int r = 0; r < 8; ++r) {
                        for (int c = 0; c < 8; ++c) dst[size_t(r) * stride + size_t(c)] = uint8_t(bundles[kColors].next());
                    }
                    break;
                default:
                    return fail(error, "bad Bink block type");
            }
            if (reader.overrun()) return fail(error, "Bink plane data ended early");
        }
    }
    reader.align32();
    return true;
}

}

bool BinkVideoDecoder::configure(const BinkHeader& header, std::string* error) {
    header_ = header;
    picture_ = {};
    have_previous_ = false;
    if (header.revision != 'i') return fail(error, "only Bink 1 revision i is supported");
    const uint32_t blocks_x = (header.width + 7) >> 3;
    const uint32_t blocks_y = (header.height + 7) >> 3;
    const uint32_t chroma_x = (header.width + 15) >> 4;
    const uint32_t chroma_y = (header.height + 15) >> 4;
    for (BinkPlane* planes : {current_, previous_}) {
        prepare_plane(planes[0], header.width, header.height, blocks_x, blocks_y, 0);
        prepare_plane(planes[1], (header.width + 1) / 2, (header.height + 1) / 2, chroma_x, chroma_y, 128);
        prepare_plane(planes[2], (header.width + 1) / 2, (header.height + 1) / 2, chroma_x, chroma_y, 128);
        if (header.alpha()) prepare_plane(planes[3], header.width, header.height, blocks_x, blocks_y, 255);
    }
    picture_.width = header.width;
    picture_.height = header.height;
    return true;
}

bool BinkVideoDecoder::decode(std::span<const std::byte> packet, std::string* error) {
    BinkBitReader reader(packet);
    const size_t total = packet.size() * 8;
    PlaneState state;
    const size_t bundle_size = size_t((header_.width + 7) >> 3) * ((header_.height + 7) >> 3) * 64;
    for (Bundle& bundle : state.bundles) bundle.values.assign(bundle_size, 0);
    const auto reference = [&](int index) -> const BinkPlane& {
        static const BinkPlane empty;
        return have_previous_ ? previous_[index] : empty;
    };
    if (header_.alpha()) {
        reader.skip(32);
        if (!decode_plane(reader, state, current_[3], reference(3), false, header_.width, header_.height, error)) {
            return false;
        }
    }
    reader.skip(32);
    const int order[3] = {0, 2, 1};
    for (int i = 0; i < 3; ++i) {
        const int index = order[i];
        if (!decode_plane(reader, state, current_[index], reference(index), i != 0, header_.width, header_.height,
                          error)) {
            return false;
        }
        if (reader.position() >= total) break;
    }
    for (int i = 0; i < 4; ++i) std::swap(current_[i], previous_[i]);
    have_previous_ = true;
    const BinkPlane* planes = previous_;
    const auto export_plane = [](const BinkPlane& plane, std::vector<uint8_t>& out) {
        out.resize(size_t(plane.width) * plane.height);
        for (uint32_t row = 0; row < plane.height; ++row) {
            std::memcpy(out.data() + size_t(row) * plane.width, plane.pixels.data() + size_t(row) * plane.stride,
                        plane.width);
        }
    };
    export_plane(planes[0], picture_.y);
    export_plane(planes[1], picture_.u);
    export_plane(planes[2], picture_.v);
    for (int i = 0; i < 4; ++i) current_[i].pixels = previous_[i].pixels;
    return true;
}

namespace {

constexpr float kQuantStep = 0.15289164787221953823f;
constexpr int kAudioRunLengths[16] = {2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 32, 64};
constexpr float kPiF = 3.14159265358979f;

float read_audio_float(BinkBitReader& reader) {
    const int power = int(reader.read(5));
    float value = std::ldexp(float(reader.read(23)), power - 23);
    if (reader.bit()) value = -value;
    return value;
}

void inverse_fft(std::vector<float>& re, std::vector<float>& im) {
    const size_t n = re.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (size_t length = 2; length <= n; length <<= 1) {
        const double angle = 2.0 * 3.14159265358979323846 / double(length);
        const float wr = float(std::cos(angle));
        const float wi = float(std::sin(angle));
        for (size_t start = 0; start < n; start += length) {
            float cr = 1.0f;
            float ci = 0.0f;
            for (size_t k = 0; k < length / 2; ++k) {
                const size_t a = start + k;
                const size_t b = a + length / 2;
                const float tr = re[b] * cr - im[b] * ci;
                const float ti = re[b] * ci + im[b] * cr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
                const float next = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = next;
            }
        }
    }
}

}

bool BinkAudioDecoder::configure(const BinkAudioTrack& track, std::string* error) {
    sample_rate_ = track.sample_rate;
    channels_ = track.stereo() ? 2 : 1;
    dct_ = track.dct();
    if (sample_rate_ == 0) return fail(error, "bad Bink audio sample rate");
    int bits = sample_rate_ < 22050 ? 9 : sample_rate_ < 44100 ? 10 : 11;
    uint32_t rate = sample_rate_;
    if (dct_) {
        transform_channels_ = channels_;
    } else {
        transform_channels_ = 1;
        rate *= channels_;
        if (channels_ == 2) ++bits;
    }
    frame_length_ = 1u << bits;
    overlap_ = frame_length_ / 16;
    const float size = float(frame_length_);
    root_ = dct_ ? size / (std::sqrt(size) * 32768.0f) : 2.0f / (std::sqrt(size) * 32768.0f);
    for (int i = 0; i < 96; ++i) quant_table_[i] = std::exp(float(i) * kQuantStep) * root_;
    const uint32_t half = (rate + 1) / 2;
    for (band_count_ = 1; band_count_ < 25; ++band_count_) {
        if (half <= kBinkAudioCriticalFrequencies[band_count_ - 1]) break;
    }
    bands_[0] = 2;
    for (uint32_t i = 1; i < band_count_; ++i) {
        bands_[i] = (uint32_t(kBinkAudioCriticalFrequencies[i - 1]) * frame_length_ / half) & ~1u;
    }
    bands_[band_count_] = frame_length_;
    for (uint32_t c = 0; c < 2; ++c) {
        previous_[c].assign(overlap_, 0.0f);
        output_[c].assign(frame_length_, 0.0f);
    }
    coefficients_.assign(frame_length_ + 2, 0.0f);
    fft_real_.assign(frame_length_, 0.0f);
    fft_imag_.assign(frame_length_, 0.0f);
    first_ = true;
    return true;
}

bool BinkAudioDecoder::decode_block(BinkBitReader& reader, std::vector<int16_t>& interleaved, std::string* error) {
    if (dct_) reader.skip(2);
    const uint32_t n = frame_length_;
    for (uint32_t ch = 0; ch < transform_channels_; ++ch) {
        if (reader.left() < 58) return fail(error, "Bink audio block ended early");
        float* coefficients = coefficients_.data();
        coefficients[0] = read_audio_float(reader) * root_;
        coefficients[1] = read_audio_float(reader) * root_;
        float quant[25];
        if (reader.left() < band_count_ * 8) return fail(error, "Bink audio block ended early");
        for (uint32_t b = 0; b < band_count_; ++b) quant[b] = quant_table_[std::min<uint32_t>(reader.read(8), 95)];
        uint32_t band = 0;
        float q = quant[0];
        uint32_t i = 2;
        while (i < n) {
            uint32_t end = i + 8;
            if (reader.bit()) end = i + uint32_t(kAudioRunLengths[reader.read(4)]) * 8;
            end = std::min(end, n);
            const int width = int(reader.read(4));
            if (width == 0) {
                std::fill(coefficients + i, coefficients + end, 0.0f);
                i = end;
                while (bands_[band] < i) q = quant[band++];
                continue;
            }
            for (; i < end; ++i) {
                if (bands_[band] == i) q = quant[band++];
                const uint32_t value = reader.read(width);
                coefficients[i] = value == 0 ? 0.0f : (reader.bit() ? -q : q) * float(value);
            }
            if (reader.overrun()) return fail(error, "Bink audio block ended early");
        }
        float* out = output_[ch].data();
        if (dct_) {
            for (uint32_t k = 0; k < n; ++k) {
                const float a = k == 0 ? coefficients[0] * 2.0f * 0.5f : coefficients[k];
                const float angle = kPiF * float(k) / (2.0f * float(n));
                fft_real_[k] = a * std::cos(angle);
                fft_imag_[k] = a * std::sin(angle);
            }
            inverse_fft(fft_real_, fft_imag_);
            const float scale = 2.0f / float(n);
            for (uint32_t m = 0; m < n / 2; ++m) {
                out[2 * m] = fft_real_[m] * scale;
                out[2 * m + 1] = fft_real_[n - 1 - m] * scale;
            }
        } else {
            const uint32_t half = n / 2;
            fft_real_[0] = coefficients[0];
            fft_imag_[0] = 0.0f;
            fft_real_[half] = coefficients[1];
            fft_imag_[half] = 0.0f;
            for (uint32_t k = 1; k < half; ++k) {
                const float re = coefficients[2 * k];
                const float im = coefficients[2 * k + 1];
                fft_real_[k] = re;
                fft_imag_[k] = -im;
                fft_real_[n - k] = re;
                fft_imag_[n - k] = im;
            }
            inverse_fft(fft_real_, fft_imag_);
            for (uint32_t m = 0; m < n; ++m) out[m] = fft_real_[m] * 0.5f;
        }
    }
    const uint32_t count = overlap_ * transform_channels_;
    for (uint32_t ch = 0; ch < transform_channels_; ++ch) {
        float* out = output_[ch].data();
        if (!first_) {
            for (uint32_t i = 0, j = ch; i < overlap_; ++i, j += transform_channels_) {
                out[i] = (previous_[ch][i] * float(count - j) + out[i] * float(j)) / float(count);
            }
        }
        std::copy(out + (n - overlap_), out + n, previous_[ch].begin());
    }
    first_ = false;
    const uint32_t frames = n - overlap_;
    const auto to_pcm = [](float value) {
        return int16_t(std::lround(std::clamp(value * 32768.0f, -32768.0f, 32767.0f)));
    };
    if (transform_channels_ == 1) {
        for (uint32_t i = 0; i < frames; ++i) interleaved.push_back(to_pcm(output_[0][i]));
    } else {
        for (uint32_t i = 0; i < frames; ++i) {
            for (uint32_t ch = 0; ch < transform_channels_; ++ch) interleaved.push_back(to_pcm(output_[ch][i]));
        }
    }
    return true;
}

bool BinkAudioDecoder::decode(std::span<const std::byte> packet, std::vector<int16_t>& interleaved, std::string* error) {
    interleaved.clear();
    if (frame_length_ == 0) return fail(error, "Bink audio decoder not configured");
    BinkBitReader reader(packet);
    while (reader.left() > 0) {
        if (!decode_block(reader, interleaved, error)) return false;
        reader.align32();
    }
    return true;
}

}
