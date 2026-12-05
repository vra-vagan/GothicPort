#include "gp/ikarus_memory.h"

#include "gp/daedalus.h"

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace gp {

namespace {

constexpr uint32_t kForeignBegin = 0x10000000;
constexpr uint32_t kForeignEnd = 0x20000000;
constexpr uint32_t kSymbolTable = 0x20000000;
constexpr uint32_t kSymbolBlocks = 0x24000000;
constexpr uint32_t kSymbolStride = 64;
constexpr uint32_t kHeapBegin = 0x30000000;
constexpr uint32_t kHeapEnd = 0x60000000;
constexpr uint32_t kWindowBegin = 0x60000000;
constexpr uint32_t kWindowEnd = 0x68000000;
constexpr uint32_t kVariableBegin = 0x68000000;
constexpr uint32_t kVariableEnd = 0x70000000;
constexpr uint32_t kParserAddress = 0x7B000000;
constexpr const char* kHeapKey = "IKARUS.HEAP";
constexpr const char* kBlockKey = "IKARUS.BLOCK";
constexpr const char* kConstPrefix = "IKARUS.CONST:";

uint32_t round16(uint32_t value) { return (value + 15u) & ~15u; }

std::string upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return text;
}

uint32_t resolve(const DaedalusVm& vm, int32_t value) {
    const DaedalusScript& script = vm.script();
    for (int guard = 0; guard < 8; ++guard) {
        if (value < 0 || size_t(value) >= script.symbols.size()) return UINT32_MAX;
        const DaedalusSymbol& s = script.symbols[size_t(value)];
        if (s.type == DaedalusType::Prototype || s.type == DaedalusType::Instance) return uint32_t(value);
        if (s.type != DaedalusType::Function) return UINT32_MAX;
        if (s.flags & (kDaedalusConst | kDaedalusExternal)) return uint32_t(value);
        const auto& words = vm.symbol_words(uint32_t(value));
        if (words.empty()) return UINT32_MAX;
        value = words[0];
    }
    return UINT32_MAX;
}

}

IkarusMemory::IkarusMemory(DaedalusVm& vm) : vm_(vm), top_(kHeapBegin), variable_top_(kVariableBegin),
                                             window_top_(kWindowBegin) {}

IkarusMemory::~IkarusMemory() = default;

void IkarusMemory::set_foreign(std::function<DaedalusInstance*(uint32_t address)> view,
                               std::function<uint32_t(const DaedalusInstance* instance)> address) {
    foreign_view_ = std::move(view);
    foreign_address_ = std::move(address);
}

uint32_t IkarusMemory::alloc(uint32_t size) {
    const uint32_t need = round16(std::max<uint32_t>(size, 4));
    uint32_t address = 0;
    for (auto it = free_.begin(); it != free_.end(); ++it) {
        if (it->second < need) continue;
        address = it->first;
        const uint32_t rest = it->second - need;
        free_.erase(it);
        if (rest) free_[address + need] = rest;
        break;
    }
    if (!address) {
        if (top_ + need > kHeapEnd || top_ + need < top_) return 0;
        address = top_;
        top_ += need;
    }
    Block block;
    block.size = size;
    block.memory = std::make_unique<DaedalusMemory>();
    block.memory->words.assign(need / 4, 0);
    blocks_[address] = std::move(block);
    for (auto it = views_.lower_bound(address); it != views_.end() && it->first < address + need; ++it) {
        it->second->memory = blocks_[address].memory.get();
        it->second->memory_offset = it->first - address;
    }
    return address;
}

void IkarusMemory::invalidate(uint32_t start, uint32_t size) {
    for (auto it = views_.lower_bound(start); it != views_.end() && it->first < start + size; ++it) {
        it->second->memory = nullptr;
        it->second->memory_offset = 0;
    }
}

void IkarusMemory::free(uint32_t address) {
    const auto found = blocks_.find(address);
    if (found == blocks_.end()) return;
    const uint32_t span = uint32_t(found->second.memory->words.size() * 4);
    invalidate(address, span);
    blocks_.erase(found);
    uint32_t start = address;
    uint32_t length = span;
    auto next = free_.lower_bound(start);
    if (next != free_.begin()) {
        auto previous = std::prev(next);
        if (previous->first + previous->second == start) {
            start = previous->first;
            length += previous->second;
            free_.erase(previous);
        }
    }
    next = free_.lower_bound(start + length);
    if (next != free_.end() && next->first == start + length) {
        length += next->second;
        free_.erase(next);
    }
    if (start + length == top_) {
        top_ = start;
    } else {
        free_[start] = length;
    }
}

uint32_t IkarusMemory::realloc(uint32_t address, uint32_t old_size, uint32_t new_size) {
    if (!address) return alloc(new_size);
    const auto found = blocks_.find(address);
    const uint32_t keep = found == blocks_.end() ? 0 : std::min({old_size, new_size, found->second.size});
    const uint32_t fresh = alloc(new_size);
    if (!fresh) return 0;
    copy(address, fresh, keep);
    free(address);
    return fresh;
}

IkarusMemory::Location IkarusMemory::locate(uint32_t address) {
    Location location;
    if (address >= kHeapBegin && address < kHeapEnd) {
        auto it = blocks_.upper_bound(address);
        if (it == blocks_.begin()) return location;
        --it;
        const uint32_t offset = address - it->first;
        if (offset >= it->second.memory->words.size() * 4) return location;
        location.memory = it->second.memory.get();
        location.offset = offset;
        return location;
    }
    const uint32_t symbols = uint32_t(vm_.script().symbols.size());
    if (address >= kSymbolBlocks && address < kSymbolBlocks + symbols * kSymbolStride) {
        const uint32_t symbol = (address - kSymbolBlocks) / kSymbolStride;
        location.symbol = int32_t(symbol);
        location.symbol_offset = (address - kSymbolBlocks) % kSymbolStride;
        location.memory = symbol_block(symbol);
        location.offset = location.symbol_offset;
        return location;
    }
    if (address >= kWindowBegin && address < kWindowEnd) {
        auto it = windows_.upper_bound(address);
        if (it == windows_.begin()) return location;
        --it;
        location.instance = it->second;
        location.instance_offset = address - it->first;
        return location;
    }
    if (address >= kVariableBegin && address < kVariableEnd) {
        auto it = variables_.upper_bound(address);
        if (it == variables_.begin()) return location;
        --it;
        location.symbol = int32_t(it->second);
        location.symbol_offset = address - it->first;
        return location;
    }
    return location;
}

DaedalusMemory* IkarusMemory::symbol_block(uint32_t symbol) {
    auto& block = symbol_blocks_[symbol];
    if (!block) {
        block = std::make_unique<DaedalusMemory>();
        block->words.assign(kSymbolStride / 4, 0);
        block->strings.resize(kSymbolStride / 4);
        refresh_symbol(symbol);
    }
    return block.get();
}

int32_t IkarusMemory::symbol_content(uint32_t symbol) {
    const DaedalusSymbol& s = vm_.script().symbols[symbol];
    if (s.flags & kDaedalusClassVar) return 0;
    switch (s.type) {
        case DaedalusType::Function:
            if (s.flags & (kDaedalusConst | kDaedalusExternal)) return int32_t(s.address);
            return vm_.symbol_words(symbol).empty() ? 0 : vm_.symbol_words(symbol)[0];
        case DaedalusType::Prototype:
        case DaedalusType::Instance: return int32_t(s.address);
        case DaedalusType::Int:
        case DaedalusType::Float:
            if (s.count <= 1) return vm_.symbol_words(symbol).empty() ? 0 : vm_.symbol_words(symbol)[0];
            return int32_t(variable_address(symbol, 0));
        case DaedalusType::String: return int32_t(variable_address(symbol, 0));
        default: return 0;
    }
}

int32_t IkarusMemory::symbol_offset(uint32_t symbol) {
    const DaedalusSymbol& s = vm_.script().symbols[symbol];
    if (s.type == DaedalusType::Instance && !(s.flags & kDaedalusClassVar)) {
        return int32_t(address_of(vm_.instance_of(symbol)));
    }
    return int32_t(s.vary);
}

void IkarusMemory::refresh_symbol(uint32_t symbol) {
    const auto found = symbol_blocks_.find(symbol);
    if (found == symbol_blocks_.end()) return;
    DaedalusMemory& block = *found->second;
    const DaedalusSymbol& s = vm_.script().symbols[symbol];
    block.strings[0] = s.name;
    block.words[5] = 0;
    block.words[6] = symbol_content(symbol);
    block.words[7] = symbol_offset(symbol);
    block.words[8] = int32_t((s.count & 0xFFFu) | (uint32_t(s.type) << 12) | (uint32_t(s.flags) << 16));
    block.words[14] = s.parent >= 0 ? int32_t(symbol_address(s.parent)) : 0;
}

uint32_t IkarusMemory::symbol_address(int32_t symbol) {
    if (symbol < 0 || size_t(symbol) >= vm_.script().symbols.size()) return 0;
    return kSymbolBlocks + uint32_t(symbol) * kSymbolStride;
}

uint32_t IkarusMemory::variable_address(uint32_t symbol, uint32_t index) {
    if (symbol >= vm_.script().symbols.size()) return 0;
    const DaedalusSymbol& s = vm_.script().symbols[symbol];
    const uint32_t element = s.type == DaedalusType::String ? 20 : 4;
    auto found = variable_bases_.find(symbol);
    if (found == variable_bases_.end()) {
        const uint32_t size = round16(std::max<uint32_t>(1, s.count) * element);
        if (variable_top_ + size > kVariableEnd) return 0;
        found = variable_bases_.emplace(symbol, variable_top_).first;
        variables_[variable_top_] = symbol;
        variable_top_ += size;
    }
    return found->second + index * element;
}

uint32_t IkarusMemory::address_of(DaedalusInstance* instance) {
    if (!instance) return 0;
    if (instance->raw) return instance->address;
    if (foreign_address_) {
        if (const uint32_t address = foreign_address_(instance)) return address;
    }
    const auto found = window_bases_.find(instance);
    if (found != window_bases_.end()) return found->second;
    const uint32_t size = round16(std::max<uint32_t>(16, vm_.class_size(instance->class_symbol)));
    if (window_top_ + size > kWindowEnd) return 0;
    const uint32_t base = window_top_;
    window_top_ += size;
    windows_[base] = instance;
    window_bases_[instance] = base;
    return base;
}

DaedalusInstance* IkarusMemory::view(uint32_t address) {
    if (!address) return nullptr;
    if (address >= kForeignBegin && address < kForeignEnd) return foreign_view_ ? foreign_view_(address) : nullptr;
    if (address >= kWindowBegin && address < kWindowEnd) {
        const auto found = windows_.find(address);
        return found == windows_.end() ? nullptr : found->second;
    }
    const Location location = locate(address);
    if (!location.memory) return nullptr;
    if (location.symbol >= 0) refresh_symbol(uint32_t(location.symbol));
    DaedalusInstance*& instance = views_[address];
    if (!instance) {
        instance = vm_.create_raw_instance();
        instance->address = address;
    }
    instance->memory = location.memory;
    instance->memory_offset = location.offset;
    return instance;
}

int32_t IkarusMemory::read_int(uint32_t address) {
    if (address & 3u) {
        const uint32_t base = address & ~3u;
        const uint32_t shift = (address & 3u) * 8;
        const uint32_t low = uint32_t(read_int(base));
        const uint32_t high = uint32_t(read_int(base + 4));
        return int32_t((low >> shift) | (high << (32 - shift)));
    }
    if (address < kForeignBegin) {
        const auto found = engine_words_.find(address);
        return found == engine_words_.end() ? 0 : found->second;
    }
    const uint32_t symbols = uint32_t(vm_.script().symbols.size());
    if (address >= kSymbolTable && address < kSymbolTable + symbols * 4) {
        return int32_t(symbol_address(int32_t((address - kSymbolTable) / 4)));
    }
    const Location location = locate(address);
    if (location.memory) {
        if (location.symbol >= 0) {
            if (location.offset == 24) return symbol_content(uint32_t(location.symbol));
            if (location.offset == 28) return symbol_offset(uint32_t(location.symbol));
        }
        return location.memory->words[location.offset / 4];
    }
    if (location.instance) {
        const int32_t* word = vm_.member_word_at(*location.instance, location.instance_offset);
        return word ? *word : 0;
    }
    if (location.symbol >= 0) {
        const DaedalusSymbol& s = vm_.script().symbols[size_t(location.symbol)];
        if (s.type == DaedalusType::String) return 0;
        const auto& words = vm_.symbol_words(uint32_t(location.symbol));
        const uint32_t index = location.symbol_offset / 4;
        return index < words.size() ? words[index] : 0;
    }
    return 0;
}

void IkarusMemory::write_int(uint32_t address, int32_t value) {
    if (address & 3u) {
        for (uint32_t k = 0; k < 4; ++k) write_byte(address + k, uint8_t(uint32_t(value) >> (8 * k)));
        return;
    }
    if (address < kForeignBegin) {
        engine_words_[address] = value;
        return;
    }
    const Location location = locate(address);
    if (location.memory) {
        if (location.symbol >= 0) {
            const uint32_t symbol = uint32_t(location.symbol);
            const DaedalusSymbol& s = vm_.script().symbols[symbol];
            if (location.offset == 28 && s.type == DaedalusType::Instance && !(s.flags & kDaedalusClassVar)) {
                vm_.set_instance_of(symbol, view(uint32_t(value)));
            } else if (location.offset == 24 && s.count <= 1 &&
                       (s.type == DaedalusType::Int || s.type == DaedalusType::Float ||
                        (s.type == DaedalusType::Function && !(s.flags & kDaedalusConst)))) {
                auto& words = vm_.symbol_words(symbol);
                if (!words.empty()) words[0] = value;
            }
        }
        location.memory->words[location.offset / 4] = value;
        return;
    }
    if (location.instance) {
        if (int32_t* word = vm_.member_word_at(*location.instance, location.instance_offset)) *word = value;
        return;
    }
    if (location.symbol >= 0) {
        const DaedalusSymbol& s = vm_.script().symbols[size_t(location.symbol)];
        if (s.type == DaedalusType::String) return;
        auto& words = vm_.symbol_words(uint32_t(location.symbol));
        const uint32_t index = location.symbol_offset / 4;
        if (index < words.size()) words[index] = value;
    }
}

uint8_t IkarusMemory::read_byte(uint32_t address) {
    return uint8_t(uint32_t(read_int(address & ~3u)) >> ((address & 3u) * 8));
}

void IkarusMemory::write_byte(uint32_t address, uint8_t value) {
    const uint32_t base = address & ~3u;
    const uint32_t shift = (address & 3u) * 8;
    const uint32_t word = (uint32_t(read_int(base)) & ~(0xFFu << shift)) | (uint32_t(value) << shift);
    write_int(base, int32_t(word));
}

std::string IkarusMemory::read_string(uint32_t address) {
    const Location location = locate(address);
    if (location.memory) {
        if (location.offset % 4) return {};
        const size_t slot = location.offset / 4;
        return slot < location.memory->strings.size() ? location.memory->strings[slot] : std::string();
    }
    if (location.instance) {
        const std::string* text = vm_.member_string_at(*location.instance, location.instance_offset);
        return text ? *text : std::string();
    }
    if (location.symbol >= 0) {
        const DaedalusSymbol& s = vm_.script().symbols[size_t(location.symbol)];
        if (s.type != DaedalusType::String || location.symbol_offset % 20) return {};
        const auto& strings = vm_.symbol_strings(uint32_t(location.symbol));
        const uint32_t index = location.symbol_offset / 20;
        return index < strings.size() ? strings[index] : std::string();
    }
    return {};
}

void IkarusMemory::write_string(uint32_t address, std::string value) {
    const Location location = locate(address);
    if (location.memory) {
        if (location.offset % 4 || location.symbol >= 0) return;
        DaedalusMemory& memory = *location.memory;
        if (memory.strings.size() < memory.words.size()) memory.strings.resize(memory.words.size());
        memory.strings[location.offset / 4] = std::move(value);
        return;
    }
    if (location.instance) {
        if (std::string* text = vm_.member_string_at(*location.instance, location.instance_offset)) {
            *text = std::move(value);
        }
        return;
    }
    if (location.symbol >= 0) {
        const DaedalusSymbol& s = vm_.script().symbols[size_t(location.symbol)];
        if (s.type != DaedalusType::String || location.symbol_offset % 20) return;
        auto& strings = vm_.symbol_strings(uint32_t(location.symbol));
        const uint32_t index = location.symbol_offset / 20;
        if (index < strings.size()) strings[index] = std::move(value);
    }
}

void IkarusMemory::copy(uint32_t source, uint32_t destination, uint32_t bytes) {
    if (!bytes || source == destination) return;
    const bool aligned = !((source | destination | bytes) & 3u);
    if (aligned) {
        const uint32_t words = bytes / 4;
        const bool backwards = destination > source && destination < source + bytes;
        for (uint32_t n = 0; n < words; ++n) {
            const uint32_t k = backwards ? words - 1 - n : n;
            const Location from = locate(source + 4 * k);
            const Location to = locate(destination + 4 * k);
            write_int(destination + 4 * k, read_int(source + 4 * k));
            if (from.memory && to.memory && from.symbol < 0 && to.symbol < 0) {
                const size_t a = from.offset / 4;
                const size_t b = to.offset / 4;
                const bool has = a < from.memory->strings.size() && !from.memory->strings[a].empty();
                if (has || b < to.memory->strings.size()) {
                    std::string text = has ? from.memory->strings[a] : std::string();
                    if (to.memory->strings.size() < to.memory->words.size()) {
                        to.memory->strings.resize(to.memory->words.size());
                    }
                    to.memory->strings[b] = std::move(text);
                }
            }
        }
        return;
    }
    std::vector<uint8_t> buffer(bytes);
    for (uint32_t k = 0; k < bytes; ++k) buffer[k] = read_byte(source + k);
    for (uint32_t k = 0; k < bytes; ++k) write_byte(destination + k, buffer[k]);
}

void IkarusMemory::clear(uint32_t address, uint32_t bytes) {
    uint32_t k = 0;
    for (; k < bytes && ((address + k) & 3u); ++k) write_byte(address + k, 0);
    for (; k + 4 <= bytes; k += 4) {
        const Location location = locate(address + k);
        write_int(address + k, 0);
        if (location.memory && location.symbol < 0 && location.offset / 4 < location.memory->strings.size()) {
            location.memory->strings[location.offset / 4].clear();
        }
    }
    for (; k < bytes; ++k) write_byte(address + k, 0);
}

size_t IkarusMemory::heap_bytes() const {
    size_t total = 0;
    for (const auto& [address, block] : blocks_) total += block.memory->words.size() * 4;
    return total;
}

void IkarusMemory::reset_symbols() {
    const DaedalusScript& script = vm_.script();
    auto set = [&](const char* name, int32_t value) { vm_.set_global_int(name, value); };
    set("CURRSYMBOLTABLEADDRESS", int32_t(kSymbolTable));
    set("CONTENTSYMBOLTABLEADDRESS", int32_t(kSymbolTable));
    set("CURRSORTEDSYMBOLTABLEADDRESS", int32_t(kSymbolTable));
    set("CURRSYMBOLTABLELENGTH", int32_t(script.symbols.size()));
    set("CURRPARSERSTACKADDRESS", 0);
    set("CURRPARSERADDRESS", int32_t(kParserAddress));
}

void IkarusMemory::install() {
    DaedalusVm& vm = vm_;
    reset_symbols();
    auto value = [](DaedalusVm& v) { return uint32_t(v.pop_int()); };
    vm.override_function("MEM_REINITPARSER", [this](DaedalusVm&) { reset_symbols(); });
    vm.override_function("MEMINT_REINITPARSER", [this](DaedalusVm&) { reset_symbols(); });
    vm.override_function("MEM_INITGLOBALINST", [](DaedalusVm&) {});
    vm.override_function("MEMINT_GETADDRESS_INIT", [](DaedalusVm& v) { v.pop_int(); });
    vm.override_function("MEM_INITLABELS", [](DaedalusVm&) {});
    vm.override_function("LOCALS", [](DaedalusVm&) {});
    const int32_t load_game = vm.script().index_of("_BR_LOADGAME");
    if (load_game >= 0) {
        vm.override_function("_BR_LOADGAME", [this, load_game](DaedalusVm& v) {
            if (!restored_) v.call_original(uint32_t(load_game));
        });
    }

    vm.override_function("MEM_ALLOC", [this, value](DaedalusVm& v) { v.push_int(int32_t(alloc(value(v)))); });
    vm.override_function("MEM_FREE", [this, value](DaedalusVm& v) { free(value(v)); });
    vm.override_function("MEM_REALLOC", [this, value](DaedalusVm& v) {
        const uint32_t new_size = value(v);
        const uint32_t old_size = value(v);
        const uint32_t address = value(v);
        v.push_int(int32_t(realloc(address, old_size, new_size)));
    });
    vm.override_function("MEM_READINT", [this, value](DaedalusVm& v) { v.push_int(read_int(value(v))); });
    vm.override_function("MEM_WRITEINT", [this, value](DaedalusVm& v) {
        const int32_t written = v.pop_int();
        write_int(value(v), written);
    });
    vm.override_function("MEM_READBYTE", [this, value](DaedalusVm& v) { v.push_int(read_byte(value(v))); });
    vm.override_function("MEM_WRITEBYTE", [this, value](DaedalusVm& v) {
        const int32_t written = v.pop_int();
        write_byte(value(v), uint8_t(written & 0xFF));
    });
    vm.override_function("MEM_READINTARRAY", [this, value](DaedalusVm& v) {
        const uint32_t offset = value(v);
        const uint32_t array = value(v);
        v.push_int(read_int(array + 4 * offset));
    });
    vm.override_function("MEM_WRITEINTARRAY", [this, value](DaedalusVm& v) {
        const int32_t written = v.pop_int();
        const uint32_t offset = value(v);
        const uint32_t array = value(v);
        write_int(array + 4 * offset, written);
    });
    vm.override_function("MEM_READSTRING", [this, value](DaedalusVm& v) { v.push_string(read_string(value(v))); });
    vm.override_function("MEM_WRITESTRING", [this, value](DaedalusVm& v) {
        std::string written = v.pop_string();
        write_string(value(v), std::move(written));
    });
    vm.override_function("MEM_READSTRINGARRAY", [this, value](DaedalusVm& v) {
        const uint32_t index = value(v);
        const uint32_t array = value(v);
        v.push_string(read_string(array + 20 * index));
    });
    vm.override_function("MEM_WRITESTRINGARRAY", [this, value](DaedalusVm& v) {
        std::string written = v.pop_string();
        const uint32_t index = value(v);
        const uint32_t array = value(v);
        write_string(array + 20 * index, std::move(written));
    });
    vm.override_function("MEM_COPYBYTES", [this, value](DaedalusVm& v) {
        const uint32_t bytes = value(v);
        const uint32_t destination = value(v);
        copy(value(v), destination, bytes);
    });
    vm.override_function("MEM_COPYWORDS", [this, value](DaedalusVm& v) {
        const uint32_t words = value(v);
        const uint32_t destination = value(v);
        copy(value(v), destination, words * 4);
    });
    auto swap = [this, value](uint32_t scale) {
        return [this, value, scale](DaedalusVm& v) {
            const uint32_t bytes = value(v) * scale;
            const uint32_t b = value(v);
            const uint32_t a = value(v);
            for (uint32_t k = 0; k < bytes; ++k) {
                const uint8_t x = read_byte(a + k);
                write_byte(a + k, read_byte(b + k));
                write_byte(b + k, x);
            }
        };
    };
    vm.override_function("MEM_SWAPBYTES", swap(1));
    vm.override_function("MEM_SWAPWORDS", swap(4));
    vm.override_function("MEM_CLEAR", [this, value](DaedalusVm& v) {
        const uint32_t bytes = value(v);
        clear(value(v), bytes);
    });
    auto compare = [this, value](uint32_t scale) {
        return [this, value, scale](DaedalusVm& v) {
            const uint32_t bytes = value(v) * scale;
            const uint32_t b = value(v);
            const uint32_t a = value(v);
            bool same = true;
            for (uint32_t k = 0; k < bytes && same; ++k) same = read_byte(a + k) == read_byte(b + k);
            v.push_int(same ? 1 : 0);
        };
    };
    vm.override_function("MEM_COMPAREBYTES", compare(1));
    vm.override_function("MEM_COMPAREWORDS", compare(4));
    vm.override_function("MEM_GETBUFFERCRC32", [this, value](DaedalusVm& v) {
        const uint32_t length = value(v);
        const uint32_t buffer = value(v);
        std::vector<uint8_t> bytes(length);
        for (uint32_t k = 0; k < length; ++k) bytes[k] = read_byte(buffer + k);
        v.push_int(buffer ? int32_t(crc32(0, bytes.data(), uInt(length))) : 0);
    });
    vm.override_function("MEM_GETSTRINGHASH", [](DaedalusVm& v) {
        const std::string text = v.pop_string();
        v.push_int(int32_t(crc32(0, reinterpret_cast<const Bytef*>(text.data()), uInt(text.size()))));
    });
    if (vm.script().index_of("HASH.VAL") >= 0) vm.override_function("HASH", [](DaedalusVm& v) {
        const int32_t key = v.pop_int();
        uint8_t bytes[4];
        std::memcpy(bytes, &key, 4);
        v.push_int(int32_t(crc32(0, bytes, 4) & 0x7FFFFFFFu));
    });

    auto as_float = [](int32_t bits) { return double(std::bit_cast<float>(bits)); };
    auto from_float = [](double x) { return std::bit_cast<int32_t>(float(x)); };
    vm.override_function("MKF", [from_float](DaedalusVm& v) { v.push_int(from_float(double(v.pop_int()))); });
    vm.override_function("TRUNCF", [as_float](DaedalusVm& v) {
        const double x = as_float(v.pop_int());
        v.push_int(std::isfinite(x) && x > -2147483649.0 && x < 2147483648.0 ? int32_t(x) : int32_t(0x80000000u));
    });
    auto binary = [as_float, from_float](auto op) {
        return [as_float, from_float, op](DaedalusVm& v) {
            const double y = as_float(v.pop_int());
            const double x = as_float(v.pop_int());
            v.push_int(from_float(op(x, y)));
        };
    };
    vm.override_function("ADDF", binary([](double x, double y) { return x + y; }));
    vm.override_function("MULF", binary([](double x, double y) { return x * y; }));
    vm.override_function("DIVF", binary([](double x, double y) { return x / y; }));
    vm.override_function("SQRTF", [as_float, from_float](DaedalusVm& v) { v.push_int(from_float(std::sqrt(as_float(v.pop_int())))); });
    auto read64 = [this](uint32_t address) {
        return int64_t(uint64_t(uint32_t(read_int(address))) | (uint64_t(uint32_t(read_int(address + 4))) << 32));
    };
    auto write64 = [this](uint32_t address, int64_t number) {
        write_int(address, int32_t(uint32_t(uint64_t(number))));
        write_int(address + 4, int32_t(uint32_t(uint64_t(number) >> 32)));
    };
    auto int64_op = [read64, write64, value](auto op) {
        return [read64, write64, value, op](DaedalusVm& v) {
            const uint32_t source = value(v);
            const uint32_t destination = value(v);
            write64(destination, op(read64(destination), read64(source)));
        };
    };
    vm.override_function("ADD64", int64_op([](int64_t a, int64_t b) { return int64_t(uint64_t(a) + uint64_t(b)); }));
    vm.override_function("SUB64", int64_op([](int64_t a, int64_t b) { return int64_t(uint64_t(a) - uint64_t(b)); }));
    vm.override_function("MUL64", int64_op([](int64_t a, int64_t b) { return int64_t(uint64_t(a) * uint64_t(b)); }));
    vm.override_function("DIV64", int64_op([](int64_t a, int64_t b) { return b == 0 ? a : a / b; }));
    vm.override_function("NEG64", [read64, write64, value](DaedalusVm& v) {
        const uint32_t destination = value(v);
        write64(destination, int64_t(0 - uint64_t(read64(destination))));
    });
    vm.override_function("MEM_READBYTE_", [this, value](DaedalusVm& v) { v.push_int(read_byte(value(v))); });
    vm.override_function("MEM_WRITEBYTE_", [this, value](DaedalusVm& v) {
        const int32_t written = v.pop_int();
        write_byte(value(v), uint8_t(written & 0xFF));
    });

    auto to_instance = [this, value](DaedalusVm& v) { v.push_instance(view(value(v))); };
    vm.override_function("MEM_PTRTOINST", to_instance);
    vm.override_function("_^", to_instance);
    vm.override_function("MEM_NULLTOINST", [](DaedalusVm& v) { v.push_instance(nullptr); });
    auto to_pointer = [this](DaedalusVm& v) { v.push_int(int32_t(address_of(v.pop_instance()))); };
    vm.override_function("MEM_INSTTOPTR", to_pointer);
    vm.override_function("MEM_INSTGETOFFSET", to_pointer);
    auto symbol_of = [](DaedalusVm::Value& slot) {
        if (slot.kind == DaedalusVm::Value::Kind::Int) return slot.number;
        return int32_t(slot.symbol);
    };
    vm.override_function("MEM_ASSIGNINST", [this, value, symbol_of](DaedalusVm& v) {
        const uint32_t pointer = value(v);
        DaedalusVm::Value slot = v.pop_value();
        const int32_t symbol = symbol_of(slot);
        if (symbol > 0) v.set_instance_of(uint32_t(symbol), view(pointer));
    });
    vm.override_function("MEM_ASSIGNINSTNULL", [symbol_of](DaedalusVm& v) {
        DaedalusVm::Value slot = v.pop_value();
        const int32_t symbol = symbol_of(slot);
        if (symbol > 0) v.set_instance_of(uint32_t(symbol), nullptr);
    });
    auto address = [this](DaedalusVm& v) {
        const DaedalusVm::Value slot = v.pop_value();
        if (slot.kind == DaedalusVm::Value::Kind::Instance) {
            v.push_int(int32_t(address_of(slot.context)));
            return;
        }
        if (slot.kind == DaedalusVm::Value::Kind::Int) {
            const bool instance = slot.number > 0 && size_t(slot.number) < v.script().symbols.size() &&
                                  v.script().symbols[size_t(slot.number)].type == DaedalusType::Instance;
            v.push_int(instance ? int32_t(address_of(v.instance_of(uint32_t(slot.number)))) : 0);
            return;
        }
        if (slot.kind != DaedalusVm::Value::Kind::Reference || slot.symbol >= v.script().symbols.size()) {
            v.push_int(0);
            return;
        }
        const DaedalusSymbol& s = v.script().symbols[slot.symbol];
        const uint32_t element = s.type == DaedalusType::String ? 20 : 4;
        if (s.flags & kDaedalusClassVar) {
            DaedalusInstance* context = slot.context ? slot.context : v.current_instance();
            const uint32_t base = address_of(context);
            v.push_int(base ? int32_t(base + s.vary + element * slot.index) : 0);
            return;
        }
        v.push_int(int32_t(variable_address(slot.symbol, slot.index)));
    };
    for (const char* name : {"_@", "_@S", "_@F", "MEM_GETINTADDRESS", "MEM_GETSTRINGADDRESS", "MEM_GETFLOATADDRESS"}) {
        vm.override_function(name, address);
    }
    vm.override_function("ZCPARSER_CREATEINSTANCE", [this, value](DaedalusVm& v) {
        const uint32_t pointer = value(v);
        const int32_t instance = v.pop_int();
        DaedalusInstance* target = view(pointer);
        v.push_int(target && instance > 0 && v.construct_instance(uint32_t(instance), target) ? 1 : 0);
    });

    vm.override_function("MEMINT_STACKPUSHINT", [](DaedalusVm& v) { v.push_int(v.pop_int()); });
    vm.override_function("MEMINT_STACKPUSHINST", [](DaedalusVm& v) { v.push_instance(v.pop_instance()); });
    vm.override_function("MEMINT_STACKPOPINT", [](DaedalusVm&) {});
    vm.override_function("MEMINT_STACKPOPINST", [](DaedalusVm&) {});
    vm.override_function("MEMINT_STACKPOPINSTASINT", [symbol_of](DaedalusVm& v) {
        DaedalusVm::Value slot = v.pop_value();
        v.push_int(slot.kind == DaedalusVm::Value::Kind::Instance ? symbol_of(slot) : slot.number);
    });
    vm.override_function("MEM_PUSHINTPARAM", [](DaedalusVm& v) { v.push_int(v.pop_int()); });
    vm.override_function("MEM_PUSHINSTPARAM", [](DaedalusVm& v) { v.push_instance(v.pop_instance()); });
    vm.override_function("MEM_PUSHSTRINGPARAM", [](DaedalusVm& v) { v.push_string(v.pop_string()); });
    vm.override_function("MEM_POPINTRESULT", [](DaedalusVm&) {});
    vm.override_function("MEM_POPSTRINGRESULT", [](DaedalusVm&) {});
    vm.override_function("MEM_POPINSTRESULT", [](DaedalusVm&) {});

    auto stat_word = [](DaedalusVm& v, const DaedalusVm::Value& array, uint32_t offset) -> int32_t* {
        if (array.kind != DaedalusVm::Value::Kind::Reference) return nullptr;
        DaedalusVm::Value element = array;
        element.index += offset;
        return v.reference_word(element);
    };
    vm.override_function("MEM_READSTATARR", [stat_word](DaedalusVm& v) {
        const uint32_t offset = uint32_t(v.pop_int());
        const DaedalusVm::Value array = v.pop_value();
        const int32_t* word = stat_word(v, array, offset);
        v.push_int(word ? *word : 0);
    });
    vm.override_function("MEM_WRITESTATARR", [stat_word](DaedalusVm& v) {
        const int32_t written = v.pop_int();
        const uint32_t offset = uint32_t(v.pop_int());
        const DaedalusVm::Value array = v.pop_value();
        if (int32_t* word = stat_word(v, array, offset)) *word = written;
    });
    vm.override_function("MEM_READSTATSTRINGARR", [](DaedalusVm& v) {
        const uint32_t offset = uint32_t(v.pop_int());
        DaedalusVm::Value array = v.pop_value();
        array.index += offset;
        v.push_string(array.kind == DaedalusVm::Value::Kind::Reference ? *v.reference_string(array) : std::string());
    });
    vm.override_function("MEM_WRITESTATSTRINGARR", [](DaedalusVm& v) {
        std::string written = v.pop_string();
        const uint32_t offset = uint32_t(v.pop_int());
        DaedalusVm::Value array = v.pop_value();
        array.index += offset;
        if (array.kind == DaedalusVm::Value::Kind::Reference) *v.reference_string(array) = std::move(written);
    });

    auto call_symbol = [](DaedalusVm& v, uint32_t symbol) {
        if (symbol >= v.script().symbols.size()) return;
        const DaedalusSymbol& s = v.script().symbols[symbol];
        if (s.type == DaedalusType::Function) {
            v.call(symbol);
        } else if (s.type == DaedalusType::Instance) {
            v.construct_instance(symbol, v.instance_of(symbol));
        }
    };
    vm.override_function("MEM_CALLBYID", [call_symbol](DaedalusVm& v) { call_symbol(v, uint32_t(v.pop_int())); });
    vm.override_function("MEM_CALL", [call_symbol](DaedalusVm& v) { call_symbol(v, resolve(v, v.pop_int())); });
    vm.override_function("MEM_CALLBYSTRING", [call_symbol](DaedalusVm& v) {
        const int32_t symbol = v.script().index_of(upper(v.pop_string()));
        if (symbol >= 0) call_symbol(v, uint32_t(symbol));
    });
    auto function_containing = [](DaedalusVm& v, uint32_t offset) -> int32_t {
        const DaedalusScript& script = v.script();
        int32_t best = -1;
        uint32_t best_address = 0;
        for (uint32_t i = 0; i < script.symbols.size(); ++i) {
            const DaedalusSymbol& s = script.symbols[i];
            if (s.type != DaedalusType::Function || !(s.flags & kDaedalusConst) || (s.flags & kDaedalusExternal)) continue;
            if (s.address <= offset && (best < 0 || s.address > best_address)) {
                best = int32_t(i);
                best_address = s.address;
            }
        }
        return best;
    };
    vm.override_function("MEM_CALLBYPTR", [call_symbol, function_containing](DaedalusVm& v) {
        const uint32_t offset = uint32_t(v.pop_int());
        const int32_t exact = v.script().function_at(offset);
        const int32_t symbol = exact >= 0 ? exact : function_containing(v, offset);
        if (symbol >= 0) call_symbol(v, uint32_t(symbol));
    });
    vm.override_function("MEM_GETFUNCID", [](DaedalusVm& v) {
        const uint32_t symbol = resolve(v, v.pop_int());
        v.push_int(symbol == UINT32_MAX ? -1 : int32_t(symbol));
    });
    auto function_offset = [](DaedalusVm& v) {
        const uint32_t symbol = resolve(v, v.pop_int());
        v.push_int(symbol == UINT32_MAX ? 0 : int32_t(v.script().symbols[symbol].address));
    };
    vm.override_function("MEM_GETFUNCPTR", function_offset);
    vm.override_function("MEM_GETFUNCOFFSET", function_offset);
    vm.override_function("MEM_GETFUNCIDBYOFFSET", [function_containing](DaedalusVm& v) {
        const uint32_t offset = uint32_t(v.pop_int());
        const int32_t exact = v.script().function_at(offset);
        v.push_int(exact >= 0 ? exact : function_containing(v, offset));
    });
    vm.override_function("MEM_FINDPARSERSYMBOL", [](DaedalusVm& v) {
        v.push_int(v.script().index_of(upper(v.pop_string())));
    });
    auto symbol_pointer = [this](DaedalusVm& v) {
        v.push_int(int32_t(symbol_address(v.script().index_of(upper(v.pop_string())))));
    };
    vm.override_function("MEM_GETPARSERSYMBOL", symbol_pointer);
    vm.override_function("MEM_GETSYMBOL", symbol_pointer);
    vm.override_function("MEM_GETSYMBOLINDEX", [](DaedalusVm& v) {
        v.push_int(v.script().index_of(upper(v.pop_string())));
    });
    vm.override_function("MEM_GETSYMBOLBYINDEX", [this](DaedalusVm& v) {
        v.push_int(int32_t(symbol_address(v.pop_int())));
    });
}

void IkarusMemory::capture(Globals& globals) const {
    const DaedalusScript& script = vm_.script();
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (s.type != DaedalusType::Int || !(s.flags & kDaedalusConst) || (s.flags & kDaedalusClassVar)) continue;
        const auto& words = vm_.symbol_words(i);
        if (words == s.words) continue;
        globals.emplace_back(kConstPrefix + s.name, words);
    }
    globals.emplace_back(kHeapKey, std::vector<int32_t>{int32_t(top_), int32_t(blocks_.size())});
    for (const auto& [address, block] : blocks_) {
        std::vector<int32_t> words;
        const DaedalusMemory& memory = *block.memory;
        words.push_back(int32_t(address));
        words.push_back(int32_t(block.size));
        words.push_back(int32_t(memory.words.size()));
        const size_t runs_at = words.size();
        words.push_back(0);
        int32_t runs = 0;
        for (size_t k = 0; k < memory.words.size();) {
            if (!memory.words[k]) {
                ++k;
                continue;
            }
            size_t end = k;
            while (end < memory.words.size() && memory.words[end]) ++end;
            words.push_back(int32_t(k));
            words.push_back(int32_t(end - k));
            words.insert(words.end(), memory.words.begin() + std::ptrdiff_t(k), memory.words.begin() + std::ptrdiff_t(end));
            ++runs;
            k = end;
        }
        words[runs_at] = runs;
        for (size_t slot = 0; slot < memory.strings.size(); ++slot) {
            const std::string& text = memory.strings[slot];
            if (text.empty()) continue;
            words.push_back(int32_t(slot));
            words.push_back(int32_t(text.size()));
            for (size_t k = 0; k < text.size(); k += 4) {
                uint32_t packed = 0;
                std::memcpy(&packed, text.data() + k, std::min<size_t>(4, text.size() - k));
                words.push_back(int32_t(packed));
            }
        }
        globals.emplace_back(kBlockKey, std::move(words));
    }
}

bool IkarusMemory::restore(const Globals& globals) {
    bool found = false;
    blocks_.clear();
    free_.clear();
    top_ = kHeapBegin;
    invalidate(kHeapBegin, kHeapEnd - kHeapBegin);
    uint32_t top = kHeapBegin;
    std::map<uint32_t, Block> blocks;
    const std::string const_prefix = kConstPrefix;
    for (const auto& [name, words] : globals) {
        if (name.compare(0, const_prefix.size(), const_prefix) == 0) {
            const int32_t symbol = vm_.script().index_of(std::string_view(name).substr(const_prefix.size()));
            if (symbol < 0) continue;
            const DaedalusSymbol& s = vm_.script().symbols[size_t(symbol)];
            if (s.type != DaedalusType::Int || !(s.flags & kDaedalusConst) || (s.flags & kDaedalusClassVar)) continue;
            auto& target = vm_.symbol_words(uint32_t(symbol));
            for (size_t k = 0; k < words.size() && k < target.size(); ++k) target[k] = words[k];
            continue;
        }
        if (name == kHeapKey && !words.empty()) {
            found = true;
            top = uint32_t(words[0]);
            continue;
        }
        if (name != kBlockKey || words.size() < 3) continue;
        const uint32_t address = uint32_t(words[0]);
        const size_t count = size_t(uint32_t(words[2]));
        if (words.size() < 4 || address < kHeapBegin || address >= kHeapEnd || count > (kHeapEnd - kHeapBegin) / 4) continue;
        Block block;
        block.size = uint32_t(words[1]);
        block.memory = std::make_unique<DaedalusMemory>();
        block.memory->words.assign(count, 0);
        const size_t runs = size_t(uint32_t(words[3]));
        size_t k = 4;
        bool broken = false;
        for (size_t run = 0; run < runs; ++run) {
            if (k + 2 > words.size()) {
                broken = true;
                break;
            }
            const size_t start = size_t(uint32_t(words[k]));
            const size_t length = size_t(uint32_t(words[k + 1]));
            k += 2;
            if (start + length > count || k + length > words.size()) {
                broken = true;
                break;
            }
            std::copy(words.begin() + std::ptrdiff_t(k), words.begin() + std::ptrdiff_t(k + length),
                      block.memory->words.begin() + std::ptrdiff_t(start));
            k += length;
        }
        if (broken) continue;
        while (k + 2 <= words.size()) {
            const size_t slot = size_t(uint32_t(words[k]));
            const size_t length = size_t(uint32_t(words[k + 1]));
            k += 2;
            const size_t packed = (length + 3) / 4;
            if (k + packed > words.size() || slot >= count) break;
            std::string text(length, '\0');
            for (size_t w = 0; w < packed; ++w) {
                const uint32_t bits = uint32_t(words[k + w]);
                std::memcpy(text.data() + 4 * w, &bits, std::min<size_t>(4, length - 4 * w));
            }
            k += packed;
            if (block.memory->strings.size() < count) block.memory->strings.resize(count);
            block.memory->strings[slot] = std::move(text);
        }
        blocks[address] = std::move(block);
    }
    restored_ = found;
    if (!found) return false;
    blocks_ = std::move(blocks);
    top_ = std::max(top, kHeapBegin);
    free_.clear();
    uint32_t cursor = kHeapBegin;
    for (const auto& [address, block] : blocks_) {
        if (address > cursor) free_[cursor] = address - cursor;
        cursor = std::max(cursor, address + uint32_t(block.memory->words.size() * 4));
    }
    if (cursor < top_) free_[cursor] = top_ - cursor;
    for (auto& [address, instance] : views_) {
        const Location location = locate(address);
        instance->memory = location.memory;
        instance->memory_offset = location.offset;
    }
    return true;
}

}
