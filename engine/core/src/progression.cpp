#include "gp/progression.h"

#include "gp/vfs.h"

#include <algorithm>
#include <cstdlib>

namespace gp {

namespace {

constexpr float kStackedTop = 5000.0f;
constexpr float kStackedLine = 170.0f;
constexpr float kStackedMove = 300.0f;
constexpr float kStackedFadeIn = 300.0f;
constexpr float kStackedWait = 4000.0f;
constexpr float kStackedFadeOut = 1000.0f;

}


namespace {

const std::string kUnknown = "?";

int32_t constant(const DaedalusScript& script, const char* name, int32_t fallback) {
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[symbol].words.empty()) return fallback;
    return script.symbols[symbol].words[0];
}

void collect_names(const DaedalusScript& script, std::string_view prefix, size_t limit,
                   std::vector<std::string>& names) {
    names.assign(limit, std::string());
    for (const DaedalusSymbol& symbol : script.symbols) {
        if (symbol.type != DaedalusType::Int || !(symbol.flags & kDaedalusConst)) continue;
        if (symbol.words.size() != 1 || symbol.name.size() <= prefix.size()) continue;
        if (std::string_view(symbol.name).substr(0, prefix.size()) != prefix) continue;
        const std::string tail = symbol.name.substr(prefix.size());
        if (tail == "MAX" || tail == "INDEX_MAX") continue;
        const int32_t value = symbol.words[0];
        if (value < 0 || static_cast<size_t>(value) >= limit) continue;
        if (names[static_cast<size_t>(value)].empty()) names[static_cast<size_t>(value)] = tail;
    }
}

}

Progression::Progression(DaedalusVm& vm, DaedalusInstance* hero) : vm_(vm) {
    const DaedalusScript& script = vm.script();
    ProgressionConstants& c = constants_;
    c.atr_hitpoints = constant(script, "ATR_HITPOINTS", 0);
    c.atr_hitpoints_max = constant(script, "ATR_HITPOINTS_MAX", 1);
    c.atr_mana = constant(script, "ATR_MANA", 2);
    c.atr_mana_max = constant(script, "ATR_MANA_MAX", 3);
    c.atr_strength = constant(script, "ATR_STRENGTH", 4);
    c.atr_dexterity = constant(script, "ATR_DEXTERITY", 5);
    c.talent_1h = constant(script, "NPC_TALENT_1H", 1);
    c.talent_2h = constant(script, "NPC_TALENT_2H", 2);
    c.talent_bow = constant(script, "NPC_TALENT_BOW", 3);
    c.talent_crossbow = constant(script, "NPC_TALENT_CROSSBOW", 4);
    c.talent_mage = constant(script, "NPC_TALENT_MAGE", 7);
    c.talent_count = std::min<int32_t>(constant(script, "NPC_TALENT_MAX", 12), int32_t(kTalents));
    c.hp_per_level = constant(script, "HP_PER_LEVEL", 12);
    c.lp_per_level = constant(script, "LP_PER_LEVEL", 10);
    collect_names(script, "ATR_", kAttributes, attribute_names_);
    collect_names(script, "NPC_TALENT_", kTalents, talent_names_);
    set_hero(hero);
}

void Progression::set_hero(DaedalusInstance* hero) {
    hero_ = hero;
    if (hero) vm_.set_global_instance("HERO", hero);
    level_ = hero ? member(hero, "C_NPC.LEVEL") : 0;
    leveled_up_ = false;
}

int Progression::member(const DaedalusInstance* npc, const char* name, uint32_t index) const {
    if (!npc) return 0;
    return vm_.get_int(*npc, name, index);
}

int Progression::attribute(size_t index) const { return attribute_of(hero_, index); }

int Progression::attribute_of(const DaedalusInstance* npc, size_t index) const {
    if (index >= kAttributes) return 0;
    return member(npc, "C_NPC.ATTRIBUTE", static_cast<uint32_t>(index));
}

int Progression::hit_chance(size_t talent) const {
    if (vm_.script().index_of("C_NPC.HITCHANCE") < 0) return talent_value_of(hero_, talent);
    if (talent >= kHitChances) return 0;
    return member(hero_, "C_NPC.HITCHANCE", static_cast<uint32_t>(talent));
}

int Progression::level() const { return member(hero_, "C_NPC.LEVEL"); }
int Progression::experience() const { return member(hero_, "C_NPC.EXP"); }
int Progression::experience_next() const { return member(hero_, "C_NPC.EXP_NEXT"); }
int Progression::learn_points() const { return member(hero_, "C_NPC.LP"); }

Progression::Talents& Progression::talents_for(const DaedalusInstance* npc) { return talents_[npc]; }

const Progression::Talents* Progression::talents_of(const DaedalusInstance* npc) const {
    const auto it = talents_.find(npc);
    return it == talents_.end() ? nullptr : &it->second;
}

int Progression::talent(size_t index) const { return talent_of(hero_, index); }

int Progression::talent_of(const DaedalusInstance* npc, size_t index) const {
    const Talents* talents = talents_of(npc);
    return talents && index < kTalents ? talents->skill[index] : 0;
}

int Progression::talent_value(size_t index) const { return talent_value_of(hero_, index); }

int Progression::talent_value_of(const DaedalusInstance* npc, size_t index) const {
    const Talents* talents = talents_of(npc);
    return talents && index < kTalents ? talents->value[index] : 0;
}

int Progression::magic_circle() const { return talent(static_cast<size_t>(constants_.talent_mage)); }

std::vector<int32_t> Progression::spells() const { return spells_of(hero_); }

std::vector<int32_t> Progression::spells_of(const DaedalusInstance* npc) const {
    const auto it = spells_.find(npc);
    return it == spells_.end() ? std::vector<int32_t>() : it->second;
}

void Progression::refresh_level() {
    if (!hero_) return;
    const int32_t level = member(hero_, "C_NPC.LEVEL");
    if (level > level_) leveled_up_ = true;
    level_ = level;
}

bool Progression::leveled_up() {
    refresh_level();
    const bool value = leveled_up_;
    leveled_up_ = false;
    return value;
}

bool Progression::take_chapter_intro(ChapterIntro& intro) {
    if (!chapter_pending_) return false;
    chapter_pending_ = false;
    intro = chapter_intro_;
    return true;
}

void Progression::update_screen_messages(float seconds) {
    if (seconds <= 0) return;
    for (ScreenMessage& message : screen_messages_) message.remaining -= seconds;
    screen_messages_.erase(std::remove_if(screen_messages_.begin(), screen_messages_.end(),
                                          [](const ScreenMessage& message) { return message.remaining <= 0; }),
                           screen_messages_.end());
    const float ms = seconds * 1000.0f;
    for (StackedPrint& print : stacked_prints_) {
        print.age += ms;
        print.move_age += ms;
        if (print.age < kStackedFadeIn) {
            print.alpha = 255.0f * print.age / kStackedFadeIn;
        } else if (print.age < kStackedFadeIn + kStackedWait) {
            print.alpha = 255.0f;
        } else {
            const float t = std::min((print.age - kStackedFadeIn - kStackedWait) / kStackedFadeOut, 1.0f);
            print.alpha = 255.0f * (1.0f - t * t);
        }
        if (stacked_count_ > print.offset) {
            print.from_y = print.y;
            print.to_y -= float(stacked_count_ - print.offset) * kStackedLine;
            print.move_age = 0;
            print.offset = stacked_count_;
        }
        const float a = std::min(print.move_age / kStackedMove, 1.0f);
        print.y = print.from_y + (print.to_y - print.from_y) * (1.0f - (1.0f - a) * (1.0f - a));
    }
    std::erase_if(stacked_prints_, [](const StackedPrint& print) {
        return print.age >= kStackedFadeIn + kStackedWait + kStackedFadeOut;
    });
}

void Progression::show_stacked_print(const std::string& text, uint32_t color) {
    StackedPrint print;
    print.id = ++stacked_serial_;
    print.text = text;
    print.font = stacked_font_;
    print.color = color;
    print.y = kStackedTop;
    print.from_y = kStackedTop;
    print.to_y = kStackedTop - kStackedLine;
    ++stacked_count_;
    print.offset = stacked_count_;
    messages_.push_back(text);
    stacked_prints_.push_back(std::move(print));
}

void Progression::show_screen_message(const std::string& text, int32_t x, int32_t y, const std::string& font,
                                      int32_t seconds) {
    if (text.empty()) return;
    messages_.push_back(text);
    ScreenMessage message;
    message.text = text;
    message.x = x;
    message.y = y;
    message.font = to_upper_ascii(font);
    message.seconds = float(seconds);
    message.remaining = float(seconds);
    screen_messages_.push_back(std::move(message));
}

void Progression::show_message(const std::string& text, float seconds) {
    if (text.empty()) return;
    ScreenMessage message;
    message.text = text;
    message.seconds = seconds;
    message.remaining = seconds;
    screen_messages_.push_back(std::move(message));
}

void Progression::clear_messages() {
    messages_.clear();
    sounds_.clear();
}

const std::string& Progression::attribute_name(size_t index) const {
    if (index >= attribute_names_.size() || attribute_names_[index].empty()) return kUnknown;
    return attribute_names_[index];
}

const std::string& Progression::talent_name(size_t index) const {
    if (index >= talent_names_.size() || talent_names_[index].empty()) return kUnknown;
    return talent_names_[index];
}

bool Progression::talents_of_npc(const DaedalusInstance* npc, std::array<int32_t, kTalents>& skills,
                                 std::array<int32_t, kTalents>& values) const {
    const Talents* talents = talents_of(npc);
    if (!talents) return false;
    skills = talents->skill;
    values = talents->value;
    return true;
}

void Progression::adopt_talents(const std::vector<LoadTalent>& talents) {
    for (const LoadTalent& entry : talents) {
        if (!entry.npc || entry.talent < 0 || static_cast<size_t>(entry.talent) >= kTalents) continue;
        Talents& own = talents_for(entry.npc);
        (entry.skill ? own.skill : own.value)[static_cast<size_t>(entry.talent)] = entry.value;
    }
}

void Progression::change_attribute(DaedalusInstance* npc, int32_t attribute, int32_t value) {
    if (!npc || attribute < 0 || static_cast<size_t>(attribute) >= kAttributes) return;
    if (npc == protected_ && value < 0 && attribute == constants_.atr_hitpoints) return;
    const auto index = static_cast<uint32_t>(attribute);
    int32_t result = vm_.get_int(*npc, "C_NPC.ATTRIBUTE", index) + value;
    if (attribute == constants_.atr_hitpoints) {
        result = std::clamp(result, 0, vm_.get_int(*npc, "C_NPC.ATTRIBUTE",
                                                  static_cast<uint32_t>(constants_.atr_hitpoints_max)));
    } else if (attribute == constants_.atr_mana) {
        result = std::clamp(result, 0,
                            vm_.get_int(*npc, "C_NPC.ATTRIBUTE", static_cast<uint32_t>(constants_.atr_mana_max)));
    } else if (result < 0) {
        result = 0;
    }
    vm_.set_int(*npc, "C_NPC.ATTRIBUTE", result, index);
}

void Progression::set_talent(DaedalusInstance* npc, int32_t talent, int32_t skill) {
    if (!npc || talent < 0 || static_cast<size_t>(talent) >= kTalents) return;
    talents_for(npc).skill[static_cast<size_t>(talent)] = skill;
}

void Progression::install() {
    if (installed_) return;
    installed_ = true;
    vm_.register_external("NPC_CHANGEATTRIBUTE", [this](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        const int32_t attribute = v.pop_int();
        change_attribute(v.pop_instance(), attribute, value);
    });
    vm_.register_external("NPC_SETTALENTSKILL", [this](DaedalusVm& v) {
        const int32_t skill = v.pop_int();
        const int32_t talent = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        if (!npc || talent < 0 || static_cast<size_t>(talent) >= kTalents) return;
        int32_t& stored = talents_for(npc).skill[static_cast<size_t>(talent)];
        const int32_t old_skill = stored;
        stored = skill;
        if (skill_changed_ && old_skill != skill) skill_changed_(npc, talent, old_skill, skill);
    });
    vm_.register_external("NPC_SETTALENTVALUE", [this](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        const int32_t talent = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        if (!npc || talent < 0 || static_cast<size_t>(talent) >= kTalents) return;
        talents_for(npc).value[static_cast<size_t>(talent)] = value;
    });
    vm_.register_external("NPC_GETTALENTSKILL", [this](DaedalusVm& v) {
        const int32_t talent = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        v.push_int(talent_of(npc, static_cast<size_t>(std::max(talent, 0))));
    });
    vm_.register_external("NPC_GETTALENTVALUE", [this](DaedalusVm& v) {
        const int32_t talent = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        v.push_int(talent_value_of(npc, static_cast<size_t>(std::max(talent, 0))));
    });
    vm_.register_external("NPC_LEARNSPELL", [this](DaedalusVm& v) {
        const int32_t spell = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        if (!npc) return;
        std::vector<int32_t>& known = spells_[npc];
        if (std::find(known.begin(), known.end(), spell) == known.end()) known.push_back(spell);
    });
    auto text_message = [this](DaedalusVm::External previous) {
        return [this, previous](DaedalusVm& v) {
            const std::string text = v.pop_string();
            if (previous) {
                v.push_string(text);
                previous(v);
            }
            if (!text.empty()) {
                messages_.push_back(text);
                print_lines_.push_back(text);
            }
        };
    };
    auto screen_message = [this](DaedalusVm::External previous, bool queued) {
        return [this, previous, queued](DaedalusVm& v) {
            const int32_t seconds = v.pop_int();
            const std::string font = v.pop_string();
            const int32_t y = v.pop_int();
            const int32_t x = v.pop_int();
            const std::string text = v.pop_string();
            if (previous) {
                v.push_string(text);
                v.push_int(x);
                v.push_int(y);
                v.push_string(font);
                v.push_int(seconds);
                previous(v);
                v.pop_int();
            }
            if (!(queued && queued_ai_print_)) show_screen_message(text, x, y, font, seconds);
            v.push_int(1);
        };
    };
    vm_.register_external("PRINT", text_message(vm_.external("PRINT")));
    if (vm_.script().index_of("PRINTS_EXT") >= 0 && vm_.script().index_of("GCPRINTS_ALPHA") >= 0) {
        const int32_t font = vm_.script().index_of("PF_FONT");
        if (font >= 0 && !vm_.script().symbols[size_t(font)].strings.empty()) {
            stacked_font_ = to_upper_ascii(vm_.script().symbols[size_t(font)].strings[0]);
        }
        vm_.override_function("PRINTS_EXT", [this](DaedalusVm& v) {
            const uint32_t color = uint32_t(v.pop_int());
            const std::string text = v.pop_string();
            show_stacked_print(text, color);
        });
    }
    if (vm_.script().index_of("PRINTMULTI") >= 0) {
        vm_.register_external("PRINTMULTI", [this](DaedalusVm& v) {
            std::vector<std::string> texts;
            for (int i = 0; i < 5; ++i) texts.push_back(v.pop_string());
            std::erase_if(texts, [](const std::string& text) { return text.empty(); });
            if (texts.empty()) return;
            const std::string& text = texts[size_t(std::rand()) % texts.size()];
            messages_.push_back(text);
            print_lines_.push_back(text);
        });
    }
    vm_.register_external("PRINTSCREEN", screen_message(vm_.external("PRINTSCREEN"), false));
    vm_.register_external("INTRODUCECHAPTER", [this](DaedalusVm& v) {
        chapter_intro_.wait_ms = v.pop_int();
        chapter_intro_.sound = v.pop_string();
        chapter_intro_.texture = v.pop_string();
        chapter_intro_.subtitle = v.pop_string();
        chapter_intro_.title = v.pop_string();
        chapter_pending_ = true;
    });
    vm_.register_external("AI_PRINTSCREEN", screen_message(vm_.external("AI_PRINTSCREEN"), true));
    vm_.register_external("SND_PLAY", [this, previous = vm_.external("SND_PLAY")](DaedalusVm& v) {
        const std::string name = v.pop_string();
        if (previous) {
            v.push_string(name);
            previous(v);
        }
        if (!name.empty()) sounds_.push_back(to_upper_ascii(name));
    });
}

int32_t Progression::function_of(std::string_view name) const {
    const int32_t symbol = vm_.script().index_of(name);
    if (symbol < 0) return -1;
    return vm_.script().symbols[symbol].type == DaedalusType::Function ? symbol : -1;
}

int32_t Progression::invoke(int32_t function, DaedalusInstance* self, DaedalusInstance* other,
                            const std::function<void(DaedalusVm&)>& push, bool* ok) {
    if (ok) *ok = false;
    if (function < 0 || static_cast<size_t>(function) >= vm_.script().symbols.size()) {
        error_ = "no such script function";
        return 0;
    }
    const size_t depth = vm_.stack_size();
    DaedalusInstance* previous_self = vm_.global_instance("SELF");
    DaedalusInstance* previous_other = vm_.global_instance("OTHER");
    vm_.set_global_instance("SELF", self);
    vm_.set_global_instance("OTHER", other);
    vm_.clear_error();
    if (push) push(vm_);
    int32_t result = 0;
    const bool called = vm_.call(static_cast<uint32_t>(function));
    if (called && (vm_.script().symbols[function].flags & kDaedalusReturn) && vm_.stack_size() > depth) {
        result = vm_.pop_int();
    }
    vm_.truncate_stack(depth);
    vm_.set_global_instance("SELF", previous_self);
    vm_.set_global_instance("OTHER", previous_other);
    if (!called) {
        error_ = vm_.last_error().empty() ? "script call failed" : vm_.last_error();
    } else {
        error_.clear();
    }
    refresh_level();
    if (ok) *ok = called;
    return result;
}

bool Progression::give_experience(int32_t experience) {
    int32_t function = function_of("B_GIVEPLAYERXP");
    if (function < 0) function = function_of("B_GIVEXP");
    if (function < 0) {
        error_ = "the script has neither B_GivePlayerXP nor B_GiveXP";
        return false;
    }
    bool ok = false;
    invoke(function, hero_, hero_, [experience](DaedalusVm& v) { v.push_int(experience); }, &ok);
    return ok;
}

bool Progression::raise_attribute(int32_t attribute, int32_t points) {
    const int32_t function = function_of("B_RAISEATTRIBUTE");
    if (function < 0) {
        error_ = "the script has no B_RaiseAttribute";
        return false;
    }
    const uint32_t parameters = vm_.script().symbols[function].count;
    DaedalusInstance* hero = hero_;
    bool ok = false;
    invoke(function, hero_, hero_,
           [parameters, hero, attribute, points](DaedalusVm& v) {
               if (parameters >= 3) v.push_instance(hero);
               v.push_int(attribute);
               v.push_int(points);
           },
           &ok);
    return ok;
}

bool Progression::raise_fight_talent(int32_t talent, int32_t percent) {
    const int32_t function = function_of("B_RAISEFIGHTTALENT");
    if (function < 0) {
        error_ = "the script has no B_RaiseFightTalent";
        return false;
    }
    DaedalusInstance* hero = hero_;
    bool ok = false;
    invoke(function, hero_, hero_,
           [hero, talent, percent](DaedalusVm& v) {
               v.push_instance(hero);
               v.push_int(talent);
               v.push_int(percent);
           },
           &ok);
    return ok;
}

int32_t Progression::learn_cost_attribute(int32_t attribute) {
    const int32_t function = function_of("B_GETLEARNCOSTATTRIBUTE");
    if (function < 0) return 0;
    DaedalusInstance* hero = hero_;
    return invoke(function, hero_, hero_,
                  [hero, attribute](DaedalusVm& v) {
                      v.push_instance(hero);
                      v.push_int(attribute);
                  },
                  nullptr);
}

int32_t Progression::learn_cost_talent(int32_t talent, int32_t skill) {
    const int32_t function = function_of("B_GETLEARNCOSTTALENT");
    if (function < 0) return 0;
    DaedalusInstance* hero = hero_;
    return invoke(function, hero_, hero_,
                  [hero, talent, skill](DaedalusVm& v) {
                      v.push_instance(hero);
                      v.push_int(talent);
                      v.push_int(skill);
                  },
                  nullptr);
}

bool Progression::teach_attribute(DaedalusInstance* teacher, int32_t attribute, int32_t points,
                                  int32_t teacher_max) {
    const int32_t function = function_of("B_TEACHATTRIBUTEPOINTS");
    if (function < 0) {
        error_ = "the script has no B_TeachAttributePoints";
        return false;
    }
    DaedalusInstance* hero = hero_;
    bool ok = false;
    const int32_t result = invoke(function, teacher, hero_,
                                  [teacher, hero, attribute, points, teacher_max](DaedalusVm& v) {
                                      v.push_instance(teacher);
                                      v.push_instance(hero);
                                      v.push_int(attribute);
                                      v.push_int(points);
                                      v.push_int(teacher_max);
                                  },
                                  &ok);
    return ok && result != 0;
}

bool Progression::teach_fight_talent(DaedalusInstance* teacher, int32_t talent, int32_t percent,
                                     int32_t teacher_max) {
    const int32_t function = function_of("B_TEACHFIGHTTALENTPERCENT");
    if (function < 0) {
        error_ = "the script has no B_TeachFightTalentPercent";
        return false;
    }
    DaedalusInstance* hero = hero_;
    bool ok = false;
    const int32_t result = invoke(function, teacher, hero_,
                                  [teacher, hero, talent, percent, teacher_max](DaedalusVm& v) {
                                      v.push_instance(teacher);
                                      v.push_instance(hero);
                                      v.push_int(talent);
                                      v.push_int(percent);
                                      v.push_int(teacher_max);
                                  },
                                  &ok);
    return ok && result != 0;
}

bool Progression::teach_magic_circle(DaedalusInstance* teacher, int32_t circle) {
    return teach(teacher, "B_TEACHMAGICCIRCLE", circle);
}

bool Progression::teach(DaedalusInstance* teacher, std::string_view function_name, int32_t argument) {
    const int32_t function = function_of(to_upper_ascii(function_name));
    if (function < 0) {
        error_ = "the script has no " + std::string(function_name);
        return false;
    }
    DaedalusInstance* hero = hero_;
    bool ok = false;
    const int32_t result = invoke(function, teacher, hero_,
                                  [teacher, hero, argument](DaedalusVm& v) {
                                      v.push_instance(teacher);
                                      v.push_instance(hero);
                                      v.push_int(argument);
                                  },
                                  &ok);
    return ok && result != 0;
}

}
