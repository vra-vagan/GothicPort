#include "gp/model_script.h"

#include "gp/binary_reader.h"
#include "gp/vfs.h"

#include <cstdlib>

namespace gp {

namespace {

constexpr uint16_t kAnimation = 0xF520;
constexpr uint16_t kAlias = 0xF530;
constexpr uint16_t kBlend = 0xF540;
constexpr uint16_t kCombine = 0xF570;
constexpr uint16_t kEventSfx = 0xF5A1;
constexpr uint16_t kEventSfxGround = 0xF5A2;
constexpr uint16_t kEventTag = 0xF5A3;
constexpr uint16_t kEventMorph = 0xF5A9;

std::string read_text(BinaryReader& r) {
    std::string out;
    while (r.remaining() > 0) {
        const char c = static_cast<char>(r.u8());
        if (c == '\n' || c == '\0') break;
        out.push_back(c);
    }
    return to_upper_ascii(out);
}

void resolve_aliases(ModelScript& script) {
    for (ScriptAnimation& animation : script.animations) {
        if (!animation.alias) continue;
        if (const ScriptAnimation* source = script.find(animation.source)) {
            animation.first_frame = source->first_frame;
            animation.last_frame = source->last_frame;
        }
    }
}

struct Token {
    std::string text;
    bool quoted = false;
};

std::vector<Token> tokenize(std::span<const std::byte> data) {
    std::vector<Token> tokens;
    const char* p = reinterpret_cast<const char*>(data.data());
    const char* end = p + data.size();
    while (p < end) {
        const char c = *p;
        if (c == '/' && p + 1 < end && p[1] == '/') {
            while (p < end && *p != '\n') ++p;
        } else if (c == '"') {
            const char* start = ++p;
            while (p < end && *p != '"' && *p != '\n') ++p;
            tokens.push_back(Token{std::string(start, p), true});
            if (p < end) ++p;
        } else if (c == '(' || c == ')' || c == '{' || c == '}') {
            tokens.push_back(Token{std::string(1, c), false});
            ++p;
        } else if (static_cast<unsigned char>(c) <= ' ') {
            ++p;
        } else {
            const char* start = p;
            while (p < end && static_cast<unsigned char>(*p) > ' ' && *p != '(' && *p != ')' && *p != '{' &&
                   *p != '}' && *p != '"') {
                ++p;
            }
            tokens.push_back(Token{std::string(start, p), false});
        }
    }
    return tokens;
}

int32_t to_int(const std::string& text) { return static_cast<int32_t>(std::strtol(text.c_str(), nullptr, 10)); }

float to_float(const std::string& text) { return std::strtof(text.c_str(), nullptr); }

}

const ScriptAnimation* ModelScript::find(const std::string& upper_name) const {
    const auto it = index.find(upper_name);
    return it == index.end() ? nullptr : &animations[it->second];
}

bool parse_model_script(std::span<const std::byte> data, ModelScript& script, std::string* error) {
    BinaryReader r(data);
    while (r.remaining() >= 6) {
        const uint16_t id = r.u16();
        const uint32_t length = r.u32();
        if (length > r.remaining()) {
            if (error) *error = "model script chunk exceeds file";
            return false;
        }
        BinaryReader chunk(data.subspan(r.position(), length));
        r.skip(length);
        if ((id == kEventSfx || id == kEventSfxGround) && !script.animations.empty()) {
            ScriptEvent event;
            event.frame = chunk.i32();
            event.type = id == kEventSfx ? "*EVENTSFX" : "*EVENTSFXGRND";
            event.slot = read_text(chunk);
            if (chunk.remaining() >= 4) event.range = chunk.f32();
            if (chunk.remaining() >= 4) event.empty_slot = chunk.u32() != 0;
            if (event.range <= 0) event.range = kDefaultSoundRange;
            script.animations.back().events.push_back(std::move(event));
            continue;
        }
        if (id == kEventMorph && !script.animations.empty()) {
            ScriptEvent event;
            event.frame = chunk.i32();
            event.type = "*EVENTMMSTARTANI";
            event.slot = to_upper_ascii(read_text(chunk));
            event.item = to_upper_ascii(read_text(chunk));
            if (chunk.remaining() >= 4) event.intensity = chunk.f32();
            if (chunk.remaining() >= 4) event.hold = chunk.f32();
            script.animations.back().events.push_back(std::move(event));
            continue;
        }
        if (id == kEventTag && !script.animations.empty()) {
            ScriptEvent event;
            event.frame = chunk.i32();
            event.type = read_text(chunk);
            event.slot = read_text(chunk);
            event.item = read_text(chunk);
            script.animations.back().events.push_back(std::move(event));
            continue;
        }
        if (id == kBlend) {
            ScriptAnimation animation;
            animation.blend = true;
            animation.name = read_text(chunk);
            animation.next = read_text(chunk);
            animation.blend_in = chunk.f32();
            animation.blend_out = chunk.f32();
            script.index.insert_or_assign(animation.name, script.animations.size());
            script.animations.push_back(std::move(animation));
            continue;
        }
        if (id == kCombine) {
            ScriptAnimation animation;
            animation.name = read_text(chunk);
            animation.layer = chunk.u32();
            animation.next = read_text(chunk);
            animation.blend_in = chunk.f32();
            animation.blend_out = chunk.f32();
            animation.flags = read_text(chunk);
            animation.combine_base = read_text(chunk);
            animation.combine_count = chunk.remaining() >= 4 ? chunk.u32() : 0;
            script.index.insert_or_assign(animation.name, script.animations.size());
            script.animations.push_back(std::move(animation));
            continue;
        }
        if (id != kAnimation && id != kAlias) continue;
        ScriptAnimation animation;
        animation.alias = id == kAlias;
        animation.name = read_text(chunk);
        animation.layer = chunk.u32();
        animation.next = read_text(chunk);
        animation.blend_in = chunk.f32();
        animation.blend_out = chunk.f32();
        animation.flags = read_text(chunk);
        const std::string reference = read_text(chunk);
        animation.reverse = read_text(chunk) == "R";
        animation.source = animation.alias ? reference : animation.name;
        if (!animation.alias && chunk.remaining() >= 8) {
            animation.first_frame = chunk.i32();
            animation.last_frame = chunk.i32();
        }
        script.index.insert_or_assign(animation.name, script.animations.size());
        script.animations.push_back(std::move(animation));
    }
    resolve_aliases(script);
    return true;
}

bool parse_model_script_text(std::span<const std::byte> data, ModelScript& script, std::string*) {
    const std::vector<Token> tokens = tokenize(data);
    size_t i = 0;
    auto arguments = [&](std::vector<std::string>& out) {
        out.clear();
        if (i >= tokens.size() || tokens[i].text != "(") return false;
        ++i;
        while (i < tokens.size() && tokens[i].text != ")") out.push_back(tokens[i++].text);
        if (i < tokens.size()) ++i;
        return true;
    };
    std::vector<std::string> args;
    while (i < tokens.size()) {
        const Token& token = tokens[i++];
        if (token.quoted) continue;
        const std::string keyword = to_upper_ascii(token.text);
        if (keyword == "ANI" || keyword == "ANIALIAS") {
            if (!arguments(args) || args.size() < 8) continue;
            ScriptAnimation animation;
            animation.alias = keyword == "ANIALIAS";
            animation.name = to_upper_ascii(args[0]);
            animation.layer = static_cast<uint32_t>(to_int(args[1]));
            animation.next = to_upper_ascii(args[2]);
            animation.blend_in = to_float(args[3]);
            animation.blend_out = to_float(args[4]);
            animation.flags = to_upper_ascii(args[5]);
            const std::string reference = to_upper_ascii(args[6]);
            animation.reverse = to_upper_ascii(args[7]) == "R";
            animation.source = animation.alias ? reference : animation.name;
            if (!animation.alias && args.size() >= 10) {
                animation.first_frame = to_int(args[8]);
                animation.last_frame = to_int(args[9]);
            }
            script.index.insert_or_assign(animation.name, script.animations.size());
            script.animations.push_back(std::move(animation));
        } else if (keyword == "*EVENTTAG") {
            if (!arguments(args) || args.size() < 2 || script.animations.empty()) continue;
            ScriptEvent event;
            event.frame = to_int(args[0]);
            event.type = to_upper_ascii(args[1]);
            if (args.size() > 2) event.slot = to_upper_ascii(args[2]);
            if (args.size() > 3) event.item = to_upper_ascii(args[3]);
            script.animations.back().events.push_back(std::move(event));
        } else if (keyword == "*EVENTMMSTARTANI") {
            if (!arguments(args) || args.size() < 2 || script.animations.empty()) continue;
            ScriptEvent event;
            event.frame = to_int(args[0]);
            event.type = keyword;
            event.slot = to_upper_ascii(args[1]);
            if (args.size() > 2) event.item = to_upper_ascii(args[2]);
            if (args.size() > 3) event.intensity = to_float(args[3]);
            if (args.size() > 4) event.hold = to_float(args[4]);
            script.animations.back().events.push_back(std::move(event));
        } else if (keyword == "*EVENTSFX" || keyword == "*EVENTSFXGRND") {
            if (!arguments(args) || args.size() < 2 || script.animations.empty()) continue;
            ScriptEvent event;
            event.frame = to_int(args[0]);
            event.type = keyword;
            event.slot = to_upper_ascii(args[1]);
            for (size_t a = 2; a < args.size(); ++a) {
                const std::string option = to_upper_ascii(args[a]);
                if (option.starts_with("R:")) {
                    event.range = to_float(option.substr(2));
                } else if (option == "EMPTY_SLOT") {
                    event.empty_slot = true;
                }
            }
            if (event.range <= 0) event.range = kDefaultSoundRange;
            script.animations.back().events.push_back(std::move(event));
        } else if (keyword == "ANIBLEND") {
            if (!arguments(args) || args.size() < 2) continue;
            ScriptAnimation animation;
            animation.blend = true;
            animation.name = to_upper_ascii(args[0]);
            animation.next = to_upper_ascii(args[1]);
            if (args.size() > 3) {
                animation.blend_in = to_float(args[2]);
                animation.blend_out = to_float(args[3]);
            }
            script.index.insert_or_assign(animation.name, script.animations.size());
            script.animations.push_back(std::move(animation));
        } else if (keyword == "ANICOMB") {
            if (!arguments(args) || args.size() < 7) continue;
            ScriptAnimation animation;
            animation.name = to_upper_ascii(args[0]);
            animation.layer = static_cast<uint32_t>(to_int(args[1]));
            animation.next = to_upper_ascii(args[2]);
            animation.blend_in = to_float(args[3]);
            animation.blend_out = to_float(args[4]);
            animation.flags = to_upper_ascii(args[5]);
            animation.combine_base = to_upper_ascii(args[6]);
            animation.combine_count = args.size() > 7 ? static_cast<uint32_t>(to_int(args[7])) : 0;
            script.index.insert_or_assign(animation.name, script.animations.size());
            script.animations.push_back(std::move(animation));
        } else if (keyword.starts_with("*") || keyword == "ANIDISABLE" ||
                   keyword == "MODELTAG" || keyword == "MESHANDTREE" || keyword == "REGISTERMESH" || keyword == "MODEL") {
            arguments(args);
        }
    }
    resolve_aliases(script);
    return !script.animations.empty();
}

}
