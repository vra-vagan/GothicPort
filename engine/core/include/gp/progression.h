#pragma once

#include "gp/daedalus.h"
#include "gp/population.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gp {

constexpr size_t kAttributes = 8;
constexpr size_t kHitChances = 5;
constexpr size_t kTalents = 32;

struct ProgressionConstants {
    int32_t atr_hitpoints = 0;
    int32_t atr_hitpoints_max = 1;
    int32_t atr_mana = 2;
    int32_t atr_mana_max = 3;
    int32_t atr_strength = 4;
    int32_t atr_dexterity = 5;
    int32_t talent_1h = 1;
    int32_t talent_2h = 2;
    int32_t talent_bow = 3;
    int32_t talent_crossbow = 4;
    int32_t talent_mage = 7;
    int32_t talent_count = 12;
    int32_t hp_per_level = 12;
    int32_t lp_per_level = 10;
};

struct ScreenMessage {
    std::string text;
    int32_t x = -1;
    int32_t y = -1;
    std::string font;
    float seconds = 0;
    float remaining = 0;
};

struct StackedPrint {
    int32_t id = 0;
    std::string text;
    std::string font;
    uint32_t color = 0xFFFFFFFF;
    float age = 0;
    float alpha = 0;
    float y = 5000;
    float from_y = 5000;
    float to_y = 4830;
    float move_age = 0;
    int32_t offset = 0;
};

struct ChapterIntro {
    std::string title;
    std::string subtitle;
    std::string texture;
    std::string sound;
    int32_t wait_ms = 0;
};

class Progression {
public:
    Progression(DaedalusVm& vm, DaedalusInstance* hero);

    void install();
    void set_hero(DaedalusInstance* hero);
    DaedalusInstance* hero() const { return hero_; }

    int attribute(size_t index) const;
    int level() const;
    int experience() const;
    int experience_next() const;
    int learn_points() const;
    int talent(size_t index) const;
    bool leveled_up();

    int attribute_of(const DaedalusInstance* npc, size_t index) const;
    int hit_chance(size_t talent) const;
    int talent_value(size_t index) const;
    int talent_of(const DaedalusInstance* npc, size_t index) const;
    int talent_value_of(const DaedalusInstance* npc, size_t index) const;
    int magic_circle() const;
    std::vector<int32_t> spells() const;
    std::vector<int32_t> spells_of(const DaedalusInstance* npc) const;

    bool give_experience(int32_t experience);
    bool raise_attribute(int32_t attribute, int32_t points);
    bool raise_fight_talent(int32_t talent, int32_t percent);
    void change_attribute(DaedalusInstance* npc, int32_t attribute, int32_t value);
    void set_protected(const DaedalusInstance* npc) { protected_ = npc; }
    void set_talent(DaedalusInstance* npc, int32_t talent, int32_t skill);

    int32_t learn_cost_attribute(int32_t attribute);
    int32_t learn_cost_talent(int32_t talent, int32_t skill);
    bool teach_attribute(DaedalusInstance* teacher, int32_t attribute, int32_t points, int32_t teacher_max);
    bool teach_fight_talent(DaedalusInstance* teacher, int32_t talent, int32_t percent, int32_t teacher_max);
    bool teach_magic_circle(DaedalusInstance* teacher, int32_t circle);
    bool teach(DaedalusInstance* teacher, std::string_view function, int32_t argument);

    const std::vector<std::string>& messages() const { return messages_; }
    std::vector<std::string> take_print_lines() { return std::exchange(print_lines_, {}); }
    const std::vector<std::string>& sounds() const { return sounds_; }
    void clear_messages();
    const std::vector<ScreenMessage>& screen_messages() const { return screen_messages_; }
    const std::vector<StackedPrint>& stacked_prints() const { return stacked_prints_; }
    void show_stacked_print(const std::string& text, uint32_t color);
    void show_message(const std::string& text, float seconds);
    void show_screen_message(const std::string& text, int32_t x, int32_t y, const std::string& font, int32_t seconds);
    void set_queued_ai_print(bool queued) { queued_ai_print_ = queued; }
    void update_screen_messages(float seconds);
    bool take_chapter_intro(ChapterIntro& intro);
    bool chapter_pending() const { return chapter_pending_; }
    void introduce_chapter(ChapterIntro intro) {
        chapter_intro_ = std::move(intro);
        chapter_pending_ = true;
    }

    void adopt_talents(const std::vector<LoadTalent>& talents);
    bool talents_of_npc(const DaedalusInstance* npc, std::array<int32_t, kTalents>& skills,
                        std::array<int32_t, kTalents>& values) const;
    void set_skill_changed(std::function<void(DaedalusInstance*, int32_t, int32_t, int32_t)> changed) {
        skill_changed_ = std::move(changed);
    }
    const std::string& attribute_name(size_t index) const;
    const std::string& talent_name(size_t index) const;
    const ProgressionConstants& constants() const { return constants_; }
    const std::string& last_error() const { return error_; }

private:
    struct Talents {
        std::array<int32_t, kTalents> skill{};
        std::array<int32_t, kTalents> value{};
    };

    Talents& talents_for(const DaedalusInstance* npc);
    const Talents* talents_of(const DaedalusInstance* npc) const;
    int32_t invoke(int32_t function, DaedalusInstance* self, DaedalusInstance* other,
                   const std::function<void(DaedalusVm&)>& push, bool* ok);
    int32_t function_of(std::string_view name) const;
    int member(const DaedalusInstance* npc, const char* name, uint32_t index = 0) const;
    void refresh_level();

    DaedalusVm& vm_;
    DaedalusInstance* hero_ = nullptr;
    ProgressionConstants constants_;
    std::unordered_map<const DaedalusInstance*, Talents> talents_;
    std::unordered_map<const DaedalusInstance*, std::vector<int32_t>> spells_;
    std::vector<std::string> messages_;
    std::vector<std::string> print_lines_;
    std::vector<ScreenMessage> screen_messages_;
    std::vector<StackedPrint> stacked_prints_;
    int32_t stacked_count_ = 0;
    int32_t stacked_serial_ = 0;
    std::string stacked_font_ = "FONT_OLD_10_WHITE.TGA";
    ChapterIntro chapter_intro_;
    bool chapter_pending_ = false;
    bool queued_ai_print_ = false;
    std::function<void(DaedalusInstance*, int32_t, int32_t, int32_t)> skill_changed_;
    std::vector<std::string> sounds_;
    std::vector<std::string> attribute_names_;
    std::vector<std::string> talent_names_;
    int32_t level_ = 0;
    bool installed_ = false;
    bool leveled_up_ = false;
    std::string error_;
    const DaedalusInstance* protected_ = nullptr;
};

}
