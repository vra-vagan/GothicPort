#pragma once

#include "gp/daedalus.h"
#include "gp/inventory.h"
#include "gp/item.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace gp {

class Progression;

enum class StealRefusal : uint8_t { None, NoVictim, Dead, NotHuman, NoTalent, Aware, OutOfRange, Empty };

struct StealVictimState {
    bool unconscious = false;
    int32_t body_state = 0;
    bool detects_thief = false;
    float distance_squared = 0;
};

struct StealAttempt {
    bool opened = false;
    StealRefusal refusal = StealRefusal::None;
    bool aware = false;
    int32_t can_steal = 1;
    std::string reaction;
    std::string animation;
};

enum class StealResult : uint8_t { None, Taken, Caught };

bool steal_victim_aware(int32_t hitpoints, const StealVictimState& state);
bool stealable_item(const ItemDef& def, bool equipped);
std::vector<InventoryStack> stealable_items(ItemCatalog& catalog, const Inventory& inventory);
const char* steal_refusal_name(StealRefusal refusal);

class Pickpocket {
public:
    using Random = std::function<int32_t()>;

    Pickpocket(ItemCatalog& catalog, Progression& progression);

    StealAttempt open(DaedalusInstance* thief, DaedalusInstance* victim, Inventory* thief_items,
                      Inventory* victim_items, const StealVictimState& state, float focus_range);
    bool active() const { return victim_items_ != nullptr && thief_items_ != nullptr; }
    DaedalusInstance* victim() const { return victim_; }
    const std::vector<InventoryStack>& items() const { return items_; }
    StealResult take(int32_t item);
    DaedalusInstance* caught_by() const { return caught_by_; }
    void close();

    void set_random(Random random) { random_ = std::move(random); }
    const std::string& last_error() const { return error_; }

private:
    int32_t call(const char* function, DaedalusInstance* self, DaedalusInstance* other, bool* defined);
    int32_t constant(const char* name, int32_t fallback) const;
    void refresh();

    ItemCatalog& catalog_;
    Progression& progression_;
    DaedalusInstance* thief_ = nullptr;
    DaedalusInstance* victim_ = nullptr;
    DaedalusInstance* caught_by_ = nullptr;
    Inventory* thief_items_ = nullptr;
    Inventory* victim_items_ = nullptr;
    std::vector<InventoryStack> items_;
    Random random_;
    std::string error_;
};

}
