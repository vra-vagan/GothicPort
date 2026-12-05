#pragma once

#include "gp/daedalus.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

constexpr size_t kDamageTypes = 8;
constexpr size_t kItemConditions = 3;
constexpr size_t kItemTextRows = 6;

enum class ItemCategory : uint8_t { None, Weapon, Armor, Rune, Magic, Food, Potion, Document, Misc };

enum class ItemKind : uint8_t {
    Misc,
    MeleeOneHanded,
    MeleeTwoHanded,
    Bow,
    Crossbow,
    Shield,
    Ammo,
    Armor,
    Food,
    Drink,
    Potion,
    Rune,
    Scroll,
    Document,
    Ring,
    Amulet,
    Belt,
    Torch,
    Light,
};

struct ItemConstants {
    int32_t kat_none = 0;
    int32_t kat_melee = 0;
    int32_t kat_ranged = 0;
    int32_t kat_ammo = 0;
    int32_t kat_armor = 0;
    int32_t kat_food = 0;
    int32_t kat_document = 0;
    int32_t kat_potion = 0;
    int32_t kat_light = 0;
    int32_t kat_rune = 0;
    int32_t kat_magic = 0;
    int32_t dagger = 0;
    int32_t sword = 0;
    int32_t axe = 0;
    int32_t two_handed_sword = 0;
    int32_t two_handed_axe = 0;
    int32_t shield = 0;
    int32_t bow = 0;
    int32_t crossbow = 0;
    int32_t ring = 0;
    int32_t amulet = 0;
    int32_t belt = 0;
    int32_t mission = 0;
    int32_t multi = 0;
    int32_t dropped = 0;
    int32_t no_focus = 0;
    int32_t create_ammo = 0;
    int32_t no_split = 0;
    int32_t drink = 0;
    int32_t torch = 0;
    int32_t throwable = 0;
    int32_t active = 0;
    int32_t burns = 0;
    int32_t atr_strength = 4;
    int32_t atr_dexterity = 5;
    int32_t atr_mana_max = 3;
    int32_t atr_hitpoints_max = 1;
};

struct ItemDef {
    int32_t symbol = -1;
    std::string instance;
    std::string name;
    std::string name_id;
    std::string visual;
    std::string visual_change;
    std::string effect;
    std::string scheme;
    std::string description;
    std::array<std::string, kItemTextRows> text;
    std::array<int32_t, kItemTextRows> count{};
    int32_t id = 0;
    int32_t main_flag = 0;
    int32_t flags = 0;
    int32_t weight = 0;
    int32_t value = 0;
    int32_t hp = 0;
    int32_t hp_max = 0;
    int32_t damage_type = 0;
    int32_t damage_total = 0;
    std::array<int32_t, kDamageTypes> damage{};
    std::array<int32_t, kDamageTypes> protection{};
    int32_t wear = 0;
    int32_t nutrition = 0;
    std::array<int32_t, kItemConditions> condition_attribute{};
    std::array<int32_t, kItemConditions> condition_value{};
    std::array<int32_t, kItemConditions> change_attribute{};
    std::array<int32_t, kItemConditions> change_value{};
    int32_t material = 0;
    int32_t munition = -1;
    int32_t spell = 0;
    int32_t range = 0;
    int32_t magic_circle = 0;
    int32_t owner_guild = 0;
    int32_t disguise_guild = 0;
    int32_t visual_skin = 0;
    int32_t inv_zbias = 0;
    int32_t inv_rot_x = 0;
    int32_t inv_rot_y = 0;
    int32_t inv_rot_z = 0;
    bool inv_animate = false;
    int32_t magic = -1;
    int32_t on_equip = -1;
    int32_t on_unequip = -1;
    std::array<int32_t, 4> on_state{};
    ItemCategory category = ItemCategory::Misc;
    ItemKind kind = ItemKind::Misc;

    bool has_flag(int32_t bit) const { return bit != 0 && (flags & bit) != 0; }
    int32_t requirement(int32_t attribute) const;
    int32_t change(int32_t attribute) const;
    bool weapon() const { return category == ItemCategory::Weapon; }
    bool equippable() const;
};

class ItemCatalog {
public:
    explicit ItemCatalog(DaedalusVm& vm);

    const ItemDef* def(int32_t symbol);
    const ItemDef* def(std::string_view instance_name);
    bool is_item(int32_t symbol) const;
    std::vector<int32_t> symbols() const;
    const ItemConstants& constants() const { return constants_; }
    DaedalusVm& vm() const { return vm_; }

private:
    DaedalusVm& vm_;
    int32_t item_class_ = -1;
    ItemConstants constants_;
    std::unordered_map<int32_t, ItemDef> defs_;
};

const char* item_category_name(ItemCategory category);
const char* item_kind_name(ItemKind kind);
const char* damage_type_name(size_t index);

}
