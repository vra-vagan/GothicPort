#include "gp/inventory.h"

#include "gp/model_script.h"
#include "gp/population.h"
#include "gp/vfs.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

namespace gp {

Inventory::Inventory() {
    equipped_.fill(-1);
    applied_.fill(-1);
}

void Inventory::clear() {
    stacks_.clear();
    equipped_.fill(-1);
    applied_.fill(-1);
    ++revision_;
}

int32_t Inventory::add(int32_t item, int32_t count, bool notify) {
    if (item < 0 || count <= 0) return 0;
    ++revision_;
    int32_t total = count;
    bool found = false;
    for (InventoryStack& stack : stacks_) {
        if (stack.item == item) {
            stack.count += count;
            total = stack.count;
            found = true;
            break;
        }
    }
    if (!found) stacks_.push_back(InventoryStack{item, count});
    if (notify && insert_hook_.function) insert_hook_.function(item, count);
    return total;
}

int32_t Inventory::remove(int32_t item, int32_t count) {
    if (item < 0 || count <= 0) return 0;
    for (size_t i = 0; i < stacks_.size(); ++i) {
        if (stacks_[i].item != item) continue;
        const int32_t taken = std::min(count, stacks_[i].count);
        stacks_[i].count -= taken;
        ++revision_;
        if (stacks_[i].count <= 0) {
            unequip_item(item);
            stacks_.erase(stacks_.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            drop_extra_pieces(item);
        }
        return taken;
    }
    return 0;
}

void Inventory::set(int32_t item, int32_t count) {
    if (item < 0) return;
    if (count <= 0) {
        remove(item, std::numeric_limits<int32_t>::max());
        return;
    }
    ++revision_;
    for (InventoryStack& stack : stacks_) {
        if (stack.item == item) {
            stack.count = count;
            drop_extra_pieces(item);
            return;
        }
    }
    stacks_.push_back(InventoryStack{item, count});
}

void Inventory::drop_extra_pieces(int32_t item) {
    const int32_t have = count(item);
    for (size_t i = equipped_.size(); i > 0 && equipped_pieces(item) > have; --i) {
        if (equipped_[i - 1] != item) continue;
        equipped_[i - 1] = -1;
        ++revision_;
    }
}

int32_t Inventory::count(int32_t item) const {
    for (const InventoryStack& stack : stacks_) {
        if (stack.item == item) return stack.count;
    }
    return 0;
}

bool Inventory::equip(EquipSlot slot, int32_t item, bool another_piece) {
    if (item < 0 || count(item) <= 0) return false;
    if (equipped_[static_cast<size_t>(slot)] == item) return true;
    if (!another_piece || equipped_pieces(item) >= count(item)) unequip_item(item);
    equipped_[static_cast<size_t>(slot)] = item;
    ++revision_;
    return true;
}

bool Inventory::equip(ItemCatalog& catalog, int32_t item) {
    const ItemDef* def = catalog.def(item);
    if (!def) return false;
    if (count(item) <= 0) add(item, 1);
    EquipSlot slot = EquipSlot::Melee;
    if (!equip_slot_of(*def, *this, slot)) return false;
    return equip(slot, item);
}

void Inventory::unequip(EquipSlot slot) {
    if (equipped_[static_cast<size_t>(slot)] < 0) return;
    equipped_[static_cast<size_t>(slot)] = -1;
    ++revision_;
}

bool Inventory::unequip_item(int32_t item) {
    bool found = false;
    for (int32_t& slot : equipped_) {
        if (slot == item) {
            slot = -1;
            found = true;
        }
    }
    if (found) ++revision_;
    return found;
}

bool Inventory::is_equipped(int32_t item) const {
    return item >= 0 && std::find(equipped_.begin(), equipped_.end(), item) != equipped_.end();
}

int32_t Inventory::equipped_pieces(int32_t item) const {
    if (item < 0) return 0;
    return int32_t(std::count(equipped_.begin(), equipped_.end(), item));
}

bool item_multi_slot(const ItemDef& def, const ItemConstants& c, bool active) {
    const int32_t flags = def.flags | def.main_flag;
    const auto has = [flags](int32_t bit) { return bit != 0 && (flags & bit) != 0; };
    if (has(c.multi) || has(c.kat_ammo) || has(c.kat_food)) return true;
    return !active && item_split_slot(def, c);
}

bool item_split_slot(const ItemDef& def, const ItemConstants& c) {
    const int32_t flags = def.flags | def.main_flag;
    if (c.no_split != 0 && (flags & c.no_split) != 0) return false;
    return (c.kat_melee != 0 && (flags & c.kat_melee) != 0) || (c.kat_ranged != 0 && (flags & c.kat_ranged) != 0);
}

int32_t Inventory::free_count(ItemCatalog& catalog, int32_t item) const {
    const int32_t have = count(item);
    const int32_t pieces = equipped_pieces(item);
    if (pieces == 0) return have;
    const ItemDef* def = catalog.def(item);
    if (def && item_multi_slot(*def, catalog.constants(), true)) return 0;
    return std::max(0, have - pieces);
}

std::vector<InventoryEntry> Inventory::entries(ItemCatalog& catalog) const {
    std::vector<InventoryEntry> out;
    const ItemConstants& c = catalog.constants();
    for (const InventoryStack& stack : stacks_) {
        if (stack.count <= 0) continue;
        const ItemDef* def = catalog.def(stack.item);
        const int32_t pieces = std::min(equipped_pieces(stack.item), stack.count);
        if (!def) {
            out.push_back(InventoryEntry{stack.item, stack.count, pieces > 0});
            continue;
        }
        if (pieces > 0 && item_multi_slot(*def, c, true)) {
            out.push_back(InventoryEntry{stack.item, stack.count, true});
            continue;
        }
        for (int32_t i = 0; i < pieces; ++i) out.push_back(InventoryEntry{stack.item, 1, true});
        const int32_t rest = stack.count - pieces;
        if (rest <= 0) continue;
        if (item_multi_slot(*def, c, false)) {
            out.push_back(InventoryEntry{stack.item, rest, false});
        } else {
            for (int32_t i = 0; i < rest; ++i) out.push_back(InventoryEntry{stack.item, 1, false});
        }
    }
    return out;
}

std::vector<int32_t> Inventory::equipment() const {
    std::vector<int32_t> out;
    for (int32_t item : equipped_) {
        if (item >= 0) out.push_back(item);
    }
    return out;
}

int32_t Inventory::weight(ItemCatalog& catalog) const {
    int32_t total = 0;
    for (const InventoryStack& stack : stacks_) {
        if (const ItemDef* def = catalog.def(stack.item)) total += def->weight * stack.count;
    }
    return total;
}

int32_t Inventory::value(ItemCatalog& catalog) const {
    int32_t total = 0;
    for (const InventoryStack& stack : stacks_) {
        if (const ItemDef* def = catalog.def(stack.item)) total += def->value * stack.count;
    }
    return total;
}

bool Inventory::can_carry(ItemCatalog& catalog, int32_t item, bool gothic1) const {
    constexpr size_t kCarryLimit = 1024;
    const ItemDef* def = catalog.def(item);
    size_t used = 0;
    for (const InventoryEntry& entry : entries(catalog)) {
        if (gothic1 && def) {
            const ItemDef* other = catalog.def(entry.item);
            if (!other || other->category != def->category) continue;
        }
        ++used;
    }
    if (used < kCarryLimit) return true;
    if (!def || count(item) <= 0) return false;
    const ItemConstants& c = catalog.constants();
    if (gothic1) return c.multi != 0 && ((def->flags | def->main_flag) & c.multi) != 0;
    return item_multi_slot(*def, c, false);
}

std::vector<InventoryStack> Inventory::category(ItemCatalog& catalog, ItemCategory wanted) const {
    std::vector<InventoryStack> out;
    for (const InventoryStack& stack : stacks_) {
        const ItemDef* def = catalog.def(stack.item);
        if (def && def->category == wanted) out.push_back(stack);
    }
    return out;
}

int32_t Inventory::protection(ItemCatalog& catalog, size_t index) const {
    if (index >= kDamageTypes) return 0;
    int32_t total = 0;
    for (int32_t item : equipped_) {
        if (item < 0) continue;
        if (const ItemDef* def = catalog.def(item)) total += def->protection[index];
    }
    return total;
}

int32_t Inventory::damage(ItemCatalog& catalog, size_t index) const {
    if (index >= kDamageTypes) return 0;
    int32_t total = 0;
    for (EquipSlot slot : {EquipSlot::Melee, EquipSlot::Ranged}) {
        const int32_t item = equipped(slot);
        if (item < 0) continue;
        if (const ItemDef* def = catalog.def(item)) total += def->damage[index];
    }
    return total;
}

bool equip_slot_of(const ItemDef& def, const Inventory& inventory, EquipSlot& slot) {
    switch (def.kind) {
        case ItemKind::MeleeOneHanded:
        case ItemKind::MeleeTwoHanded:
        case ItemKind::Torch: slot = EquipSlot::Melee; return true;
        case ItemKind::Bow:
        case ItemKind::Crossbow: slot = EquipSlot::Ranged; return true;
        case ItemKind::Shield: slot = EquipSlot::Shield; return true;
        case ItemKind::Armor: slot = EquipSlot::Armor; return true;
        case ItemKind::Amulet: slot = EquipSlot::Amulet; return true;
        case ItemKind::Belt: slot = EquipSlot::Belt; return true;
        case ItemKind::Ring:
            slot = inventory.equipped(EquipSlot::RingLeft) < 0 ? EquipSlot::RingLeft : EquipSlot::RingRight;
            return true;
        case ItemKind::Rune:
        case ItemKind::Scroll: {
            for (size_t i = 0; i < kSpellSlots; ++i) {
                const auto candidate = static_cast<EquipSlot>(static_cast<size_t>(EquipSlot::Spell0) + i);
                if (inventory.equipped(candidate) < 0) {
                    slot = candidate;
                    return true;
                }
            }
            slot = EquipSlot::Spell0;
            return true;
        }
        default: return false;
    }
}

const char* equip_slot_name(EquipSlot slot) {
    switch (slot) {
        case EquipSlot::Melee: return "melee";
        case EquipSlot::Ranged: return "ranged";
        case EquipSlot::Shield: return "shield";
        case EquipSlot::Armor: return "armor";
        case EquipSlot::Amulet: return "amulet";
        case EquipSlot::RingLeft: return "ring-left";
        case EquipSlot::RingRight: return "ring-right";
        case EquipSlot::Belt: return "belt";
        case EquipSlot::Spell0: return "spell0";
        case EquipSlot::Spell1: return "spell1";
        case EquipSlot::Spell2: return "spell2";
        case EquipSlot::Spell3: return "spell3";
        case EquipSlot::Spell4: return "spell4";
        case EquipSlot::Spell5: return "spell5";
        case EquipSlot::Spell6: return "spell6";
        case EquipSlot::Spell7: return "spell7";
        case EquipSlot::Spell8: return "spell8";
    }
    return "?";
}

int32_t give_items(ItemCatalog& catalog, Inventory& inventory, std::string_view list, std::string* error) {
    int32_t added = 0;
    size_t at = 0;
    while (at <= list.size()) {
        const size_t end = std::min(list.find_first_of(",;", at), list.size());
        std::string_view entry = list.substr(at, end - at);
        at = end + 1;
        while (!entry.empty() && (entry.front() == ' ' || entry.front() == '\t')) entry.remove_prefix(1);
        while (!entry.empty() && (entry.back() == ' ' || entry.back() == '\t')) entry.remove_suffix(1);
        if (entry.empty()) continue;
        int32_t count = 1;
        const size_t colon = entry.find_first_of(":xX*");
        if (colon != std::string_view::npos) {
            count = std::atoi(std::string(entry.substr(colon + 1)).c_str());
            entry = entry.substr(0, colon);
        }
        const ItemDef* def = catalog.def(entry);
        if (!def || count <= 0) {
            if (error) {
                if (!error->empty()) error->append(", ");
                error->append("no item ").append(entry);
            }
            continue;
        }
        inventory.add(def->symbol, count);
        ++added;
    }
    return added;
}

std::unordered_set<std::string> consuming_item_schemes(const ModelScript& humans) {
    static constexpr std::string_view prefix = "T_";
    static constexpr std::string_view suffix = "_S0_2_STAND";
    std::unordered_set<std::string> out;
    for (const ScriptAnimation& animation : humans.animations) {
        const std::string name = to_upper_ascii(animation.name);
        if (name.size() <= prefix.size() + suffix.size()) continue;
        if (!name.starts_with(prefix) || !name.ends_with(suffix)) continue;
        for (const ScriptEvent& event : animation.events) {
            if (to_upper_ascii(event.type) != "DEF_DESTROY_ITEM") continue;
            out.insert(name.substr(prefix.size(), name.size() - prefix.size() - suffix.size()));
            break;
        }
    }
    return out;
}

ItemActions::ItemActions(DaedalusVm& vm, ItemCatalog& catalog) : vm_(vm), catalog_(catalog) {}

bool ItemActions::load_consuming_schemes(const std::string& game_dir, std::string* error) {
    Vfs vfs;
    if (vfs.mount_game(game_dir) == 0) {
        if (error) *error = "no game archives in " + game_dir;
        return false;
    }
    return load_consuming_schemes(vfs, error);
}

bool ItemActions::load_consuming_schemes(const Vfs& vfs, std::string* error) {
    ModelScript humans;
    const auto binary = vfs.read("HUMANS.MSB");
    bool ok = !binary.empty() && parse_model_script(binary, humans);
    if (!ok) {
        humans = ModelScript{};
        const auto text = vfs.read("HUMANS.MDS");
        ok = !text.empty() && parse_model_script_text(text, humans, error);
    }
    if (!ok) {
        if (error && error->empty()) *error = "no HUMANS model script";
        return false;
    }
    consuming_ = consuming_item_schemes(humans);
    return true;
}

int32_t ItemActions::call_external(const char* name, const std::vector<int32_t>& numbers, DaedalusInstance* first,
                                   DaedalusInstance* second, const char* text) {
    const int32_t symbol = vm_.script().index_of(name);
    if (symbol < 0) return 0;
    const DaedalusSymbol& entry = vm_.script().symbols[size_t(symbol)];
    if (entry.type != DaedalusType::Function) return 0;
    const size_t depth = vm_.stack_size();
    if (first) vm_.push_instance(first);
    if (second) vm_.push_instance(second);
    for (int32_t number : numbers) vm_.push_int(number);
    if (text) vm_.push_string(text);
    vm_.clear_error();
    int32_t result = 0;
    if (vm_.call(uint32_t(symbol)) && (entry.flags & kDaedalusReturn) && vm_.stack_size() > depth) {
        result = vm_.pop_int();
    }
    vm_.truncate_stack(depth);
    return result;
}

bool ItemActions::is_player(DaedalusInstance* npc) {
    return npc && call_external("NPC_ISPLAYER", {}, npc) != 0;
}

bool ItemActions::requirements_met(DaedalusInstance* npc, const ItemDef& def, int32_t* attribute, int32_t* needed) {
    if (!npc) return true;
    const int32_t mage = vm_.script().index_of("NPC_TALENT_MAGE");
    const int32_t talent = mage >= 0 && !vm_.script().symbols[size_t(mage)].words.empty()
                               ? vm_.script().symbols[size_t(mage)].words[0]
                               : 7;
    if (def.magic_circle > 0 && call_external("NPC_GETTALENTSKILL", {talent}, npc) < def.magic_circle) {
        if (attribute) *attribute = -1;
        if (needed) *needed = def.magic_circle;
        return false;
    }
    for (size_t i = 0; i < kItemConditions; ++i) {
        const int32_t index = def.condition_attribute[i];
        if (index <= 0) continue;
        if (vm_.get_int(*npc, "C_NPC.ATTRIBUTE", uint32_t(index)) >= def.condition_value[i]) continue;
        if (attribute) *attribute = index;
        if (needed) *needed = def.condition_value[i];
        return false;
    }
    return true;
}

bool ItemActions::can_use(DaedalusInstance* npc, const ItemDef& def) {
    int32_t attribute = 0;
    int32_t needed = 0;
    if (requirements_met(npc, def, &attribute, &needed)) return true;
    const int32_t player = is_player(npc) ? 1 : 0;
    DaedalusInstance* previous_self = vm_.global_instance("SELF");
    DaedalusInstance* previous_item = vm_.global_instance("ITEM");
    vm_.set_global_instance("SELF", npc);
    vm_.set_global_instance("ITEM", vm_.instance_of(uint32_t(def.symbol)));
    if (attribute < 0) {
        const int32_t mage = vm_.script().index_of("NPC_TALENT_MAGE");
        const int32_t talent = mage >= 0 && !vm_.script().symbols[size_t(mage)].words.empty()
                                   ? vm_.script().symbols[size_t(mage)].words[0]
                                   : 7;
        const int32_t possessed = call_external("NPC_GETTALENTSKILL", {talent}, npc);
        call_external("G_CANNOTCAST", {player, needed, possessed}, nullptr);
        error_ = def.name + " needs magic circle " + std::to_string(needed);
    } else {
        call_external("G_CANNOTUSE", {player, attribute, needed}, nullptr);
        error_ = def.name + " needs attribute " + std::to_string(attribute) + " of " + std::to_string(needed);
    }
    vm_.set_global_instance("SELF", previous_self);
    vm_.set_global_instance("ITEM", previous_item);
    if (player) call_external("AI_OUTPUTSVM", {}, npc, npc, "$SC_CANTUSEITEM");
    return false;
}

bool ItemActions::consumed_on_use(const ItemDef& def) const {
    return !def.scheme.empty() && consuming_.count(def.scheme) != 0;
}

bool ItemActions::usable(const ItemDef& def, size_t state) const {
    return state < def.on_state.size() && def.on_state[state] >= 0;
}

bool ItemActions::call(DaedalusInstance* npc, int32_t function, int32_t item) {
    if (function < 0 || static_cast<size_t>(function) >= vm_.script().symbols.size()) return false;
    const size_t depth = vm_.stack_size();
    DaedalusInstance* previous_self = vm_.global_instance("SELF");
    DaedalusInstance* previous_item = vm_.global_instance("ITEM");
    vm_.set_global_instance("SELF", npc);
    if (item >= 0) vm_.set_global_instance("ITEM", vm_.instance_of(uint32_t(item)));
    vm_.clear_error();
    const bool ok = vm_.call(static_cast<uint32_t>(function));
    vm_.truncate_stack(depth);
    vm_.set_global_instance("SELF", previous_self);
    vm_.set_global_instance("ITEM", previous_item);
    if (!ok) error_ = vm_.last_error().empty() ? "script call failed" : vm_.last_error();
    return ok;
}

int32_t ItemActions::constant(const char* name, int32_t fallback) const {
    const int32_t symbol = vm_.script().index_of(name);
    if (symbol < 0 || vm_.script().symbols[size_t(symbol)].words.empty()) return fallback;
    return vm_.script().symbols[size_t(symbol)].words[0];
}

void ItemActions::change_attribute(DaedalusInstance* npc, int32_t attribute, int32_t value) {
    if (!npc || value == 0 || attribute < 0 || attribute >= 8) return;
    const int32_t hitpoints = constant("ATR_HITPOINTS", 0);
    const int32_t immortal = constant("NPC_FLAG_IMMORTAL", 2);
    if (attribute == hitpoints && (vm_.get_int(*npc, "C_NPC.FLAGS") & immortal) != 0 && value != -999) return;
    int32_t result = std::max(0, vm_.get_int(*npc, "C_NPC.ATTRIBUTE", uint32_t(attribute)) + value);
    if (attribute == constant("ATR_MANA", 2)) {
        result = std::min(result, vm_.get_int(*npc, "C_NPC.ATTRIBUTE", uint32_t(constant("ATR_MANA_MAX", 3))));
    } else if (attribute == hitpoints) {
        result = std::min(result, vm_.get_int(*npc, "C_NPC.ATTRIBUTE", uint32_t(constant("ATR_HITPOINTS_MAX", 1))));
    }
    vm_.set_int(*npc, "C_NPC.ATTRIBUTE", result, uint32_t(attribute));
}

bool ItemActions::add_effects(DaedalusInstance* npc, const ItemDef& def, int32_t item) {
    if (!npc) return false;
    bool disguised = false;
    for (size_t i = 0; i < kItemConditions; ++i) {
        if (def.change_attribute[i] > 0) change_attribute(npc, def.change_attribute[i], def.change_value[i]);
    }
    for (uint32_t i = 0; i < kDamageTypes; ++i) {
        vm_.set_int(*npc, "C_NPC.PROTECTION", vm_.get_int(*npc, "C_NPC.PROTECTION", i) + def.protection[i], i);
    }
    if (def.disguise_guild != 0) {
        const Npc* owner = npc_of_instance(npc);
        if (!owner || def.disguise_guild != owner->true_guild) {
            vm_.set_int(*npc, "C_NPC.GUILD", def.disguise_guild);
            disguised = true;
        }
    }
    if (def.on_equip > 0) call(npc, def.on_equip, item);
    return disguised;
}

void ItemActions::remove_effects(DaedalusInstance* npc, const ItemDef& def, int32_t item) {
    if (!npc) return;
    for (size_t i = 0; i < kItemConditions; ++i) {
        if (def.change_attribute[i] > 0) change_attribute(npc, def.change_attribute[i], -def.change_value[i]);
    }
    for (uint32_t i = 0; i < kDamageTypes; ++i) {
        vm_.set_int(*npc, "C_NPC.PROTECTION", vm_.get_int(*npc, "C_NPC.PROTECTION", i) - def.protection[i], i);
    }
    if (def.disguise_guild != 0) {
        if (const Npc* owner = npc_of_instance(npc)) vm_.set_int(*npc, "C_NPC.GUILD", owner->true_guild);
    }
    if (def.on_unequip > 0) call(npc, def.on_unequip, item);
}

void ItemActions::sync_effects(DaedalusInstance* npc, Inventory& inventory) {
    if (!inventory.effects_pending()) return;
    std::vector<int32_t> removed;
    std::vector<int32_t> added;
    for (const int32_t item : inventory.applied_slots()) {
        if (item >= 0) removed.push_back(item);
    }
    for (const int32_t item : inventory.equipped_slots()) {
        if (item < 0) continue;
        const auto found = std::find(removed.begin(), removed.end(), item);
        if (found != removed.end()) {
            removed.erase(found);
        } else {
            added.push_back(item);
        }
    }
    inventory.set_applied(inventory.equipped_slots());
    if (!npc) return;
    for (const int32_t item : removed) {
        if (const ItemDef* def = catalog_.def(item)) remove_effects(npc, *def, item);
    }
    for (const int32_t item : added) {
        const ItemDef* def = catalog_.def(item);
        if (def && add_effects(npc, *def, item)) inventory.note_disguise();
    }
    if (!removed.empty() || !added.empty()) check_all_can_use(npc, inventory);
}

void ItemActions::check_all_can_use(DaedalusInstance* npc, Inventory& inventory) {
    if (checking_ || !npc) return;
    checking_ = true;
    bool stable = false;
    while (!stable) {
        stable = true;
        for (const int32_t item : inventory.equipped_slots()) {
            if (item < 0) continue;
            const ItemDef* def = catalog_.def(item);
            if (!def || requirements_met(npc, *def)) continue;
            inventory.unequip_item(item);
            can_use(npc, *def);
            checking_ = false;
            sync_effects(npc, inventory);
            checking_ = true;
            stable = false;
            break;
        }
    }
    checking_ = false;
}

bool ItemActions::equip(DaedalusInstance* npc, Inventory& inventory, int32_t item) {
    const ItemDef* def = catalog_.def(item);
    if (!def) {
        error_ = "not an item";
        return false;
    }
    if (!def->equippable()) {
        error_ = def->name + " cannot be equipped";
        return false;
    }
    if (inventory.count(item) <= 0) {
        error_ = def->name + " is not in the inventory";
        return false;
    }
    if (!can_use(npc, *def)) return false;
    EquipSlot slot = EquipSlot::Melee;
    if (!equip_slot_of(*def, inventory, slot)) {
        error_ = def->name + " has no equipment slot";
        return false;
    }
    if (inventory.equipped(slot) == item) return true;
    if (!inventory.equip(slot, item, inventory.free_count(catalog_, item) > 0)) {
        error_ = "the slot could not be filled";
        return false;
    }
    error_.clear();
    sync_effects(npc, inventory);
    return true;
}

bool ItemActions::equip_spell(DaedalusInstance* npc, Inventory& inventory, int32_t item, size_t slot) {
    const ItemDef* def = catalog_.def(item);
    if (!def || slot >= kSpellSlots || (def->kind != ItemKind::Rune && def->kind != ItemKind::Scroll)) {
        error_ = "not a spell";
        return false;
    }
    if (inventory.count(item) <= 0) {
        error_ = def->name + " is not in the inventory";
        return false;
    }
    if (!can_use(npc, *def)) return false;
    const auto target = static_cast<EquipSlot>(static_cast<size_t>(EquipSlot::Spell0) + slot);
    if (inventory.equipped(target) == item) return true;
    for (size_t i = 0; i < kSpellSlots; ++i) {
        const auto other = static_cast<EquipSlot>(static_cast<size_t>(EquipSlot::Spell0) + i);
        if (inventory.equipped(other) == item) inventory.unequip(other);
    }
    if (!inventory.equip(target, item)) {
        error_ = "the slot could not be filled";
        return false;
    }
    error_.clear();
    sync_effects(npc, inventory);
    return true;
}

bool ItemActions::unequip(DaedalusInstance* npc, Inventory& inventory, int32_t item) {
    if (!inventory.is_equipped(item)) {
        error_ = "the item is not equipped";
        return false;
    }
    inventory.unequip_item(item);
    error_.clear();
    sync_effects(npc, inventory);
    return true;
}

bool ItemActions::allowed(DaedalusInstance* npc, int32_t item) {
    const ItemDef* def = catalog_.def(item);
    if (!def) {
        error_ = "not an item";
        return false;
    }
    if (!usable(*def, 0)) {
        error_ = def->name + " has no on_state function";
        return false;
    }
    if (!can_use(npc, *def)) return false;
    error_.clear();
    return true;
}

bool ItemActions::enter_state(DaedalusInstance* npc, int32_t item, size_t state) {
    const ItemDef* def = catalog_.def(item);
    if (!def || state >= def->on_state.size() || def->on_state[state] < 0) return false;
    return call(npc, def->on_state[state], item);
}

bool ItemActions::use(DaedalusInstance* npc, Inventory& inventory, int32_t item, size_t state) {
    const ItemDef* def = catalog_.def(item);
    if (!def) {
        error_ = "not an item";
        return false;
    }
    if (inventory.count(item) <= 0) {
        error_ = def->name + " is not in the inventory";
        return false;
    }
    if (!usable(*def, state)) {
        error_ = def->name + " has no on_state function";
        return false;
    }
    if (!can_use(npc, *def)) return false;
    error_.clear();
    const bool consume = consumed_on_use(*def);
    if (!call(npc, def->on_state[state], item)) return false;
    if (consume) inventory.remove(item, 1);
    return true;
}

}
