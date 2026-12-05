#include "gp/script_libraries.h"

#include "gp/daedalus.h"
#include "gp/ikarus_memory.h"
#include "gp/script_screen.h"
#include "gp/sky.h"
#include "gp/vfs.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gp {

namespace {

constexpr const char* kFramePrefix = "LEGO.FF:";
constexpr int32_t kVobHandleBase = 0x10000000;
constexpr uint32_t kKeyEventTable = 0x8D1678;
constexpr int32_t kKeyEventCount = 0x220;
constexpr uint32_t kGothic2CodeStart = 0x401000;
constexpr int32_t kGothic2CodeStartWord = 504628679;
constexpr int32_t kProcBase = 0x7E000000;
constexpr int32_t kLibraryHandle = 0x7D000000;

bool vob_handle(int32_t value) { return value >= kVobHandleBase && value < 0x20000000; }

std::string upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return text;
}

uint32_t resolve_function(const DaedalusVm& vm, int32_t value) {
    const DaedalusScript& script = vm.script();
    for (int guard = 0; guard < 8; ++guard) {
        if (value <= 0 || static_cast<size_t>(value) >= script.symbols.size()) return 0;
        const DaedalusSymbol& s = script.symbols[static_cast<size_t>(value)];
        if (s.type != DaedalusType::Function) return 0;
        if (s.flags & (kDaedalusConst | kDaedalusExternal)) return static_cast<uint32_t>(value);
        const auto& words = vm.symbol_words(static_cast<uint32_t>(value));
        if (words.empty()) return 0;
        value = words[0];
    }
    return 0;
}

}

ScriptLibraries::ScriptLibraries() = default;

ScriptLibraries::~ScriptLibraries() = default;

void ScriptLibraries::set_vfs(std::shared_ptr<const Vfs> vfs) {
    if (screen_) screen_->set_vfs(std::move(vfs));
}

void ScriptLibraries::register_native(const std::string& name, NativeFunction function) {
    natives_[upper(name)] = std::move(function);
}

int32_t ScriptLibraries::proc_address(const std::string& name) {
    const std::string key = upper(name);
    for (size_t i = 0; i < proc_names_.size(); ++i) {
        if (proc_names_[i] == key) return kProcBase + int32_t(i);
    }
    proc_names_.push_back(key);
    return kProcBase + int32_t(proc_names_.size() - 1);
}

void ScriptLibraries::dispatch(int32_t address, int32_t self) {
    NativeCall call;
    call.ints.assign(call_ints_.rbegin(), call_ints_.rend());
    call.strings.assign(call_strings_.rbegin(), call_strings_.rend());
    call.self = self;
    call_ints_.clear();
    call_strings_.clear();
    call_result_ = 0;
    std::string name;
    if (address >= kProcBase && size_t(address - kProcBase) < proc_names_.size()) {
        name = proc_names_[size_t(address - kProcBase)];
    } else {
        char text[16];
        std::snprintf(text, sizeof(text), "0x%08X", uint32_t(address));
        name = text;
    }
    name = upper(name);
    const auto found = natives_.find(name);
    ++native_calls_[found == natives_.end() ? "?" + name : name];
    if (found != natives_.end()) call_result_ = found->second(call);
    if (call_put_result_ > 0 && memory_) memory_->write_int(uint32_t(call_put_result_), call_result_);
    call_put_result_ = 0;
}

void ScriptLibraries::install_calls(DaedalusVm& vm) {
    auto as_float = [](int32_t bits) { return std::bit_cast<float>(bits); };
    auto as_bits = [](float value) { return std::bit_cast<int32_t>(value); };
    auto arg = [](const NativeCall& call, size_t k) { return k < call.ints.size() ? call.ints[k] : 0; };
    register_native("0X00505280", [](const NativeCall&) {
        static const auto start = std::chrono::steady_clock::now();
        return int32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    });
    register_native("0X005FAAC0", [=, this](const NativeCall& call) {
        const float angle = as_float(arg(call, 0));
        if (memory_) {
            if (const int32_t sine = arg(call, 1)) memory_->write_int(uint32_t(sine), as_bits(std::sin(angle)));
            if (const int32_t cosine = arg(call, 2)) memory_->write_int(uint32_t(cosine), as_bits(std::cos(angle)));
        }
        return 0;
    });
    register_native("0X007BF606", [=](const NativeCall& call) { return as_bits(std::sin(as_float(arg(call, 0)))); });
    register_native("0X007BF592", [=](const NativeCall& call) { return as_bits(std::acos(as_float(arg(call, 0)))); });
    register_native("0X007BF59C", [=](const NativeCall& call) {
        return as_bits(std::atan2(as_float(arg(call, 0)), as_float(arg(call, 1))));
    });
    vm.override_function("LOADLIBRARY", [](DaedalusVm& v) {
        v.pop_string();
        v.push_int(kLibraryHandle);
    });
    vm.override_function("GETPROCADDRESS", [this](DaedalusVm& v) {
        const std::string name = v.pop_string();
        v.pop_int();
        v.push_int(proc_address(name));
    });
    vm.override_function("CALL_BEGIN", [this](DaedalusVm& v) {
        v.pop_int();
        call_recyclable_ = true;
        v.push_int(1);
    });
    vm.override_function("CALL_END", [this](DaedalusVm& v) {
        call_recyclable_ = false;
        v.push_int(0);
    });
    auto int_param = [this](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        call_ints_.push_back(call_recyclable_ && memory_ ? memory_->read_int(uint32_t(value)) : value);
    };
    vm.override_function("CALL_INTPARAM", int_param);
    vm.override_function("CALL_PTRPARAM", int_param);
    vm.override_function("CALL_FLOATPARAM", int_param);
    auto string_param = [this](DaedalusVm& v) { call_strings_.push_back(v.pop_string()); };
    vm.override_function("CALL_ZSTRINGPTRPARAM", string_param);
    vm.override_function("CALL_CSTRINGPTRPARAM", string_param);
    vm.override_function("CALL_STRUCTPARAM", [this](DaedalusVm& v) {
        v.pop_int();
        call_ints_.push_back(v.pop_int());
    });
    vm.override_function("CALL_PUTRETVALTO", [this](DaedalusVm& v) { call_put_result_ = v.pop_int(); });
    vm.override_function("CALL_RETVALISFLOAT", [](DaedalusVm&) {});
    vm.override_function("CALL_RETVALISZSTRING", [](DaedalusVm&) {});
    vm.override_function("CALL_RETVALISSTRUCT", [](DaedalusVm& v) { v.pop_int(); });
    vm.override_function("CALL__CDECL", [this](DaedalusVm& v) { dispatch(v.pop_int(), 0); });
    vm.override_function("CALL__STDCALL", [this](DaedalusVm& v) { dispatch(v.pop_int(), 0); });
    vm.override_function("CALL__THISCALL", [this](DaedalusVm& v) {
        const int32_t address = v.pop_int();
        dispatch(address, v.pop_int());
    });
    vm.override_function("CALL__FASTCALL", [this](DaedalusVm& v) {
        const int32_t address = v.pop_int();
        const int32_t edx = v.pop_int();
        const int32_t ecx = v.pop_int();
        call_ints_.push_back(edx);
        dispatch(address, ecx);
    });
    auto result = [this](DaedalusVm& v) { v.push_int(call_result_); };
    vm.override_function("CALL_RETVALASINT", result);
    vm.override_function("CALL_RETVALASPTR", result);
    vm.override_function("CALL_RETVALASFLOAT", result);
    vm.override_function("CALL_RETVALASZSTRINGPTR", result);
    vm.override_function("CALL_RETVALASSTRUCTPTR", result);
    vm.override_function("CALL_RETVALASZSTRING", [this](DaedalusVm& v) {
        v.push_string(memory_ && call_result_ ? memory_->read_string(uint32_t(call_result_)) : std::string());
    });
}

void ScriptLibraries::set_music_host(std::function<void(const KmMusicCommand& command)> host) {
    music_host_ = std::move(host);
    if (music_host_ && km_music_.serial) music_host_(km_music_);
}

void ScriptLibraries::install_kmlib() {
    kmlib_ = true;
    register_native("InitializeMenu", [this](const NativeCall&) {
        if (!vm_) return 0;
        const int32_t name = vm_->script().index_of("GAME_VERSION_NAME");
        if (name >= 0 && !vm_->symbol_strings(uint32_t(name)).empty()) km_version_name_ = vm_->symbol_strings(uint32_t(name))[0];
        km_save_version_ = vm_->global_int("SAVE_VERSION");
        km_menu_ = true;
        return 0;
    });
    register_native("InitializeGamestart", [](const NativeCall&) { return 0; });
    register_native("InitializeAlways", [](const NativeCall&) { return 0; });
    register_native("MusicSystem_OverrideTrack", [this](const NativeCall& call) {
        km_music_.override = true;
        km_music_.track = call.ints.empty() ? 0 : call.ints.front();
        ++km_music_.serial;
        if (music_host_) music_host_(km_music_);
        return 0;
    });
    register_native("MusicSystem_DisableTrackOverride", [this](const NativeCall&) {
        km_music_.override = false;
        km_music_.track = 0;
        ++km_music_.serial;
        if (music_host_) music_host_(km_music_);
        return 0;
    });
}

namespace {

constexpr std::array<uint8_t, 256> kZStringUpper = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60,
    61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89,
    90, 91, 92, 93, 94, 95, 96, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86,
    87, 88, 89, 90, 123, 124, 125, 126, 127, 128, 154, 144, 182, 142, 183, 143, 128, 210, 211, 212, 216, 215, 221, 142,
    143, 144, 146, 226, 153, 227, 234, 235, 190, 152, 153, 154, 157, 156, 157, 158, 159, 181, 214, 224, 233, 165, 165,
    166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188,
    189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 198, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211,
    212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 229, 229, 230, 232, 232, 233, 208,
    235, 237, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255};

constexpr std::array<uint8_t, 256> kZStringLower = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60,
    61, 62, 63, 64, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116,
    117, 118, 119, 120, 121, 122, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109,
    110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 135, 129, 130, 131, 132,
    133, 134, 135, 136, 137, 138, 139, 140, 141, 132, 134, 130, 145, 145, 147, 148, 149, 150, 151, 152, 148, 129, 155,
    156, 155, 158, 159, 160, 161, 162, 163, 164, 164, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178,
    179, 180, 160, 131, 133, 184, 185, 186, 187, 188, 189, 152, 191, 192, 193, 194, 195, 196, 197, 199, 199, 200, 201,
    202, 203, 204, 205, 206, 207, 234, 209, 136, 137, 138, 213, 161, 140, 139, 217, 218, 219, 220, 141, 222, 223, 162,
    225, 147, 149, 228, 228, 230, 231, 231, 163, 150, 151, 236, 236, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247,
    248, 249, 250, 251, 252, 253, 254, 255};

constexpr int32_t kBuilderHandleBase = 0x7C000000;

std::vector<std::string> split_tokens(const std::string& text, char separator) {
    std::vector<std::string> tokens;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == separator) {
            tokens.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    return tokens;
}

}

void ScriptLibraries::install_strings(DaedalusVm& vm) {
    vm.override_function("STR_LEN", [](DaedalusVm& v) { v.push_int(int32_t(v.pop_string().size())); });
    vm.override_function("STR_GETCHARAT", [](DaedalusVm& v) {
        const int32_t position = v.pop_int();
        const std::string text = v.pop_string();
        v.push_int(position < 0 || size_t(position) >= text.size() ? 0 : int32_t(uint8_t(text[size_t(position)])));
    });
    vm.override_function("STR_SUBSTR", [](DaedalusVm& v) {
        int32_t count = v.pop_int();
        const int32_t start = v.pop_int();
        const std::string text = v.pop_string();
        if (start < 0 || count < 0 || size_t(start) > text.size()) {
            v.push_string("");
            return;
        }
        if (text.size() < size_t(start) + size_t(count)) count = int32_t(text.size()) - start;
        v.push_string(text.substr(size_t(start), size_t(count)));
    });
    vm.override_function("STR_STARTSWITH", [](DaedalusVm& v) {
        const std::string start = v.pop_string();
        const std::string text = v.pop_string();
        v.push_int(start.size() <= text.size() && text.compare(0, start.size(), start) == 0 ? 1 : 0);
    });
    vm.override_function("STR_TOINT", [](DaedalusVm& v) {
        const std::string text = v.pop_string();
        int32_t result = 0;
        bool minus = false;
        for (size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (c >= '0' && c <= '9') {
                result = int32_t(uint32_t(result) * 10u + uint32_t(c - '0'));
            } else if (i == 0 && (c == '+' || c == '-')) {
                minus = c == '-';
            } else {
                v.push_int(0);
                return;
            }
        }
        v.push_int(minus ? -result : result);
    });
    auto mapped = [](const std::array<uint8_t, 256>& table) {
        return [&table](DaedalusVm& v) {
            std::string text = v.pop_string();
            for (char& c : text) c = char(table[uint8_t(c)]);
            v.push_string(std::move(text));
        };
    };
    vm.override_function("STR_UPPER", mapped(kZStringUpper));
    vm.override_function("STR_LOWER", mapped(kZStringLower));
    vm.override_function("STR_COMPARE", [](DaedalusVm& v) {
        const std::string second = v.pop_string();
        const std::string first = v.pop_string();
        const size_t n = std::min(first.size(), second.size());
        for (size_t i = 0; i < n; ++i) {
            const uint8_t a = uint8_t(first[i]);
            const uint8_t b = uint8_t(second[i]);
            if (a != b) {
                v.push_int(a < b ? -1 : 1);
                return;
            }
        }
        v.push_int(first.size() > second.size() ? 1 : first.size() < second.size() ? -1 : 0);
    });
    vm.override_function("STR_FROMCHAR", [](DaedalusVm& v) {
        const uint32_t value = uint32_t(v.pop_int());
        std::string text;
        for (int shift = 0; shift < 32; shift += 8) {
            const char c = char((value >> shift) & 0xFF);
            if (c == 0) break;
            text += c;
        }
        v.push_string(std::move(text));
    });
    vm.override_function("STR_INDEXOF", [](DaedalusVm& v) {
        const std::string token = v.pop_string();
        const std::string text = v.pop_string();
        if (token.empty()) {
            v.push_int(0);
            return;
        }
        const size_t found = text.find(token);
        v.push_int(found == std::string::npos ? -1 : int32_t(found));
    });
    vm.override_function("STR_SPLIT", [](DaedalusVm& v) {
        const int32_t offset = v.pop_int();
        const std::string separator = v.pop_string();
        const std::string text = v.pop_string();
        if (separator.size() != 1 || offset < 0) {
            v.push_string("");
            return;
        }
        const std::vector<std::string> tokens = split_tokens(text, separator[0]);
        v.push_string(size_t(offset) < tokens.size() ? tokens[size_t(offset)] : std::string());
    });
    vm.override_function("STR_SPLITCOUNT", [](DaedalusVm& v) {
        const std::string separator = v.pop_string();
        const std::string text = v.pop_string();
        v.push_int(separator.size() == 1 ? int32_t(split_tokens(text, separator[0]).size()) : 0);
    });
    vm.override_function("STR_ESCAPE", [this](DaedalusVm& v) { v.push_string(escape(v, v.pop_string())); });
    vm.override_function("STR_UNESCAPE", [this](DaedalusVm& v) { v.push_string(unescape(v, v.pop_string())); });
}

void ScriptLibraries::install_string_builder(DaedalusVm& vm) {
    auto use = [this](DaedalusVm& v, int32_t handle) {
        builder_current_ = handle;
        v.set_global_int("_SB_CURRENT", handle);
    };
    auto current = [this]() -> std::string* {
        const auto found = builders_.find(builder_current_);
        return found == builders_.end() ? nullptr : &found->second;
    };
    vm.override_function("SB_NEW", [this, use](DaedalusVm& v) {
        builder_next_ = builder_next_ % 0xFFFFFF + 1;
        const int32_t handle = kBuilderHandleBase + builder_next_;
        builders_[handle].clear();
        use(v, handle);
        v.push_int(handle);
    });
    vm.override_function("SB_USE", [use](DaedalusVm& v) { use(v, v.pop_int()); });
    vm.override_function("SB_GET", [this](DaedalusVm& v) { v.push_int(builder_current_); });
    vm.override_function("SB_INITBUFFER", [current](DaedalusVm& v) {
        const int32_t size = v.pop_int();
        if (std::string* text = current()) text->reserve(size_t(std::max(size, 8)));
    });
    vm.override_function("SB_CLEAR", [current](DaedalusVm&) {
        if (std::string* text = current()) text->clear();
    });
    vm.override_function("SB_RELEASE", [this](DaedalusVm&) { builders_.erase(builder_current_); });
    vm.override_function("SB_DESTROY", [this](DaedalusVm&) { builders_.erase(builder_current_); });
    vm.override_function("SB_TOSTRING", [current](DaedalusVm& v) {
        const std::string* text = current();
        v.push_string(text ? *text : std::string());
    });
    vm.override_function("SB_LENGTH", [current](DaedalusVm& v) {
        const std::string* text = current();
        v.push_int(text ? int32_t(text->size()) : 0);
    });
    vm.override_function("SB_SETLENGTH", [current](DaedalusVm& v) {
        const int32_t length = v.pop_int();
        if (std::string* text = current(); text && length >= 0) text->resize(size_t(length), '\0');
    });
    vm.override_function("SB", [current](DaedalusVm& v) {
        const std::string part = v.pop_string();
        if (std::string* text = current()) *text += part;
    });
    vm.override_function("SBC", [current](DaedalusVm& v) {
        const int32_t byte = v.pop_int();
        if (std::string* text = current()) *text += char(byte & 0xFF);
    });
    vm.override_function("SBW", [current](DaedalusVm& v) {
        const uint32_t word = uint32_t(v.pop_int());
        if (std::string* text = current()) {
            for (int shift = 0; shift < 32; shift += 8) *text += char((word >> shift) & 0xFF);
        }
    });
}

std::string ScriptLibraries::escape(const DaedalusVm& vm, const std::string& text) const {
    const int32_t table = vm.script().index_of("STR_SEQUENCES");
    const std::vector<int32_t>* sequences =
        table >= 0 ? &vm.symbol_words(static_cast<uint32_t>(table)) : nullptr;
    std::string out;
    for (const char ch : text) {
        const uint8_t c = uint8_t(ch);
        if (c == '\\') {
            out += "\\\\";
        } else if (c < 33) {
            out += '\\';
            out += char(sequences && c < sequences->size() ? (*sequences)[c] & 0xFF : 0);
        } else {
            out += char(c);
        }
    }
    return out;
}

std::string ScriptLibraries::unescape(const DaedalusVm& vm, const std::string& text) const {
    const int32_t table = vm.script().index_of("STR_SEQUENCES");
    const std::vector<int32_t>* sequences =
        table >= 0 ? &vm.symbol_words(static_cast<uint32_t>(table)) : nullptr;
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c != '\\') {
            out += char(c);
            continue;
        }
        if (++i >= text.size()) break;
        const unsigned char next = static_cast<unsigned char>(text[i]);
        if (next == '\\') {
            out += '\\';
            continue;
        }
        if (!sequences) continue;
        for (size_t j = 0; j < 33 && j < sequences->size(); ++j) {
            if ((*sequences)[j] == int32_t(next)) out += char(j);
        }
    }
    return out;
}

bool ScriptLibraries::ai_function(DaedalusVm& vm, const std::string& animation) {
    if (!ai_functions_ || !animation.starts_with("CALL ")) return false;
    std::vector<std::string> parts;
    size_t start = 0;
    for (;;) {
        const size_t space = animation.find(' ', start);
        parts.push_back(animation.substr(start, space == std::string::npos ? std::string::npos : space - start));
        if (space == std::string::npos) break;
        start = space + 1;
    }
    auto part = [&](size_t index) { return index < parts.size() ? parts[index] : std::string(); };
    auto number = [&](size_t index) { return int32_t(std::strtol(part(index).c_str(), nullptr, 10)); };
    const std::string kind = part(1);
    int32_t function = 0;
    if (kind == "I") {
        vm.push_int(number(2));
        function = number(3);
    } else if (kind == "S") {
        vm.push_string(unescape(vm, part(2)));
        function = number(3);
    } else if (kind == "II") {
        vm.push_int(number(2));
        vm.push_int(number(3));
        function = number(4);
    } else if (kind == "SS") {
        vm.push_string(unescape(vm, part(2)));
        vm.push_string(unescape(vm, part(3)));
        function = number(4);
    } else if (kind == "SI") {
        vm.push_string(unescape(vm, part(2)));
        vm.push_int(number(3));
        function = number(4);
    } else if (kind == "IS") {
        vm.push_int(number(2));
        vm.push_string(unescape(vm, part(3)));
        function = number(4);
    } else if (kind == "NSII") {
        ++ai_function_calls_;
        const int32_t npc = number(2);
        vm.push_instance(npc > 0 ? vm.instance_of(static_cast<uint32_t>(npc)) : nullptr);
        vm.push_string(unescape(vm, part(3)));
        vm.push_float(float(number(4)));
        vm.push_float(float(number(5)));
        vm.call("MDL_STARTFACEANI");
        return true;
    } else {
        function = int32_t(std::strtol(kind.c_str(), nullptr, 10));
    }
    ++ai_function_calls_;
    if (function > 0) vm.call(static_cast<uint32_t>(function));
    return true;
}

void ScriptLibraries::install(DaedalusVm& vm) {
    vm_ = &vm;
    vm.override_function("ASMINT_CALLMYEXTERNAL", [](DaedalusVm&) {});
    const DaedalusScript& script = vm.script();
    if (script.index_of("MEM_SEARCHVOBBYNAME") >= 0 && script.index_of("MEM_PTRTOINST") >= 0) {
        ikarus_ = true;
        vm.override_function("MEM_SEARCHVOBBYNAME", [this](DaedalusVm& v) {
            const std::string name = v.pop_string();
            const int32_t vob = world_.find_vob ? world_.find_vob(name) : -1;
            v.push_int(vob >= 0 ? kVobHandleBase + vob : 0);
        });
        memory_ = std::make_unique<IkarusMemory>(vm);
        memory_->set_foreign(
            [this](uint32_t address) {
                const int32_t pointer = int32_t(address);
                return vob_handle(pointer) ? vob_instance(*vm_, pointer - kVobHandleBase) : nullptr;
            },
            [this](const DaedalusInstance* instance) {
                const auto found = instance_vobs_.find(instance);
                return found == instance_vobs_.end() ? 0u : uint32_t(kVobHandleBase + found->second);
            });
        memory_->install();
        if (const int32_t base = script.index_of("GOTHIC_BASE_VERSION");
            base >= 0 && !script.symbols[size_t(base)].words.empty() && script.symbols[size_t(base)].words[0] == 2) {
            memory_->set_engine_word(kGothic2CodeStart, kGothic2CodeStartWord);
        }
        if (script.index_of("ZCVIEW") >= 0 && script.index_of("OCGAME") >= 0) {
            screen_ = std::make_unique<ScriptScreen>(vm, *memory_, *this);
            screen_->install();
        }
        install_strings(vm);
        install_options(vm);
        install_hooks(vm);
        if (script.index_of("SB_NEW") >= 0 && script.index_of("_SB_CURRENT") >= 0) install_string_builder(vm);
        if (script.index_of("CALL__CDECL") >= 0 && script.index_of("GETPROCADDRESS") >= 0) install_calls(vm);
        if (script.index_of("KMLIB_GETPROCADDRESS") >= 0) install_kmlib();
    }
    if (script.index_of("FRAMEFUNCTIONS") < 0 || script.index_of("FF_APPLYEXTGT") < 0) return;
    lego_ = true;
    ai_functions_ = script.index_of("_AI_FUNCTION_EVENT") >= 0;
    timer_symbol_ = script.index_of("_TIMER");
    timer_gt_symbol_ = script.index_of("_TIMERGT");
    pause_in_menu_symbol_ = script.index_of("_TIMER_PIM");

    auto apply_with = [this](bool once, bool with_data, bool game_time, bool with_timing) {
        return [this, once, with_data, game_time, with_timing](DaedalusVm& v) {
            const int32_t data = with_data ? v.pop_int() : 0;
            const int32_t cycles = with_timing ? v.pop_int() : -1;
            const int32_t delay = with_timing ? v.pop_int() : 0;
            const uint32_t function = resolve_function(v, v.pop_int());
            if (function == 0) return;
            if (once && active(function, with_data, data)) return;
            apply(function, delay, cycles, with_data, data, game_time);
        };
    };
    vm.override_function("FF_APPLYEXTDATA", apply_with(false, true, false, true));
    vm.override_function("FF_APPLYEXT", apply_with(false, false, false, true));
    vm.override_function("FF_APPLYEXTDATAGT", apply_with(false, true, true, true));
    vm.override_function("FF_APPLYEXTGT", apply_with(false, false, true, true));
    vm.override_function("FF_APPLY", apply_with(false, false, false, false));
    vm.override_function("FF_APPLYGT", apply_with(false, false, true, false));
    vm.override_function("FF_APPLYDATA", apply_with(false, true, false, false));
    vm.override_function("FF_APPLYONCEEXT", apply_with(true, false, false, true));
    vm.override_function("FF_APPLYONCEEXTGT", apply_with(true, false, true, true));
    vm.override_function("FF_APPLYONCE", apply_with(true, false, false, false));
    vm.override_function("FF_APPLYONCEGT", apply_with(true, false, true, false));
    vm.override_function("FF_APPLYONCEEXTDATA", apply_with(true, true, false, true));
    vm.override_function("FF_APPLYONCEDATA", apply_with(true, true, false, false));
    vm.override_function("FF_ACTIVE", [this](DaedalusVm& v) {
        const uint32_t function = resolve_function(v, v.pop_int());
        v.push_int(function != 0 && active(function, false, 0) ? 1 : 0);
    });
    vm.override_function("FF_ACTIVEDATA", [this](DaedalusVm& v) {
        const int32_t data = v.pop_int();
        const uint32_t function = resolve_function(v, v.pop_int());
        v.push_int(function != 0 && active(function, true, data) ? 1 : 0);
    });
    vm.override_function("FF_REMOVE", [this](DaedalusVm& v) {
        if (const uint32_t function = resolve_function(v, v.pop_int())) remove(function, false, false, 0);
    });
    vm.override_function("FF_REMOVEALL", [this](DaedalusVm& v) {
        if (const uint32_t function = resolve_function(v, v.pop_int())) remove(function, true, false, 0);
    });
    vm.override_function("FF_REMOVEDATA", [this](DaedalusVm& v) {
        const int32_t data = v.pop_int();
        if (const uint32_t function = resolve_function(v, v.pop_int())) remove(function, false, true, data);
    });
    vm.override_function("TIMER", [this](DaedalusVm& v) { v.push_int(timer(false)); });
    vm.override_function("TIMERGT", [this](DaedalusVm& v) { v.push_int(timer(true)); });
}

void ScriptLibraries::set_key(int32_t code, bool down) {
    if (!memory_ || code < 0 || code >= kKeyEventCount) return;
    memory_->write_byte(kKeyEventTable + uint32_t(code), down ? 1 : 0);
}

bool ScriptLibraries::has_engine_hooks(uint32_t address) const {
    const auto found = engine_hooks_.find(address);
    return found != engine_hooks_.end() && !found->second.empty();
}

void ScriptLibraries::run_engine_hooks(DaedalusVm& vm, uint32_t address) {
    const auto found = engine_hooks_.find(address);
    if (found == engine_hooks_.end()) return;
    const std::vector<int32_t> functions = found->second;
    for (const int32_t function : functions) {
        const size_t stack = vm.stack_size();
        vm.call(uint32_t(function));
        vm.truncate_stack(stack);
        vm.clear_error();
    }
}

void ScriptLibraries::install_hooks(DaedalusVm& vm) {
    auto valid = [](const DaedalusVm& v, int32_t function) {
        return function >= 0 && size_t(function) < v.script().symbols.size() &&
               v.script().symbols[size_t(function)].type == DaedalusType::Function;
    };
    vm.override_function("HOOKENGINEI", [this, valid](DaedalusVm& v) {
        const int32_t function = v.pop_int();
        const int32_t old_instructions = v.pop_int();
        const uint32_t address = uint32_t(v.pop_int());
        if (old_instructions < 5 || !valid(v, function)) return;
        auto& list = engine_hooks_[address];
        if (std::find(list.begin(), list.end(), function) == list.end()) list.push_back(function);
    });
    vm.override_function("ISHOOKI", [this](DaedalusVm& v) {
        const int32_t function = v.pop_int();
        const uint32_t address = uint32_t(v.pop_int());
        const auto found = engine_hooks_.find(address);
        v.push_int(found != engine_hooks_.end() &&
                   std::find(found->second.begin(), found->second.end(), function) != found->second.end());
    });
    vm.override_function("ISHOOKED", [this](DaedalusVm& v) { v.push_int(has_engine_hooks(uint32_t(v.pop_int())) ? 1 : 0); });
    vm.override_function("REMOVEHOOKI", [this](DaedalusVm& v) {
        const int32_t function = v.pop_int();
        v.pop_int();
        const uint32_t address = uint32_t(v.pop_int());
        const auto found = engine_hooks_.find(address);
        if (found == engine_hooks_.end()) return;
        auto& list = found->second;
        list.erase(std::remove(list.begin(), list.end(), function), list.end());
    });
}

bool ScriptLibraries::gothic_option(const std::string& section, const std::string& key, std::string& value) const {
    const auto found = gothic_options_.find(to_upper_ascii(section) + "\n" + to_upper_ascii(key));
    if (found != gothic_options_.end()) {
        value = found->second;
        return true;
    }
    return !game_dir_.empty() && gothic_ini_value(game_dir_, section, key, value);
}

void ScriptLibraries::install_options(DaedalusVm& vm) {
    vm.override_function("MEM_GETGOTHOPT", [this](DaedalusVm& v) {
        const std::string key = v.pop_string();
        const std::string section = v.pop_string();
        std::string value;
        gothic_option(section, key, value);
        v.push_string(value);
    });
    vm.override_function("MEM_GOTHOPTEXISTS", [this](DaedalusVm& v) {
        const std::string key = v.pop_string();
        const std::string section = v.pop_string();
        std::string value;
        v.push_int(gothic_option(section, key, value) ? 1 : 0);
    });
    vm.override_function("MEM_SETGOTHOPT", [this](DaedalusVm& v) {
        const std::string value = v.pop_string();
        const std::string key = v.pop_string();
        const std::string section = v.pop_string();
        gothic_options_[to_upper_ascii(section) + "\n" + to_upper_ascii(key)] = value;
    });
    vm.override_function("MEM_GETMODOPT", [](DaedalusVm& v) {
        v.pop_string();
        v.pop_string();
        v.push_string(std::string());
    });
    vm.override_function("MEM_MODOPTEXISTS", [](DaedalusVm& v) {
        v.pop_string();
        v.pop_string();
        v.push_int(0);
    });
}

DaedalusInstance* ScriptLibraries::vob_instance(DaedalusVm& vm, int32_t vob) {
    if (const auto found = vob_instances_.find(vob); found != vob_instances_.end()) {
        refresh(vm, vob, *found->second);
        return found->second;
    }
    const DaedalusScript& script = vm.script();
    int32_t class_symbol = -1;
    const std::string classes = world_.class_name ? upper(world_.class_name(vob)) : std::string();
    size_t start = 0;
    while (class_symbol < 0 && start <= classes.size()) {
        const size_t colon = classes.find(':', start);
        const std::string name = classes.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
        const int32_t symbol = name.empty() ? -1 : script.index_of(name);
        if (symbol >= 0 && script.symbols[size_t(symbol)].type == DaedalusType::Class) class_symbol = symbol;
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    if (class_symbol < 0) class_symbol = script.index_of("ZCVOB");
    if (class_symbol < 0) return nullptr;
    DaedalusInstance* instance = vm.create_instance(uint32_t(class_symbol));
    if (!instance) return nullptr;
    vob_instances_[vob] = instance;
    instance_vobs_[instance] = vob;
    refresh(vm, vob, *instance);
    return instance;
}

void ScriptLibraries::refresh(DaedalusVm& vm, int32_t vob, DaedalusInstance& instance) {
    const DaedalusScript& script = vm.script();
    const std::string prefix = script.symbols[instance.class_symbol].name + ".";
    if (world_.mover_state) {
        const int32_t state = world_.mover_state(vob);
        if (state >= 0 && script.index_of(prefix + "MOVERSTATE") >= 0) vm.set_int(instance, prefix + "MOVERSTATE", state);
    }
    std::array<float, 12> trafo{};
    if (world_.transform && world_.transform(vob, trafo)) {
        for (const char* field : {"TRAFOOBJTOWORLD", "_ZCVOB_TRAFOOBJTOWORLD"}) {
            const std::string member = prefix + field;
            if (script.index_of(member) < 0) continue;
            for (uint32_t k = 0; k < 12; ++k) vm.set_float(instance, member, trafo[k], k);
        }
    }
}

int32_t ScriptLibraries::timer(bool game_time) const {
    const int32_t symbol = game_time ? timer_gt_symbol_ : timer_symbol_;
    if (!vm_ || symbol < 0) return 0;
    const auto& words = vm_->symbol_words(static_cast<uint32_t>(symbol));
    return words.empty() ? 0 : words[0];
}

void ScriptLibraries::apply(uint32_t function, int32_t delay, int32_t cycles, bool has_data, int32_t data,
                            bool game_time) {
    LegoFrameFunction item;
    item.function = function;
    item.delay = delay;
    item.cycles = cycles;
    item.data = data;
    item.has_data = has_data;
    item.game_time = game_time;
    item.next = timer(game_time) + delay;
    frames_.push_back(item);
}

bool ScriptLibraries::active(uint32_t function, bool match_data, int32_t data) const {
    return std::any_of(frames_.begin(), frames_.end(), [&](const LegoFrameFunction& item) {
        return !item.removed && item.function == function && (!match_data || item.data == data);
    });
}

void ScriptLibraries::remove(uint32_t function, bool all, bool match_data, int32_t data) {
    for (LegoFrameFunction& item : frames_) {
        if (item.removed || item.function != function || (match_data && item.data != data)) continue;
        item.removed = true;
        if (!all) return;
    }
}

void ScriptLibraries::compact() {
    frames_.erase(std::remove_if(frames_.begin(), frames_.end(), [](const LegoFrameFunction& item) { return item.removed; }),
                  frames_.end());
}

void ScriptLibraries::update(DaedalusVm& vm, float dt, bool paused) {
    if (!lego_) return;
    const float ms = std::max(0.0f, dt) * 1000.0f;
    auto advance = [&](int32_t symbol, float& carry) {
        if (symbol < 0) return;
        auto& words = vm.symbol_words(static_cast<uint32_t>(symbol));
        if (words.empty()) return;
        carry += ms;
        const float whole = std::floor(carry);
        carry -= whole;
        words[0] += static_cast<int32_t>(whole);
    };
    const bool pause_in_menu = pause_in_menu_symbol_ >= 0 && !vm.symbol_words(uint32_t(pause_in_menu_symbol_)).empty() &&
                               vm.symbol_words(uint32_t(pause_in_menu_symbol_))[0] != 0;
    if (!paused || !pause_in_menu) advance(timer_symbol_, carry_);
    if (!paused) advance(timer_gt_symbol_, carry_gt_);
    for (const auto& [vob, instance] : vob_instances_) refresh(vm, vob, *instance);
    if (paused) return;
    if (screen_ && npcs_) {
        npc_scratch_.clear();
        npcs_(npc_scratch_);
        screen_->set_world_npcs(npc_scratch_);
    }
    if (vm.global_instance("HERO") == nullptr) {
        if (screen_) screen_->update(ms);
        return;
    }

    for (size_t i = 0; i < frames_.size(); ++i) {
        if (frames_[i].removed) continue;
        const int32_t now = timer(frames_[i].game_time);
        while (!frames_[i].removed && now >= frames_[i].next) {
            const size_t stack = vm.stack_size();
            if (frames_[i].has_data) vm.push_int(frames_[i].data);
            vm.call(frames_[i].function);
            ++frame_calls_;
            vm.truncate_stack(stack);
            if (!vm.last_error().empty()) vm.clear_error();
            if (frames_[i].removed) break;
            LegoFrameFunction& item = frames_[i];
            if (item.cycles != -1) {
                --item.cycles;
                if (item.cycles <= 0) {
                    item.removed = true;
                    break;
                }
            }
            if (item.delay != 0) {
                item.next += item.delay;
            } else {
                item.next = now + 1;
                break;
            }
        }
    }
    compact();
    if (screen_) screen_->update(ms);
}

void ScriptLibraries::capture(const DaedalusVm& vm, Globals& globals) const {
    if (memory_) memory_->capture(globals);
    if (!lego_) return;
    const DaedalusScript& script = vm.script();
    for (const LegoFrameFunction& item : frames_) {
        if (item.removed || item.function >= script.symbols.size()) continue;
        globals.emplace_back(std::string(kFramePrefix) + script.symbols[item.function].name,
                             std::vector<int32_t>{item.delay, item.cycles, item.next, item.data, item.has_data ? 1 : 0,
                                                  item.game_time ? 1 : 0});
    }
}

void ScriptLibraries::restore(const DaedalusVm& vm, const Globals& globals) {
    if (memory_) memory_->restore(globals);
    if (screen_) screen_->reset_world_npcs();
    if (!lego_) return;
    frames_.clear();
    const std::string prefix = kFramePrefix;
    for (const auto& [name, words] : globals) {
        if (name.compare(0, prefix.size(), prefix) != 0 || words.size() < 6) continue;
        const int32_t symbol = vm.script().index_of(name.substr(prefix.size()));
        const uint32_t function = resolve_function(vm, symbol);
        if (function == 0) continue;
        LegoFrameFunction item;
        item.function = function;
        item.delay = words[0];
        item.cycles = words[1];
        item.next = words[2];
        item.data = words[3];
        item.has_data = words[4] != 0;
        item.game_time = words[5] != 0;
        frames_.push_back(item);
    }
}

}
