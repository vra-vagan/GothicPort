#pragma once

#include "gp/daedalus.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/journal.h"
#include "gp/menu_def.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <string_view>
#include <vector>

namespace gp {

struct UiBars {
    float health = 0;
    float health_max = 0;
    float mana = 0;
    float mana_max = 0;
    float breath = 0;
    float breath_max = 0;
    bool diving = false;
};

struct UiFocus {
    std::string name;
    float health = 0;
    float health_max = 0;
    bool visible = false;
};

struct UiHud {
    UiBars bars;
    UiFocus focus;
    std::string portrait_texture = "HUM_HEAD_V18_C0.TGA";
    bool hidden = false;
    bool health_moved = false;
    bool mana_moved = false;
    bool focus_moved = false;
    float health_alpha = 1.0f;
    float mana_alpha = 1.0f;
    float focus_alpha = 1.0f;
};

struct UiRow {
    std::string label;
    std::string value;
    std::string extra;
    int32_t y = 0;
    int32_t extra_x = 0;
};

struct UiSection {
    std::string title;
    std::vector<UiRow> rows;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t title_x = 0;
    int32_t title_width = 0;
};

struct UiStatus {
    std::vector<UiSection> left;
    std::vector<UiSection> right;
    std::vector<std::pair<std::string, std::string>> texts;
};

struct UiLogEntry {
    std::string title;
    std::vector<std::string> notes;
};

enum class UiLogTab : uint8_t { Running, Success, Failed, Notes, Count };

struct UiJournal {
    std::vector<UiLogEntry> tabs[size_t(UiLogTab::Count)];
    std::string tab_titles[size_t(UiLogTab::Count)];
    std::string day_label;
    std::string time_label;
    int day = 0;
    int hour = 0;
    int minute = 0;
};

enum class UiItemCategory : uint8_t { Weapons, Armor, Runes, Magic, Food, Potions, Documents, Misc, Count };

struct UiItem {
    std::string name;
    std::string description;
    std::vector<UiRow> info;
    std::string visual;
    int32_t item = -1;
    int amount = 1;
    int value = 0;
    int weight = 0;
    int price = 0;
    UiItemCategory category = UiItemCategory::Misc;
    ItemKind kind = ItemKind::Misc;
    int32_t rot_x = 0;
    int32_t rot_y = 0;
    int32_t rot_z = 0;
    int32_t zbias = 0;
    bool animate = false;
    bool equipped = false;
};

struct UiInventory {
    std::vector<UiItem> items;
    std::vector<UiItem> equipment;
    std::vector<UiItem> spells;
    std::string currency;
    std::string currency_prefix;
    UiItem currency_stack;
    int gold = 0;
    int weight = 0;
};

struct UiTrade {
    std::string partner;
    UiInventory player;
    UiInventory merchant;
    bool barter = false;
    UiInventory player_offer;
    UiInventory merchant_offer;
    int player_value = 0;
    int merchant_value = 0;
};

enum class UiDialogueMode : uint8_t { Closed, Topics, Line };

struct UiDialogueChoice {
    std::string text;
    int32_t info = -1;
    size_t index = 0;
    bool choice = false;
    bool end = false;
};

struct UiDialogueLine {
    std::string speaker;
    std::string text;
    std::string sound;
    bool hero = false;
};

struct UiDialogue {
    UiDialogueMode mode = UiDialogueMode::Closed;
    std::string partner;
    std::vector<UiDialogueChoice> topics;
    UiDialogueLine line;
    bool trade = false;
};

struct UiMenuEntry {
    std::string label;
    std::string hint;
    std::string target;
    int32_t action = 0;
    int32_t execute = 0;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    bool centered = true;
    bool enabled = true;
};

struct UiMenu {
    std::string name;
    std::string back_pic;
    std::string title_pic;
    std::string title;
    int32_t title_x = 0;
    int32_t title_y = 0;
    int32_t title_width = 0;
    int32_t title_height = 0;
    std::vector<UiMenuEntry> entries;
};

struct UiSaveSlot {
    std::string name;
    std::string hint;
    std::string world;
    std::string saved;
    std::string play_time;
    std::string thumbnail;
    int day = 0;
    int hour = 0;
    int minute = 0;
    bool used = false;
};

struct UiMap {
    int32_t item = -1;
    std::string world;
    std::string texture;
    float left = 0;
    float top = 0;
    float right = 0;
    float bottom = 0;
};

struct UiMapMarker {
    bool shown = false;
    float x = 0;
    float y = 0;
    std::string texture;
};

struct UiState {
    UiHud hud;
    UiStatus status;
    UiJournal journal;
    UiInventory inventory;
    std::string inventory_font;
    std::string default_font;
};

struct UiLinks {
    DaedalusVm* vm = nullptr;
    DaedalusInstance* hero = nullptr;
    ItemCatalog* catalog = nullptr;
    const Inventory* inventory = nullptr;
    MenuScript* menus = nullptr;
    const std::vector<JournalTopic>* journal = nullptr;
    std::function<int32_t(size_t)> talent;
    int day = 0;
    float minutes_of_day = 600;
    float breath = 0;
    float breath_max = 0;
    bool diving = false;
};

const char* ui_log_tab_name(UiLogTab tab);
const char* ui_item_category_name(UiItemCategory category);
UiItemCategory ui_category_of(ItemCategory category);

bool build_ui_state(const UiLinks& links, UiState& state);
void build_ui_hud(const UiLinks& links, UiHud& hud);
UiStatus build_ui_status(const UiLinks& links);
void layout_ui_status_mobile(UiStatus& status);
UiJournal build_ui_journal(const UiLinks& links);
UiInventory build_ui_inventory(ItemCatalog& catalog, const Inventory& inventory);
UiItem build_ui_item(ItemCatalog& catalog, int32_t item, int amount, bool equipped);
UiMenu build_ui_menu(MenuScript& menus, std::string_view name, bool in_game);
std::vector<UiSaveSlot> build_ui_save_slots(MenuScript& menus, bool saving);
UiTrade build_ui_trade(ItemCatalog& catalog, const Inventory& player, const Inventory& merchant,
                       std::string partner);
int32_t ui_currency_item(ItemCatalog& catalog);
int ui_item_price(ItemCatalog& catalog, int32_t item, bool selling);
std::vector<std::string> ui_loading_images(std::string_view world);
std::vector<UiMap> ui_owned_maps_gothic1(ItemCatalog& catalog, const Inventory& inventory);
std::string ui_map_marker_texture(float hero_yaw_degrees);
UiMapMarker ui_map_marker(const UiMap& map, std::string_view current_world, float hero_x, float hero_z,
                          float hero_yaw_degrees);

}
