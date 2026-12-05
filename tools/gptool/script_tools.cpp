#include "script_tools.h"

#include "gp/binary_reader.h"
#include "gp/daedalus.h"
#include "gp/mapped_file.h"
#include "gp/population.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <map>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

namespace {

struct Instruction {
    uint32_t address = 0;
    uint8_t opcode = 0;
    int32_t operand = 0;
    uint8_t index = 0;
    bool has_operand = false;
};

bool operand_of(uint8_t opcode) {
    switch (opcode) {
        case 61:
        case 62:
        case 64:
        case 65:
        case 67:
        case 75:
        case 76:
        case 80:
        case 245:
            return true;
        default:
            return false;
    }
}

const char* opcode_name(uint8_t opcode) {
    switch (opcode) {
        case 0: return "add";
        case 1: return "sub";
        case 2: return "mul";
        case 3: return "div";
        case 4: return "mod";
        case 5: return "or";
        case 6: return "and";
        case 7: return "lt";
        case 8: return "gt";
        case 9: return "mov";
        case 11: return "lor";
        case 12: return "land";
        case 13: return "shl";
        case 14: return "shr";
        case 15: return "le";
        case 16: return "eq";
        case 17: return "ne";
        case 18: return "ge";
        case 19: return "addmov";
        case 20: return "submov";
        case 21: return "mulmov";
        case 22: return "divmov";
        case 30: return "plus";
        case 31: return "neg";
        case 32: return "not";
        case 33: return "cmpl";
        case 45: return "nop";
        case 60: return "ret";
        case 61: return "call";
        case 62: return "callext";
        case 64: return "pushi";
        case 65: return "pushv";
        case 67: return "pushinst";
        case 70: return "movs";
        case 71: return "movsr";
        case 72: return "movf";
        case 73: return "movfl";
        case 74: return "movinst";
        case 75: return "jmp";
        case 76: return "jz";
        case 80: return "setinst";
        case 245: return "pusharr";
        default: return "?";
    }
}

struct Program {
    gp::DaedalusScript script;
    std::vector<uint32_t> starts;
};

bool load(const std::string& game_dir, Program& program) {
    std::string error;
    const char* dat = std::getenv("GP_SCRIPT_DAT");
    auto file = gp::MappedFile::open(gp::find_compiled_script(game_dir, dat ? dat : "GOTHIC.DAT"), &error);
    if (!file || !program.script.load(file->bytes(), &error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return false;
    }
    std::set<uint32_t> starts;
    for (const auto& s : program.script.symbols) {
        const bool code = s.type == gp::DaedalusType::Function || s.type == gp::DaedalusType::Instance ||
                          s.type == gp::DaedalusType::Prototype;
        if (code && !(s.flags & gp::kDaedalusExternal) && (s.flags & gp::kDaedalusConst) && s.address > 0) {
            starts.insert(s.address);
        }
    }
    starts.insert(static_cast<uint32_t>(program.script.code.size()));
    program.starts.assign(starts.begin(), starts.end());
    return true;
}

std::vector<Instruction> decode(const Program& program, uint32_t start) {
    const auto next = std::upper_bound(program.starts.begin(), program.starts.end(), start);
    const uint32_t end = next == program.starts.end() ? static_cast<uint32_t>(program.script.code.size()) : *next;
    std::vector<Instruction> out;
    uint32_t pc = start;
    const auto& code = program.script.code;
    while (pc < end && pc < code.size()) {
        Instruction ins;
        ins.address = pc;
        ins.opcode = code[pc++];
        if (operand_of(ins.opcode) && pc + 4 <= code.size()) {
            std::memcpy(&ins.operand, &code[pc], 4);
            pc += 4;
            ins.has_operand = true;
            if (ins.opcode == 245 && pc < code.size()) ins.index = code[pc++];
        }
        out.push_back(ins);
    }
    return out;
}

std::string symbol_text(const gp::DaedalusScript& script, int32_t index) {
    if (index < 0 || static_cast<size_t>(index) >= script.symbols.size()) return "#" + std::to_string(index);
    const auto& s = script.symbols[index];
    std::string text = s.name;
    if ((s.flags & gp::kDaedalusConst) && s.type == gp::DaedalusType::String && !s.strings.empty()) {
        text += " \"" + s.strings[0] + "\"";
    } else if ((s.flags & gp::kDaedalusConst) && s.type == gp::DaedalusType::Int && s.words.size() == 1) {
        text += " =" + std::to_string(s.words[0]);
    }
    return text;
}

}

namespace {

std::string member_text(const gp::DaedalusScript& script, int32_t index, const std::string& instance) {
    const std::string text = symbol_text(script, index);
    const auto dot = text.find('.');
    if (dot == std::string::npos || index < 0 || !(script.symbols[index].flags & gp::kDaedalusClassVar)) return text;
    return instance + text.substr(dot);
}

const char* binary_operator(uint8_t opcode) {
    switch (opcode) {
        case 0: return "+";
        case 1: return "-";
        case 2: return "*";
        case 3: return "/";
        case 4: return "%";
        case 5: return "|";
        case 6: return "&";
        case 7: return "<";
        case 8: return ">";
        case 11: return "||";
        case 12: return "&&";
        case 13: return "<<";
        case 14: return ">>";
        case 15: return "<=";
        case 16: return "==";
        case 17: return "!=";
        case 18: return ">=";
        default: return nullptr;
    }
}

void print_brief(const Program& program, uint32_t start) {
    const auto& script = program.script;
    std::vector<std::string> stack;
    std::string instance = "?";
    auto pop = [&]() {
        if (stack.empty()) return std::string("<?>");
        std::string v = stack.back();
        stack.pop_back();
        return v;
    };
    for (const Instruction& ins : decode(program, start)) {
        const uint8_t op = ins.opcode;
        if (const char* bin = binary_operator(op)) {
            const std::string left = pop();
            const std::string right = pop();
            stack.push_back("(" + left + " " + bin + " " + right + ")");
            continue;
        }
        switch (op) {
            case 64: {
                std::string text = std::to_string(ins.operand);
                if (ins.operand > 500 && size_t(ins.operand) < script.symbols.size()) {
                    const std::string& name = script.symbols[size_t(ins.operand)].name;
                    if (name.starts_with("ZS_") || name.starts_with("B_")) text = name;
                }
                stack.push_back(std::move(text));
                break;
            }
            case 65: stack.push_back(member_text(script, ins.operand, instance)); break;
            case 245:
                stack.push_back(member_text(script, ins.operand, instance) + "[" + std::to_string(ins.index) + "]");
                break;
            case 67: stack.push_back(symbol_text(script, ins.operand)); break;
            case 80: instance = symbol_text(script, ins.operand); break;
            case 31: stack.push_back("-" + pop()); break;
            case 32: stack.push_back("!" + pop()); break;
            case 9:
            case 19:
            case 20:
            case 21:
            case 22:
            case 70:
            case 71:
            case 72:
            case 73:
            case 74: {
                const std::string target = pop();
                const std::string value = pop();
                const char* assign = op == 19 ? "+=" : op == 20 ? "-=" : op == 21 ? "*=" : op == 22 ? "/=" : "=";
                std::printf("  %6u %s %s %s\n", ins.address, target.c_str(), assign, value.c_str());
                break;
            }
            case 75: std::printf("  %6u goto %d\n", ins.address, ins.operand); break;
            case 76: std::printf("  %6u if !%s goto %d\n", ins.address, pop().c_str(), ins.operand); break;
            case 60:
                std::printf("  %6u return%s%s\n", ins.address, stack.empty() ? "" : " ", stack.empty() ? "" : pop().c_str());
                stack.clear();
                break;
            case 61:
            case 62: {
                const int32_t target =
                    op == 61 ? script.function_at(static_cast<uint32_t>(ins.operand)) : ins.operand;
                if (target < 0) break;
                const auto& f = script.symbols[target];
                std::vector<std::string> args(f.count);
                for (uint32_t a = f.count; a > 0; --a) args[a - 1] = pop();
                std::string call = f.name + "(";
                for (size_t a = 0; a < args.size(); ++a) call += (a ? ", " : "") + args[a];
                call += ")";
                if (f.flags & gp::kDaedalusReturn) {
                    if (f.name.starts_with("AI_")) std::printf("  %6u %s\n", ins.address, call.c_str());
                    stack.push_back(call);
                } else {
                    std::printf("  %6u %s\n", ins.address, call.c_str());
                }
                break;
            }
            default: break;
        }
    }
}

}

int cmd_disasm(const std::string& game_dir, const std::string& name, bool brief) {
    Program program;
    if (!load(game_dir, program)) return 1;
    if (name == "*") {
        for (const auto& s : program.script.symbols) {
            if (s.type != gp::DaedalusType::Function || (s.flags & gp::kDaedalusExternal) || s.address == 0) continue;
            std::printf("%s @%u\n", s.name.c_str(), s.address);
            print_brief(program, s.address);
        }
        return 0;
    }
    const int32_t symbol = program.script.index_of(gp::to_upper_ascii(name));
    if (symbol < 0) {
        std::fprintf(stderr, "error: %s not found\n", name.c_str());
        return 1;
    }
    const auto& s = program.script.symbols[symbol];
    std::printf("%s @%u\n", s.name.c_str(), s.address);
    if (brief) {
        print_brief(program, s.address);
        return 0;
    }
    for (const Instruction& ins : decode(program, s.address)) {
        std::printf("  %6u %-8s", ins.address, opcode_name(ins.opcode));
        if (ins.opcode == 61) {
            const int32_t target = program.script.function_at(static_cast<uint32_t>(ins.operand));
            std::printf(" %s", symbol_text(program.script, target).c_str());
        } else if (ins.opcode == 64 || ins.opcode == 75 || ins.opcode == 76) {
            std::printf(" %d", ins.operand);
        } else if (ins.has_operand) {
            std::printf(" %s", symbol_text(program.script, ins.operand).c_str());
            if (ins.opcode == 245) std::printf("[%u]", ins.index);
        }
        std::printf("\n");
    }
    return 0;
}

int cmd_calls(const std::string& game_dir, const std::string& prefix) {
    Program program;
    if (!load(game_dir, program)) return 1;
    const std::string upper = gp::to_upper_ascii(prefix);
    std::map<std::string, std::set<std::string>> externals;
    std::set<std::string> helpers;
    size_t roots = 0;
    for (size_t i = 0; i < program.script.symbols.size(); ++i) {
        const auto& s = program.script.symbols[i];
        if (s.type != gp::DaedalusType::Function || (s.flags & gp::kDaedalusExternal) || !s.name.starts_with(upper)) {
            continue;
        }
        ++roots;
        std::set<uint32_t> seen;
        std::vector<uint32_t> stack{s.address};
        while (!stack.empty()) {
            const uint32_t address = stack.back();
            stack.pop_back();
            if (!seen.insert(address).second) continue;
            for (const Instruction& ins : decode(program, address)) {
                if (ins.opcode == 61) {
                    const int32_t target = program.script.function_at(static_cast<uint32_t>(ins.operand));
                    if (target >= 0 && !program.script.symbols[target].name.starts_with(upper)) {
                        helpers.insert(program.script.symbols[target].name);
                    }
                    stack.push_back(static_cast<uint32_t>(ins.operand));
                } else if (ins.opcode == 62) {
                    externals[symbol_text(program.script, ins.operand)].insert(s.name);
                }
            }
        }
    }
    std::vector<std::pair<std::string, size_t>> sorted;
    for (const auto& [name, users] : externals) sorted.emplace_back(name, users.size());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    std::printf("%zu functions with prefix %s, %zu externals, %zu helper functions\n", roots, upper.c_str(),
                sorted.size(), helpers.size());
    for (const auto& [name, count] : sorted) std::printf("  %4zu %s\n", count, name.c_str());
    return 0;
}

int cmd_callers(const std::string& game_dir, const std::string& name) {
    Program program;
    if (!load(game_dir, program)) return 1;
    const std::string upper = gp::to_upper_ascii(name);
    const int32_t target = program.script.index_of(upper);
    if (target < 0) {
        std::fprintf(stderr, "error: no symbol %s\n", upper.c_str());
        return 1;
    }
    const auto& wanted = program.script.symbols[static_cast<size_t>(target)];
    const bool external = (wanted.flags & gp::kDaedalusExternal) != 0;
    std::map<std::string, size_t> callers;
    for (size_t i = 0; i < program.script.symbols.size(); ++i) {
        const auto& s = program.script.symbols[i];
        if (s.type != gp::DaedalusType::Function || (s.flags & gp::kDaedalusExternal) || i == size_t(target)) continue;
        for (const Instruction& ins : decode(program, s.address)) {
            const bool hit = external ? ins.opcode == 62 && ins.operand == target
                                      : ins.opcode == 61 && static_cast<uint32_t>(ins.operand) == wanted.address;
            if (hit) ++callers[s.name];
        }
    }
    std::printf("%zu functions call %s\n", callers.size(), upper.c_str());
    for (const auto& [caller, count] : callers) std::printf("  %s%s\n", caller.c_str(), count > 1 ? (" x" + std::to_string(count)).c_str() : "");
    return 0;
}

int cmd_externals(const std::string& game_dir, const std::vector<std::string>& names) {
    Program program;
    if (!load(game_dir, program)) return 1;
    const auto& symbols = program.script.symbols;
    std::vector<std::pair<uint32_t, int32_t>> owners;
    for (size_t i = 0; i < symbols.size(); ++i) {
        const auto& s = symbols[i];
        if (s.flags & gp::kDaedalusExternal) continue;
        const bool body = s.type == gp::DaedalusType::Instance || s.type == gp::DaedalusType::Prototype ||
                          (s.type == gp::DaedalusType::Function && (s.flags & gp::kDaedalusConst));
        if (body) owners.emplace_back(s.address, static_cast<int32_t>(i));
    }
    std::sort(owners.begin(), owners.end());
    struct Row {
        size_t kind[5] = {};
        std::set<std::string> callers;
    };
    std::map<int32_t, Row> rows;
    const auto& code = program.script.code;
    uint32_t pc = 0;
    while (pc < code.size()) {
        const uint32_t at = pc;
        const uint8_t opcode = code[pc++];
        if (!operand_of(opcode) || pc + 4 > code.size()) continue;
        int32_t operand = 0;
        std::memcpy(&operand, &code[pc], 4);
        pc += opcode == 245 ? 5 : 4;
        if (opcode != 62) continue;
        Row& row = rows[operand];
        const auto it = std::upper_bound(owners.begin(), owners.end(), std::make_pair(at, INT32_MAX));
        if (it == owners.begin()) {
            ++row.kind[4];
            continue;
        }
        const auto& owner = symbols[static_cast<size_t>(std::prev(it)->second)];
        int kind = 4;
        if (owner.name.starts_with("STARTUP_") || owner.name.starts_with("INIT_")) kind = 0;
        else if (owner.type != gp::DaedalusType::Function) kind = 1;
        else if (owner.name.starts_with("DIA_") || owner.name.find("_INFO") != std::string::npos) kind = 2;
        else if (owner.name.starts_with("ZS_")) kind = 3;
        ++row.kind[kind];
        if (kind >= 2) row.callers.insert(owner.name);
    }
    std::set<std::string> wanted;
    for (const std::string& name : names) wanted.insert(gp::to_upper_ascii(name));
    struct Line {
        size_t total = 0;
        std::string name;
        const Row* row = nullptr;
    };
    std::vector<Line> lines;
    size_t externals = 0;
    static const Row none;
    for (size_t i = 0; i < symbols.size(); ++i) {
        const auto& s = symbols[i];
        if (!(s.flags & gp::kDaedalusExternal)) continue;
        if (!wanted.empty() && !wanted.contains(s.name)) continue;
        ++externals;
        const auto found = rows.find(static_cast<int32_t>(i));
        const Row* row = found == rows.end() ? &none : &found->second;
        size_t total = 0;
        for (size_t k : row->kind) total += k;
        lines.push_back({total, s.name, row});
    }
    std::sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) {
        return a.total != b.total ? a.total > b.total : a.name < b.name;
    });
    const size_t called = std::count_if(lines.begin(), lines.end(), [](const Line& l) { return l.total > 0; });
    std::printf("%zu externals, %zu called; columns: total, load (STARTUP_/INIT_), instances, dialogues (DIA_), states "
                "(ZS_), other, callers\n",
                externals, called);
    for (const Line& line : lines) {
        if (!line.total) continue;
        const auto& k = line.row->kind;
        std::printf("  %5zu %5zu %4zu %4zu %4zu %4zu  %-30s", line.total, k[0], k[1], k[2], k[3], k[4], line.name.c_str());
        size_t shown = 0;
        for (const std::string& caller : line.row->callers) {
            if (shown++ == 4) {
                std::printf(" +%zu", line.row->callers.size() - 4);
                break;
            }
            std::printf(" %s", caller.c_str());
        }
        std::printf("\n");
    }
    if (called < lines.size()) {
        std::printf("never called:");
        for (const Line& line : lines) {
            if (!line.total) std::printf(" %s", line.name.c_str());
        }
        std::printf("\n");
    }
    return 0;
}
