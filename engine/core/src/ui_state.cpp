#include "gp/ui_state.h"

#include "gp/trade.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace gp {

const char* ui_log_tab_name(UiLogTab tab) {
    switch (tab) {
        case UiLogTab::Running: return "Current missions";
        case UiLogTab::Success: return "Completed missions";
        case UiLogTab::Failed: return "Failed missions";
        case UiLogTab::Notes: return "General information";
        case UiLogTab::Count: break;
    }
    return "";
}

const char* ui_item_category_name(UiItemCategory category) {
    switch (category) {
        case UiItemCategory::Weapons: return "Weapons";
        case UiItemCategory::Armor: return "Armour";
        case UiItemCategory::Runes: return "Runes";
        case UiItemCategory::Magic: return "Magic";
        case UiItemCategory::Food: return "Food";
        case UiItemCategory::Potions: return "Potions";
        case UiItemCategory::Documents: return "Documents";
        case UiItemCategory::Misc: return "Miscellaneous";
        case UiItemCategory::Count: break;
    }
    return "";
}

namespace {

int32_t script_constant(const DaedalusVm& vm, const char* name, int32_t fallback) {
    const int32_t symbol = vm.script().index_of(name);
    if (symbol < 0) return fallback;
    const DaedalusSymbol& entry = vm.script().symbols[size_t(symbol)];
    return entry.words.empty() ? fallback : entry.words[0];
}

std::string script_string(const DaedalusVm& vm, const char* name, size_t index) {
    const int32_t symbol = vm.script().index_of(name);
    if (symbol < 0) return {};
    const DaedalusSymbol& entry = vm.script().symbols[size_t(symbol)];
    return index < entry.strings.size() ? entry.strings[index] : std::string();
}

std::string split_text(const std::string& text, int32_t index) {
    if (index < 0) index = 0;
    size_t start = 0;
    for (int32_t i = 0; i < index; ++i) {
        const size_t next = text.find('|', start);
        if (next == std::string::npos) return {};
        start = next + 1;
    }
    const size_t end = text.find('|', start);
    return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

bool item_index(const std::string& name, std::string_view prefix, std::string_view suffix, int32_t& index) {
    if (name.size() <= prefix.size() + suffix.size()) return false;
    if (name.compare(0, prefix.size(), prefix) != 0) return false;
    if (!suffix.empty() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) return false;
    const std::string digits = name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos) return false;
    index = std::atoi(digits.c_str());
    return true;
}

int32_t hero_attribute(const UiLinks& links, const char* constant, int32_t fallback) {
    return links.vm->get_int(*links.hero, "C_NPC.ATTRIBUTE", uint32_t(script_constant(*links.vm, constant, fallback)));
}

int32_t hero_talent(const UiLinks& links, int32_t talent) {
    return links.talent ? links.talent(size_t(talent)) : 0;
}

std::string status_text(const UiLinks& links, const MenuItemDef& item) {
    if (!item.text[0].empty()) return item.text[0];
    DaedalusVm& vm = *links.vm;
    DaedalusInstance& hero = *links.hero;
    const std::string& name = item.name;
    int32_t index = 0;
    if (name == "MENU_ITEM_PLAYERGUILD") {
        const int32_t guild = vm.get_int(hero, "C_NPC.GUILD");
        const std::string guild_name = script_string(vm, "TXT_GUILDS", size_t(guild));
        return guild_name.empty() ? std::to_string(guild) : guild_name;
    }
    if (name == "MENU_ITEM_LEVEL") return std::to_string(vm.get_int(hero, "C_NPC.LEVEL"));
    if (name == "MENU_ITEM_EXP") return std::to_string(vm.get_int(hero, "C_NPC.EXP"));
    if (name == "MENU_ITEM_LEVEL_NEXT") return std::to_string(vm.get_int(hero, "C_NPC.EXP_NEXT"));
    if (name == "MENU_ITEM_LEARN") return std::to_string(vm.get_int(hero, "C_NPC.LP"));
    if (item_index(name, "MENU_ITEM_ATTRIBUTE_", "", index)) {
        switch (index) {
            case 1: return std::to_string(hero_attribute(links, "ATR_STRENGTH", 4));
            case 2: return std::to_string(hero_attribute(links, "ATR_DEXTERITY", 5));
            case 3:
                return std::to_string(hero_attribute(links, "ATR_MANA", 2)) + "/" +
                       std::to_string(hero_attribute(links, "ATR_MANA_MAX", 3));
            case 4:
                return std::to_string(hero_attribute(links, "ATR_HITPOINTS", 0)) + "/" +
                       std::to_string(hero_attribute(links, "ATR_HITPOINTS_MAX", 1));
            default: return {};
        }
    }
    if (item_index(name, "MENU_ITEM_ARMOR_", "", index)) {
        const char* constants[] = {"PROT_EDGE", "PROT_POINT", "PROT_FIRE", "PROT_MAGIC"};
        const int32_t fallbacks[] = {2, 6, 3, 5};
        if (index < 1 || index > 4) return {};
        const int32_t slot = script_constant(vm, constants[index - 1], fallbacks[index - 1]);
        return std::to_string(vm.get_int(hero, "C_NPC.PROTECTION", uint32_t(slot)));
    }
    if (item_index(name, "MENU_ITEM_TALENT_", "_TITLE", index)) {
        return script_string(vm, "TXT_TALENTS", size_t(index));
    }
    if (item_index(name, "MENU_ITEM_TALENT_", "_SKILL", index)) {
        const std::string levels = script_string(vm, "TXT_TALENTS_SKILLS", size_t(index));
        return levels.empty() ? std::string() : split_text(levels, hero_talent(links, index));
    }
    if (item_index(name, "MENU_ITEM_TALENT_", "", index)) {
        if (vm.script().index_of("C_NPC.HITCHANCE") < 0) {
            const int32_t function = vm.script().index_of("NPC_GETTALENTVALUE");
            if (index < 1 || function < 0) return {};
            const size_t depth = vm.stack_size();
            vm.push_instance(&hero);
            vm.push_int(index);
            int32_t value = 0;
            if (vm.call(uint32_t(function)) && vm.stack_size() > depth) value = vm.pop_int();
            vm.truncate_stack(depth);
            vm.clear_error();
            return std::to_string(value) + "%";
        }
        if (index < 1 || index > 5) return {};
        return std::to_string(vm.get_int(hero, "C_NPC.HITCHANCE", uint32_t(index - 1))) + "%";
    }
    return {};
}

struct StatusRow {
    size_t column = 0;
    int32_t y = 0;
    int32_t x = 0;
    bool heading = false;
    std::vector<std::pair<int32_t, std::string>> cells;
};

bool is_heading(const MenuItemDef& item) { return item.name.find("_HEADING") != std::string::npos; }

std::vector<int32_t> status_columns(const MenuDef& menu) {
    std::vector<int32_t> out;
    for (const MenuItemDef& item : menu.items) {
        if (!is_heading(item) || item.text[0].empty()) continue;
        if (std::find(out.begin(), out.end(), item.x) == out.end()) out.push_back(item.x);
    }
    std::sort(out.begin(), out.end());
    if (out.empty()) out.push_back(0);
    return out;
}

size_t column_of(const std::vector<int32_t>& columns, int32_t x) {
    size_t index = 0;
    for (size_t i = 0; i < columns.size(); ++i) {
        if (x >= columns[i]) index = i;
    }
    return index;
}

}

UiItemCategory ui_category_of(ItemCategory category) {
    switch (category) {
        case ItemCategory::Weapon: return UiItemCategory::Weapons;
        case ItemCategory::Armor: return UiItemCategory::Armor;
        case ItemCategory::Rune: return UiItemCategory::Runes;
        case ItemCategory::Magic: return UiItemCategory::Magic;
        case ItemCategory::Food: return UiItemCategory::Food;
        case ItemCategory::Potion: return UiItemCategory::Potions;
        case ItemCategory::Document: return UiItemCategory::Documents;
        default: return UiItemCategory::Misc;
    }
}

UiStatus build_ui_status(const UiLinks& links) {
    UiStatus out;
    if (!links.vm || !links.hero || !links.menus) return out;
    const MenuDef* menu = links.menus->menu("MENU_STATUS");
    if (!menu) return out;

    const std::vector<int32_t> columns = status_columns(*menu);
    std::vector<StatusRow> rows;
    for (const MenuItemDef& item : menu->items) {
        if (item.type != MenuItemType::Text) continue;
        const std::string text = status_text(links, item);
        if (text.empty()) continue;
        out.texts.emplace_back(item.name, text);
        const size_t column = column_of(columns, item.x);
        StatusRow* row = nullptr;
        for (StatusRow& candidate : rows) {
            if (candidate.y == item.y && candidate.column == column) row = &candidate;
        }
        if (!row) {
            rows.push_back({column, item.y, item.x, false, {}});
            row = &rows.back();
        }
        row->heading = row->heading || is_heading(item);
        row->x = std::min(row->x, item.x);
        row->cells.emplace_back(item.x, text);
    }
    if (rows.empty()) return out;

    std::sort(rows.begin(), rows.end(), [](const StatusRow& a, const StatusRow& b) {
        if (a.column != b.column) return a.column < b.column;
        return a.y == b.y ? a.x < b.x : a.y < b.y;
    });
    for (StatusRow& row : rows) {
        std::sort(row.cells.begin(), row.cells.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<UiSection>& column = row.column == 0 ? out.left : out.right;
        const int32_t start = columns[std::min(row.column, columns.size() - 1)];
        const bool last = row.column + 1 >= columns.size();
        const int32_t width = last ? kMenuVirtualSize - start - columns.front()
                                   : columns[row.column + 1] - start - kMenuVirtualSize / 16;
        if (row.heading || column.empty()) {
            UiSection section;
            section.x = start;
            section.y = row.y;
            section.width = width;
            if (row.heading) section.title = row.cells.front().second;
            column.push_back(std::move(section));
            if (row.heading) continue;
        }
        UiRow entry;
        entry.y = row.y;
        entry.label = row.cells.front().second;
        if (row.cells.size() > 1) entry.value = row.cells.back().second;
        for (size_t i = 1; i + 1 < row.cells.size(); ++i) {
            if (entry.extra.empty()) entry.extra_x = row.cells[i].first;
            entry.extra += entry.extra.empty() ? row.cells[i].second : " " + row.cells[i].second;
        }
        column.back().rows.push_back(std::move(entry));
    }
    return out;
}

UiJournal build_ui_journal(const UiLinks& links) {
    UiJournal out;
    const int minutes = int(links.minutes_of_day);
    out.day = links.day;
    out.hour = (minutes / 60) % 24;
    out.minute = minutes % 60;
    static const char* tab_items[] = {"MENU_ITEM_SEL_MISSIONS_ACT", "MENU_ITEM_SEL_MISSIONS_OLD",
                                      "MENU_ITEM_SEL_MISSIONS_FAILED", "MENU_ITEM_SEL_LOG"};
    if (links.menus) {
        if (const MenuDef* menu = links.menus->menu("MENU_LOG")) {
            for (size_t i = 0; i < size_t(UiLogTab::Count); ++i) {
                if (const MenuItemDef* item = menu->item(tab_items[i])) out.tab_titles[i] = item->text[0];
            }
            if (const MenuItemDef* item = menu->item("MENU_ITEM_DAY_TITLE")) out.day_label = item->text[0];
            if (const MenuItemDef* item = menu->item("MENU_ITEM_TIME_TITLE")) out.time_label = item->text[0];
        }
    }
    for (size_t i = 0; i < size_t(UiLogTab::Count); ++i) {
        if (out.tab_titles[i].empty()) out.tab_titles[i] = ui_log_tab_name(UiLogTab(i));
    }
    if (!links.journal) return out;
    for (const JournalTopic& topic : *links.journal) {
        UiLogTab tab = UiLogTab::Notes;
        if (topic.mission) {
            if (topic.status == JournalStatus::Running) {
                tab = UiLogTab::Running;
            } else if (topic.status == JournalStatus::Success) {
                tab = UiLogTab::Success;
            } else if (topic.status == JournalStatus::Failed) {
                tab = UiLogTab::Failed;
            } else {
                continue;
            }
        }
        UiLogEntry entry;
        entry.title = topic.name;
        for (const JournalEntry& note : topic.entries) entry.notes.push_back(note.text);
        out.tabs[size_t(tab)].push_back(std::move(entry));
    }
    return out;
}

UiItem build_ui_item(ItemCatalog& catalog, int32_t item, int amount, bool equipped) {
    UiItem out;
    out.item = item;
    out.amount = amount;
    out.equipped = equipped;
    const ItemDef* def = catalog.def(item);
    if (!def) return out;
    out.name = def->name.empty() ? def->instance : def->name;
    out.description = def->description;
    out.visual = def->visual;
    out.value = def->value;
    out.weight = def->weight;
    out.category = ui_category_of(def->category);
    out.kind = def->kind;
    out.rot_x = def->inv_rot_x;
    out.rot_y = def->inv_rot_y;
    out.rot_z = def->inv_rot_z;
    out.zbias = def->inv_zbias;
    out.animate = def->inv_animate;
    for (size_t i = 0; i < kItemTextRows; ++i) {
        if (def->text[i].empty() && def->count[i] == 0) continue;
        UiRow row;
        row.label = def->text[i];
        row.y = int32_t(i);
        if (def->count[i] != 0) row.value = std::to_string(def->count[i]);
        out.info.push_back(std::move(row));
    }
    return out;
}

int32_t ui_currency_item(ItemCatalog& catalog) {
    return trade_currency_item(catalog);
}

int ui_item_price(ItemCatalog& catalog, int32_t item, bool selling) {
    Trade trade(catalog);
    if (trade.barter()) return trade.offer_piece_value(selling, item);
    return selling ? trade.sell_price(item) : trade.buy_price(item);
}

UiInventory build_ui_inventory(ItemCatalog& catalog, const Inventory& inventory) {
    UiInventory out;
    const int32_t currency = ui_currency_item(catalog);
    if (const ItemDef* def = currency >= 0 ? catalog.def(currency) : nullptr) out.currency = def->name;
    for (const InventoryEntry& stack : inventory.entries(catalog)) {
        if (stack.item == currency) {
            out.gold += stack.count;
            continue;
        }
        UiItem item = build_ui_item(catalog, stack.item, stack.count, stack.equipped);
        out.weight += item.weight * item.amount;
        out.items.push_back(std::move(item));
    }
    if (out.gold > 0) out.currency_stack = build_ui_item(catalog, currency, out.gold, false);
    std::stable_sort(out.items.begin(), out.items.end(), [](const UiItem& a, const UiItem& b) {
        if (a.category != b.category) return a.category < b.category;
        if (a.kind != b.kind) return a.kind < b.kind;
        return a.value > b.value;
    });
    static const EquipSlot slots[] = {EquipSlot::Melee,    EquipSlot::Ranged,   EquipSlot::Armor, EquipSlot::Amulet,
                                      EquipSlot::RingLeft, EquipSlot::RingRight, EquipSlot::Belt};
    for (EquipSlot slot : slots) {
        const int32_t item = inventory.equipped(slot);
        out.equipment.push_back(item >= 0 ? build_ui_item(catalog, item, 1, true) : UiItem{});
    }
    for (size_t i = 0; i < kSpellSlots; ++i) {
        const int32_t item = inventory.equipped(EquipSlot(size_t(EquipSlot::Spell0) + i));
        out.spells.push_back(item >= 0 ? build_ui_item(catalog, item, 1, true) : UiItem{});
    }
    return out;
}

UiTrade build_ui_trade(ItemCatalog& catalog, const Inventory& player, const Inventory& merchant,
                       std::string partner) {
    UiTrade out;
    out.partner = std::move(partner);
    out.player = build_ui_inventory(catalog, player);
    out.merchant = build_ui_inventory(catalog, merchant);
    std::erase_if(out.merchant.items, [&catalog](const UiItem& item) {
        const ItemDef* def = catalog.def(item.item);
        return !def || !trader_lists_item(*def, item.equipped);
    });
    for (UiItem& item : out.player.items) item.price = ui_item_price(catalog, item.item, true);
    for (UiItem& item : out.merchant.items) item.price = ui_item_price(catalog, item.item, false);
    return out;
}

UiMenu build_ui_menu(MenuScript& menus, std::string_view name, bool in_game) {
    UiMenu out;
    const MenuDef* def = menus.menu(name);
    if (!def) return out;
    out.name = def->name;
    out.back_pic = def->back_pic;
    for (const MenuItemDef& item : def->items) {
        if (in_game ? !item.shown_in_game() : !item.shown_out_of_game()) continue;
        if (item.text[0].empty()) {
            if (!item.back_pic.empty()) {
                out.title_pic = item.back_pic;
                out.title_x = item.x;
                out.title_y = item.y;
                out.title_width = item.width;
                out.title_height = item.height;
            }
            continue;
        }
        if (!item.selectable()) {
            if (out.title.empty()) {
                out.title = item.text[0];
                out.title_x = item.x;
                out.title_y = item.y;
                out.title_width = item.width;
                out.title_height = item.height;
            }
            continue;
        }
        UiMenuEntry entry;
        entry.label = item.text[0];
        entry.hint = item.text[1];
        entry.action = item.action[0];
        entry.target = item.action_target[0];
        entry.x = item.x;
        entry.y = item.y;
        entry.width = item.width;
        entry.height = item.height;
        entry.centered = item.centered();
        entry.execute = item.event_function[kMenuEventExecute];
        entry.enabled = entry.action == kMenuActionBack || entry.target == "LEAVE_GAME" ||
                        entry.target == "MENU_LEAVE_GAME" || entry.target == "NEW_GAME" ||
                        entry.target == "MENU_SAVEGAME_LOAD" || entry.target == "MENU_SAVEGAME_SAVE" ||
                        entry.target == "MENU_OPTIONS" || entry.execute > 0;
        out.entries.push_back(std::move(entry));
    }
    return out;
}

std::vector<UiSaveSlot> build_ui_save_slots(MenuScript& menus, bool saving) {
    std::vector<UiSaveSlot> out;
    const MenuDef* def = menus.menu(saving ? "MENU_SAVEGAME_SAVE" : "MENU_SAVEGAME_LOAD");
    if (!def) return out;
    for (const MenuItemDef& item : def->items) {
        int32_t index = 0;
        if (!item_index(item.name, saving ? "MENUITEM_SAVE_SLOT" : "MENUITEM_LOAD_SLOT", "", index)) continue;
        UiSaveSlot slot;
        slot.name = item.text[0];
        slot.hint = item.text[1];
        out.push_back(std::move(slot));
    }
    return out;
}

std::vector<std::string> ui_loading_images(std::string_view world) {
    std::vector<std::string> out;
    std::string base(world);
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos) base.resize(dot);
    for (char& c : base) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    if (!base.empty()) out.push_back("LOADING_" + base + ".TGA");
    out.push_back("LOADING.TGA");
    return out;
}

void build_ui_hud(const UiLinks& links, UiHud& hud) {
    hud.bars.breath = links.breath;
    hud.bars.breath_max = links.breath_max;
    hud.bars.diving = links.diving;
    if (!links.vm || !links.hero) return;
    hud.bars.health = float(hero_attribute(links, "ATR_HITPOINTS", 0));
    hud.bars.health_max = float(hero_attribute(links, "ATR_HITPOINTS_MAX", 1));
    hud.bars.mana = float(hero_attribute(links, "ATR_MANA", 2));
    hud.bars.mana_max = float(hero_attribute(links, "ATR_MANA_MAX", 3));
}

void layout_ui_status_mobile(UiStatus& status) {
    constexpr int32_t kHeadings[] = {914, 3371, 5542};
    constexpr int32_t kHeadingStep = 2314;
    constexpr int32_t kFirstRow = 457;
    constexpr int32_t kRowPitch = 286;
    constexpr int32_t kSourcePitch = 300;
    struct Column {
        int32_t x;
        int32_t value_edge;
        int32_t title_x;
        int32_t title_width;
        int32_t extra_x;
    };
    constexpr Column kColumns[] = {{654, 2860, 654, 2370, 0}, {3391, 7538, 3381, 4147, 5556}};
    for (int column = 0; column < 2; ++column) {
        std::vector<UiSection>& sections = column == 0 ? status.left : status.right;
        const Column& target = kColumns[column];
        for (size_t index = 0; index < sections.size(); ++index) {
            UiSection& section = sections[index];
            const int32_t heading = index < std::size(kHeadings)
                                        ? kHeadings[index]
                                        : kHeadings[std::size(kHeadings) - 1] +
                                              int32_t(index + 1 - std::size(kHeadings)) * kHeadingStep;
            const int32_t first = section.rows.empty() ? 0 : section.rows.front().y;
            const int32_t source_x = section.x;
            const int32_t source_width = std::max(section.width, 1);
            for (UiRow& row : section.rows) {
                const int32_t slot = (row.y - first + kSourcePitch / 2) / kSourcePitch;
                row.y = heading + kFirstRow + slot * kRowPitch;
                if (row.extra_x > 0) {
                    row.extra_x = target.extra_x > 0
                                      ? target.extra_x
                                      : target.x + (row.extra_x - source_x) * (target.value_edge - target.x) /
                                                       source_width;
                }
            }
            section.y = heading;
            section.x = target.x;
            section.width = target.value_edge - target.x;
            section.title_x = target.title_x;
            section.title_width = target.title_width;
        }
    }
}

bool build_ui_state(const UiLinks& links, UiState& state) {
    if (!links.vm || !links.hero) return false;
    build_ui_hud(links, state.hud);
    state.status = build_ui_status(links);
    layout_ui_status_mobile(state.status);
    state.journal = build_ui_journal(links);
    if (links.catalog && links.inventory) {
        state.inventory = build_ui_inventory(*links.catalog, *links.inventory);
    }
    const DaedalusScript& script = links.vm->script();
    const auto script_text = [&script](const char* name) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0 || script.symbols[size_t(symbol)].strings.empty()) return std::string();
        return script.symbols[size_t(symbol)].strings[0];
    };
    state.inventory.currency_prefix = script_text("NAME_CURRENCY");
    state.inventory_font = script_text("TEXT_FONT_INVENTORY");
    state.default_font = script_text("TEXT_FONT_DEFAULT");
    return true;
}

}

namespace gp {

namespace {

struct GothicOneMap {
    const char* item;
    const char* world;
    const char* texture;
    float left;
    float top;
    float right;
    float bottom;
};

constexpr GothicOneMap kGothicOneMaps[] = {
    {"ITWROMMAP", "WORLD.ZEN", "MAP_OLDMINE.TGA", -61183, 43524, 17121, -18838},
    {"ITWRWORLDMAP", "WORLD.ZEN", "MAP_WORLD.TGA", -74595, 54534, 73419, -55616},
    {"ITWROCMAP", "WORLD.ZEN", "MAP_OLDCAMP.TGA", -12327, 8217, 11565, -9563},
    {"ITWRNCMAP", "WORLD.ZEN", "MAP_NEWCAMP.TGA", -64683, 15903, -41659, -1230},
    {"ITWRPSIMAP", "WORLD.ZEN", "MAP_PSICAMP.TGA", 33726, 3063, 66401, -21252},
    {"ITWRFOCUSMAPPSI", "WORLD.ZEN", "MAP_WORLD_FOCUSPSI.TGA", -4197, 44410, 80640, -40430},
    {"ITWRFOCIMAP", "WORLD.ZEN", "MAP_WORLD_FOKI.TGA", -74595, 54534, 73419, -55616},
    {"ITWRWORLDMAP_ORC", "WORLD.ZEN", "MAP_WORLD_ORC.TGA", -74595, 54534, 73419, -55616},
    {"ITWRTEMPLEMAP", "ORCTEMPEL.ZEN", "MAP_TEMPLE.TGA", -19307, 33240, 45058, -14660},
};

}

std::vector<UiMap> ui_owned_maps_gothic1(ItemCatalog& catalog, const Inventory& inventory) {
    std::vector<UiMap> out;
    for (const InventoryStack& stack : inventory.category(catalog, ItemCategory::Document)) {
        const ItemDef* def = catalog.def(stack.item);
        if (!def || stack.count <= 0) continue;
        for (const GothicOneMap& map : kGothicOneMaps) {
            if (def->instance != map.item) continue;
            const bool known = std::any_of(out.begin(), out.end(), [&](const UiMap& m) { return m.item == stack.item; });
            if (known) break;
            UiMap entry;
            entry.item = stack.item;
            entry.world = map.world;
            entry.texture = map.texture;
            entry.left = map.left;
            entry.top = map.top;
            entry.right = map.right;
            entry.bottom = map.bottom;
            out.push_back(std::move(entry));
            break;
        }
    }
    return out;
}

std::string ui_map_marker_texture(float hero_yaw_degrees) {
    float azimuth = -hero_yaw_degrees;
    while (azimuth > 180.0f) azimuth -= 360.0f;
    while (azimuth <= -180.0f) azimuth += 360.0f;
    if (std::fabs(azimuth) <= 22.5f) return "O.TGA";
    if (azimuth <= -157.5f || azimuth > 157.5f) return "U.TGA";
    if (azimuth < 0) {
        if (azimuth > -67.5f) return "RO.TGA";
        if (azimuth > -112.5f) return "R.TGA";
        return "RU.TGA";
    }
    if (azimuth <= 67.5f) return "LO.TGA";
    if (azimuth <= 112.5f) return "L.TGA";
    return "LU.TGA";
}

UiMapMarker ui_map_marker(const UiMap& map, std::string_view current_world, float hero_x, float hero_z,
                          float hero_yaw_degrees) {
    UiMapMarker marker;
    const std::string world = to_upper_ascii(std::string(current_world));
    const std::string wanted = to_upper_ascii(map.world);
    const auto file = [](const std::string& path) {
        const size_t slash = path.find_last_of("\\/");
        return slash == std::string::npos ? path : path.substr(slash + 1);
    };
    if (file(world) != file(wanted)) return marker;
    const float width = map.right - map.left;
    const float height = map.top - map.bottom;
    if (width == 0 || height == 0) return marker;
    marker.x = (hero_x - map.left) / width;
    marker.y = 1.0f - (hero_z - map.bottom) / height;
    marker.shown = marker.x >= 0 && marker.x <= 1 && marker.y >= 0 && marker.y <= 1;
    marker.texture = ui_map_marker_texture(hero_yaw_degrees);
    return marker;
}

}
