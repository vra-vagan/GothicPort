#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

enum class DaedalusType : uint8_t { Void, Float, Int, String, Class, Function, Prototype, Instance };

enum DaedalusFlag : uint8_t {
    kDaedalusConst = 1,
    kDaedalusReturn = 2,
    kDaedalusClassVar = 4,
    kDaedalusExternal = 8,
    kDaedalusMerged = 16,
};

struct DaedalusInstance;

struct DaedalusNameHash {
    using is_transparent = void;
    size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
};

struct DaedalusSymbol {
    std::string name;
    uint32_t vary = 0;
    uint32_t count = 0;
    DaedalusType type = DaedalusType::Void;
    uint8_t flags = 0;
    int32_t parent = -1;
    uint32_t address = 0;
    std::vector<int32_t> words;
    std::vector<std::string> strings;
};

class DaedalusScript {
public:
    bool load(std::span<const std::byte> data, std::string* error = nullptr);

    int32_t index_of(std::string_view name) const;
    int32_t function_at(uint32_t address) const;

    std::vector<DaedalusSymbol> symbols;
    std::vector<uint8_t> code;

private:
    std::unordered_map<std::string, uint32_t, DaedalusNameHash, std::equal_to<>> by_name_;
    std::unordered_map<uint32_t, uint32_t> by_address_;
};

struct DaedalusMemory {
    std::vector<int32_t> words;
    std::vector<std::string> strings;
};

struct DaedalusInstance {
    uint32_t symbol = 0;
    uint32_t class_symbol = 0;
    std::vector<int32_t> words;
    std::vector<std::string> strings;
    void* user = nullptr;
    bool raw = false;
    DaedalusMemory* memory = nullptr;
    uint32_t memory_offset = 0;
    uint32_t address = 0;
    std::unique_ptr<std::unordered_map<uint32_t, int32_t>> foreign_words;
    std::unique_ptr<std::unordered_map<uint32_t, std::string>> foreign_strings;
};

class ScriptLibraries;

class DaedalusVm {
public:
    using External = std::function<void(DaedalusVm&)>;

    struct Value {
        enum class Kind : uint8_t { Int, Reference, String, Instance };
        Kind kind = Kind::Int;
        int32_t number = 0;
        uint32_t symbol = 0;
        uint32_t index = 0;
        DaedalusInstance* context = nullptr;
        std::string text;
    };

    explicit DaedalusVm(const DaedalusScript& script);
    ~DaedalusVm();
    DaedalusVm(const DaedalusVm&) = delete;
    DaedalusVm& operator=(const DaedalusVm&) = delete;

    ScriptLibraries& libraries() { return *libraries_; }
    const ScriptLibraries& libraries() const { return *libraries_; }

    const DaedalusScript& script() const { return script_; }

    void register_external(std::string_view name, External handler);
    External external(std::string_view name) const;
    bool override_function(std::string_view name, External handler);
    void clear_externals() { externals_.clear(); }
    size_t stack_size() const { return stack_.size(); }
    void truncate_stack(size_t size) {
        if (stack_.size() > size) stack_.resize(size);
    }
    bool call(std::string_view function);
    bool call(uint32_t function_symbol);
    bool call_original(uint32_t function_symbol);
    DaedalusInstance* create_instance(uint32_t class_symbol);
    DaedalusInstance* init_instance(uint32_t instance_symbol, void* user = nullptr,
                                    const std::function<void(DaedalusInstance&)>& prepare = {});
    DaedalusInstance* create_raw_instance();
    bool construct_instance(uint32_t instance_symbol, DaedalusInstance* instance);
    Value pop_value();
    void push_value(Value value);
    int32_t* reference_word(const Value& reference) { return word_ref(reference); }
    std::string* reference_string(const Value& reference) { return string_ref(reference); }
    int32_t* member_word_at(DaedalusInstance& instance, uint32_t byte_offset);
    int32_t* foreign_word(DaedalusInstance& instance, int32_t foreign_class, uint32_t byte_offset);
    std::string* foreign_string(DaedalusInstance& instance, int32_t foreign_class, uint32_t byte_offset);
    int32_t class_delta(int32_t foreign_class, uint32_t own_class);
    std::string* member_string_at(DaedalusInstance& instance, uint32_t byte_offset);
    uint32_t class_size(uint32_t class_symbol) const;
    DaedalusInstance* current_instance() const { return current_; }
    std::vector<std::string>& symbol_strings(uint32_t symbol) { return strings_[symbol]; }
    void set_instance_of(uint32_t symbol, DaedalusInstance* instance) {
        if (symbol < instances_.size()) instances_[symbol] = instance;
    }

    int32_t pop_int();
    float pop_float();
    std::string pop_string();
    DaedalusInstance* pop_instance();
    void push_int(int32_t value);
    void push_float(float value);
    void push_string(std::string value);
    void push_instance(DaedalusInstance* instance);

    void set_global_instance(std::string_view name, DaedalusInstance* instance);
    DaedalusInstance* global_instance(std::string_view name) const;
    DaedalusInstance* instance_of(uint32_t symbol) const;

    int32_t get_int(const DaedalusInstance& instance, std::string_view member, uint32_t index = 0) const;
    std::string get_string(const DaedalusInstance& instance, std::string_view member, uint32_t index = 0) const;
    float get_float(const DaedalusInstance& instance, std::string_view member, uint32_t index = 0) const;
    void set_int(DaedalusInstance& instance, std::string_view member, int32_t value, uint32_t index = 0) const;
    void set_float(DaedalusInstance& instance, std::string_view member, float value, uint32_t index = 0) const;
    void set_string(DaedalusInstance& instance, std::string_view member, std::string value, uint32_t index = 0) const;
    int32_t global_int(std::string_view name, uint32_t index = 0) const;
    const std::vector<int32_t>& symbol_words(uint32_t symbol) const { return words_[symbol]; }
    std::vector<int32_t>& symbol_words(uint32_t symbol) { return words_[symbol]; }
    bool set_global_int(std::string_view name, int32_t value, uint32_t index = 0);
    bool set_global_string(std::string_view name, std::string value, uint32_t index = 0);

    size_t instructions_executed() const { return executed_; }
    size_t loop_count() const { return loops_.size(); }
    size_t unclosed_loops() const;
    size_t goto_count() const { return gotos_.size(); }
    const std::unordered_map<std::string, size_t>& stubbed_calls() const { return stubbed_; }
    const std::string& last_error() const { return error_; }
    void clear_error() { error_.clear(); }
    size_t stack_underflows() const { return underflows_; }

private:
    struct Member {
        bool string = false;
        uint32_t base = 0;
    };

    struct ClassLayout {
        uint32_t words = 0;
        uint32_t strings = 0;
    };

    struct Frame {
        uint32_t return_pc = 0;
        DaedalusInstance* context = nullptr;
    };

    struct Loop {
        bool repeat = false;
        uint32_t condition = 0;
        uint32_t body = 0;
        uint32_t exit = 0;
        Value counter;
        int32_t limit = 0;
    };
    struct LoopMark {
        uint8_t kind = 0;
        uint32_t loop = 0;
    };

    void build_control_flow();
    bool loop_call(uint32_t at, uint32_t target, uint32_t& pc);
    bool loop_mark(uint32_t at, uint32_t symbol, uint32_t& pc);
    bool run(uint32_t address);
    void call_external(uint32_t symbol);
    void stub_external(uint32_t symbol);
    Value pop();
    Value raw_member(const DaedalusInstance& instance, int32_t symbol, uint32_t index) const;
    int32_t* word_ref(const Value& reference);
    std::string* string_ref(const Value& reference);
    uint32_t class_of(uint32_t symbol) const;
    void fail(std::string message);

    const DaedalusScript& script_;
    std::vector<std::vector<int32_t>> words_;
    std::vector<std::vector<std::string>> strings_;
    std::vector<DaedalusInstance*> instances_;
    std::vector<Member> members_;
    std::unordered_map<uint32_t, ClassLayout> layouts_;
    std::unordered_map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>> member_offsets_;
    std::unordered_map<uint64_t, int32_t> class_deltas_;
    const std::vector<std::pair<uint32_t, uint32_t>>& offsets_of(uint32_t class_symbol);
    int32_t stack_pos_member_ = -1;
    uint32_t* pc_ = nullptr;
    std::vector<std::unique_ptr<DaedalusInstance>> owned_;
    std::unordered_map<uint32_t, External> externals_;
    std::unordered_map<uint32_t, External> overrides_;
    std::unique_ptr<ScriptLibraries> libraries_;
    std::vector<Loop> loops_;
    std::unordered_map<uint32_t, uint32_t> loop_calls_;
    std::unordered_map<uint32_t, LoopMark> loop_marks_;
    std::unordered_map<uint32_t, uint32_t> gotos_;
    uint32_t while_address_ = UINT32_MAX;
    uint32_t repeat_address_ = UINT32_MAX;
    uint32_t label_address_ = UINT32_MAX;
    uint32_t goto_address_ = UINT32_MAX;
    int32_t end_symbol_ = -1;
    int32_t break_symbol_ = -1;
    int32_t continue_symbol_ = -1;
    std::unordered_map<std::string, size_t> stubbed_;
    std::vector<Value> stack_;
    std::vector<Frame> frames_;
    DaedalusInstance* current_ = nullptr;
    size_t executed_ = 0;
    size_t underflows_ = 0;
    std::string error_;
};

}
