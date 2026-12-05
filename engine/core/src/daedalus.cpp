#include "gp/daedalus.h"
#include "gp/script_libraries.h"

#include "gp/binary_reader.h"
#include "gp/vfs.h"

#include <bit>
#include <algorithm>
#include <cstring>

namespace gp {

namespace {

enum Opcode : uint8_t {
    kAdd = 0,
    kSub = 1,
    kMul = 2,
    kDiv = 3,
    kMod = 4,
    kBitOr = 5,
    kBitAnd = 6,
    kLess = 7,
    kGreater = 8,
    kMovInt = 9,
    kLogicOr = 11,
    kLogicAnd = 12,
    kShiftLeft = 13,
    kShiftRight = 14,
    kLessEqual = 15,
    kEqual = 16,
    kNotEqual = 17,
    kGreaterEqual = 18,
    kAddMov = 19,
    kSubMov = 20,
    kMulMov = 21,
    kDivMov = 22,
    kPlus = 30,
    kNegate = 31,
    kNot = 32,
    kComplement = 33,
    kNop = 45,
    kReturn = 60,
    kCall = 61,
    kCallExternal = 62,
    kPushInt = 64,
    kPushVar = 65,
    kPushInstance = 67,
    kMovString = 70,
    kMovStringRef = 71,
    kMovFunction = 72,
    kMovFloat = 73,
    kMovInstance = 74,
    kJump = 75,
    kJumpIfZero = 76,
    kSetInstance = 80,
    kPushArrayVar = 245,
};

constexpr size_t kMaxInstructions = 20'000'000;
constexpr size_t kMaxFrames = 2048;

std::string read_line(BinaryReader& r) {
    std::string out;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n') {
            return out;
        }
        out.push_back(c);
    }
    r.skip(1);
    return out;
}

int32_t scratch_word = 0;
std::string scratch_string;

}

bool DaedalusScript::load(std::span<const std::byte> data, std::string* error) {
    BinaryReader r(data);
    r.u8();
    const uint32_t count = r.u32();
    r.skip(size_t(count) * 4);
    if (!r.ok()) {
        if (error) *error = "script header is truncated";
        return false;
    }
    symbols.assign(count, DaedalusSymbol{});
    by_name_.clear();
    by_address_.clear();
    for (uint32_t i = 0; i < count; ++i) {
        DaedalusSymbol& s = symbols[i];
        if (r.u32() != 0) {
            s.name = read_line(r);
        }
        s.vary = r.u32();
        const uint32_t properties = r.u32();
        s.count = properties & 0xFFF;
        s.type = static_cast<DaedalusType>((properties >> 12) & 0xF);
        s.flags = static_cast<uint8_t>((properties >> 16) & 0x3F);
        r.skip(20);
        if (!(s.flags & kDaedalusClassVar)) {
            switch (s.type) {
                case DaedalusType::Float:
                case DaedalusType::Int:
                    s.words.resize(s.count);
                    for (int32_t& word : s.words) word = r.i32();
                    break;
                case DaedalusType::String:
                    s.strings.resize(s.count);
                    for (std::string& text : s.strings) text = read_line(r);
                    break;
                case DaedalusType::Class:
                    r.u32();
                    break;
                case DaedalusType::Function:
                case DaedalusType::Prototype:
                case DaedalusType::Instance:
                    s.address = r.u32();
                    break;
                default:
                    break;
            }
        }
        s.parent = r.i32();
        if (!r.ok()) {
            if (error) *error = "symbol " + std::to_string(i) + " is truncated";
            return false;
        }
        if (!s.name.empty()) {
            by_name_.emplace(s.name, i);
        }
        if ((s.type == DaedalusType::Function || s.type == DaedalusType::Prototype ||
             s.type == DaedalusType::Instance) &&
            !(s.flags & kDaedalusExternal)) {
            by_address_.emplace(s.address, i);
        }
    }
    const uint32_t size = r.u32();
    const auto bytes = r.bytes(size);
    if (!r.ok()) {
        if (error) *error = "bytecode is truncated";
        return false;
    }
    code.assign(reinterpret_cast<const uint8_t*>(bytes.data()), reinterpret_cast<const uint8_t*>(bytes.data()) + size);
    return true;
}

int32_t DaedalusScript::index_of(std::string_view name) const {
    const bool upper = std::none_of(name.begin(), name.end(), [](char c) { return c >= 'a' && c <= 'z'; });
    const auto it = upper ? by_name_.find(name) : by_name_.find(to_upper_ascii(name));
    return it == by_name_.end() ? -1 : static_cast<int32_t>(it->second);
}

int32_t DaedalusScript::function_at(uint32_t address) const {
    const auto it = by_address_.find(address);
    return it == by_address_.end() ? -1 : static_cast<int32_t>(it->second);
}

DaedalusVm::DaedalusVm(const DaedalusScript& script) : script_(script) {
    const size_t count = script.symbols.size();
    words_.resize(count);
    strings_.resize(count);
    instances_.assign(count, nullptr);
    members_.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (s.flags & kDaedalusClassVar) {
            continue;
        }
        words_[i] = s.words;
        strings_[i] = s.strings;
        const size_t slots = std::max<size_t>(1, s.count);
        if (s.type == DaedalusType::String) {
            if (strings_[i].size() < slots) strings_[i].resize(slots);
        } else if (words_[i].size() < slots) {
            words_[i].resize(slots);
        }
    }
    for (size_t i = 0; i < count; ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (!(s.flags & kDaedalusClassVar) || s.parent < 0) {
            continue;
        }
        ClassLayout& layout = layouts_[static_cast<uint32_t>(s.parent)];
        const uint32_t slots = std::max<uint32_t>(1, s.count);
        if (s.type == DaedalusType::String) {
            members_[i] = Member{true, layout.strings};
            layout.strings += slots;
        } else {
            members_[i] = Member{false, layout.words};
            layout.words += slots;
        }
    }
    stack_pos_member_ = script.index_of("MEMINT_STACKPOS.POSITION");
    build_control_flow();
    libraries_ = std::make_unique<ScriptLibraries>();
    libraries_->install(*this);
}

void DaedalusVm::build_control_flow() {
    auto function_address = [&](const char* name) {
        const int32_t index = script_.index_of(name);
        if (index < 0) return UINT32_MAX;
        const DaedalusSymbol& s = script_.symbols[size_t(index)];
        return s.type == DaedalusType::Function && !(s.flags & kDaedalusExternal) ? s.address : UINT32_MAX;
    };
    while_address_ = function_address("WHILE");
    repeat_address_ = function_address("REPEAT");
    label_address_ = function_address("MEM_LABEL");
    goto_address_ = function_address("MEM_GOTO");
    end_symbol_ = script_.index_of("END");
    break_symbol_ = script_.index_of("BREAK");
    continue_symbol_ = script_.index_of("CONTINUE");
    const bool loops = while_address_ != UINT32_MAX || repeat_address_ != UINT32_MAX;
    const bool labels = label_address_ != UINT32_MAX && goto_address_ != UINT32_MAX;
    if (!loops && !labels) return;

    std::unordered_map<uint32_t, const DaedalusSymbol*> functions;
    std::vector<uint32_t> starts;
    for (const DaedalusSymbol& s : script_.symbols) {
        if (s.type != DaedalusType::Function || (s.flags & kDaedalusExternal) || !(s.flags & kDaedalusConst)) continue;
        if (functions.emplace(s.address, &s).second) starts.push_back(s.address);
    }
    std::sort(starts.begin(), starts.end());
    const auto& code = script_.code;
    auto read_at = [&](uint32_t at) {
        uint32_t value = 0;
        if (at + 4 <= code.size()) std::memcpy(&value, &code[at], 4);
        return value;
    };
    struct Step {
        uint32_t at;
        int depth;
    };
    for (size_t f = 0; f < starts.size(); ++f) {
        const uint32_t begin = starts[f];
        const uint32_t end = f + 1 < starts.size() ? starts[f + 1] : uint32_t(code.size());
        std::vector<Step> steps;
        std::vector<uint32_t> open;
        std::unordered_map<int32_t, uint32_t> label_targets;
        std::vector<std::pair<uint32_t, int32_t>> pending_gotos;
        int depth = 0;
        uint32_t pc = begin;
        uint32_t last_push_int_at = UINT32_MAX;
        int32_t last_push_int = 0;
        while (pc < end) {
            const uint32_t at = pc;
            const uint8_t op = code[pc++];
            steps.push_back(Step{at, depth});
            if (op == kCall) {
                const uint32_t target = read_at(pc);
                pc += 4;
                if (loops && (target == while_address_ || target == repeat_address_)) {
                    Loop loop;
                    loop.repeat = target == repeat_address_;
                    loop.body = pc;
                    loop.condition = at;
                    if (!loop.repeat) {
                        for (size_t k = steps.size() - 1; k-- > 0;) {
                            if (steps[k].depth == depth - 1) {
                                while (k > 0 && steps[k - 1].depth == depth - 1 && code[steps[k - 1].at] == kSetInstance) --k;
                                loop.condition = steps[k].at;
                                break;
                            }
                        }
                    }
                    loop_calls_[at] = uint32_t(loops_.size());
                    open.push_back(uint32_t(loops_.size()));
                    loops_.push_back(std::move(loop));
                    depth -= loop.repeat ? 2 : 1;
                } else if (labels && target == label_address_ && last_push_int_at + 5 == at) {
                    label_targets[last_push_int] = pc;
                    depth -= 1;
                } else if (labels && target == goto_address_ && last_push_int_at + 5 == at) {
                    pending_gotos.emplace_back(at, last_push_int);
                    depth -= 1;
                } else if (const auto it = functions.find(target); it != functions.end()) {
                    depth += -int(it->second->count) + ((it->second->flags & kDaedalusReturn) ? 1 : 0);
                }
            } else if (op == kCallExternal) {
                const uint32_t symbol = read_at(pc);
                pc += 4;
                if (symbol < script_.symbols.size()) {
                    const DaedalusSymbol& s = script_.symbols[symbol];
                    depth += -int(s.count) + ((s.flags & kDaedalusReturn) ? 1 : 0);
                }
            } else if (op == kPushInt) {
                last_push_int_at = at;
                last_push_int = int32_t(read_at(pc));
                pc += 4;
                depth += 1;
            } else if (op == kPushVar) {
                const int32_t symbol = int32_t(read_at(pc));
                pc += 4;
                if (loops && !open.empty() && symbol >= 0 &&
                    (symbol == end_symbol_ || symbol == break_symbol_ || symbol == continue_symbol_)) {
                    const uint8_t kind = symbol == end_symbol_ ? 0 : symbol == break_symbol_ ? 1 : 2;
                    loop_marks_[at] = LoopMark{kind, open.back()};
                    if (kind == 0) {
                        loops_[open.back()].exit = pc;
                        open.pop_back();
                    }
                } else {
                    depth += 1;
                }
            } else if (op == kPushInstance) {
                pc += 4;
                depth += 1;
            } else if (op == kPushArrayVar) {
                pc += 5;
                depth += 1;
            } else if (op == kJump || op == kSetInstance) {
                pc += 4;
            } else if (op == kJumpIfZero) {
                pc += 4;
                depth -= 1;
            } else if (op <= kGreater || (op >= kLogicOr && op <= kGreaterEqual)) {
                depth -= 1;
            } else if (op == kMovInt || (op >= kAddMov && op <= kDivMov) || (op >= kMovString && op <= kMovInstance)) {
                depth -= 2;
            }
        }
        for (const uint32_t unclosed : open) loops_[unclosed].exit = loops_[unclosed].body;
        for (const auto& [at, label] : pending_gotos) {
            if (const auto target = label_targets.find(label); target != label_targets.end()) gotos_[at] = target->second;
        }
    }
}

size_t DaedalusVm::unclosed_loops() const {
    return size_t(std::count_if(loops_.begin(), loops_.end(), [](const Loop& loop) { return loop.exit == loop.body; }));
}

bool DaedalusVm::loop_call(uint32_t at, uint32_t target, uint32_t& pc) {
    if (target == label_address_) {
        pop_int();
        return true;
    }
    if (target == goto_address_) {
        pop_int();
        if (const auto it = gotos_.find(at); it != gotos_.end()) pc = it->second;
        return true;
    }
    const auto it = loop_calls_.find(at);
    if (it == loop_calls_.end()) return false;
    Loop& loop = loops_[it->second];
    if (loop.repeat) {
        loop.limit = pop_int();
        loop.counter = pop();
        *word_ref(loop.counter) = 0;
        if (loop.limit <= 0) pc = loop.exit;
    } else if (pop_int() == 0) {
        pc = loop.exit;
    }
    return true;
}

bool DaedalusVm::loop_mark(uint32_t at, uint32_t symbol, uint32_t& pc) {
    if (symbol != uint32_t(end_symbol_) && symbol != uint32_t(break_symbol_) && symbol != uint32_t(continue_symbol_)) {
        return false;
    }
    const auto it = loop_marks_.find(at);
    if (it == loop_marks_.end()) return false;
    Loop& loop = loops_[it->second.loop];
    if (it->second.kind == 1) {
        pc = loop.exit;
        return true;
    }
    if (!loop.repeat) {
        pc = loop.condition;
        return true;
    }
    int32_t* counter = word_ref(loop.counter);
    *counter += 1;
    pc = *counter < loop.limit ? loop.body : loop.exit;
    return true;
}

DaedalusVm::~DaedalusVm() = default;

void DaedalusVm::register_external(std::string_view name, External handler) {
    const int32_t index = script_.index_of(name);
    if (index >= 0) {
        externals_[static_cast<uint32_t>(index)] = std::move(handler);
    }
}

bool DaedalusVm::override_function(std::string_view name, External handler) {
    const int32_t index = script_.index_of(name);
    if (index < 0) return false;
    const DaedalusSymbol& s = script_.symbols[static_cast<uint32_t>(index)];
    if (s.type != DaedalusType::Function || (s.flags & kDaedalusExternal)) return false;
    overrides_[s.address] = std::move(handler);
    return true;
}

bool DaedalusVm::call(std::string_view function) {
    const int32_t index = script_.index_of(function);
    if (index < 0) {
        fail("unknown function " + std::string(function));
        return false;
    }
    return call(static_cast<uint32_t>(index));
}

bool DaedalusVm::call(uint32_t function_symbol) {
    if (function_symbol >= script_.symbols.size()) {
        return false;
    }
    const DaedalusSymbol& s = script_.symbols[function_symbol];
    if (s.flags & kDaedalusExternal) {
        call_external(function_symbol);
        return true;
    }
    if (const auto it = overrides_.find(s.address); it != overrides_.end()) {
        it->second(*this);
        return error_.empty();
    }
    return run(s.address);
}

bool DaedalusVm::call_original(uint32_t function_symbol) {
    if (function_symbol >= script_.symbols.size()) return false;
    const DaedalusSymbol& s = script_.symbols[function_symbol];
    if (s.type != DaedalusType::Function || (s.flags & kDaedalusExternal)) return false;
    return run(s.address);
}

uint32_t DaedalusVm::class_of(uint32_t symbol) const {
    int32_t parent = script_.symbols[symbol].parent;
    while (parent >= 0 && script_.symbols[parent].type == DaedalusType::Prototype) {
        parent = script_.symbols[parent].parent;
    }
    return parent < 0 ? 0 : static_cast<uint32_t>(parent);
}

DaedalusInstance* DaedalusVm::create_instance(uint32_t class_symbol) {
    if (class_symbol >= script_.symbols.size() || script_.symbols[class_symbol].type != DaedalusType::Class) return nullptr;
    auto instance = std::make_unique<DaedalusInstance>();
    instance->class_symbol = class_symbol;
    const auto layout = layouts_.find(class_symbol);
    if (layout != layouts_.end()) {
        instance->words.assign(layout->second.words, 0);
        instance->strings.assign(layout->second.strings, std::string());
    }
    DaedalusInstance* raw = instance.get();
    owned_.push_back(std::move(instance));
    return raw;
}

DaedalusInstance* DaedalusVm::init_instance(uint32_t instance_symbol, void* user,
                                           const std::function<void(DaedalusInstance&)>& prepare) {
    if (instance_symbol >= script_.symbols.size() ||
        script_.symbols[instance_symbol].type != DaedalusType::Instance) {
        return nullptr;
    }
    auto instance = std::make_unique<DaedalusInstance>();
    instance->symbol = instance_symbol;
    instance->class_symbol = class_of(instance_symbol);
    instance->user = user;
    const auto layout = layouts_.find(instance->class_symbol);
    if (layout != layouts_.end()) {
        instance->words.assign(layout->second.words, 0);
        instance->strings.assign(layout->second.strings, std::string());
    }
    if (prepare) prepare(*instance);
    DaedalusInstance* raw = instance.get();
    owned_.push_back(std::move(instance));
    instances_[instance_symbol] = raw;

    const int32_t self = script_.index_of("SELF");
    DaedalusInstance* previous_self = self >= 0 ? instances_[self] : nullptr;
    if (self >= 0) instances_[self] = raw;
    DaedalusInstance* previous = current_;
    current_ = raw;

    const DaedalusSymbol& s = script_.symbols[instance_symbol];
    if (s.parent >= 0 && script_.symbols[s.parent].type == DaedalusType::Prototype) {
        run(script_.symbols[s.parent].address);
        current_ = raw;
    }
    run(s.address);

    current_ = previous;
    if (self >= 0) instances_[self] = previous_self;
    return raw;
}

DaedalusInstance* DaedalusVm::create_raw_instance() {
    auto instance = std::make_unique<DaedalusInstance>();
    instance->raw = true;
    DaedalusInstance* raw = instance.get();
    owned_.push_back(std::move(instance));
    return raw;
}

bool DaedalusVm::construct_instance(uint32_t instance_symbol, DaedalusInstance* instance) {
    if (instance_symbol >= script_.symbols.size() || script_.symbols[instance_symbol].type != DaedalusType::Instance) {
        return false;
    }
    instances_[instance_symbol] = instance;
    if (instance) {
        if (!instance->symbol) instance->symbol = instance_symbol;
        if (!instance->class_symbol) instance->class_symbol = class_of(instance_symbol);
    }
    DaedalusInstance* previous = current_;
    current_ = instance;
    const DaedalusSymbol& s = script_.symbols[instance_symbol];
    if (s.parent >= 0 && script_.symbols[s.parent].type == DaedalusType::Prototype) {
        run(script_.symbols[s.parent].address);
        current_ = instance;
    }
    run(s.address);
    current_ = previous;
    return true;
}

DaedalusVm::Value DaedalusVm::pop_value() { return pop(); }

void DaedalusVm::push_value(Value value) { stack_.push_back(std::move(value)); }

uint32_t DaedalusVm::class_size(uint32_t class_symbol) const {
    if (class_symbol >= script_.symbols.size() || script_.symbols[class_symbol].type != DaedalusType::Class) return 0;
    return script_.symbols[class_symbol].vary;
}

const std::vector<std::pair<uint32_t, uint32_t>>& DaedalusVm::offsets_of(uint32_t class_symbol) {
    auto found = member_offsets_.find(class_symbol);
    if (found != member_offsets_.end()) return found->second;
    std::vector<std::pair<uint32_t, uint32_t>> offsets;
    for (uint32_t i = 0; i < script_.symbols.size(); ++i) {
        const DaedalusSymbol& s = script_.symbols[i];
        if ((s.flags & kDaedalusClassVar) && s.parent == int32_t(class_symbol)) offsets.emplace_back(s.vary, i);
    }
    std::sort(offsets.begin(), offsets.end());
    return member_offsets_.emplace(class_symbol, std::move(offsets)).first->second;
}

int32_t* DaedalusVm::member_word_at(DaedalusInstance& instance, uint32_t byte_offset) {
    if (instance.raw) {
        if (!instance.memory) return nullptr;
        const size_t slot = (size_t(instance.memory_offset) + byte_offset) / 4;
        return slot < instance.memory->words.size() ? &instance.memory->words[slot] : nullptr;
    }
    const auto& offsets = offsets_of(instance.class_symbol);
    auto it = std::upper_bound(offsets.begin(), offsets.end(), std::make_pair(byte_offset, UINT32_MAX));
    if (it == offsets.begin()) return nullptr;
    --it;
    const DaedalusSymbol& s = script_.symbols[it->second];
    if (s.type == DaedalusType::String) return nullptr;
    const uint32_t index = (byte_offset - it->first) / 4;
    if (index >= std::max<uint32_t>(1, s.count)) return nullptr;
    const Member& member = members_[it->second];
    return member.base + index < instance.words.size() ? &instance.words[member.base + index] : nullptr;
}

int32_t DaedalusVm::class_delta(int32_t foreign_class, uint32_t own_class) {
    if (foreign_class < 0) return 0;
    const uint64_t key = (uint64_t(uint32_t(foreign_class)) << 32) | own_class;
    if (const auto found = class_deltas_.find(key); found != class_deltas_.end()) return found->second;
    int32_t delta = 0;
    const std::string& foreign_name = script_.symbols[size_t(foreign_class)].name;
    const std::string& own_name = script_.symbols[own_class].name;
    for (const auto& [offset, member] : offsets_of(own_class)) {
        const std::string& name = script_.symbols[member].name;
        if (name.size() <= own_name.size() + 1) continue;
        const int32_t match = script_.index_of(foreign_name + name.substr(own_name.size()));
        if (match < 0 || script_.symbols[size_t(match)].parent != foreign_class) continue;
        delta = int32_t(script_.symbols[size_t(match)].vary) - int32_t(offset);
        break;
    }
    class_deltas_.emplace(key, delta);
    return delta;
}

int32_t* DaedalusVm::foreign_word(DaedalusInstance& instance, int32_t foreign_class, uint32_t byte_offset) {
    const int32_t delta = instance.raw ? 0 : class_delta(foreign_class, instance.class_symbol);
    if (int32_t(byte_offset) >= delta) {
        if (int32_t* own = member_word_at(instance, uint32_t(int32_t(byte_offset) - delta))) return own;
    }
    if (!instance.foreign_words) instance.foreign_words = std::make_unique<std::unordered_map<uint32_t, int32_t>>();
    return &(*instance.foreign_words)[byte_offset];
}

std::string* DaedalusVm::foreign_string(DaedalusInstance& instance, int32_t foreign_class, uint32_t byte_offset) {
    const int32_t delta = instance.raw ? 0 : class_delta(foreign_class, instance.class_symbol);
    if (int32_t(byte_offset) >= delta) {
        if (std::string* own = member_string_at(instance, uint32_t(int32_t(byte_offset) - delta))) return own;
    }
    if (!instance.foreign_strings) instance.foreign_strings = std::make_unique<std::unordered_map<uint32_t, std::string>>();
    return &(*instance.foreign_strings)[byte_offset];
}

std::string* DaedalusVm::member_string_at(DaedalusInstance& instance, uint32_t byte_offset) {
    if (instance.raw) {
        if (!instance.memory) return nullptr;
        const size_t slot = (size_t(instance.memory_offset) + byte_offset) / 4;
        DaedalusMemory& memory = *instance.memory;
        if (slot >= memory.words.size()) return nullptr;
        if (memory.strings.size() < memory.words.size()) memory.strings.resize(memory.words.size());
        return &memory.strings[slot];
    }
    const auto& offsets = offsets_of(instance.class_symbol);
    auto it = std::upper_bound(offsets.begin(), offsets.end(), std::make_pair(byte_offset, UINT32_MAX));
    if (it == offsets.begin()) return nullptr;
    --it;
    const DaedalusSymbol& s = script_.symbols[it->second];
    if (s.type != DaedalusType::String || (byte_offset - it->first) % 20 != 0) return nullptr;
    const uint32_t index = (byte_offset - it->first) / 20;
    if (index >= std::max<uint32_t>(1, s.count)) return nullptr;
    const Member& member = members_[it->second];
    return member.base + index < instance.strings.size() ? &instance.strings[member.base + index] : nullptr;
}

void DaedalusVm::fail(std::string message) {
    if (error_.empty()) {
        error_ = std::move(message);
    }
}

DaedalusVm::Value DaedalusVm::pop() {
    if (stack_.empty()) {
        ++underflows_;
        return Value{};
    }
    Value v = std::move(stack_.back());
    stack_.pop_back();
    return v;
}

int32_t* DaedalusVm::word_ref(const Value& reference) {
    if (reference.symbol >= script_.symbols.size()) {
        return &scratch_word;
    }
    const DaedalusSymbol& s = script_.symbols[reference.symbol];
    if (s.flags & kDaedalusClassVar) {
        DaedalusInstance* context = reference.context ? reference.context : current_;
        if (context && context->raw) {
            if (!context->memory) return &scratch_word;
            const size_t slot = (size_t(context->memory_offset) + s.vary) / 4 + reference.index;
            return slot < context->memory->words.size() ? &context->memory->words[slot] : &scratch_word;
        }
        if (context && s.parent != int32_t(context->class_symbol) && s.parent >= 0) {
            return foreign_word(*context, s.parent, s.vary + 4 * reference.index);
        }
        const Member& member = members_[reference.symbol];
        if (!context || member.string || member.base + reference.index >= context->words.size()) {
            return &scratch_word;
        }
        return &context->words[member.base + reference.index];
    }
    auto& words = words_[reference.symbol];
    if (reference.index >= words.size()) {
        return &scratch_word;
    }
    return &words[reference.index];
}

std::string* DaedalusVm::string_ref(const Value& reference) {
    if (reference.symbol >= script_.symbols.size()) {
        return &scratch_string;
    }
    const DaedalusSymbol& s = script_.symbols[reference.symbol];
    if (s.flags & kDaedalusClassVar) {
        DaedalusInstance* context = reference.context ? reference.context : current_;
        if (context && context->raw) {
            if (!context->memory) return &scratch_string;
            const size_t slot = (size_t(context->memory_offset) + s.vary + 20 * size_t(reference.index)) / 4;
            DaedalusMemory& memory = *context->memory;
            if (slot >= memory.words.size()) return &scratch_string;
            if (memory.strings.size() < memory.words.size()) memory.strings.resize(memory.words.size());
            return &memory.strings[slot];
        }
        if (context && s.parent != int32_t(context->class_symbol) && s.parent >= 0) {
            return foreign_string(*context, s.parent, s.vary + 20 * reference.index);
        }
        const Member& member = members_[reference.symbol];
        if (!context || !member.string || member.base + reference.index >= context->strings.size()) {
            return &scratch_string;
        }
        return &context->strings[member.base + reference.index];
    }
    auto& strings = strings_[reference.symbol];
    if (reference.index >= strings.size()) {
        return &scratch_string;
    }
    return &strings[reference.index];
}

int32_t DaedalusVm::pop_int() {
    const Value v = pop();
    switch (v.kind) {
        case Value::Kind::Int: return v.number;
        case Value::Kind::Reference:
            if (int32_t(v.symbol) == stack_pos_member_ && pc_) return int32_t(*pc_);
            return *word_ref(v);
        case Value::Kind::Instance: return v.context ? static_cast<int32_t>(v.context->symbol) : -1;
        default: return 0;
    }
}

float DaedalusVm::pop_float() { return std::bit_cast<float>(pop_int()); }

std::string DaedalusVm::pop_string() {
    Value v = pop();
    if (v.kind == Value::Kind::String) return std::move(v.text);
    if (v.kind == Value::Kind::Reference) return *string_ref(v);
    return {};
}

DaedalusInstance* DaedalusVm::pop_instance() {
    const Value v = pop();
    switch (v.kind) {
        case Value::Kind::Instance: return v.context;
        case Value::Kind::Reference: return v.symbol < instances_.size() ? instances_[v.symbol] : nullptr;
        case Value::Kind::Int:
            return v.number >= 0 && static_cast<size_t>(v.number) < instances_.size() ? instances_[v.number] : nullptr;
        default: return nullptr;
    }
}

void DaedalusVm::push_int(int32_t value) {
    Value v;
    v.number = value;
    stack_.push_back(std::move(v));
}

void DaedalusVm::push_float(float value) { push_int(std::bit_cast<int32_t>(value)); }

void DaedalusVm::push_string(std::string value) {
    Value v;
    v.kind = Value::Kind::String;
    v.text = std::move(value);
    stack_.push_back(std::move(v));
}

void DaedalusVm::push_instance(DaedalusInstance* instance) {
    Value v;
    v.kind = Value::Kind::Instance;
    v.context = instance;
    stack_.push_back(std::move(v));
}

void DaedalusVm::set_global_instance(std::string_view name, DaedalusInstance* instance) {
    const int32_t index = script_.index_of(name);
    if (index >= 0) instances_[index] = instance;
}

DaedalusInstance* DaedalusVm::global_instance(std::string_view name) const {
    const int32_t index = script_.index_of(name);
    return index >= 0 ? instances_[index] : nullptr;
}

DaedalusInstance* DaedalusVm::instance_of(uint32_t symbol) const {
    return symbol < instances_.size() ? instances_[symbol] : nullptr;
}

int32_t DaedalusVm::global_int(std::string_view name, uint32_t index) const {
    const int32_t symbol = script_.index_of(name);
    if (symbol < 0 || (script_.symbols[symbol].flags & kDaedalusClassVar)) return 0;
    const auto& words = words_[static_cast<size_t>(symbol)];
    return index < words.size() ? words[index] : 0;
}

bool DaedalusVm::set_global_int(std::string_view name, int32_t value, uint32_t index) {
    const int32_t symbol = script_.index_of(name);
    if (symbol < 0 || (script_.symbols[symbol].flags & kDaedalusClassVar)) return false;
    auto& words = words_[static_cast<size_t>(symbol)];
    if (index >= words.size()) return false;
    words[index] = value;
    return true;
}

bool DaedalusVm::set_global_string(std::string_view name, std::string value, uint32_t index) {
    const int32_t symbol = script_.index_of(name);
    if (symbol < 0 || (script_.symbols[symbol].flags & kDaedalusClassVar)) return false;
    auto& strings = strings_[static_cast<size_t>(symbol)];
    if (index >= strings.size()) return false;
    strings[index] = std::move(value);
    return true;
}

DaedalusVm::Value DaedalusVm::raw_member(const DaedalusInstance& instance, int32_t symbol, uint32_t index) const {
    Value v;
    v.kind = Value::Kind::Reference;
    v.symbol = (script_.symbols[size_t(symbol)].flags & kDaedalusClassVar) ? uint32_t(symbol) : UINT32_MAX;
    v.index = index;
    v.context = const_cast<DaedalusInstance*>(&instance);
    return v;
}

int32_t DaedalusVm::get_int(const DaedalusInstance& instance, std::string_view member, uint32_t index) const {
    const int32_t symbol = script_.index_of(member);
    if (symbol < 0) return 0;
    if (instance.raw) return *const_cast<DaedalusVm*>(this)->word_ref(raw_member(instance, symbol, index));
    const Member& m = members_[symbol];
    if (m.string || m.base + index >= instance.words.size()) return 0;
    return instance.words[m.base + index];
}

void DaedalusVm::set_int(DaedalusInstance& instance, std::string_view member, int32_t value, uint32_t index) const {
    const int32_t symbol = script_.index_of(member);
    if (symbol < 0) return;
    if (instance.raw) {
        *const_cast<DaedalusVm*>(this)->word_ref(raw_member(instance, symbol, index)) = value;
        return;
    }
    const Member& m = members_[symbol];
    if (m.string || m.base + index >= instance.words.size()) return;
    instance.words[m.base + index] = value;
}

void DaedalusVm::set_float(DaedalusInstance& instance, std::string_view member, float value, uint32_t index) const {
    int32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    set_int(instance, member, bits, index);
}

void DaedalusVm::set_string(DaedalusInstance& instance, std::string_view member, std::string value,
                            uint32_t index) const {
    const int32_t symbol = script_.index_of(member);
    if (symbol < 0) return;
    if (instance.raw) {
        *const_cast<DaedalusVm*>(this)->string_ref(raw_member(instance, symbol, index)) = std::move(value);
        return;
    }
    const Member& m = members_[symbol];
    if (!m.string || m.base + index >= instance.strings.size()) return;
    instance.strings[m.base + index] = std::move(value);
}

float DaedalusVm::get_float(const DaedalusInstance& instance, std::string_view member, uint32_t index) const {
    return std::bit_cast<float>(get_int(instance, member, index));
}

std::string DaedalusVm::get_string(const DaedalusInstance& instance, std::string_view member, uint32_t index) const {
    const int32_t symbol = script_.index_of(member);
    if (symbol < 0) return {};
    if (instance.raw) return *const_cast<DaedalusVm*>(this)->string_ref(raw_member(instance, symbol, index));
    const Member& m = members_[symbol];
    if (!m.string || m.base + index >= instance.strings.size()) return {};
    return instance.strings[m.base + index];
}

DaedalusVm::External DaedalusVm::external(std::string_view name) const {
    const int32_t index = script_.index_of(name);
    if (index < 0) return {};
    const auto it = externals_.find(static_cast<uint32_t>(index));
    return it == externals_.end() ? External{} : it->second;
}

void DaedalusVm::call_external(uint32_t symbol) {
    const auto it = externals_.find(symbol);
    if (it != externals_.end()) {
        it->second(*this);
        return;
    }
    stub_external(symbol);
}

void DaedalusVm::stub_external(uint32_t symbol) {
    const DaedalusSymbol& s = script_.symbols[symbol];
    ++stubbed_[s.name];
    for (uint32_t k = s.count; k >= 1; --k) {
        pop();
    }
    if (s.flags & kDaedalusReturn) {
        switch (static_cast<DaedalusType>(s.vary)) {
            case DaedalusType::String: push_string({}); break;
            case DaedalusType::Instance: push_instance(nullptr); break;
            default: push_int(0); break;
        }
    }
}

bool DaedalusVm::run(uint32_t address) {
    const auto& code = script_.code;
    const size_t base_depth = frames_.size();
    if (base_depth >= kMaxFrames) {
        fail("call stack overflow");
        return false;
    }
    frames_.push_back(Frame{UINT32_MAX, current_});
    uint32_t pc = address;
    size_t budget = kMaxInstructions;
    struct PcScope {
        uint32_t*& slot;
        uint32_t* previous;
        PcScope(uint32_t*& s, uint32_t* pc) : slot(s), previous(s) { slot = pc; }
        ~PcScope() { slot = previous; }
    } pc_scope(pc_, &pc);

    auto read_u32 = [&]() {
        uint32_t value = 0;
        if (pc + 4 <= code.size()) std::memcpy(&value, &code[pc], 4);
        pc += 4;
        return value;
    };
    auto binary = [&](auto op) {
        const int32_t a = pop_int();
        const int32_t b = pop_int();
        push_int(op(a, b));
    };
    auto compound = [&](auto op) {
        const Value target = pop();
        const int32_t value = pop_int();
        int32_t* word = word_ref(target);
        *word = op(*word, value);
    };

    while (true) {
        if (pc >= code.size() || --budget == 0 || !error_.empty()) {
            fail(pc >= code.size() ? "program counter out of range" : "instruction budget exceeded at " + std::to_string(pc));
            frames_.resize(base_depth);
            return false;
        }
        ++executed_;
        const uint32_t at = pc;
        const uint8_t op = code[pc++];
        switch (op) {
            case kAdd: binary([](int32_t a, int32_t b) { return a + b; }); break;
            case kSub: binary([](int32_t a, int32_t b) { return a - b; }); break;
            case kMul: binary([](int32_t a, int32_t b) { return a * b; }); break;
            case kDiv: binary([](int32_t a, int32_t b) { return b == 0 ? 0 : a / b; }); break;
            case kMod: binary([](int32_t a, int32_t b) { return b == 0 ? 0 : a % b; }); break;
            case kBitOr: binary([](int32_t a, int32_t b) { return a | b; }); break;
            case kBitAnd: binary([](int32_t a, int32_t b) { return a & b; }); break;
            case kLess: binary([](int32_t a, int32_t b) { return int32_t(a < b); }); break;
            case kGreater: binary([](int32_t a, int32_t b) { return int32_t(a > b); }); break;
            case kLogicOr: binary([](int32_t a, int32_t b) { return int32_t(a || b); }); break;
            case kLogicAnd: binary([](int32_t a, int32_t b) { return int32_t(a && b); }); break;
            case kShiftLeft: binary([](int32_t a, int32_t b) { return int32_t(uint32_t(a) << (b & 31)); }); break;
            case kShiftRight: binary([](int32_t a, int32_t b) { return a >> (b & 31); }); break;
            case kLessEqual: binary([](int32_t a, int32_t b) { return int32_t(a <= b); }); break;
            case kEqual: binary([](int32_t a, int32_t b) { return int32_t(a == b); }); break;
            case kNotEqual: binary([](int32_t a, int32_t b) { return int32_t(a != b); }); break;
            case kGreaterEqual: binary([](int32_t a, int32_t b) { return int32_t(a >= b); }); break;
            case kAddMov: compound([](int32_t a, int32_t b) { return a + b; }); break;
            case kSubMov: compound([](int32_t a, int32_t b) { return a - b; }); break;
            case kMulMov: compound([](int32_t a, int32_t b) { return a * b; }); break;
            case kDivMov: compound([](int32_t a, int32_t b) { return b == 0 ? 0 : a / b; }); break;
            case kPlus: push_int(pop_int()); break;
            case kNegate: push_int(-pop_int()); break;
            case kNot: push_int(int32_t(pop_int() == 0)); break;
            case kComplement: push_int(~pop_int()); break;
            case kNop: break;
            case kMovInt:
            case kMovFunction:
            case kMovFloat: {
                const Value target = pop();
                const DaedalusSymbol& s = script_.symbols[std::min<size_t>(target.symbol, script_.symbols.size() - 1)];
                if (s.type == DaedalusType::Instance && !(s.flags & kDaedalusClassVar)) {
                    instances_[target.symbol] = pop_instance();
                    break;
                }
                const int32_t value = pop_int();
                if (int32_t(target.symbol) == stack_pos_member_ && pc_) {
                    *pc_ = uint32_t(value);
                    break;
                }
                *word_ref(target) = value;
                break;
            }
            case kMovString:
            case kMovStringRef: {
                const Value target = pop();
                std::string value = pop_string();
                *string_ref(target) = std::move(value);
                break;
            }
            case kMovInstance: {
                Value target = pop();
                DaedalusInstance* value = pop_instance();
                if (target.symbol >= script_.symbols.size()) break;
                const DaedalusSymbol& s = script_.symbols[target.symbol];
                if (s.type == DaedalusType::Instance && !(s.flags & kDaedalusClassVar)) {
                    instances_[target.symbol] = value;
                } else {
                    target.kind = Value::Kind::Reference;
                    *word_ref(target) = value ? static_cast<int32_t>(value->symbol) : -1;
                }
                break;
            }
            case kReturn: {
                const Frame frame = frames_.back();
                frames_.pop_back();
                current_ = frame.context;
                if (frames_.size() == base_depth) {
                    return true;
                }
                pc = frame.return_pc;
                break;
            }
            case kCall: {
                const uint32_t target = read_u32();
                if ((target == while_address_ || target == repeat_address_ || target == label_address_ ||
                     target == goto_address_) &&
                    loop_call(at, target, pc)) {
                    break;
                }
                if (const auto it = overrides_.find(target); it != overrides_.end()) {
                    it->second(*this);
                    break;
                }
                if (frames_.size() >= kMaxFrames) {
                    fail("call stack overflow");
                    break;
                }
                frames_.push_back(Frame{pc, current_});
                pc = target;
                break;
            }
            case kCallExternal: {
                const uint32_t symbol = read_u32();
                if (symbol < script_.symbols.size()) call_external(symbol);
                break;
            }
            case kPushInt: push_int(static_cast<int32_t>(read_u32())); break;
            case kPushVar: {
                Value v;
                v.kind = Value::Kind::Reference;
                v.symbol = read_u32();
                if (!loop_marks_.empty() && loop_mark(at, v.symbol, pc)) break;
                v.context = current_;
                stack_.push_back(std::move(v));
                break;
            }
            case kPushArrayVar: {
                Value v;
                v.kind = Value::Kind::Reference;
                v.symbol = read_u32();
                v.index = pc < code.size() ? code[pc] : 0;
                ++pc;
                v.context = current_;
                stack_.push_back(std::move(v));
                break;
            }
            case kPushInstance: {
                Value v;
                v.kind = Value::Kind::Instance;
                v.symbol = read_u32();
                v.context = v.symbol < instances_.size() ? instances_[v.symbol] : nullptr;
                stack_.push_back(std::move(v));
                break;
            }
            case kSetInstance: {
                const uint32_t symbol = read_u32();
                current_ = symbol < instances_.size() ? instances_[symbol] : nullptr;
                break;
            }
            case kJump: pc = read_u32(); break;
            case kJumpIfZero: {
                const uint32_t target = read_u32();
                if (pop_int() == 0) pc = target;
                break;
            }
            default:
                fail("unknown opcode " + std::to_string(op));
                break;
        }
    }
}

}
