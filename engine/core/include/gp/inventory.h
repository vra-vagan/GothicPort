#pragma once

#include "gp/daedalus.h"
#include "gp/item.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace gp {

class Vfs;

constexpr size_t kSpellSlots = 9;

enum class EquipSlot : uint8_t {
    Melee,
    Ranged,
    Shield,
    Armor,
    Amulet,
    RingLeft,
    RingRight,
    Belt,
    Spell0,
    Spell1,
    Spell2,
    Spell3,
    Spell4,
    Spell5,
    Spell6,
    Spell7,
    Spell8,
};

constexpr size_t kEquipSlots = static_cast<size_t>(EquipSlot::Spell8) + 1;

struct InventoryStack {
    int32_t item = -1;
    int32_t count = 0;
};

struct InventoryEntry {
    int32_t item = -1;
    int32_t count = 0;
    bool equipped = false;
};

bool item_multi_slot(const ItemDef& def, const ItemConstants& constants, bool active);
bool item_split_slot(const ItemDef& def, const ItemConstants& constants);

class Inventory {
public:
    struct InsertHook {
        std::function<void(int32_t item, int32_t count)> function;
        InsertHook() = default;
        InsertHook(const InsertHook&) {}
        InsertHook& operator=(const InsertHook&) { return *this; }
    };

    Inventory();
    void set_insert_hook(std::function<void(int32_t item, int32_t count)> hook) { insert_hook_.function = std::move(hook); }

    int32_t add(int32_t item, int32_t count = 1, bool notify = true);
    int32_t remove(int32_t item, int32_t count = 1);
    void set(int32_t item, int32_t count);
    int32_t count(int32_t item) const;
    bool empty() const { return stacks_.empty(); }
    size_t size() const { return stacks_.size(); }
    const std::vector<InventoryStack>& stacks() const { return stacks_; }
    void clear();
    uint64_t revision() const { return revision_; }

    bool equip(ItemCatalog& catalog, int32_t item);
    bool equip(EquipSlot slot, int32_t item, bool another_piece = false);
    void unequip(EquipSlot slot);
    bool unequip_item(int32_t item);
    int32_t equipped(EquipSlot slot) const { return equipped_[static_cast<size_t>(slot)]; }
    bool is_equipped(int32_t item) const;
    int32_t equipped_pieces(int32_t item) const;
    int32_t free_count(ItemCatalog& catalog, int32_t item) const;
    std::vector<InventoryEntry> entries(ItemCatalog& catalog) const;
    bool can_carry(ItemCatalog& catalog, int32_t item, bool gothic1) const;
    uint32_t disguise_events() const { return disguise_events_; }
    void note_disguise() { ++disguise_events_; }
    std::vector<int32_t> equipment() const;
    const std::array<int32_t, kEquipSlots>& equipped_slots() const { return equipped_; }
    const std::array<int32_t, kEquipSlots>& applied_slots() const { return applied_; }
    void set_applied(const std::array<int32_t, kEquipSlots>& applied) { applied_ = applied; }
    void assume_effects_applied() { applied_ = equipped_; }
    bool effects_pending() const { return applied_ != equipped_; }

    int32_t weight(ItemCatalog& catalog) const;
    int32_t value(ItemCatalog& catalog) const;
    std::vector<InventoryStack> category(ItemCatalog& catalog, ItemCategory wanted) const;
    int32_t protection(ItemCatalog& catalog, size_t index) const;
    int32_t damage(ItemCatalog& catalog, size_t index) const;

private:
    void drop_extra_pieces(int32_t item);

    std::vector<InventoryStack> stacks_;
    std::array<int32_t, kEquipSlots> equipped_{};
    std::array<int32_t, kEquipSlots> applied_{};
    uint64_t revision_ = 0;
    InsertHook insert_hook_;
    uint32_t disguise_events_ = 0;
};

bool equip_slot_of(const ItemDef& def, const Inventory& inventory, EquipSlot& slot);
const char* equip_slot_name(EquipSlot slot);

int32_t give_items(ItemCatalog& catalog, Inventory& inventory, std::string_view list, std::string* error = nullptr);

struct ModelScript;

std::unordered_set<std::string> consuming_item_schemes(const ModelScript& humans);

class ItemActions {
public:
    ItemActions(DaedalusVm& vm, ItemCatalog& catalog);

    void set_consuming_schemes(std::unordered_set<std::string> schemes) { consuming_ = std::move(schemes); }
    bool load_consuming_schemes(const std::string& game_dir, std::string* error = nullptr);
    bool load_consuming_schemes(const Vfs& vfs, std::string* error = nullptr);
    const std::unordered_set<std::string>& consuming_schemes() const { return consuming_; }

    bool requirements_met(DaedalusInstance* npc, const ItemDef& def, int32_t* attribute = nullptr,
                          int32_t* needed = nullptr);
    bool consumed_on_use(const ItemDef& def) const;
    bool usable(const ItemDef& def, size_t state = 0) const;

    bool equip(DaedalusInstance* npc, Inventory& inventory, int32_t item);
    bool equip_spell(DaedalusInstance* npc, Inventory& inventory, int32_t item, size_t slot);
    bool unequip(DaedalusInstance* npc, Inventory& inventory, int32_t item);
    void sync_effects(DaedalusInstance* npc, Inventory& inventory);
    bool add_effects(DaedalusInstance* npc, const ItemDef& def, int32_t item);
    void remove_effects(DaedalusInstance* npc, const ItemDef& def, int32_t item);
    void change_attribute(DaedalusInstance* npc, int32_t attribute, int32_t value);
    void check_all_can_use(DaedalusInstance* npc, Inventory& inventory);
    bool use(DaedalusInstance* npc, Inventory& inventory, int32_t item, size_t state = 0);
    bool allowed(DaedalusInstance* npc, int32_t item);
    bool enter_state(DaedalusInstance* npc, int32_t item, size_t state);

    const std::string& last_error() const { return error_; }

private:
    bool can_use(DaedalusInstance* npc, const ItemDef& def);
    bool call(DaedalusInstance* npc, int32_t function, int32_t item = -1);
    int32_t call_external(const char* name, const std::vector<int32_t>& numbers, DaedalusInstance* first,
                          DaedalusInstance* second = nullptr, const char* text = nullptr);
    int32_t constant(const char* name, int32_t fallback) const;
    bool is_player(DaedalusInstance* npc);

    DaedalusVm& vm_;
    ItemCatalog& catalog_;
    std::unordered_set<std::string> consuming_;
    std::string error_;
    bool checking_ = false;
};

}
