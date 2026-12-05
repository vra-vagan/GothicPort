#include "gp/interaction.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gp {
namespace {

constexpr float kPlayerSlotRange = 150.0f;
constexpr float kGotoReach = 100.0f;
constexpr float kSightShare = 0.95f;
constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kGravity = 981.0f;
constexpr float kItemInvMass = 0.1f;
constexpr float kDropHand = 100.0f;
constexpr float kBounceKeep = 0.3f;
constexpr float kRestSpeed2 = 10000.0f;
constexpr float kSlideFloorLimit = 70.0f;
constexpr float kSlideApproachLow = 40.0f;
constexpr float kSlideApproachHigh = 110.0f;
constexpr float kSlideMaxSpeed2 = 490000.0f;
constexpr float kSlideLift = 5.0f;
constexpr float kSlideRestAngle = 30.0f;
constexpr float kSlideRestSpeed2 = 2500.0f;
constexpr float kSlideFloorMargin = 15.0f;
constexpr float kSlideFloorRay = 100000.0f;
constexpr float kUpAlign = 0.5f;
constexpr float kStillMove2 = 1.0f;
constexpr int kStillFrames = 8;
constexpr float kContactLift = 0.5f;

Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scaled(const Vec3& a, float k) { return Vec3{a.x * k, a.y * k, a.z * k}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Vec3 unit(const Vec3& v) {
    const float l = std::sqrt(dot(v, v));
    return scaled(v, 1.0f / (l == 0 ? 1e-6f : l));
}

float angle_degrees(float cosine) {
    if (cosine > 1.0f) return 0;
    if (cosine < -1.0f) return 180.0f;
    return std::acos(cosine) / kDegrees;
}

Vec3 rotate(const DroppedItem& item, const Vec3& local) {
    return add(add(scaled(item.right, local.x), scaled(item.up, local.y)), scaled(item.at, local.z));
}

Vec3 contact_offset(const DroppedItem& item) {
    return rotate(item, Vec3{(item.low.x + item.high.x) * 0.5f, item.low.y, (item.low.z + item.high.z) * 0.5f});
}

void set_up_vector(DroppedItem& item, const Vec3& up) {
    const Vec3 at = unit(item.at);
    const Vec3 upright = unit(sub(up, scaled(at, dot(up, at))));
    item.at = at;
    item.up = upright;
    item.right = cross(upright, at);
}
constexpr float kTakeOffset = 100.0f;
constexpr float kTakeScale = 0.005f;

bool is_item_vob(const Vob& vob) { return vob.class_name.starts_with("oCItem"); }

}

void Interaction::set_world(std::shared_ptr<const World> world) {
    world_ = std::move(world);
    clear_taken();
}

void Interaction::clear_taken() {
    taken_.clear();
    taken_order_.clear();
}

int32_t Interaction::item_of(const Vob& vob) const {
    if (!catalog_ || !is_item_vob(vob)) return -1;
    const ItemDef* def = catalog_->def(vob.name);
    return def ? def->symbol : -1;
}

void Interaction::set_actors(ActorScene* actors, const Vfs* vfs) {
    actors_ = actors;
    actor_vfs_ = vfs;
}

uint32_t Interaction::dropped_vob(size_t index) const {
    const size_t base = world_ ? world_->vobs.size() : 0;
    return static_cast<uint32_t>(base + index);
}

ActionTarget Interaction::resolve(const FocusPick& focus) const {
    ActionTarget target;
    target.focus = focus.kind;
    target.index = static_cast<uint32_t>(focus.index);
    if (focus.kind == FocusKind::Npc) {
        target.kind = downed_ && downed_(target.index) ? ActionKind::Plunder : ActionKind::Talk;
        return target;
    }
    if (world_ && focus.kind == FocusKind::Item && focus.index >= world_->vobs.size()) {
        const size_t slot = focus.index - world_->vobs.size();
        if (slot >= dropped_.size()) return target;
        const DroppedItem& dropped = dropped_[slot];
        target.item = dropped.item;
        target.amount = dropped.amount;
        target.name = dropped.name;
        target.kind = ActionKind::Take;
        return target;
    }
    if (!world_ || focus.index >= world_->vobs.size()) return target;
    const Vob& vob = world_->vobs[focus.index];
    if (focus.kind == FocusKind::Item) {
        if (taken(target.index)) return target;
        target.item = item_of(vob);
        if (target.item < 0) return target;
        if (const ItemDef* def = catalog_->def(target.item); def && !def->name.empty()) target.name = def->name;
        target.kind = ActionKind::Take;
        return target;
    }
    if (focus.kind != FocusKind::Mob) return target;
    target.name.clear();
    if (!mobs_) return target;
    int32_t mob = mobs_->find_by_vob(focus.index);
    if (mob < 0) mob = mobs_->find_by_name(vob.name, vob.transform.position);
    target.mob = mob >= 0 ? mob : mobs_->find_near(vob.transform.position, 120.0f);
    if (target.mob < 0) return target;
    const Mob& found = mobs_->mobs()[static_cast<size_t>(target.mob)];
    target.name = found.display_name;
    target.kind = ActionKind::Use;
    return target;
}

bool Interaction::takes_focus(size_t vob) const {
    if (!mobs_) return true;
    const int32_t mob = mobs_->find_by_vob(vob);
    return mob >= 0 && mobs_->takes_focus(mobs_->mobs()[static_cast<size_t>(mob)]);
}

bool Interaction::occupied(size_t vob) const {
    const int32_t mob = mobs_ ? mobs_->find_by_vob(vob) : -1;
    if (mob < 0) return false;
    const Mob& found = mobs_->mobs()[static_cast<size_t>(mob)];
    if (found.slots.empty()) return false;
    for (const uint32_t slot : found.slots) {
        if (mobs_->slots()[slot].owner < 0) return false;
    }
    return true;
}

Vec3 Interaction::user_origin() const {
    Vec3 origin = position_;
    if (actors_ && hero_ < actors_->actors.size()) {
        const Actor& actor = actors_->actors[hero_];
        if (actor.asset < actors_->assets.size()) origin.y += actors_->assets[actor.asset].stand_root.y * actor.scale.y;
    }
    return origin;
}

bool Interaction::sees(const Vec3& from, const Vec3& to) const {
    if (!surface_) return true;
    const Vec3 end{from.x + (to.x - from.x) * kSightShare, from.y + (to.y - from.y) * kSightShare,
                   from.z + (to.z - from.z) * kSightShare};
    return !surface_->blocked(from, end);
}

SlotChoice Interaction::choose_slot(uint32_t mob, bool player_range) const {
    SlotChoice choice;
    if (!mobs_ || mob >= mobs_->mobs().size()) {
        choice.result = MobUseResult::NotInteractive;
        return choice;
    }
    const Mob& target = mobs_->mobs()[mob];
    const Vec3 origin = user_origin();
    const bool upright = actors_ && hero_ < actors_->actors.size();
    const auto me = static_cast<int32_t>(hero_);
    float best = std::numeric_limits<float>::max();
    bool far = false;
    bool hidden = false;
    bool taken = false;
    for (uint32_t index : target.slots) {
        const MobSlot& slot = mobs_->slots()[index];
        if (slot.owner == me) {
            choice.slot = static_cast<int32_t>(index);
            choice.result = MobUseResult::Ok;
            return choice;
        }
        if (slot.owner >= 0) {
            taken = true;
            continue;
        }
        const float dx = slot.position.x - origin.x;
        const float dy = upright ? slot.position.y - origin.y : 0.0f;
        const float dz = slot.position.z - origin.z;
        const float distance = dx * dx + dy * dy + dz * dz;
        if (distance >= best) continue;
        if (!slot.distance && !sees(origin, slot.position)) {
            hidden = true;
            continue;
        }
        if (player_range && !slot.distance && distance > kPlayerSlotRange * kPlayerSlotRange) {
            far = true;
            continue;
        }
        best = distance;
        choice.slot = static_cast<int32_t>(index);
    }
    if (choice.slot >= 0) {
        choice.result = MobUseResult::Ok;
    } else if (far) {
        choice.result = MobUseResult::TooFarAway;
    } else if (hidden) {
        choice.result = MobUseResult::WrongSide;
    } else if (taken) {
        choice.result = MobUseResult::AnotherIsUsing;
    }
    return choice;
}

Approach Interaction::approach(const ActionTarget& target) const {
    Approach result;
    if ((target.kind != ActionKind::Use && target.kind != ActionKind::Loot) || !mobs_ || target.mob < 0) return result;
    const auto mob = static_cast<uint32_t>(target.mob);
    if (mob >= mobs_->mobs().size() || mobs_->busy(hero_)) return result;
    int32_t slot = choose_slot(mob, false).slot;
    if (slot < 0) {
        const Vec3 origin = user_origin();
        float best = std::numeric_limits<float>::max();
        for (uint32_t index : mobs_->mobs()[mob].slots) {
            const MobSlot& candidate = mobs_->slots()[index];
            if (candidate.owner >= 0) continue;
            const float distance = std::hypot(candidate.position.x - origin.x, candidate.position.z - origin.z);
            if (distance >= best) continue;
            best = distance;
            slot = static_cast<int32_t>(index);
        }
    }
    if (slot < 0) return result;
    const MobSlot& place = mobs_->slots()[static_cast<size_t>(slot)];
    float yaw = 0;
    mobs_->slot_pose(place, position_, result.goal, yaw);
    result.slot = slot;
    result.stop = kGotoReach;
    result.sight = place.position;
    result.sight_needed = !place.distance;
    const bool near = std::hypot(result.goal.x - position_.x, result.goal.z - position_.z) <= kGotoReach;
    result.needed = !near || (result.sight_needed && !sees(user_origin(), place.position));
    return result;
}

bool Interaction::take(const ActionTarget& target, TakenItem* taken_out) {
    if (target.kind != ActionKind::Take || target.item < 0 || !inventory_) return false;
    if (busy()) return false;
    if (catalog_ && !inventory_->can_carry(*catalog_, target.item, mobs_ && mobs_->lock_rule() == MobLockRule::Gothic1)) {
        float length = 0;
        play_hero("T_CANNOTTAKE", length);
        return false;
    }
    if (taken_out) {
        taken_out->item = target.item;
        taken_out->amount = std::max(target.amount, 1);
        taken_out->name = target.name;
    }
    take_.target = target;
    take_.height = take_height(target);
    take_.time = 0;
    if ((swimming_ && swimming_()) || !play_hero_row("C_STAND_2_IGET_", take_.height, take_.length)) {
        apply_take(target);
        return true;
    }
    take_.stage = DropStage::Bend;
    return true;
}

float Interaction::take_height(const ActionTarget& target) const {
    const size_t base = world_ ? world_->vobs.size() : 0;
    float item_height = position_.y;
    if (target.index >= base) {
        const size_t slot = target.index - base;
        if (slot < dropped_.size()) item_height = dropped_[slot].position.y;
    } else if (world_ && target.index < world_->vobs.size()) {
        item_height = world_->vobs[target.index].transform.position.y;
    }
    float vob = position_.y;
    if (actors_ && hero_ < actors_->actors.size()) {
        const Actor& actor = actors_->actors[hero_];
        vob = actor.transform.position.y;
        if (actor.asset < actors_->assets.size()) {
            const ActorAsset& asset = actors_->assets[actor.asset];
            const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
            vob += root * actor.scale.y;
        }
    }
    return std::clamp((item_height - vob + kTakeOffset) * kTakeScale, 0.0f, 1.0f);
}

void Interaction::apply_take(const ActionTarget& target) {
    if (target.item < 0 || !inventory_) return;
    const int32_t amount = std::max(target.amount, 1);
    inventory_->add(target.item, amount);
    const size_t base = world_ ? world_->vobs.size() : 0;
    if (listener_) {
        InteractionEvent event;
        event.item = target.item;
        event.dropped = target.index >= base;
        if (target.index >= base) {
            const size_t slot = target.index - base;
            if (slot < dropped_.size()) event.position = dropped_[slot].position;
        } else if (world_ && target.index < world_->vobs.size()) {
            event.position = world_->vobs[target.index].transform.position;
        }
        listener_(event);
    }
    if (target.index >= base) {
        const size_t slot = target.index - base;
        if (slot < dropped_.size()) dropped_.erase(dropped_.begin() + static_cast<long>(slot));
        return;
    }
    taken_.insert(target.index);
    taken_order_.push_back(target.index);
}

bool Interaction::on_ladder() const { return mobs_ && mobs_->on_ladder(hero_); }

bool Interaction::take_exit_velocity(Vec3& velocity) { return mobs_ && mobs_->take_exit_velocity(hero_, velocity); }

std::string Interaction::mob_scheme() const {
    if (!mobs_) return {};
    const MobUse* use = mobs_->use_of(hero_);
    if (!use || use->mob < 0 || use->slot < 0 || size_t(use->slot) >= mobs_->slots().size()) return {};
    return mobs_->slots()[size_t(use->slot)].scheme;
}

void Interaction::climb(int direction) {
    if (mobs_) mobs_->ladder_input(hero_, direction, false);
}

MobUseResult Interaction::leave() {
    if (!mobs_) return MobUseResult::NotUsing;
    if (mobs_->on_ladder(hero_)) {
        mobs_->ladder_input(hero_, 0, true);
        return MobUseResult::Ok;
    }
    return mobs_->leave(hero_);
}

MobUseResult Interaction::use(const ActionTarget& target, int32_t* looted) {
    if (!mobs_ || target.mob < 0) return MobUseResult::NotInteractive;
    const auto mob = static_cast<uint32_t>(target.mob);
    if (target.kind == ActionKind::Loot) {
        if (!inventory_) return MobUseResult::NotInteractive;
        const int32_t moved = mobs_->take_contents(mob, *inventory_);
        if (looted) *looted = moved;
        return MobUseResult::Ok;
    }
    if (target.kind != ActionKind::Use) return MobUseResult::NotInteractive;
    if (mobs_->busy(hero_)) return mobs_->leave(hero_);
    const SlotChoice choice = choose_slot(mob, true);
    if (choice.slot < 0) return choice.result;
    return mobs_->begin_use(mob, hero_, kMobToggle, choice.slot);
}

bool Interaction::play_hero(const std::string& name, float& length) { return play_hero(name.c_str(), length); }

bool Interaction::play_hero_row(const std::string& base, float y, float& length) {
    length = 0;
    if (!actors_ || !actor_vfs_ || hero_ >= actors_->actors.size()) return false;
    Actor& actor = actors_->actors[hero_];
    if (actor.asset >= actors_->assets.size()) return false;
    ActorAsset& asset = actors_->assets[actor.asset];
    if (!start_row_combine(actor, asset, *actor_vfs_, base, y)) return false;
    length = asset.animations[actor.animation].duration();
    return true;
}

bool Interaction::play_hero(const char* name, float& length) {
    length = 0;
    if (!actors_ || !actor_vfs_ || hero_ >= actors_->actors.size()) return false;
    Actor& actor = actors_->actors[hero_];
    if (actor.asset >= actors_->assets.size()) return false;
    ActorAsset& asset = actors_->assets[actor.asset];
    const int32_t animation = asset.ensure_animation(*actor_vfs_, name);
    if (animation < 0) return false;
    length = asset.animations[static_cast<size_t>(animation)].duration();
    start_animation(actor, asset, static_cast<uint32_t>(animation), 0, false);
    return true;
}

bool Interaction::drop(int32_t item, int32_t amount) {
    if (!inventory_ || !catalog_ || dropping() || busy()) return false;
    const int32_t wanted = std::max(amount, 1);
    if (inventory_->count(item) < wanted) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def || def->visual.empty()) return false;
    if (inventory_->free_count(*catalog_, item) < wanted) unequip(item);
    const int32_t moved = inventory_->remove(item, wanted);
    if (moved <= 0) return false;
    drop_.item = item;
    drop_.amount = moved;
    drop_.time = 0;
    if (!play_hero("T_STAND_2_IDROP", drop_.length)) {
        place_drop();
        return true;
    }
    drop_.stage = DropStage::Bend;
    return true;
}

InventoryDrop Interaction::drop_from_inventory(int32_t item) {
    if (!inventory_ || !catalog_ || dropping() || busy()) return InventoryDrop::Refused;
    const int32_t count = inventory_->count(item);
    if (count <= 0) return InventoryDrop::Refused;
    if (drop_filter_ && drop_filter_(item)) return InventoryDrop::Refused;
    const int32_t free = inventory_->free_count(*catalog_, item);
    if (inventory_->is_equipped(item) && free > 0) return drop(item, free) ? InventoryDrop::Dropping : InventoryDrop::Refused;
    if (inventory_->is_equipped(item) && keeps_on_drop(item)) {
        unequip(item);
        return inventory_->is_equipped(item) ? InventoryDrop::Refused : InventoryDrop::Unequipped;
    }
    return drop(item, count) ? InventoryDrop::Dropping : InventoryDrop::Refused;
}

bool Interaction::keeps_on_drop(int32_t item) const {
    if (!catalog_ || (world_ && world_->bsp_version == kBspVersionGothic1)) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def) return false;
    const ItemConstants& c = catalog_->constants();
    const int32_t flags = def->main_flag | def->flags;
    if (c.no_split != 0 && (flags & c.no_split) != 0) return false;
    return (flags & (c.kat_melee | c.kat_ranged)) != 0;
}

void Interaction::unequip(int32_t item) {
    if (!inventory_ || !inventory_->is_equipped(item)) return;
    if (actions_) actions_->unequip(user_, *inventory_, item);
    if (inventory_->is_equipped(item)) inventory_->unequip_item(item);
}

void Interaction::place_drop() {
    if (!catalog_ || drop_.item < 0) return;
    const ItemDef* def = catalog_->def(drop_.item);
    if (!def) return;
    DroppedItem dropped;
    dropped.item = drop_.item;
    dropped.amount = drop_.amount;
    dropped.name = def->name.empty() ? def->instance : def->name;
    dropped.visual = def->visual;
    Vec3 origin = position_;
    if (actors_ && hero_ < actors_->actors.size()) {
        origin = node_position(hero_, "ZS_RIGHTHAND");
    } else {
        origin.y += kDropHand;
    }
    start_item_motion(dropped, origin, hero_, 0);
    dropped.moved = true;
    dropped.owner = int32_t(hero_);
    dropped_.push_back(std::move(dropped));
}

Vec3 Interaction::node_position(uint32_t actor_index, const char* node) const {
    if (!actors_ || actor_index >= actors_->actors.size()) return position_;
    const Actor& actor = actors_->actors[actor_index];
    const Vec3 at = actor.transform.position;
    const Vec3 hand{at.x, at.y + kDropHand * actor.scale.y, at.z};
    if (actor.asset >= actors_->assets.size()) return hand;
    const ActorAsset& asset = actors_->assets[actor.asset];
    const int index = asset.hierarchy.find(node);
    if (index < 0) return hand;
    const auto pose = actor_pose(asset, actor);
    if (size_t(index) >= pose.size()) return hand;
    const Vec3 local = pose[size_t(index)].translation();
    const auto& r = actor.transform.rotation;
    const Vec3& k = actor.scale;
    return Vec3{at.x + r[0] * local.x * k.x + r[1] * local.y * k.y + r[2] * local.z * k.z,
                at.y + r[3] * local.x * k.x + r[4] * local.y * k.y + r[5] * local.z * k.z,
                at.z + r[6] * local.x * k.x + r[7] * local.y * k.y + r[8] * local.z * k.z};
}

void Interaction::start_item_motion(DroppedItem& item, const Vec3& origin, uint32_t thrower, float angle) const {
    item.position = origin;
    item.right = Vec3{1, 0, 0};
    item.up = Vec3{0, 1, 0};
    item.at = Vec3{0, 0, 1};
    if (!mesh_bounds(item.visual, item.low, item.high)) {
        item.low = Vec3{};
        item.high = Vec3{};
    }
    Vec3 ahead{0, 0, 1};
    if (actors_ && thrower < actors_->actors.size()) {
        const auto& r = actors_->actors[thrower].transform.rotation;
        ahead = Vec3{r[2], r[5], r[8]};
    } else {
        const float facing = std::sqrt(facing_.x * facing_.x + facing_.z * facing_.z);
        if (facing > 1e-3f) ahead = Vec3{facing_.x / facing, 0, facing_.z / facing};
    }
    const float flat = std::sqrt(ahead.x * ahead.x + ahead.z * ahead.z);
    const float pitch = std::atan2(ahead.y, flat) + angle * kDegrees;
    const Vec3 heading = flat > 1e-6f ? Vec3{ahead.x / flat, 0, ahead.z / flat} : Vec3{0, 0, 1};
    item.velocity = Vec3{heading.x * std::cos(pitch), std::sin(pitch), heading.z * std::cos(pitch)};
    item.sliding = false;
    item.bounced = false;
    item.still = 0;
    item.resting = false;
}

bool Interaction::find_item(const Vec3& center, float range, int32_t flags, int32_t& item, Vec3& position) const {
    if (!catalog_) return false;
    float best = std::numeric_limits<float>::max();
    bool found = false;
    auto consider = [&](int32_t symbol, const Vec3& at) {
        const ItemDef* def = catalog_->def(symbol);
        if (!def) return;
        if ((def->flags & catalog_->constants().no_focus) != 0) return;
        if ((flags & (def->flags | def->main_flag)) == 0) return;
        if (std::fabs(at.x - center.x) > range || std::fabs(at.y - center.y) > range || std::fabs(at.z - center.z) > range) {
            return;
        }
        const float dx = at.x - center.x;
        const float dy = at.y - center.y;
        const float dz = at.z - center.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d >= best) return;
        best = d;
        item = symbol;
        position = at;
        found = true;
    };
    if (world_) {
        for (uint32_t i = 0; i < world_->vobs.size(); ++i) {
            if (taken_.count(i) != 0) continue;
            const int32_t symbol = item_of(world_->vobs[i]);
            if (symbol >= 0) consider(symbol, world_->vobs[i].transform.position);
        }
    }
    for (const DroppedItem& dropped : dropped_) consider(dropped.item, dropped.position);
    return found;
}

void Interaction::visit_items(const std::function<void(int32_t item, const Vec3& position)>& visit) const {
    if (world_) {
        for (uint32_t i = 0; i < world_->vobs.size(); ++i) {
            if (taken_.count(i) != 0) continue;
            const int32_t symbol = item_of(world_->vobs[i]);
            if (symbol >= 0) visit(symbol, world_->vobs[i].transform.position);
        }
    }
    for (const DroppedItem& dropped : dropped_) visit(dropped.item, dropped.position);
}

size_t Interaction::remove_moved_items(int32_t item) {
    const size_t before = dropped_.size();
    std::erase_if(dropped_, [item](const DroppedItem& dropped) { return dropped.moved && dropped.item == item; });
    return before - dropped_.size();
}

bool Interaction::claim_item(int32_t item, const Vec3& position) {
    constexpr float kClaimReach = 10.0f;
    auto near = [&](const Vec3& at) {
        return std::fabs(at.x - position.x) < kClaimReach && std::fabs(at.y - position.y) < kClaimReach &&
               std::fabs(at.z - position.z) < kClaimReach;
    };
    for (size_t i = 0; i < dropped_.size(); ++i) {
        if (dropped_[i].item != item || !near(dropped_[i].position)) continue;
        dropped_.erase(dropped_.begin() + static_cast<long>(i));
        return true;
    }
    if (!world_) return false;
    for (uint32_t i = 0; i < world_->vobs.size(); ++i) {
        if (taken_.count(i) != 0 || item_of(world_->vobs[i]) != item || !near(world_->vobs[i].transform.position)) continue;
        taken_.insert(i);
        taken_order_.push_back(i);
        return true;
    }
    return false;
}

bool Interaction::vob_item(uint32_t vob, int32_t& item, Vec3& position) const {
    const size_t base = world_ ? world_->vobs.size() : 0;
    if (vob >= base) {
        const size_t slot = vob - base;
        if (slot >= dropped_.size()) return false;
        item = dropped_[slot].item;
        position = dropped_[slot].position;
        return true;
    }
    if (!world_ || taken(vob)) return false;
    item = item_of(world_->vobs[vob]);
    position = world_->vobs[vob].transform.position;
    return item >= 0;
}

uint32_t Interaction::hold_item(uint32_t vob) {
    const size_t base = world_ ? world_->vobs.size() : 0;
    if (vob >= base) {
        const size_t slot = vob - base;
        if (slot >= dropped_.size()) return 0;
        DroppedItem& dropped = dropped_[slot];
        if (dropped.serial == 0) dropped.serial = next_serial_++;
        return dropped.serial;
    }
    if (!world_ || !catalog_ || taken(vob)) return 0;
    const Vob& source = world_->vobs[vob];
    const int32_t item = item_of(source);
    const ItemDef* def = item >= 0 ? catalog_->def(item) : nullptr;
    if (!def || def->visual.empty()) return 0;
    DroppedItem held;
    held.item = item;
    held.name = def->name.empty() ? def->instance : def->name;
    held.visual = def->visual;
    held.position = source.transform.position;
    const auto& r = source.transform.rotation;
    held.right = Vec3{r[0], r[3], r[6]};
    held.up = Vec3{r[1], r[4], r[7]};
    held.at = Vec3{r[2], r[5], r[8]};
    held.resting = true;
    held.moved = true;
    held.serial = next_serial_++;
    taken_.insert(vob);
    taken_order_.push_back(vob);
    dropped_.push_back(std::move(held));
    return dropped_.back().serial;
}

bool Interaction::held_item(uint32_t serial, int32_t& item, Vec3& position) const {
    if (serial == 0) return false;
    for (const DroppedItem& dropped : dropped_) {
        if (dropped.serial != serial) continue;
        item = dropped.item;
        position = dropped.position;
        return true;
    }
    return false;
}

bool Interaction::move_held_item(uint32_t serial, const Vec3& position) {
    if (serial == 0) return false;
    for (DroppedItem& dropped : dropped_) {
        if (dropped.serial != serial) continue;
        dropped.position = position;
        dropped.velocity = Vec3{};
        dropped.resting = true;
        return true;
    }
    return false;
}

bool Interaction::release_held_item(uint32_t serial, const Vec3& velocity) {
    if (serial == 0) return false;
    for (DroppedItem& dropped : dropped_) {
        if (dropped.serial != serial) continue;
        if (dropped.low.x == dropped.high.x && dropped.low.y == dropped.high.y && dropped.low.z == dropped.high.z &&
            !mesh_bounds(dropped.visual, dropped.low, dropped.high)) {
            dropped.low = Vec3{};
            dropped.high = Vec3{};
        }
        float bottom = std::numeric_limits<float>::max();
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p{corner & 1 ? dropped.high.x : dropped.low.x, corner & 2 ? dropped.high.y : dropped.low.y,
                         corner & 4 ? dropped.high.z : dropped.low.z};
            bottom = std::min(bottom, rotate(dropped, p).y);
        }
        const Vec3 below{dropped.position.x, dropped.position.y + bottom - 1.0f, dropped.position.z};
        HeroRay hit;
        if (surface_ && surface_->ray(dropped.position, below, false, hit)) return false;
        dropped.resting = false;
        dropped.sliding = false;
        dropped.bounced = false;
        dropped.still = 0;
        dropped.velocity = velocity;
        return true;
    }
    return false;
}

bool Interaction::drop_at(int32_t item, int32_t amount, const Vec3& position, int32_t owner) {
    if (!catalog_) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def || def->visual.empty()) return false;
    DroppedItem dropped;
    dropped.item = item;
    dropped.amount = std::max(amount, 1);
    dropped.name = def->name.empty() ? def->instance : def->name;
    dropped.visual = def->visual;
    start_item_motion(dropped, Vec3{position.x, position.y + kDropHand, position.z}, UINT32_MAX, 0);
    dropped.moved = true;
    dropped.owner = owner;
    dropped_.push_back(std::move(dropped));
    return true;
}

bool Interaction::drop_from(int32_t item, int32_t amount, uint32_t actor, const char* node) {
    if (!catalog_) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def || def->visual.empty()) return false;
    DroppedItem dropped;
    dropped.item = item;
    dropped.amount = std::max(amount, 1);
    dropped.name = def->name.empty() ? def->instance : def->name;
    dropped.visual = def->visual;
    start_item_motion(dropped, node_position(actor, node), actor, 0);
    dropped.moved = true;
    dropped.owner = int32_t(actor);
    dropped_.push_back(std::move(dropped));
    return true;
}

void Interaction::restore_taken(const std::vector<uint32_t>& vobs) {
    for (uint32_t vob : vobs) {
        if (taken_.insert(vob).second) taken_order_.push_back(vob);
    }
}

bool Interaction::insert_item(int32_t item, const Vec3& position) {
    if (!catalog_) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def || def->visual.empty()) return false;
    DroppedItem inserted;
    inserted.item = item;
    inserted.name = def->name.empty() ? def->instance : def->name;
    inserted.visual = def->visual;
    inserted.position = position;
    inserted.resting = true;
    dropped_.push_back(std::move(inserted));
    return true;
}

bool Interaction::mesh_bounds(const std::string& visual, Vec3& low, Vec3& high) const {
    if (!actors_ || !actor_vfs_) return false;
    const int32_t mesh = actors_->ensure_held_mesh(*actor_vfs_, visual, 0);
    if (mesh < 0) return false;
    const SkinnedMesh& held = actors_->held_meshes[static_cast<size_t>(mesh)].mesh;
    if (held.vertices.empty()) return false;
    const float far = std::numeric_limits<float>::max();
    low = Vec3{far, far, far};
    high = Vec3{-far, -far, -far};
    for (const SkinnedVertex& vertex : held.vertices) {
        const auto& v = vertex.weighted_positions[0];
        low = Vec3{std::min(low.x, v[0]), std::min(low.y, v[1]), std::min(low.z, v[2])};
        high = Vec3{std::max(high.x, v[0]), std::max(high.y, v[1]), std::max(high.z, v[2])};
    }
    return true;
}

void Interaction::advance_drop(float dt) {
    if (drop_.stage == DropStage::Idle) return;
    if (actors_ && hero_ < actors_->actors.size()) {
        Actor& actor = actors_->actors[hero_];
        advance_blending(actor, actors_->assets[actor.asset], dt);
        actor.animation_time += dt;
    }
    drop_.time += dt;
    if (drop_.time < drop_.length) return;
    if (drop_.stage == DropStage::Bend) {
        place_drop();
        drop_.time = 0;
        drop_.stage = play_hero("T_IDROP_2_STAND", drop_.length) ? DropStage::Rise : DropStage::Idle;
        return;
    }
    drop_.stage = DropStage::Idle;
    drop_.item = -1;
}

void Interaction::fall_items(float dt) {
    if (!(dt > 0)) return;
    for (DroppedItem& item : dropped_) {
        if (item.resting) continue;
        move_item(item, dt);
        if (item.resting && landing_ && item.owner >= 0) landing_(item.owner);
    }
}

void Interaction::move_item(DroppedItem& item, float dt) {
    const Vec3 before_origin = item.position;
    const Vec3 before = add(item.position, contact_offset(item));
    Vec3& v = item.velocity;
    if (item.bounced) {
        item.bounced = false;
        v.y += kItemInvMass * dt;
    } else if (item.sliding) {
        const Vec3& d = item.slide_down;
        const float pull = -kGravity * d.y;
        v = add(v, scaled(sub(scaled(d, pull), v), dt));
    } else {
        v.y -= kGravity * dt;
    }
    item.position = add(item.position, scaled(v, dt));
    const Vec3 after = add(item.position, contact_offset(item));
    HeroRay hit;
    if (surface_ && surface_->ray(before, after, false, hit)) {
        const Vec3 normal = dot(hit.normal, sub(after, before)) > 0 ? scaled(hit.normal, -1.0f) : hit.normal;
        const Vec3 contact = add(hit.point, scaled(normal, kContactLift));
        item.position = add(item.position, sub(contact, after));
        item_collision(item, contact, normal);
        if (item.resting) return;
    }
    if (item.sliding) {
        const float far = std::numeric_limits<float>::max();
        Vec3 low{far, far, far};
        Vec3 high{-far, -far, -far};
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 local{(corner & 1) ? item.high.x : item.low.x, (corner & 2) ? item.high.y : item.low.y,
                             (corner & 4) ? item.high.z : item.low.z};
            const Vec3 w = add(item.position, rotate(item, local));
            low = Vec3{std::min(low.x, w.x), std::min(low.y, w.y), std::min(low.z, w.z)};
            high = Vec3{std::max(high.x, w.x), std::max(high.y, w.y), std::max(high.z, w.z)};
        }
        const float middle = (low.y + high.y) * 0.5f;
        const float reach = middle - low.y + kSlideFloorMargin;
        bool floor = false;
        for (const Vec3& corner : {Vec3{low.x, middle, low.z}, Vec3{low.x, middle, high.z}, Vec3{high.x, middle, low.z},
                                   Vec3{high.x, middle, high.z}}) {
            HeroRay down;
            if (surface_ && surface_->ray(corner, Vec3{corner.x, corner.y - kSlideFloorRay, corner.z}, false, down) &&
                std::fabs(down.point.y - middle) < reach) {
                floor = true;
                break;
            }
        }
        if (!floor) {
            item.sliding = false;
        } else if (item.slide_angle < kSlideRestAngle && dot(v, v) < kSlideRestSpeed2) {
            item.velocity = Vec3{};
            item.sliding = false;
            item.resting = true;
            return;
        }
    }
    const Vec3 moved = sub(item.position, before_origin);
    if (dot(moved, moved) < kStillMove2) {
        item.still = uint8_t((item.still + 1) & 0x0f);
        if (item.still > kStillFrames) {
            item.velocity = Vec3{};
            item.sliding = false;
            item.resting = true;
            item.still = 0;
        }
    }
}

void Interaction::item_collision(DroppedItem& item, const Vec3& point, const Vec3& normal) {
    Vec3& v = item.velocity;
    const float speed = std::sqrt(dot(v, v));
    ItemHit hit;
    hit.position = point;
    hit.velocity = v;
    hit.item = item.item;
    if (const ItemDef* def = catalog_ ? catalog_->def(item.item) : nullptr) hit.material = def->material;
    item_hits_.push_back(hit);
    const float floor_angle = angle_degrees(normal.y);
    const float approach = speed > 0 ? angle_degrees(-dot(v, normal) / speed) : 0.0f;
    const bool slide = speed > 0 && floor_angle < kSlideFloorLimit && approach > kSlideApproachLow &&
                       approach < kSlideApproachHigh && dot(v, v) < kSlideMaxSpeed2;
    bool align = true;
    if (!slide) {
        item.sliding = false;
        if (speed > 0) {
            const Vec3 back = scaled(v, -1.0f / speed);
            const Vec3 out = sub(scaled(normal, 2.0f * dot(back, normal)), back);
            v = scaled(out, speed * kBounceKeep);
        }
        item.bounced = true;
        align = normal.y > kUpAlign;
    } else {
        item.slide_angle = floor_angle;
        const Vec3 tangent = sub(v, scaled(normal, dot(v, normal)));
        v = Vec3{tangent.x, tangent.y + kSlideLift, tangent.z};
        Vec3 down{normal.x * normal.y, normal.y * normal.y - 1.0f, normal.z * normal.y};
        if (down.y > 0) down = scaled(down, -1.0f);
        item.slide_down = down;
        item.sliding = true;
    }
    if (align) {
        const Vec3 contact = add(item.position, contact_offset(item));
        set_up_vector(item, normal);
        item.position = sub(contact, contact_offset(item));
    }
    if (dot(v, v) < kRestSpeed2) {
        v = Vec3{};
        item.sliding = false;
        item.resting = true;
    }
}

void Interaction::advance_take(float dt) {
    if (take_.stage == DropStage::Idle) return;
    if (actors_ && hero_ < actors_->actors.size()) {
        Actor& actor = actors_->actors[hero_];
        advance_blending(actor, actors_->assets[actor.asset], dt);
        actor.animation_time += dt;
    }
    take_.time += dt;
    if (take_.time < take_.length) return;
    if (take_.stage == DropStage::Bend) {
        apply_take(take_.target);
        take_.time = 0;
        take_.stage = play_hero_row("C_IGET_2_STAND_", take_.height, take_.length) ? DropStage::Rise : DropStage::Idle;
        if (take_.stage == DropStage::Idle && actors_ && hero_ < actors_->actors.size()) {
            stop_row_combine(actors_->actors[hero_]);
        }
        return;
    }
    take_.stage = DropStage::Idle;
    if (actors_ && hero_ < actors_->actors.size()) stop_row_combine(actors_->actors[hero_]);
}

bool Interaction::use_item(int32_t item) {
    if (!inventory_ || !catalog_ || !actions_ || !actors_ || !actor_vfs_ || busy()) return false;
    if (hero_ >= actors_->actors.size() || inventory_->count(item) <= 0) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def || !actions_->usable(*def, 0)) return false;
    const std::string scheme = to_upper_ascii(def->scheme);
    Actor& actor = actors_->actors[hero_];
    ActorAsset& asset = actors_->assets[actor.asset];
    if (scheme.empty() || asset.ensure_animation(*actor_vfs_, "T_" + scheme + "_STAND_2_S0") < 0) {
        return actions_->use(user_, *inventory_, item);
    }
    if (!actions_->allowed(user_, item)) return false;
    use_ = ItemUse{};
    use_.item = item;
    use_.scheme = scheme;
    use_.top = 0;
    for (int state = 1; state < int(def->on_state.size()); ++state) {
        if (asset.ensure_animation(*actor_vfs_, "S_" + scheme + "_S" + std::to_string(state)) < 0) break;
        use_.top = state;
    }
    use_.stage = UseStage::Raise;
    use_.state = -1;
    use_.target = 0;
    start_use_transition();
    return true;
}

void Interaction::start_use_transition() {
    const auto state_name = [&](int state) { return state < 0 ? std::string("STAND") : "S" + std::to_string(state); };
    const std::string name = "T_" + use_.scheme + "_" + state_name(use_.state) + "_2_" + state_name(use_.target);
    use_.time = 0;
    use_.length = 0;
    use_.animation = -1;
    Actor& actor = actors_->actors[hero_];
    ActorAsset& asset = actors_->assets[actor.asset];
    const int32_t animation = asset.ensure_animation(*actor_vfs_, name);
    if (animation < 0) return;
    use_.animation = animation;
    use_.length = asset.animations[size_t(animation)].duration();
    start_animation(actor, asset, uint32_t(animation), 0, false);
}

void Interaction::use_item_events(float from, float to, bool inclusive) {
    if (use_.animation < 0) return;
    const ActorAsset& asset = actors_->assets[actors_->actors[hero_].asset];
    for (const AnimationEvent& event : asset.animations[size_t(use_.animation)].events) {
        if (event.time < from || (event.time >= to && !(inclusive && event.time <= to))) continue;
        const std::string type = to_upper_ascii(event.type);
        if (type == "DEF_INSERT_ITEM") {
            hold_used_item(event.slot);
        } else if (type == "DEF_DESTROY_ITEM") {
            release_used_item(false);
        } else if (type == "DEF_REMOVE_ITEM") {
            release_used_item(true);
        }
    }
}

void Interaction::hold_used_item(const std::string& slot) {
    if (use_.in_hand || slot.empty()) return;
    if (inventory_->remove(use_.item, 1) <= 0) return;
    use_.in_hand = true;
    use_.slot = to_upper_ascii(slot);
    const ItemDef* def = catalog_->def(use_.item);
    Actor& actor = actors_->actors[hero_];
    const int node = actors_->assets[actor.asset].hierarchy.find(use_.slot);
    if (!def || def->visual.empty() || node < 0) return;
    const int32_t mesh = actors_->ensure_held_mesh(*actor_vfs_, def->visual, node);
    if (mesh < 0) return;
    auto& held = actor.held;
    held.erase(std::remove_if(held.begin(), held.end(), [&](const HeldItem& h) { return h.slot == use_.slot; }),
               held.end());
    held.push_back(HeldItem{mesh, use_.item, use_.slot});
}

void Interaction::release_used_item(bool to_inventory) {
    if (!use_.in_hand) return;
    if (to_inventory) inventory_->add(use_.item, 1);
    use_.in_hand = false;
    if (!use_.slot.empty() && hero_ < actors_->actors.size()) {
        auto& held = actors_->actors[hero_].held;
        held.erase(std::remove_if(held.begin(), held.end(), [&](const HeldItem& h) { return h.slot == use_.slot; }),
                   held.end());
    }
    use_.slot.clear();
}

void Interaction::reach_use_state() {
    use_.state = use_.target;
    if (use_.state >= 0 && actions_) actions_->enter_state(user_, use_.item, size_t(use_.state));
    if (use_.stage == UseStage::Raise && use_.state < use_.top) {
        use_.target = use_.state + 1;
        start_use_transition();
        return;
    }
    if (use_.state >= 0) {
        use_.stage = UseStage::Lower;
        use_.target = use_.state - 1;
        start_use_transition();
        return;
    }
    finish_use();
}

void Interaction::finish_use() {
    release_used_item(true);
    use_ = ItemUse{};
}

void Interaction::advance_use(float dt) {
    if (use_.stage == UseStage::Idle) return;
    if (!actors_ || hero_ >= actors_->actors.size()) {
        use_ = ItemUse{};
        return;
    }
    Actor& actor = actors_->actors[hero_];
    advance_blending(actor, actors_->assets[actor.asset], dt);
    actor.animation_time += dt;
    const float before = use_.time;
    use_.time += dt;
    const bool ended = use_.time >= use_.length;
    use_item_events(before, std::min(use_.time, use_.length), ended);
    if (ended) reach_use_state();
}

void Interaction::update(float dt) {
    if (mobs_) mobs_->update(dt);
    advance_drop(dt);
    advance_take(dt);
    advance_use(dt);
    fall_items(dt);
}

bool Interaction::busy() const {
    return (mobs_ && mobs_->busy(hero_)) || dropping() || taking() || using_item();
}

const char* Interaction::icon_of(ActionKind kind) const {
    switch (kind) {
        case ActionKind::Talk: return "talk";
        case ActionKind::Take: return "action";
        case ActionKind::Use: return "action";
        case ActionKind::Loot: return "inventory";
        case ActionKind::Plunder: return "action";
        default: return "action";
    }
}

const char* action_kind_name(ActionKind kind) {
    switch (kind) {
        case ActionKind::Talk: return "talk";
        case ActionKind::Take: return "take";
        case ActionKind::Use: return "use";
        case ActionKind::Loot: return "loot";
        case ActionKind::Plunder: return "plunder";
        default: return "none";
    }
}

size_t prepare_world_items(World& world, const Population& population, ItemCatalog& catalog) {
    size_t ready = 0;
    for (Vob& vob : world.vobs) {
        if (!is_item_vob(vob)) continue;
        vob.cd_dyn = false;
        vob.cd_static = false;
        if (!vob.visual.empty() && vob.show_visual) {
            ++ready;
            continue;
        }
        const ItemDef* def = catalog.def(vob.name);
        if (!def || def->visual.empty()) continue;
        vob.visual = def->visual;
        vob.show_visual = true;
        ++ready;
    }
    std::vector<size_t> indices;
    std::vector<Vob> extra = item_vobs(population, world, nullptr, &indices);
    for (size_t i = 0; i < extra.size() && i < indices.size(); ++i) {
        const WorldItem& item = population.items[indices[i]];
        if (const ItemDef* def = catalog.def(item.instance); def) extra[i].name = def->instance;
        extra[i].show_visual = true;
        extra[i].cd_dyn = false;
        extra[i].cd_static = false;
        world.vobs.push_back(std::move(extra[i]));
        ++ready;
    }
    return ready;
}

}
