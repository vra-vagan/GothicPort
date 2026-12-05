#include "gp/steal.h"

#include "gp/progression.h"

#include <cstdlib>

namespace gp {

namespace {

constexpr int32_t kItemKatArmor = 0x10;
constexpr int32_t kGuildSeparatorHuman = 16;
constexpr int32_t kGuildSeparatorOrc = 37;

}

bool steal_victim_aware(int32_t hitpoints, const StealVictimState& state) {
    const bool alive = hitpoints >= 1;
    const bool sees = alive && state.detects_thief;
    const bool helpless = state.unconscious || !alive;
    const int32_t body = state.body_state & 0x7f;
    const bool still = body == 0 || body == 11 || body == 12 || body == 14 || body == 15 || body == 16;
    return sees || !(helpless || still);
}

bool stealable_item(const ItemDef& def, bool equipped) {
    if (equipped) return false;
    return ((def.flags | def.main_flag) & kItemKatArmor) != kItemKatArmor;
}

std::vector<InventoryStack> stealable_items(ItemCatalog& catalog, const Inventory& inventory) {
    static constexpr ItemCategory kOrder[] = {ItemCategory::Weapon, ItemCategory::Armor,  ItemCategory::Rune,
                                              ItemCategory::Magic,  ItemCategory::Food,   ItemCategory::Potion,
                                              ItemCategory::Document, ItemCategory::Misc, ItemCategory::None};
    std::vector<InventoryStack> out;
    for (ItemCategory category : kOrder) {
        for (const InventoryStack& stack : inventory.category(catalog, category)) {
            const ItemDef* def = catalog.def(stack.item);
            const int32_t free = inventory.free_count(catalog, stack.item);
            if (!def || free <= 0) continue;
            if (!stealable_item(*def, false)) continue;
            out.push_back(InventoryStack{stack.item, free});
        }
    }
    return out;
}

const char* steal_refusal_name(StealRefusal refusal) {
    switch (refusal) {
        case StealRefusal::None: return "none";
        case StealRefusal::NoVictim: return "no victim";
        case StealRefusal::Dead: return "dead";
        case StealRefusal::NotHuman: return "not human";
        case StealRefusal::NoTalent: return "no talent";
        case StealRefusal::Aware: return "aware";
        case StealRefusal::OutOfRange: return "out of range";
        case StealRefusal::Empty: return "empty";
    }
    return "?";
}

Pickpocket::Pickpocket(ItemCatalog& catalog, Progression& progression)
    : catalog_(catalog), progression_(progression) {}

int32_t Pickpocket::constant(const char* name, int32_t fallback) const {
    const DaedalusScript& script = catalog_.vm().script();
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[size_t(symbol)].words.empty()) return fallback;
    return script.symbols[size_t(symbol)].words[0];
}

int32_t Pickpocket::call(const char* function, DaedalusInstance* self, DaedalusInstance* other, bool* defined) {
    DaedalusVm& vm = catalog_.vm();
    const int32_t symbol = vm.script().index_of(function);
    const bool found = symbol >= 0 && vm.script().symbols[size_t(symbol)].type == DaedalusType::Function;
    if (defined) *defined = found;
    if (!found) return 0;
    DaedalusInstance* previous_self = vm.global_instance("SELF");
    DaedalusInstance* previous_other = vm.global_instance("OTHER");
    vm.set_global_instance("SELF", self);
    vm.set_global_instance("OTHER", other);
    const size_t depth = vm.stack_size();
    vm.clear_error();
    const bool ok = vm.call(uint32_t(symbol));
    int32_t result = 0;
    if (ok && (vm.script().symbols[size_t(symbol)].flags & kDaedalusReturn) && vm.stack_size() > depth) {
        result = vm.pop_int();
    }
    vm.truncate_stack(depth);
    vm.set_global_instance("SELF", previous_self);
    vm.set_global_instance("OTHER", previous_other);
    return result;
}

StealAttempt Pickpocket::open(DaedalusInstance* thief, DaedalusInstance* victim, Inventory* thief_items,
                              Inventory* victim_items, const StealVictimState& state, float focus_range) {
    close();
    caught_by_ = nullptr;
    error_.clear();
    StealAttempt attempt;
    if (!thief || !victim || !thief_items || !victim_items) {
        attempt.refusal = StealRefusal::NoVictim;
        error_ = "no victim in focus";
        return attempt;
    }
    DaedalusVm& vm = catalog_.vm();
    const int32_t hitpoints = vm.get_int(*victim, "C_NPC.ATTRIBUTE", 0);
    if (hitpoints < 1) {
        attempt.refusal = StealRefusal::Dead;
        error_ = "the victim is dead";
        return attempt;
    }
    const int32_t guild = vm.get_int(*victim, "C_NPC.GUILD", 0);
    if (guild > kGuildSeparatorHuman || guild == kGuildSeparatorOrc) {
        attempt.refusal = StealRefusal::NotHuman;
        error_ = "only humans can be robbed";
        return attempt;
    }
    attempt.aware = steal_victim_aware(hitpoints, state);
    bool defined = false;
    attempt.can_steal = call("G_CANSTEAL", thief, victim, &defined);
    if (!defined) attempt.can_steal = 1;
    const bool in_range = state.distance_squared <= focus_range * focus_range;
    if (attempt.can_steal == 0 || attempt.aware || !in_range) {
        const char* reaction = "PLAYER_STEAL_NOT_IN_RANGE";
        attempt.refusal = StealRefusal::OutOfRange;
        if (attempt.aware) {
            reaction = "PLAYER_STEAL_NPC_IS_AWARE";
            attempt.refusal = StealRefusal::Aware;
        }
        if (attempt.can_steal == 0) {
            reaction = "PLAYER_STEAL_NO_TALENT";
            attempt.refusal = StealRefusal::NoTalent;
        }
        error_ = steal_refusal_name(attempt.refusal);
        bool reacted = false;
        call(reaction, thief, victim, &reacted);
        if (reacted) {
            attempt.reaction = reaction;
        } else {
            attempt.animation = "T_DONTKNOW";
        }
        return attempt;
    }
    thief_ = thief;
    victim_ = victim;
    thief_items_ = thief_items;
    victim_items_ = victim_items;
    refresh();
    if (items_.empty()) {
        close();
        attempt.refusal = StealRefusal::Empty;
        error_ = steal_refusal_name(attempt.refusal);
        bool reacted = false;
        call("PLAYER_STEAL_NPC_IS_EMPTY", thief, victim, &reacted);
        if (reacted) {
            attempt.reaction = "PLAYER_STEAL_NPC_IS_EMPTY";
        } else {
            attempt.animation = "T_DONTKNOW";
        }
        return attempt;
    }
    attempt.opened = true;
    attempt.animation = "T_SNEAK_2_STEAL";
    return attempt;
}

void Pickpocket::refresh() {
    items_.clear();
    if (victim_items_) items_ = stealable_items(catalog_, *victim_items_);
}

StealResult Pickpocket::take(int32_t item) {
    error_.clear();
    caught_by_ = nullptr;
    if (!active()) {
        error_ = "nothing is open";
        return StealResult::None;
    }
    if (victim_items_->count(item) <= 0) {
        error_ = "the victim has none of that";
        return StealResult::None;
    }
    if (!thief_items_->can_carry(catalog_, item, true)) {
        error_ = "the thief cannot carry more";
        return StealResult::None;
    }
    if (victim_items_->free_count(catalog_, item) <= 0) {
        caught_by_ = victim_;
        close();
        return StealResult::Caught;
    }
    const int32_t talent = constant("NPC_TALENT_PICKPOCKET", 6);
    const int32_t roll = (random_ ? random_() : std::rand()) % 100;
    if (roll <= progression_.talent_value_of(thief_, size_t(talent < 0 ? 0 : talent))) {
        caught_by_ = victim_;
        close();
        return StealResult::Caught;
    }
    victim_items_->remove(item, 1);
    thief_items_->add(item, 1);
    refresh();
    if (items_.empty()) close();
    return StealResult::Taken;
}

void Pickpocket::close() {
    thief_ = nullptr;
    victim_ = nullptr;
    thief_items_ = nullptr;
    victim_items_ = nullptr;
    items_.clear();
}

}
