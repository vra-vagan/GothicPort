#pragma once

#include "gp/focus.h"
#include "gp/hero.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/mob.h"
#include "gp/population.h"
#include "gp/world.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace gp {

enum class ActionKind : uint8_t { None, Talk, Take, Use, Loot, Plunder };

struct ActionTarget {
    ActionKind kind = ActionKind::None;
    FocusKind focus = FocusKind::None;
    uint32_t index = 0;
    int32_t item = -1;
    int32_t mob = -1;
    int32_t amount = 1;
    std::string name;
};

struct InteractionEvent {
    int32_t item = -1;
    bool dropped = false;
    Vec3 position;
};

struct DroppedItem {
    int32_t item = -1;
    int32_t amount = 1;
    std::string name;
    std::string visual;
    Vec3 position;
    Vec3 right{1, 0, 0};
    Vec3 up{0, 1, 0};
    Vec3 at{0, 0, 1};
    Vec3 velocity;
    Vec3 low;
    Vec3 high;
    float slide_angle = 0;
    Vec3 slide_down;
    uint8_t still = 0;
    bool sliding = false;
    bool bounced = false;
    bool resting = false;
    bool moved = false;
    int32_t owner = -1;
    uint32_t serial = 0;
};

struct ItemHit {
    Vec3 position;
    Vec3 velocity;
    int32_t item = -1;
    int32_t material = 0;
};

struct Approach {
    bool needed = false;
    Vec3 goal;
    Vec3 sight;
    float stop = 0;
    float yaw = 0;
    int32_t slot = -1;
    bool sight_needed = false;
    bool face = false;
    bool face_goal = false;
};

struct SlotChoice {
    int32_t slot = -1;
    MobUseResult result = MobUseResult::TooFarAway;
};

enum class InventoryDrop : uint8_t { Refused, Unequipped, Dropping };

struct TakenItem {
    int32_t item = -1;
    int32_t amount = 0;
    std::string name;
};

class Interaction {
public:
    void set_world(std::shared_ptr<const World> world);
    void set_catalog(ItemCatalog* catalog) { catalog_ = catalog; }
    void set_inventory(Inventory* inventory) { inventory_ = inventory; }
    void set_mobs(MobScene* mobs) { mobs_ = mobs; }
    bool on_ladder() const;
    bool take_exit_velocity(Vec3& velocity);
    std::string mob_scheme() const;
    void climb(int direction);
    void set_hero(uint32_t actor) { hero_ = actor; }
    void set_downed(std::function<bool(uint32_t)> downed) { downed_ = std::move(downed); }
    void set_swimming(std::function<bool()> swimming) { swimming_ = std::move(swimming); }
    void set_actors(ActorScene* actors, const Vfs* vfs);
    void set_surface(std::shared_ptr<const HeroWorld> surface) { surface_ = std::move(surface); }
    void set_listener(std::function<void(const InteractionEvent&)> listener) { listener_ = std::move(listener); }
    void set_landing(std::function<void(int32_t owner)> landing) { landing_ = std::move(landing); }

    ActionTarget resolve(const FocusPick& focus) const;
    Approach approach(const ActionTarget& target) const;
    SlotChoice choose_slot(uint32_t mob, bool player_range) const;
    bool takes_focus(size_t vob) const;
    bool occupied(size_t vob) const;
    bool take(const ActionTarget& target, TakenItem* taken = nullptr);
    MobUseResult use(const ActionTarget& target, int32_t* looted = nullptr);
    MobUseResult leave();
    bool drop(int32_t item, int32_t amount = 1);
    bool insert_item(int32_t item, const Vec3& position);
    bool find_item(const Vec3& center, float range, int32_t flags, int32_t& item, Vec3& position) const;
    void visit_items(const std::function<void(int32_t item, const Vec3& position)>& visit) const;
    size_t remove_moved_items(int32_t item);
    bool claim_item(int32_t item, const Vec3& position);
    bool vob_item(uint32_t vob, int32_t& item, Vec3& position) const;
    uint32_t hold_item(uint32_t vob);
    bool held_item(uint32_t serial, int32_t& item, Vec3& position) const;
    bool move_held_item(uint32_t serial, const Vec3& position);
    bool release_held_item(uint32_t serial, const Vec3& velocity);
    bool drop_at(int32_t item, int32_t amount, const Vec3& position, int32_t owner = -1);
    bool drop_from(int32_t item, int32_t amount, uint32_t actor, const char* node);
    std::vector<ItemHit> take_item_hits() { return std::exchange(item_hits_, {}); }
    InventoryDrop drop_from_inventory(int32_t item);
    void set_drop_filter(std::function<bool(int32_t item)> filter) { drop_filter_ = std::move(filter); }
    bool keeps_on_drop(int32_t item) const;
    void set_item_actions(ItemActions* actions, DaedalusInstance* user) {
        actions_ = actions;
        user_ = user;
    }
    bool use_item(int32_t item);
    bool using_item() const { return use_.stage != UseStage::Idle; }
    int32_t used_item() const { return use_.item; }
    int used_item_state() const { return use_.state; }
    bool dropping() const { return drop_.stage != DropStage::Idle; }
    bool taking() const { return take_.stage != DropStage::Idle; }
    const std::vector<DroppedItem>& dropped() const { return dropped_; }
    uint32_t dropped_vob(size_t index) const;
    void set_user_position(const Vec3& position) { position_ = position; }
    void set_user_facing(const Vec3& facing) { facing_ = facing; }
    void update(float dt);
    bool busy() const;

    bool taken(uint32_t vob) const { return taken_.count(vob) != 0; }
    void restore_taken(const std::vector<uint32_t>& vobs);
    const std::vector<uint32_t>& taken_vobs() const { return taken_order_; }
    void clear_taken();

    int32_t item_of(const Vob& vob) const;
    const char* icon_of(ActionKind kind) const;

private:
    std::function<bool(int32_t item)> drop_filter_;
    enum class DropStage : uint8_t { Idle, Bend, Rise };

    struct Take {
        DropStage stage = DropStage::Idle;
        ActionTarget target;
        float time = 0;
        float length = 0;
        float height = 0.5f;
    };

    enum class UseStage : uint8_t { Idle, Raise, Lower };

    struct ItemUse {
        UseStage stage = UseStage::Idle;
        int32_t item = -1;
        std::string scheme;
        int state = -1;
        int target = -1;
        int top = 0;
        int32_t animation = -1;
        float time = 0;
        float length = 0;
        std::string slot;
        bool in_hand = false;
    };

    struct Drop {
        DropStage stage = DropStage::Idle;
        int32_t item = -1;
        int32_t amount = 1;
        float time = 0;
        float length = 0;
    };

    Vec3 user_origin() const;
    void unequip(int32_t item);
    bool sees(const Vec3& from, const Vec3& to) const;
    bool play_hero(const char* name, float& length);
    bool play_hero(const std::string& name, float& length);
    bool play_hero_row(const std::string& base, float y, float& length);
    void advance_take(float dt);
    void apply_take(const ActionTarget& target);
    float take_height(const ActionTarget& target) const;
    bool mesh_bounds(const std::string& visual, Vec3& low, Vec3& high) const;
    Vec3 node_position(uint32_t actor, const char* node) const;
    void start_item_motion(DroppedItem& item, const Vec3& origin, uint32_t thrower, float angle) const;
    void advance_drop(float dt);
    void place_drop();
    void fall_items(float dt);
    void move_item(DroppedItem& item, float dt);
    void item_collision(DroppedItem& item, const Vec3& point, const Vec3& normal);
    void advance_use(float dt);
    void start_use_transition();
    void reach_use_state();
    void use_item_events(float from, float to, bool inclusive);
    void hold_used_item(const std::string& slot);
    void release_used_item(bool to_inventory);
    void finish_use();

    std::shared_ptr<const World> world_;
    ItemCatalog* catalog_ = nullptr;
    Inventory* inventory_ = nullptr;
    MobScene* mobs_ = nullptr;
    std::function<void(const InteractionEvent&)> listener_;
    std::function<void(int32_t owner)> landing_;
    ActorScene* actors_ = nullptr;
    const Vfs* actor_vfs_ = nullptr;
    std::shared_ptr<const HeroWorld> surface_;
    uint32_t hero_ = 0;
    std::function<bool(uint32_t)> downed_;
    std::function<bool()> swimming_;
    Drop drop_;
    Take take_;
    ItemUse use_;
    ItemActions* actions_ = nullptr;
    DaedalusInstance* user_ = nullptr;
    std::vector<DroppedItem> dropped_;
    uint32_t next_serial_ = 1;
    std::vector<ItemHit> item_hits_;
    Vec3 position_;
    Vec3 facing_{0, 0, 0};
    std::unordered_set<uint32_t> taken_;
    std::vector<uint32_t> taken_order_;
};

const char* action_kind_name(ActionKind kind);
size_t prepare_world_items(World& world, const Population& population, ItemCatalog& catalog);

}
