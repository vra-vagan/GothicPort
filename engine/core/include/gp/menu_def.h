#pragma once

#include "gp/daedalus.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr int32_t kMenuVirtualSize = 8192;
constexpr size_t kMenuItemTexts = 10;
constexpr size_t kMenuItemActions = 5;
constexpr size_t kMenuItemEvents = 10;
constexpr size_t kMenuEventExecute = 1;

enum class MenuItemType : uint8_t { Undefined, Text, Slider, Input, Cursor, ChoiceBox, Button, ListBox };

enum MenuItemFlag : int32_t {
    kMenuItemChromaKeyed = 1 << 0,
    kMenuItemTransparent = 1 << 1,
    kMenuItemSelectable = 1 << 2,
    kMenuItemMovable = 1 << 3,
    kMenuItemCentered = 1 << 4,
    kMenuItemDisabled = 1 << 5,
    kMenuItemFade = 1 << 6,
    kMenuItemEffects = 1 << 7,
    kMenuItemOutGameOnly = 1 << 8,
    kMenuItemInGameOnly = 1 << 9,
    kMenuItemPerfOption = 1 << 10,
    kMenuItemMultiline = 1 << 11,
    kMenuItemNeedsApply = 1 << 12,
    kMenuItemNeedsRestart = 1 << 13,
    kMenuItemExtended = 1 << 14,
};

enum MenuAction : int32_t {
    kMenuActionNone = 0,
    kMenuActionBack = 1,
    kMenuActionStartMenu = 2,
    kMenuActionStartItem = 3,
    kMenuActionClose = 4,
    kMenuActionConcatMenu = 5,
    kMenuActionDelete = 6,
    kMenuActionCommands = 7,
};

struct MenuItemDef {
    std::string name;
    std::string font;
    std::string back_pic;
    std::array<std::string, kMenuItemTexts> text;
    std::array<int32_t, kMenuItemActions> action{};
    std::array<std::string, kMenuItemActions> action_target;
    std::array<int32_t, kMenuItemEvents> event_function{};
    MenuItemType type = MenuItemType::Undefined;
    int32_t flags = 0;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = -1;
    int32_t height = -1;
    std::string option;
    std::string option_section;
    std::array<float, 4> user_float{};
    std::array<std::string, 4> user_string;

    bool has(int32_t flag) const { return (flags & flag) != 0; }
    bool centered() const { return has(kMenuItemCentered); }
    bool selectable() const { return has(kMenuItemSelectable); }
    bool multiline() const { return has(kMenuItemMultiline); }
    bool shown_in_game() const { return !has(kMenuItemOutGameOnly); }
    bool shown_out_of_game() const { return !has(kMenuItemInGameOnly); }
};

struct MenuDef {
    std::string name;
    std::string back_pic;
    std::string music;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = kMenuVirtualSize;
    int32_t height = kMenuVirtualSize;
    int32_t flags = 0;
    std::vector<MenuItemDef> items;

    const MenuItemDef* item(std::string_view item_name) const;
};

class MenuScript {
public:
    bool load(const std::string& game_dir, std::string* error = nullptr);
    bool load_data(std::span<const std::byte> data, std::string* error = nullptr);
    bool loaded() const { return vm_ != nullptr; }

    const MenuDef* menu(std::string_view name);
    std::vector<std::string> names();
    bool call_event(int32_t function, const std::function<void(const std::string& video)>& play_video,
                    const std::function<void(const std::string& external)>& apply = {});
    int32_t int_constant(std::string_view name, int32_t fallback) const;
    std::string string_constant(std::string_view name, std::string fallback) const;
    void set_item_text(std::string_view item, std::string text);

private:
    std::unique_ptr<DaedalusScript> script_;
    std::unique_ptr<DaedalusVm> vm_;
    std::unordered_map<std::string, MenuDef> menus_;
    std::unordered_map<std::string, std::string> item_texts_;
};

const char* menu_item_type_name(MenuItemType type);

}
