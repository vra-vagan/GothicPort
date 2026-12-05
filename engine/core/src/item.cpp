#include "gp/item.h"

#include "gp/vfs.h"

namespace gp {

namespace {

int32_t class_of_symbol(const DaedalusScript& script, int32_t symbol) {
    if (symbol < 0 || static_cast<size_t>(symbol) >= script.symbols.size()) return -1;
    int32_t parent = script.symbols[symbol].parent;
    while (parent >= 0 && static_cast<size_t>(parent) < script.symbols.size() &&
           script.symbols[parent].type == DaedalusType::Prototype) {
        parent = script.symbols[parent].parent;
    }
    return parent;
}

int32_t symbol_value(const DaedalusScript& script, const char* name, int32_t fallback = 0) {
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[symbol].words.empty()) return fallback;
    return script.symbols[symbol].words[0];
}

int32_t reference(int32_t value) { return value > 0 ? value : -1; }

}

int32_t ItemDef::requirement(int32_t attribute) const {
    for (size_t i = 0; i < kItemConditions; ++i) {
        if (condition_attribute[i] == attribute) return condition_value[i];
    }
    return 0;
}

int32_t ItemDef::change(int32_t attribute) const {
    for (size_t i = 0; i < kItemConditions; ++i) {
        if (change_attribute[i] == attribute) return change_value[i];
    }
    return 0;
}

bool ItemDef::equippable() const {
    switch (kind) {
        case ItemKind::MeleeOneHanded:
        case ItemKind::MeleeTwoHanded:
        case ItemKind::Bow:
        case ItemKind::Crossbow:
        case ItemKind::Shield:
        case ItemKind::Armor:
        case ItemKind::Rune:
        case ItemKind::Scroll:
        case ItemKind::Ring:
        case ItemKind::Amulet:
        case ItemKind::Belt:
        case ItemKind::Torch: return true;
        default: return false;
    }
}

ItemCatalog::ItemCatalog(DaedalusVm& vm) : vm_(vm) {
    const DaedalusScript& script = vm.script();
    item_class_ = script.index_of("C_ITEM");
    ItemConstants& c = constants_;
    c.kat_none = symbol_value(script, "ITEM_KAT_NONE");
    c.kat_melee = symbol_value(script, "ITEM_KAT_NF");
    c.kat_ranged = symbol_value(script, "ITEM_KAT_FF");
    c.kat_ammo = symbol_value(script, "ITEM_KAT_MUN");
    c.kat_armor = symbol_value(script, "ITEM_KAT_ARMOR");
    c.kat_food = symbol_value(script, "ITEM_KAT_FOOD");
    c.kat_document = symbol_value(script, "ITEM_KAT_DOCS");
    c.kat_potion = symbol_value(script, "ITEM_KAT_POTIONS");
    c.kat_light = symbol_value(script, "ITEM_KAT_LIGHT");
    c.kat_rune = symbol_value(script, "ITEM_KAT_RUNE");
    c.kat_magic = symbol_value(script, "ITEM_KAT_MAGIC");
    c.dagger = symbol_value(script, "ITEM_DAG");
    c.sword = symbol_value(script, "ITEM_SWD");
    c.axe = symbol_value(script, "ITEM_AXE");
    c.two_handed_sword = symbol_value(script, "ITEM_2HD_SWD");
    c.two_handed_axe = symbol_value(script, "ITEM_2HD_AXE");
    c.shield = symbol_value(script, "ITEM_SHIELD");
    c.bow = symbol_value(script, "ITEM_BOW");
    c.crossbow = symbol_value(script, "ITEM_CROSSBOW");
    c.ring = symbol_value(script, "ITEM_RING");
    c.amulet = symbol_value(script, "ITEM_AMULET");
    c.belt = symbol_value(script, "ITEM_BELT");
    c.mission = symbol_value(script, "ITEM_MISSION");
    c.multi = symbol_value(script, "ITEM_MULTI");
    c.dropped = symbol_value(script, "ITEM_DROPPED");
    c.no_focus = symbol_value(script, "ITEM_NFOCUS");
    c.create_ammo = symbol_value(script, "ITEM_CREATEAMMO");
    c.no_split = symbol_value(script, "ITEM_NSPLIT");
    c.drink = symbol_value(script, "ITEM_DRINK");
    c.torch = symbol_value(script, "ITEM_TORCH");
    c.throwable = symbol_value(script, "ITEM_THROW");
    c.active = symbol_value(script, "ITEM_ACTIVE");
    c.burns = symbol_value(script, "ITEM_BURN");
    c.atr_strength = symbol_value(script, "ATR_STRENGTH", 4);
    c.atr_dexterity = symbol_value(script, "ATR_DEXTERITY", 5);
    c.atr_mana_max = symbol_value(script, "ATR_MANA_MAX", 3);
    c.atr_hitpoints_max = symbol_value(script, "ATR_HITPOINTS_MAX", 1);
}

bool ItemCatalog::is_item(int32_t symbol) const {
    const DaedalusScript& script = vm_.script();
    if (item_class_ < 0 || symbol < 0 || static_cast<size_t>(symbol) >= script.symbols.size()) return false;
    const DaedalusSymbol& s = script.symbols[symbol];
    if (s.type != DaedalusType::Instance || !(s.flags & kDaedalusConst) || s.address == 0) return false;
    return class_of_symbol(script, symbol) == item_class_;
}

std::vector<int32_t> ItemCatalog::symbols() const {
    std::vector<int32_t> out;
    const DaedalusScript& script = vm_.script();
    for (size_t i = 0; i < script.symbols.size(); ++i) {
        if (is_item(static_cast<int32_t>(i))) out.push_back(static_cast<int32_t>(i));
    }
    return out;
}

const ItemDef* ItemCatalog::def(std::string_view instance_name) {
    return def(vm_.script().index_of(to_upper_ascii(instance_name)));
}

const ItemDef* ItemCatalog::def(int32_t symbol) {
    const auto cached = defs_.find(symbol);
    if (cached != defs_.end()) return &cached->second;
    if (!is_item(symbol)) return nullptr;
    DaedalusInstance* values = vm_.instance_of(static_cast<uint32_t>(symbol));
    if (!values || static_cast<int32_t>(values->class_symbol) != item_class_) {
        values = vm_.init_instance(static_cast<uint32_t>(symbol));
    }
    if (!values) return nullptr;

    ItemDef def;
    def.symbol = symbol;
    def.instance = vm_.script().symbols[symbol].name;
    auto number = [&](const char* member, uint32_t index = 0) { return vm_.get_int(*values, member, index); };
    auto text = [&](const char* member, uint32_t index = 0) { return vm_.get_string(*values, member, index); };
    def.name = text("C_ITEM.NAME");
    def.name_id = text("C_ITEM.NAMEID");
    def.visual = to_upper_ascii(text("C_ITEM.VISUAL"));
    def.visual_change = to_upper_ascii(text("C_ITEM.VISUAL_CHANGE"));
    def.effect = to_upper_ascii(text("C_ITEM.EFFECT"));
    def.scheme = to_upper_ascii(text("C_ITEM.SCEMENAME"));
    def.description = text("C_ITEM.DESCRIPTION");
    for (uint32_t i = 0; i < kItemTextRows; ++i) {
        def.text[i] = text("C_ITEM.TEXT", i);
        def.count[i] = number("C_ITEM.COUNT", i);
    }
    def.id = number("C_ITEM.ID");
    def.main_flag = number("C_ITEM.MAINFLAG");
    def.flags = number("C_ITEM.FLAGS");
    def.weight = number("C_ITEM.WEIGHT");
    def.value = number("C_ITEM.VALUE");
    def.hp = number("C_ITEM.HP");
    def.hp_max = number("C_ITEM.HP_MAX");
    def.damage_type = number("C_ITEM.DAMAGETYPE");
    def.damage_total = number("C_ITEM.DAMAGETOTAL");
    for (uint32_t i = 0; i < kDamageTypes; ++i) {
        def.damage[i] = number("C_ITEM.DAMAGE", i);
        def.protection[i] = number("C_ITEM.PROTECTION", i);
    }
    int32_t damage_kinds = 0;
    for (uint32_t i = 0; i < kDamageTypes; ++i) {
        if (def.damage_type & (1 << i)) ++damage_kinds;
    }
    if (damage_kinds > 0) {
        const int32_t share = int32_t(float(def.damage_total) / float(damage_kinds));
        for (uint32_t i = 0; i < kDamageTypes; ++i) {
            if ((def.damage_type & (1 << i)) && def.damage[i] == 0) def.damage[i] = share;
        }
    }
    def.wear = number("C_ITEM.WEAR");
    def.nutrition = number("C_ITEM.NUTRITION");
    for (uint32_t i = 0; i < kItemConditions; ++i) {
        def.condition_attribute[i] = number("C_ITEM.COND_ATR", i);
        def.condition_value[i] = number("C_ITEM.COND_VALUE", i);
        def.change_attribute[i] = number("C_ITEM.CHANGE_ATR", i);
        def.change_value[i] = number("C_ITEM.CHANGE_VALUE", i);
    }
    def.material = number("C_ITEM.MATERIAL");
    def.munition = reference(number("C_ITEM.MUNITION"));
    def.spell = number("C_ITEM.SPELL");
    def.range = number("C_ITEM.RANGE");
    def.magic_circle = number("C_ITEM.MAG_CIRCLE");
    def.owner_guild = number("C_ITEM.OWNERGUILD");
    def.disguise_guild = number("C_ITEM.DISGUISEGUILD");
    def.visual_skin = number("C_ITEM.VISUAL_SKIN");
    def.inv_zbias = number("C_ITEM.INV_ZBIAS");
    def.inv_rot_x = number("C_ITEM.INV_ROTX");
    def.inv_rot_y = number("C_ITEM.INV_ROTY");
    def.inv_rot_z = number("C_ITEM.INV_ROTZ");
    def.inv_animate = number("C_ITEM.INV_ANIMATE") != 0;
    def.magic = reference(number("C_ITEM.MAGIC"));
    def.on_equip = reference(number("C_ITEM.ON_EQUIP"));
    def.on_unequip = reference(number("C_ITEM.ON_UNEQUIP"));
    for (uint32_t i = 0; i < def.on_state.size(); ++i) def.on_state[i] = reference(number("C_ITEM.ON_STATE", i));

    const ItemConstants& c = constants_;
    auto main = [&](int32_t bit) { return bit != 0 && (def.main_flag & bit) != 0; };
    auto flag = [&](int32_t bit) { return bit != 0 && (def.flags & bit) != 0; };
    if (main(c.kat_melee) || main(c.kat_ranged) || main(c.kat_ammo)) {
        def.category = ItemCategory::Weapon;
    } else if (main(c.kat_armor)) {
        def.category = ItemCategory::Armor;
    } else if (main(c.kat_rune)) {
        def.category = ItemCategory::Rune;
    } else if (main(c.kat_magic)) {
        def.category = ItemCategory::Magic;
    } else if (main(c.kat_food)) {
        def.category = ItemCategory::Food;
    } else if (main(c.kat_potion)) {
        def.category = ItemCategory::Potion;
    } else if (main(c.kat_document)) {
        def.category = ItemCategory::Document;
    } else {
        def.category = ItemCategory::Misc;
    }
    if (main(c.kat_ammo)) {
        def.kind = ItemKind::Ammo;
    } else if (flag(c.shield)) {
        def.kind = ItemKind::Shield;
    } else if (flag(c.crossbow)) {
        def.kind = ItemKind::Crossbow;
    } else if (flag(c.bow)) {
        def.kind = ItemKind::Bow;
    } else if (flag(c.two_handed_sword) || flag(c.two_handed_axe)) {
        def.kind = ItemKind::MeleeTwoHanded;
    } else if (flag(c.sword) || flag(c.axe) || flag(c.dagger)) {
        def.kind = ItemKind::MeleeOneHanded;
    } else if (flag(c.ring)) {
        def.kind = ItemKind::Ring;
    } else if (flag(c.amulet)) {
        def.kind = ItemKind::Amulet;
    } else if (flag(c.belt)) {
        def.kind = ItemKind::Belt;
    } else if (flag(c.torch)) {
        def.kind = ItemKind::Torch;
    } else if (main(c.kat_melee)) {
        def.kind = ItemKind::MeleeOneHanded;
    } else if (main(c.kat_ranged)) {
        def.kind = ItemKind::Bow;
    } else if (main(c.kat_armor)) {
        def.kind = ItemKind::Armor;
    } else if (main(c.kat_food)) {
        def.kind = flag(c.drink) ? ItemKind::Drink : ItemKind::Food;
    } else if (main(c.kat_potion)) {
        def.kind = ItemKind::Potion;
    } else if (main(c.kat_document)) {
        def.kind = ItemKind::Document;
    } else if (main(c.kat_rune)) {
        def.kind = flag(c.multi) ? ItemKind::Scroll : ItemKind::Rune;
    } else if (main(c.kat_magic)) {
        def.kind = ItemKind::Misc;
    } else if (main(c.kat_light)) {
        def.kind = ItemKind::Light;
    } else {
        def.kind = ItemKind::Misc;
    }
    return &defs_.emplace(symbol, std::move(def)).first->second;
}

const char* item_category_name(ItemCategory category) {
    switch (category) {
        case ItemCategory::None: return "none";
        case ItemCategory::Weapon: return "weapon";
        case ItemCategory::Armor: return "armor";
        case ItemCategory::Rune: return "rune";
        case ItemCategory::Magic: return "magic";
        case ItemCategory::Food: return "food";
        case ItemCategory::Potion: return "potion";
        case ItemCategory::Document: return "document";
        case ItemCategory::Misc: return "misc";
    }
    return "misc";
}

const char* item_kind_name(ItemKind kind) {
    switch (kind) {
        case ItemKind::Misc: return "misc";
        case ItemKind::MeleeOneHanded: return "melee1h";
        case ItemKind::MeleeTwoHanded: return "melee2h";
        case ItemKind::Bow: return "bow";
        case ItemKind::Crossbow: return "crossbow";
        case ItemKind::Shield: return "shield";
        case ItemKind::Ammo: return "ammo";
        case ItemKind::Armor: return "armor";
        case ItemKind::Food: return "food";
        case ItemKind::Drink: return "drink";
        case ItemKind::Potion: return "potion";
        case ItemKind::Rune: return "rune";
        case ItemKind::Scroll: return "scroll";
        case ItemKind::Document: return "document";
        case ItemKind::Ring: return "ring";
        case ItemKind::Amulet: return "amulet";
        case ItemKind::Belt: return "belt";
        case ItemKind::Torch: return "torch";
        case ItemKind::Light: return "light";
    }
    return "misc";
}

const char* damage_type_name(size_t index) {
    static const char* names[kDamageTypes] = {"barrier", "blunt", "edge", "fire", "fly", "magic", "point", "fall"};
    return index < kDamageTypes ? names[index] : "?";
}

}
