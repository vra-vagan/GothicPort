#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gp {

class DaedalusVm;
struct DaedalusInstance;
struct DaedalusMemory;

class IkarusMemory {
public:
    using Globals = std::vector<std::pair<std::string, std::vector<int32_t>>>;

    explicit IkarusMemory(DaedalusVm& vm);
    ~IkarusMemory();

    void install();
    void set_foreign(std::function<DaedalusInstance*(uint32_t address)> view,
                     std::function<uint32_t(const DaedalusInstance* instance)> address);

    uint32_t alloc(uint32_t size);
    void free(uint32_t address);
    uint32_t realloc(uint32_t address, uint32_t old_size, uint32_t new_size);
    int32_t read_int(uint32_t address);
    void write_int(uint32_t address, int32_t value);
    uint8_t read_byte(uint32_t address);
    void write_byte(uint32_t address, uint8_t value);
    std::string read_string(uint32_t address);
    void write_string(uint32_t address, std::string value);
    void copy(uint32_t source, uint32_t destination, uint32_t bytes);
    void clear(uint32_t address, uint32_t bytes);
    DaedalusInstance* view(uint32_t address);
    uint32_t address_of(DaedalusInstance* instance);
    uint32_t variable_address(uint32_t symbol, uint32_t index);
    uint32_t symbol_address(int32_t symbol);
    void set_engine_word(uint32_t address, int32_t value) { engine_words_[address] = value; }
    size_t heap_blocks() const { return blocks_.size(); }
    size_t heap_bytes() const;

    void capture(Globals& globals) const;
    bool restore(const Globals& globals);
    bool restored() const { return restored_; }

private:
    struct Block {
        uint32_t size = 0;
        std::unique_ptr<DaedalusMemory> memory;
    };
    struct Location {
        DaedalusMemory* memory = nullptr;
        uint32_t offset = 0;
        int32_t symbol = -1;
        uint32_t symbol_offset = 0;
        DaedalusInstance* instance = nullptr;
        uint32_t instance_offset = 0;
    };

    Location locate(uint32_t address);
    DaedalusMemory* symbol_block(uint32_t symbol);
    void refresh_symbol(uint32_t symbol);
    int32_t symbol_content(uint32_t symbol);
    int32_t symbol_offset(uint32_t symbol);
    void invalidate(uint32_t start, uint32_t size);
    void reset_symbols();

    DaedalusVm& vm_;
    std::map<uint32_t, Block> blocks_;
    std::map<uint32_t, uint32_t> free_;
    uint32_t top_ = 0;
    bool restored_ = false;
    std::unordered_map<uint32_t, std::unique_ptr<DaedalusMemory>> symbol_blocks_;
    std::map<uint32_t, uint32_t> variables_;
    std::unordered_map<uint32_t, uint32_t> variable_bases_;
    uint32_t variable_top_ = 0;
    std::map<uint32_t, DaedalusInstance*> windows_;
    std::unordered_map<const DaedalusInstance*, uint32_t> window_bases_;
    uint32_t window_top_ = 0;
    std::map<uint32_t, DaedalusInstance*> views_;
    std::unordered_map<uint32_t, int32_t> engine_words_;
    std::function<DaedalusInstance*(uint32_t address)> foreign_view_;
    std::function<uint32_t(const DaedalusInstance* instance)> foreign_address_;
};

}
