#include "gp/mob.h"

#include "gp/collision.h"
#include "gp/light.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace gp {

namespace {

constexpr float kUseMobPerceptionInterval = 3.0f;
constexpr float kFindMobRange = 500.0f;
constexpr float kSightShare = 0.95f;
constexpr float kSharedSlotRange = 10.0f;
constexpr float kNpcCenterFallback = 90.0f;
constexpr float kSearchCell = 1000.0f;
constexpr int kMaxStates = 32;
constexpr size_t kMaxEvents = 512;

float distance_xz(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + dz * dz);
}

std::array<float, 9> yaw_matrix(float yaw) {
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return {c, 0, s, 0, 1, 0, -s, 0, c};
}

Vec3 rotate_vector(const std::array<float, 9>& r, const Vec3& v) {
    return Vec3{r[0] * v.x + r[1] * v.y + r[2] * v.z, r[3] * v.x + r[4] * v.y + r[5] * v.z,
                r[6] * v.x + r[7] * v.y + r[8] * v.z};
}

int64_t cell_key(const Vec3& p) {
    const auto x = static_cast<int64_t>(std::floor(p.x / kSearchCell));
    const auto z = static_cast<int64_t>(std::floor(p.z / kSearchCell));
    return (x << 32) ^ (z & 0xFFFFFFFF);
}

std::string trim(std::string_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    return std::string(text.substr(begin, end - begin));
}

std::vector<std::string> split_list(std::string_view text) {
    std::vector<std::string> out;
    size_t begin = 0;
    while (begin <= text.size()) {
        const size_t comma = text.find(',', begin);
        const size_t end = comma == std::string_view::npos ? text.size() : comma;
        std::string item = trim(text.substr(begin, end - begin));
        if (!item.empty()) out.push_back(to_upper_ascii(item));
        if (comma == std::string_view::npos) break;
        begin = comma + 1;
    }
    return out;
}

std::string class_head(const std::string& class_name) {
    return class_name.substr(0, class_name.find(':'));
}

MobKind kind_of(const std::string& class_name) {
    const std::string head = class_head(class_name);
    if (head == "oCMobDoor") return MobKind::Door;
    if (head == "oCMobContainer") return MobKind::Container;
    if (head == "oCMobSwitch") return MobKind::Switch;
    if (head == "oCMobBed") return MobKind::Bed;
    if (head == "oCMobLadder") return MobKind::Ladder;
    if (head == "oCMobWheel") return MobKind::Wheel;
    if (head == "oCMobFire") return MobKind::Fire;
    if (head == "oCMobItemSlot") return MobKind::ItemSlot;
    if (head == "oCMobInter" || head == "oCMobLockable") return MobKind::Inter;
    return MobKind::Plain;
}

template <typename Fn>
void for_each_near(const std::unordered_map<int64_t, std::vector<uint32_t>>& grid, const Vec3& p, Fn&& fn) {
    const auto cx = static_cast<int64_t>(std::floor(p.x / kSearchCell));
    const auto cz = static_cast<int64_t>(std::floor(p.z / kSearchCell));
    for (int64_t dz = -1; dz <= 1; ++dz) {
        for (int64_t dx = -1; dx <= 1; ++dx) {
            const auto it = grid.find(((cx + dx) << 32) ^ ((cz + dz) & 0xFFFFFFFF));
            if (it == grid.end()) continue;
            for (uint32_t index : it->second) fn(index);
        }
    }
}

}

const char* mob_kind_name(MobKind kind) {
    switch (kind) {
        case MobKind::Plain: return "mob";
        case MobKind::Inter: return "inter";
        case MobKind::Door: return "door";
        case MobKind::Container: return "container";
        case MobKind::Switch: return "switch";
        case MobKind::Bed: return "bed";
        case MobKind::Ladder: return "ladder";
        case MobKind::Wheel: return "wheel";
        case MobKind::Fire: return "fire";
        case MobKind::ItemSlot: return "itemslot";
    }
    return "mob";
}

const char* mob_body_name(MobBody body) {
    switch (body) {
        case MobBody::Interact: return "mobinteract";
        case MobBody::Sit: return "sit";
        case MobBody::Lie: return "lie";
        case MobBody::Climb: return "climb";
    }
    return "mobinteract";
}

const char* mob_result_name(MobUseResult result) {
    switch (result) {
        case MobUseResult::Ok: return "ok";
        case MobUseResult::NotInteractive: return "not interactive";
        case MobUseResult::Destroyed: return "destroyed";
        case MobUseResult::ConditionFailed: return "condition failed";
        case MobUseResult::MissingItem: return "missing item";
        case MobUseResult::MissingKey: return "missing key";
        case MobUseResult::MissingLockpick: return "missing lockpick";
        case MobUseResult::MissingKeyOrLockpick: return "missing key or lockpick";
        case MobUseResult::NeverOpen: return "never open";
        case MobUseResult::AnotherIsUsing: return "another is using";
        case MobUseResult::TooFarAway: return "too far away";
        case MobUseResult::WrongSide: return "wrong side";
        case MobUseResult::NoAnimation: return "no animation";
        case MobUseResult::Busy: return "busy";
        case MobUseResult::NotUsing: return "not using";
    }
    return "ok";
}

const char* mob_result_script(MobUseResult result) {
    switch (result) {
        case MobUseResult::MissingItem: return "PLAYER_MOB_MISSING_ITEM";
        case MobUseResult::MissingKey: return "PLAYER_MOB_MISSING_KEY";
        case MobUseResult::MissingLockpick: return "PLAYER_MOB_MISSING_LOCKPICK";
        case MobUseResult::MissingKeyOrLockpick: return "PLAYER_MOB_MISSING_KEY_OR_LOCKPICK";
        case MobUseResult::NeverOpen: return "PLAYER_MOB_NEVER_OPEN";
        case MobUseResult::AnotherIsUsing: return "PLAYER_MOB_ANOTHER_IS_USING";
        case MobUseResult::TooFarAway: return "PLAYER_MOB_TOO_FAR_AWAY";
        case MobUseResult::WrongSide: return "PLAYER_MOB_WRONG_SIDE";
        default: return "";
    }
}

const char* mob_label_name(MobLabel label) {
    switch (label) {
        case MobLabel::None: return "none";
        case MobLabel::Named: return "named";
        case MobLabel::Silent: return "silent";
        case MobLabel::Unresolved: return "unresolved";
    }
    return "none";
}

const char* mob_stage_name(MobStage stage) {
    switch (stage) {
        case MobStage::Idle: return "idle";
        case MobStage::Enter: return "enter";
        case MobStage::Loop: return "loop";
        case MobStage::Change: return "change";
        case MobStage::Lock: return "lock";
        case MobStage::Leave: return "leave";
    }
    return "idle";
}

std::string mob_scheme_of(std::string_view visual) {
    std::string upper = to_upper_ascii(visual);
    if (const auto dot = upper.rfind('.'); dot != std::string::npos) upper.resize(dot);
    if (const auto bar = upper.find('_'); bar != std::string::npos) upper.resize(bar);
    return upper;
}

std::string mob_base_scheme(const std::string& scheme) {
    for (const char* suffix : {"_FRONT", "_BACK"}) {
        if (scheme.ends_with(suffix)) return scheme.substr(0, scheme.size() - std::strlen(suffix));
    }
    return scheme;
}

std::string mob_state_name(int state) { return state < 0 ? std::string("STAND") : "S" + std::to_string(state); }

std::vector<std::pair<std::string, int32_t>> parse_mob_contains(std::string_view text) {
    std::vector<std::pair<std::string, int32_t>> out;
    size_t begin = 0;
    while (begin <= text.size()) {
        const size_t comma = text.find(',', begin);
        const size_t end = comma == std::string_view::npos ? text.size() : comma;
        std::string item = trim(text.substr(begin, end - begin));
        if (!item.empty()) {
            int32_t count = 1;
            if (const auto colon = item.find(':'); colon != std::string::npos) {
                const std::string number = trim(std::string_view(item).substr(colon + 1));
                item = trim(std::string_view(item).substr(0, colon));
                count = std::atoi(number.c_str());
                if (count <= 0) count = 1;
            }
            if (!item.empty()) out.emplace_back(to_upper_ascii(item), count);
        }
        if (comma == std::string_view::npos) break;
        begin = comma + 1;
    }
    return out;
}

bool MobScene::build(const World& world, const Vfs& vfs, std::string* error) {
    mobs_.clear();
    slots_.clear();
    assets_.clear();
    asset_index_.clear();
    grid_.clear();
    fire_by_vob_.clear();
    uses_.clear();
    detected_.clear();
    events_.clear();
    for (size_t index = 0; index < world.vobs.size(); ++index) {
        const Vob& vob = world.vobs[index];
        if (!vob.mob->present) continue;
        Mob mob;
        mob.vob = index;
        mob.kind = kind_of(vob.class_name);
        mob.name = to_upper_ascii(vob.name);
        mob.visual = to_upper_ascii(vob.visual);
        mob.scheme = mob_scheme_of(vob.visual);
        mob.focus_name = to_upper_ascii(vob.mob->focus_name);
        mob.trigger_target = vob.mob->trigger_target;
        mob.condition_func = vob.mob->condition_func;
        mob.on_state_func = vob.mob->on_state_func;
        mob.use_with_item = to_upper_ascii(vob.use_with_item);
        mob.key_instance = to_upper_ascii(vob.mob->key_instance);
        mob.pick_lock_str = to_upper_ascii(vob.mob->pick_lock_str);
        mob.fire_slot = vob.fire_slot;
        mob.fire_vobtree = vob.fire_vobtree;
        mob.owner = to_upper_ascii(vob.mob->owner);
        mob.owner_guild = to_upper_ascii(vob.mob->owner_guild);
        mob.position = vob.transform.position;
        mob.bbox = vob.bbox;
        mob.interactive = vob.mob->interactive;
        mob.locked = vob.mob->locked;
        mob.rewind = vob.mob->rewind;
        mob.destroyed = vob.mob->destroyed;
        mob.takeable = vob.mob->takeable;
        mob.moveable = vob.mob->moveable;
        mob.focus_override = vob.mob->focus_override;
        mob.hitpoints = vob.mob->hitpoints;
        mob.state_num = vob.mob->state_num;
        mob.material = vob.mob->sound_material;
        mob.contains = parse_mob_contains(vob.mob->contains);
        if (!vob.mob->inserted_item.empty()) mob.contains.emplace_back(to_upper_ascii(vob.mob->inserted_item), 1);
        if (!mob.visual.empty()) mob.asset = ensure_asset(mob.visual, vfs);
        if (mob.asset >= 0) {
            const ActorAsset& asset = assets_[mob.asset];
            int highest = -1;
            for (const auto& script : asset.scripts) {
                for (const ScriptAnimation& entry : script->animations) {
                    if (entry.name.size() < 4 || !entry.name.starts_with("S_S")) continue;
                    highest = std::max(highest, std::atoi(entry.name.c_str() + 3));
                }
            }
            mob.mob_states = highest + 1;
        }
        const auto mob_index = static_cast<uint32_t>(mobs_.size());
        if (mob.kind == MobKind::Fire) fire_by_vob_[index] = mob_index;
        const Vec3 forward = vob.transform.forward();
        if (mob.asset >= 0) {
            const ActorAsset& asset = assets_[mob.asset];
            const auto pose = rest_pose(asset.hierarchy, false);
            for (size_t n = 0; n < asset.hierarchy.nodes.size(); ++n) {
                const std::string& node = asset.hierarchy.nodes[n].name;
                if (!node.starts_with("ZS_POS")) continue;
                std::string suffix;
                if (node.find("_FRONT") != std::string::npos) suffix = "_FRONT";
                if (node.find("_BACK") != std::string::npos) suffix = "_BACK";
                int32_t number = 0;
                for (size_t c = 6; c < node.size() && node[c] >= '0' && node[c] <= '9'; ++c) {
                    number = number * 10 + (node[c] - '0');
                }
                const auto& m = pose[n].m;
                const Vec3 local{m[3], m[7], m[11]};
                const Vec3 facing{m[2], m[6], m[10]};
                const Vec3 offset = rotate_vector(vob.transform.rotation, local);
                const Vec3 direction = rotate_vector(vob.transform.rotation, facing);
                MobSlot slot;
                slot.mob = mob_index;
                slot.node = number;
                slot.position = Vec3{mob.position.x + offset.x, mob.position.y + offset.y, mob.position.z + offset.z};
                slot.yaw = std::atan2(direction.x, direction.z);
                const Vec3 side = rotate_vector(vob.transform.rotation, Vec3{m[0], m[4], m[8]});
                const Vec3 up = rotate_vector(vob.transform.rotation, Vec3{m[1], m[5], m[9]});
                slot.rotation = {side.x, up.x, direction.x, side.y, up.y, direction.y, side.z, up.z, direction.z};
                slot.scheme = mob.scheme + suffix;
                slot.distance = node.find("DIST") != std::string::npos;
                mob.slots.push_back(static_cast<uint32_t>(slots_.size()));
                slots_.push_back(std::move(slot));
            }
        }
        if (mob.slots.empty() && mob.interactive) {
            MobSlot slot;
            slot.mob = mob_index;
            slot.position = mob.position;
            slot.yaw = std::atan2(forward.x, forward.z);
            slot.rotation = yaw_matrix(slot.yaw);
            slot.scheme = mob.scheme;
            mob.slots.push_back(static_cast<uint32_t>(slots_.size()));
            slots_.push_back(std::move(slot));
        }
        grid_[cell_key(mob.position)].push_back(mob_index);
        mobs_.push_back(std::move(mob));
    }
    built_ = true;
    if (vm_) resolve_script();
    if (error) error->clear();
    return true;
}

int32_t MobScene::ensure_asset(const std::string& visual, const Vfs& vfs) {
    std::string stem = visual;
    if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
    if (const auto it = asset_index_.find(stem); it != asset_index_.end()) return it->second;
    ActorAsset asset;
    asset.name = stem;
    asset.model = stem;
    bool loaded = false;
    for (const char* ext : {".MDL", ".MDH"}) {
        const auto data = vfs.read(stem + ext);
        if (data.empty() || !parse_model_chunks(data, &asset.hierarchy, nullptr)) continue;
        loaded = true;
        break;
    }
    if (!loaded) {
        asset_index_.emplace(stem, -1);
        return -1;
    }
    const auto script_data = vfs.read(stem + ".MSB");
    if (!script_data.empty()) {
        auto script = std::make_shared<ModelScript>();
        if (parse_model_script(script_data, *script)) {
            script->name = stem;
            asset.scripts.push_back(std::move(script));
        }
    }
    const auto index = static_cast<int32_t>(assets_.size());
    assets_.push_back(std::move(asset));
    asset_index_.emplace(stem, index);
    return index;
}

void MobScene::set_actors(ActorScene& actors, const Vfs& vfs) {
    actors_ = &actors;
    actor_vfs_ = &vfs;
}

void MobScene::set_script(DaedalusVm& vm) {
    vm_ = &vm;
    if (built_) resolve_script();
}

void MobScene::set_catalog(ItemCatalog& catalog) {
    catalog_ = &catalog;
    if (built_ && vm_) resolve_script();
}

void MobScene::set_ground(std::shared_ptr<const StaticLight> ground) { ground_ = std::move(ground); }

void MobScene::set_objects(std::shared_ptr<const StaticCollision> objects) { objects_ = std::move(objects); }

void MobScene::set_trigger(std::function<void(size_t, const std::string&, bool, int32_t)> trigger) {
    trigger_ = std::move(trigger);
}

void MobScene::set_talent(std::function<int32_t(uint32_t, int32_t)> talent) { talent_ = std::move(talent); }

void MobScene::set_pick_breaks(std::function<bool(uint32_t)> breaks) { pick_breaks_ = std::move(breaks); }

void MobScene::randomize_pick_locks(const std::function<int32_t(int32_t)>& random) {
    for (Mob& mob : mobs_) {
        for (char& c : mob.pick_lock_str) c = random(100) <= 50 ? 'L' : 'R';
    }
}

void MobScene::set_talent_value(std::function<int32_t(uint32_t, int32_t)> value) { talent_value_ = std::move(value); }

void MobScene::set_attribute(std::function<int32_t(uint32_t, int32_t)> attribute) { attribute_ = std::move(attribute); }

void MobScene::set_use_perception(std::function<void(uint32_t, uint32_t)> perceive) {
    use_perception_ = std::move(perceive);
}

void MobScene::set_user(uint32_t actor, Inventory* inventory, DaedalusInstance* instance) {
    User& user = users_[actor];
    user.inventory = inventory;
    user.instance = instance;
}

void MobScene::resolve_script() {
    if (!vm_) return;
    const DaedalusScript& script = vm_->script();
    auto constant = [&](const char* name) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0 || script.symbols[symbol].strings.empty()) return std::vector<std::string>{};
        return split_list(script.symbols[symbol].strings[0]);
    };
    const std::vector<std::string> sit = constant("MOB_SIT");
    const std::vector<std::string> lie = constant("MOB_LIE");
    const std::vector<std::string> climb = constant("MOB_CLIMB");
    const std::vector<std::string> hard = constant("MOB_NOTINTERRUPTABLE");
    auto listed = [](const std::vector<std::string>& list, const std::string& value) {
        return std::find(list.begin(), list.end(), value) != list.end();
    };
    for (Mob& mob : mobs_) {
        const std::string base = mob_base_scheme(mob.scheme);
        mob.body = MobBody::Interact;
        if (listed(sit, base)) mob.body = MobBody::Sit;
        if (listed(lie, base)) mob.body = MobBody::Lie;
        if (listed(climb, base)) mob.body = MobBody::Climb;
        mob.interruptable = !listed(hard, base);
        mob.display_name.clear();
        mob.label_symbol.clear();
        mob.label = MobLabel::None;
        const std::string wanted = trim(mob.focus_name);
        if (!wanted.empty()) {
            mob.label = MobLabel::Unresolved;
            for (const std::string& name : {wanted, "MOBNAME_" + wanted}) {
                const int32_t symbol = script.index_of(name);
                if (symbol < 0 || script.symbols[symbol].strings.empty()) continue;
                mob.label_symbol = script.symbols[symbol].name;
                mob.display_name = script.symbols[symbol].strings[0];
                mob.label = mob.display_name.empty() ? MobLabel::Silent : MobLabel::Named;
                break;
            }
        }
        mob.contents.clear();
        for (const auto& [instance, count] : mob.contains) {
            const int32_t symbol = item_symbol(instance);
            if (symbol >= 0) mob.contents.add(symbol, count);
        }
    }
}

int MobScene::probe_states(ActorAsset& asset, const Vfs& vfs, const std::string& scheme) {
    const auto cached = scheme_states_.find(scheme);
    if (cached != scheme_states_.end()) return cached->second;
    int states = 0;
    while (states < kMaxStates && asset.ensure_animation(vfs, "S_" + scheme + "_S" + std::to_string(states)) >= 0) {
        ++states;
    }
    if (states == 0 && asset.ensure_animation(vfs, "T_" + scheme + "_STAND_2_S0") >= 0) states = 1;
    scheme_states_.emplace(scheme, states);
    return states;
}

void MobScene::resolve_slots(Mob& mob, ActorAsset& asset, const Vfs& vfs) {
    int best = 0;
    for (uint32_t index : mob.slots) {
        MobSlot& slot = slots_[index];
        int states = probe_states(asset, vfs, slot.scheme);
        if (states == 0) {
            const std::string base = mob_base_scheme(slot.scheme);
            if (base != slot.scheme) {
                states = probe_states(asset, vfs, base);
                if (states > 0) slot.scheme = base;
            }
        }
        best = std::max(best, states);
    }
    if (mob.kind == MobKind::Ladder && best > 0) {
        const std::string upper = to_upper_ascii(mob.visual);
        const size_t bar = upper.find('_');
        if (bar != std::string::npos) {
            const long rungs = std::atol(upper.c_str() + bar + 1);
            if (rungs - 1 >= 1) best = std::min(best, static_cast<int>(rungs));
        }
    }
    mob.states = best;
}

void MobScene::resolve_states(ActorAsset& asset, const Vfs& vfs) {
    for (Mob& mob : mobs_) resolve_slots(mob, asset, vfs);
    states_resolved_ = true;
}

void MobScene::set_routines(std::vector<MobRoutine> routines) {
    std::stable_sort(routines.begin(), routines.end(),
                     [](const MobRoutine& a, const MobRoutine& b) { return a.minutes < b.minutes; });
    routines_ = std::move(routines);
    routine_next_ = 0;
    routine_day_ = -1;
}

size_t MobScene::update_routines(int day, float minutes_of_day) {
    if (routines_.empty()) return 0;
    if (day != routine_day_) {
        routine_day_ = day;
        routine_next_ = 0;
    }
    size_t changed = 0;
    while (routine_next_ < routines_.size() && float(routines_[routine_next_].minutes) <= minutes_of_day) {
        const MobRoutine& routine = routines_[routine_next_++];
        changed += routine_state(routine.scheme, routine.state);
    }
    return changed;
}

size_t MobScene::routine_state(const std::string& scheme, int state) {
    size_t changed = 0;
    for (Mob& mob : mobs_) {
        if (mob.kind == MobKind::Plain || mob.kind == MobKind::ItemSlot || mob.scheme != scheme) continue;
        bool on = false;
        if (state == 1 && mob.state == 0) {
            on = true;
        } else if (state != 0 || mob.state <= 0) {
            continue;
        }
        ++changed;
        if (mob.kind == MobKind::Fire) {
            mob.state = on ? 1 : 0;
            continue;
        }
        if (!mob.trigger_target.empty() && trigger_) trigger_(mob.vob, mob.trigger_target, on, -1);
        if (mob.kind == MobKind::Wheel) {
            mob.state = on ? 1 : 0;
            play_mob(mob, "S_" + mob_state_name(mob.state));
        }
    }
    return changed;
}

int MobScene::states_of(const std::string& scheme) const {
    const auto it = scheme_states_.find(scheme);
    return it == scheme_states_.end() ? 0 : it->second;
}

int32_t MobScene::find_by_vob(size_t vob) const {
    for (size_t index = 0; index < mobs_.size(); ++index) {
        if (mobs_[index].vob == vob) return static_cast<int32_t>(index);
    }
    return -1;
}

int32_t MobScene::find_by_name(std::string_view name) const {
    const std::string wanted = to_upper_ascii(name);
    if (wanted.empty()) return -1;
    for (size_t index = 0; index < mobs_.size(); ++index) {
        if (mobs_[index].name == wanted || mobs_[index].focus_name == wanted) return static_cast<int32_t>(index);
    }
    return -1;
}

int32_t MobScene::find_by_name(std::string_view name, const Vec3& near) const {
    const std::string wanted = to_upper_ascii(name);
    if (wanted.empty()) return -1;
    int32_t best = -1;
    float best_distance = 0;
    for (size_t index = 0; index < mobs_.size(); ++index) {
        if (mobs_[index].name != wanted && mobs_[index].focus_name != wanted) continue;
        const float d = distance_xz(mobs_[index].position, near);
        if (best < 0 || d < best_distance) {
            best = static_cast<int32_t>(index);
            best_distance = d;
        }
    }
    return best;
}

std::vector<uint32_t> MobScene::find_all_by_name(std::string_view name) const {
    const std::string wanted = to_upper_ascii(name);
    std::vector<uint32_t> out;
    if (wanted.empty()) return out;
    for (size_t index = 0; index < mobs_.size(); ++index) {
        if (mobs_[index].name == wanted || mobs_[index].focus_name == wanted) {
            out.push_back(static_cast<uint32_t>(index));
        }
    }
    return out;
}

int32_t MobScene::find_near(const Vec3& position, float range) const {
    int32_t best = -1;
    float best_distance = range;
    for_each_near(grid_, position, [&](uint32_t index) {
        const Mob& mob = mobs_[index];
        if (!mob.interactive) return;
        const float d = distance_xz(mob.position, position);
        if (d > best_distance) return;
        best_distance = d;
        best = static_cast<int32_t>(index);
    });
    return best;
}

bool MobScene::takes_focus(const Mob& mob) const {
    if (mob.focus_override) return true;
    if (!vm_) return !mob.focus_name.empty() || mob.interactive;
    if (mob.label == MobLabel::Named) return true;
    if (!states_resolved_) return mob.interactive;
    return mob.states > 0;
}

void MobScene::focus_candidates(std::vector<FocusCandidate>& out) const {
    out.clear();
    out.reserve(mobs_.size());
    for (size_t index = 0; index < mobs_.size(); ++index) {
        const Mob& mob = mobs_[index];
        if (!takes_focus(mob)) continue;
        Vec3 position = mob.position;
        if (mob.bbox.max.y > mob.bbox.min.y) {
            position = Vec3{(mob.bbox.min.x + mob.bbox.max.x) * 0.5f, (mob.bbox.min.y + mob.bbox.max.y) * 0.5f,
                            (mob.bbox.min.z + mob.bbox.max.z) * 0.5f};
        }
        out.push_back(FocusCandidate{position, FocusKind::Mob, static_cast<uint32_t>(index)});
    }
}

int32_t MobScene::find_slot(uint32_t mob, const Vec3& position, float range) const {
    if (mob >= mobs_.size()) return -1;
    int32_t best = -1;
    float best_distance = range;
    for (uint32_t index : mobs_[mob].slots) {
        const MobSlot& slot = slots_[index];
        if (slot.owner >= 0) continue;
        const float d = distance_xz(slot.position, position);
        if (d > best_distance) continue;
        best_distance = d;
        best = static_cast<int32_t>(index);
    }
    return best;
}

int32_t MobScene::item_symbol(std::string_view instance) const {
    if (instance.empty()) return -1;
    if (catalog_) {
        if (const ItemDef* def = catalog_->def(instance)) return def->symbol;
    }
    if (!vm_) return -1;
    const int32_t symbol = vm_->script().index_of(instance);
    return symbol;
}

const MobScene::User* MobScene::user_of(uint32_t actor) const {
    const auto it = users_.find(actor);
    return it == users_.end() ? nullptr : &it->second;
}

int32_t MobScene::carried(uint32_t actor, std::string_view instance) const {
    const User* user = user_of(actor);
    if (!user || !user->inventory) return 0;
    const int32_t symbol = item_symbol(instance);
    return symbol < 0 ? 0 : user->inventory->count(symbol);
}

int32_t MobScene::lockpick_item() const {
    const int32_t g2 = item_symbol("ITKE_LOCKPICK");
    return g2 >= 0 ? g2 : item_symbol("ITKELOCKPICK");
}

MobLockRule MobScene::lock_rule() const {
    if (vm_ && vm_->script().index_of("ITKE_LOCKPICK") < 0 && vm_->script().index_of("ITKELOCKPICK") >= 0) {
        return MobLockRule::Gothic1;
    }
    return MobLockRule::Gothic2;
}

bool MobScene::can_pick(uint32_t actor) const {
    const User* user = user_of(actor);
    const int32_t lockpick = lockpick_item();
    if (!user || !user->inventory || lockpick < 0 || user->inventory->count(lockpick) <= 0) return false;
    if (lock_rule() == MobLockRule::Gothic2 && talent_ && talent_(actor, kTalentPickLock) < 1) return false;
    return true;
}

int32_t MobScene::pick_break_chance(uint32_t actor) const {
    if (lock_rule() == MobLockRule::Gothic1) {
        const int32_t value = talent_value_ ? talent_value_(actor, kTalentPickLock) : 0;
        return std::clamp(value, 0, 100);
    }
    int32_t dexterity = 0;
    if (attribute_) {
        dexterity = attribute_(actor, kAttributeDexterity);
    } else if (const User* user = user_of(actor); user && user->instance && vm_) {
        dexterity = vm_->get_int(*user->instance, "C_NPC.ATTRIBUTE", static_cast<uint32_t>(kAttributeDexterity));
    }
    return std::clamp(100 - dexterity, 0, 100);
}

bool MobScene::call_condition(const Mob& mob, uint32_t actor) const {
    if (mob.condition_func.empty() || !vm_) return true;
    const int32_t symbol = vm_->script().index_of(mob.condition_func);
    if (symbol < 0) return true;
    const User* user = user_of(actor);
    const size_t depth = vm_->stack_size();
    if (user && user->instance) vm_->set_global_instance("SELF", user->instance);
    int32_t result = 1;
    if (vm_->call(static_cast<uint32_t>(symbol)) && (vm_->script().symbols[symbol].flags & kDaedalusReturn) &&
        vm_->stack_size() > depth) {
        result = vm_->pop_int();
    }
    vm_->truncate_stack(depth);
    return result != 0;
}

MobUseResult MobScene::can_use(uint32_t mob_index, uint32_t actor) {
    if (mob_index >= mobs_.size()) return MobUseResult::NotInteractive;
    Mob& mob = mobs_[mob_index];
    if (!mob.interactive) return MobUseResult::NotInteractive;
    if (mob.destroyed) return MobUseResult::Destroyed;
    if (mob.user >= 0 && mob.user != static_cast<int32_t>(actor)) return MobUseResult::AnotherIsUsing;
    if (!call_condition(mob, actor)) return MobUseResult::ConditionFailed;
    if (!mob.use_with_item.empty() && carried(actor, mob.use_with_item) <= 0) return MobUseResult::MissingItem;
    if (!actors_ || actor >= actors_->actors.size()) return MobUseResult::NoAnimation;
    const Vec3& position = actors_->actors[actor].transform.position;
    const int32_t slot = find_slot(mob_index, position);
    if (slot < 0) {
        bool taken = false;
        for (uint32_t index : mob.slots) {
            if (slots_[index].owner >= 0 && slots_[index].owner != static_cast<int32_t>(actor)) taken = true;
        }
        if (taken) return MobUseResult::AnotherIsUsing;
        if (distance_xz(mob.position, position) <= kMobUseRange && !mob.slots.empty()) {
            return MobUseResult::WrongSide;
        }
        return MobUseResult::TooFarAway;
    }
    if (mob.locked && auto_open_ && !mob.pick_lock_str.empty() && auto_open_(mob.pick_lock_str)) {
        mob.locked = false;
        note("lock opened by skill");
    }
    if (mob.locked) {
        const bool has_key = !mob.key_instance.empty() && carried(actor, mob.key_instance) > 0;
        if (!has_key) {
            const bool key_possible = !mob.key_instance.empty();
            const bool pick_possible = !mob.pick_lock_str.empty();
            if (!key_possible && !pick_possible) return MobUseResult::NeverOpen;
            if (pick_possible && can_pick(actor)) return MobUseResult::Ok;
            if (key_possible && pick_possible) return MobUseResult::MissingKeyOrLockpick;
            if (key_possible) return MobUseResult::MissingKey;
            return MobUseResult::MissingLockpick;
        }
    }
    return MobUseResult::Ok;
}

MobUse& MobScene::use_for(uint32_t actor) {
    for (MobUse& use : uses_) {
        if (use.actor == actor) return use;
    }
    uses_.push_back(MobUse{});
    uses_.back().actor = actor;
    return uses_.back();
}

const MobUse* MobScene::use_of(uint32_t actor) const {
    for (const MobUse& use : uses_) {
        if (use.actor == actor && use.mob >= 0) return &use;
    }
    return nullptr;
}

bool MobScene::busy(uint32_t actor) const { return use_of(actor) != nullptr; }

int MobScene::state_of(uint32_t mob) const { return mob < mobs_.size() ? mobs_[mob].state : -1; }

int MobScene::fire_state(size_t vob) const {
    const auto it = fire_by_vob_.find(vob);
    return it == fire_by_vob_.end() || it->second >= mobs_.size() ? -1 : mobs_[it->second].state;
}

bool MobScene::fire_trigger(size_t vob, bool on) {
    const auto it = fire_by_vob_.find(vob);
    if (it == fire_by_vob_.end() || it->second >= mobs_.size()) return false;
    Mob& fire = mobs_[it->second];
    if (on && fire.state == 0) {
        fire.state = 1;
    } else if (!on && fire.state == 1) {
        fire.state = 0;
    } else {
        return false;
    }
    return true;
}

bool MobScene::set_state(uint32_t mob, int state) {
    if (mob >= mobs_.size()) return false;
    Mob& target = mobs_[mob];
    if (state < 0) return false;
    const int from = target.state;
    target.state = state;
    play_mob(target, "S_" + mob_state_name(state));
    enter_state(target, from, state);
    return true;
}

bool MobScene::unlock(uint32_t mob, bool locked) {
    if (mob >= mobs_.size()) return false;
    mobs_[mob].locked = locked;
    mobs_[mob].pick_progress = 0;
    return true;
}

int32_t MobScene::take_contents(uint32_t mob, Inventory& into) {
    if (mob >= mobs_.size()) return 0;
    int32_t moved = 0;
    for (const InventoryStack& stack : mobs_[mob].contents.stacks()) {
        into.add(stack.item, stack.count);
        moved += stack.count;
    }
    mobs_[mob].contents.clear();
    mobs_[mob].contains.clear();
    if (moved > 0) note("take all " + std::to_string(moved));
    return moved;
}

int32_t MobScene::take_item(uint32_t mob, int32_t item, int32_t count, Inventory& into) {
    if (mob >= mobs_.size() || item < 0 || count <= 0) return 0;
    Mob& target = mobs_[mob];
    const int32_t moved = std::min(count, target.contents.count(item));
    if (moved <= 0) return 0;
    if (catalog_ && !into.can_carry(*catalog_, item, lock_rule() == MobLockRule::Gothic1)) return 0;
    target.contents.remove(item, moved);
    into.add(item, moved);
    sync_contains(target);
    note("take " + std::to_string(moved));
    return moved;
}

int32_t MobScene::put_item(uint32_t mob, int32_t item, int32_t count, Inventory& from) {
    if (mob >= mobs_.size() || item < 0 || count <= 0) return 0;
    Mob& target = mobs_[mob];
    const int32_t moved = std::min(count, from.count(item));
    if (moved <= 0) return 0;
    from.remove(item, moved);
    target.contents.add(item, moved);
    sync_contains(target);
    note("put " + std::to_string(moved));
    return moved;
}

void MobScene::sync_contains(Mob& mob) {
    mob.contains.clear();
    for (const InventoryStack& stack : mob.contents.stacks()) {
        std::string name;
        if (vm_ && stack.item >= 0 && static_cast<size_t>(stack.item) < vm_->script().symbols.size()) {
            name = vm_->script().symbols[static_cast<size_t>(stack.item)].name;
        }
        mob.contains.emplace_back(name, stack.count);
    }
}

int32_t MobScene::open_container(uint32_t actor) const {
    const MobUse* use = use_of(actor);
    return use && use->container_open ? use->mob : -1;
}

int32_t MobScene::production_of(uint32_t actor) const {
    const MobUse* use = use_of(actor);
    return use ? use->production : 0;
}

int32_t MobScene::interact_item_of(uint32_t actor) const {
    const MobUse* use = use_of(actor);
    return use ? use->interact_item : -1;
}

int32_t MobScene::content_count(uint32_t mob, std::string_view instance) const {
    if (mob >= mobs_.size()) return 0;
    const int32_t symbol = item_symbol(instance);
    return symbol < 0 ? 0 : mobs_[mob].contents.count(symbol);
}

int32_t MobScene::create_contents(uint32_t mob, std::string_view instance, int32_t count) {
    if (mob >= mobs_.size() || count <= 0) return 0;
    const int32_t symbol = item_symbol(instance);
    if (symbol < 0) return 0;
    mobs_[mob].contents.add(symbol, count);
    mobs_[mob].contains.emplace_back(to_upper_ascii(instance), count);
    return count;
}

int32_t MobScene::actor_animation(uint32_t actor, const std::string& name) {
    if (!actors_ || !actor_vfs_ || actor >= actors_->actors.size()) return -1;
    const Actor& a = actors_->actors[actor];
    if (a.asset >= actors_->assets.size()) return -1;
    return actors_->assets[a.asset].ensure_animation(*actor_vfs_, name);
}

float MobScene::animation_length(uint32_t actor, int32_t animation) const {
    if (!actors_ || actor >= actors_->actors.size() || animation < 0) return 0;
    const Actor& a = actors_->actors[actor];
    const ActorAsset& asset = actors_->assets[a.asset];
    if (static_cast<size_t>(animation) >= asset.animations.size()) return 0;
    return asset.animations[animation].duration();
}

int32_t MobScene::mob_animation(Mob& mob, const std::string& name) {
    if (mob.asset < 0 || !actor_vfs_) return -1;
    return assets_[mob.asset].ensure_animation(*actor_vfs_, name);
}

void MobScene::play_mob(Mob& mob, const std::string& name) {
    const int32_t index = mob_animation(mob, name);
    if (index < 0) return;
    mob.animation = index;
    mob.animation_time = 0;
    mob.animation_length = assets_[mob.asset].animations[index].duration();
}

void MobScene::let_rays_pass(uint32_t mob, bool on, uint32_t actor) {
    if (!objects_ || mob >= mobs_.size()) return;
    if (!on) {
        for (const MobUse& use : uses_) {
            if (use.mob == static_cast<int32_t>(mob) && use.actor != actor) return;
        }
    }
    objects_->ignore_vob(static_cast<uint32_t>(mobs_[mob].vob), on);
}

void MobScene::climb_frame(MobUse& use, float before, float dt) {
    if (use.mob < 0 || mobs_[use.mob].kind != MobKind::Ladder || !actors_ || use.animation < 0) return;
    Actor& actor = actors_->actors[use.actor];
    const ActorAsset& asset = actors_->assets[actor.asset];
    if (static_cast<size_t>(use.animation) >= asset.animations.size()) return;
    const Animation& animation = asset.animations[use.animation];
    const float end = animation.duration();
    const Vec3 local = root_travel(animation, std::min(before, end), std::min(use.time, end));
    const Vec3 delta = rotate_vector(actor.transform.rotation,
                                     Vec3{local.x * actor.scale.x, local.y * actor.scale.y, local.z * actor.scale.z});
    actor.transform.position = Vec3{actor.transform.position.x + delta.x, actor.transform.position.y + delta.y,
                                    actor.transform.position.z + delta.z};
    use.place = Vec3{use.place.x + delta.x, use.place.y + delta.y, use.place.z + delta.z};
    if (!(dt > 0)) return;
    use.velocity[use.velocity_next] = Vec3{delta.x / dt, delta.y / dt, delta.z / dt};
    use.velocity_next = (use.velocity_next + 1) % use.velocity.size();
}

bool MobScene::take_exit_velocity(uint32_t actor, Vec3& velocity) {
    for (MobUse& use : uses_) {
        if (use.actor != actor || !use.stepped_off) continue;
        use.stepped_off = false;
        velocity = Vec3{0, 0, 0};
        const float share = 1.0f / float(use.velocity.size());
        for (const Vec3& v : use.velocity) {
            velocity = Vec3{velocity.x + v.x * share, velocity.y + v.y * share, velocity.z + v.z * share};
        }
        return true;
    }
    return false;
}

void MobScene::play_actor(MobUse& use, const std::string& name) {
    use.animation = actor_animation(use.actor, name);
    use.animation_name = use.animation >= 0 ? to_upper_ascii(name) : std::string();
    use.time = 0;
    use.events_done = 0;
    use.length = animation_length(use.actor, use.animation);
    if (use.animation < 0 || !actors_) return;
    Actor& actor = actors_->actors[use.actor];
    const ActorAsset& asset = actors_->assets[actor.asset];
    const bool ladder = use.mob >= 0 && mobs_[use.mob].kind == MobKind::Ladder;
    start_animation(actor, asset, static_cast<uint32_t>(use.animation), 0, ladder);
    if (ladder) actor.lock_root_height = true;
}

void MobScene::slot_pose(const MobSlot& slot, const Vec3& from, Vec3& position, float& yaw) const {
    position = slot.position;
    yaw = slot.yaw;
    if (!slot.distance || slot.mob >= mobs_.size()) return;
    const Vec3& center = mobs_[slot.mob].position;
    const float radius = std::hypot(slot.position.x - center.x, slot.position.z - center.z);
    const float dx = from.x - center.x;
    const float dz = from.z - center.z;
    const float length = std::hypot(dx, dz);
    if (length < 1.0f) return;
    position.x = center.x + dx / length * radius;
    position.z = center.z + dz / length * radius;
    yaw = std::atan2(-dx, -dz);
}

void MobScene::place_actor(MobUse& use, int32_t entry) {
    if (!actors_ || use.slot < 0) return;
    Actor& actor = actors_->actors[use.actor];
    const ActorAsset& asset = actors_->assets[actor.asset];
    if (use.mob >= 0 && mobs_[use.mob].kind == MobKind::Ladder) {
        use.place.y = actor.transform.position.y;
        const MobSlot& slot = slots_[use.slot];
        actor.transform.rotation = slot.distance ? yaw_matrix(use.place_yaw) : slot.rotation;
        use.lean = Vec3{actor.transform.rotation[1], actor.transform.rotation[4], actor.transform.rotation[7]};
        const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
        use.lean_height = root * actor.scale.y;
        actor.transform.position = Vec3{use.place.x - use.lean.x * use.lean_height,
                                        use.place.y + (1.0f - use.lean.y) * use.lean_height,
                                        use.place.z - use.lean.z * use.lean_height};
        return;
    }
    Vec3 position = use.place;
    if (ground_) {
        float height = 0;
        uint32_t light = 0;
        if (ground_->floor(Vec3{position.x, position.y + 20.0f, position.z}, 250.0f, height, light)) {
            position.y = height;
        }
    }
    actor.transform.rotation = yaw_matrix(use.place_yaw);
    if (entry >= 0 && static_cast<size_t>(entry) < asset.animations.size()) {
        const Vec3 start = root_start(asset.animations[entry]);
        const Vec3 shift = rotate_vector(actor.transform.rotation,
                                         Vec3{(asset.stand_root.x - start.x) * actor.scale.x, 0,
                                              (asset.stand_root.z - start.z) * actor.scale.z});
        position.x += shift.x;
        position.z += shift.z;
    }
    actor.transform.position = position;
}

void MobScene::trigger(const Mob& mob, bool on) {
    if (mob.trigger_target.empty()) return;
    note((on ? std::string("trigger ") : std::string("untrigger ")) + mob.trigger_target);
    if (trigger_) trigger_(mob.vob, mob.trigger_target, on, mob.user);
}

void MobScene::call_state(Mob& mob, int state) {
    if (mob.on_state_func.empty() || !vm_) return;
    const std::string name = to_upper_ascii(mob.on_state_func) + "_S" + std::to_string(state);
    const int32_t symbol = vm_->script().index_of(name);
    if (symbol < 0) return;
    const User* user = mob.user >= 0 ? user_of(static_cast<uint32_t>(mob.user)) : nullptr;
    const MobUse* use = mob.user >= 0 ? use_of(static_cast<uint32_t>(mob.user)) : nullptr;
    DaedalusInstance* item = nullptr;
    if (use && use->interact_item >= 0 && size_t(use->interact_item) < vm_->script().symbols.size()) {
        item = vm_->instance_of(static_cast<uint32_t>(use->interact_item));
        if (!item) item = vm_->init_instance(static_cast<uint32_t>(use->interact_item));
    }
    const size_t depth = vm_->stack_size();
    DaedalusInstance* const saved_self = vm_->global_instance("SELF");
    DaedalusInstance* const saved_item = vm_->global_instance("ITEM");
    if (user && user->instance) vm_->set_global_instance("SELF", user->instance);
    vm_->set_global_instance("ITEM", item);
    ++script_calls_;
    note("call " + name);
    vm_->call(static_cast<uint32_t>(symbol));
    vm_->truncate_stack(depth);
    vm_->set_global_instance("SELF", saved_self);
    vm_->set_global_instance("ITEM", saved_item);
}

void MobScene::enter_state(Mob& mob, int from, int to) {
    note(mob.scheme + " state S" + std::to_string(to));
    if (!mob.trigger_target.empty() && (to == 0 || to == 1)) trigger(mob, to == 1);
    if (from < to || (from == 1 && to == 0)) call_state(mob, to);
}

void MobScene::call_pick(uint32_t actor, bool success, bool broken) {
    if (!vm_) return;
    const int32_t symbol = vm_->script().index_of("G_PICKLOCK");
    note(std::string("pick ") + (success ? "ok" : "fail") + (broken ? " broken" : ""));
    if (symbol < 0) return;
    const User* user = user_of(actor);
    const size_t depth = vm_->stack_size();
    if (user && user->instance) vm_->set_global_instance("SELF", user->instance);
    vm_->push_int(success ? 1 : 0);
    vm_->push_int(broken ? 1 : 0);
    ++script_calls_;
    vm_->call(static_cast<uint32_t>(symbol));
    vm_->truncate_stack(depth);
}

void MobScene::note(std::string text) {
    if (events_.size() >= kMaxEvents) events_.erase(events_.begin());
    events_.push_back(std::move(text));
}

MobUseResult MobScene::begin_use(uint32_t mob_index, uint32_t actor, int target, int32_t chosen) {
    if (mob_index >= mobs_.size()) return MobUseResult::NotInteractive;
    MobUse* current = nullptr;
    for (MobUse& use : uses_) {
        if (use.actor == actor && use.mob >= 0) current = &use;
    }
    if (current && current->mob != static_cast<int32_t>(mob_index)) return MobUseResult::Busy;
    const MobUseResult result = can_use(mob_index, actor);
    if (result != MobUseResult::Ok) return result;
    Mob& mob = mobs_[mob_index];
    if (mob.states <= 0) {
        if (!actors_ || !actor_vfs_ || actor >= actors_->actors.size()) return MobUseResult::NoAnimation;
        resolve_slots(mob, actors_->assets[actors_->actors[actor].asset], *actor_vfs_);
    }
    if (mob.states <= 0) return MobUseResult::NoAnimation;
    if (mob.kind == MobKind::Ladder && !current) {
        const int32_t ladder_slot = find_slot(mob_index, actors_->actors[actor].transform.position);
        const int32_t entry_slot = chosen >= 0 ? chosen : ladder_slot;
        if (entry_slot >= 0 && static_cast<size_t>(entry_slot) < slots_.size()) {
            const float middle = (mob.bbox.min.y + mob.bbox.max.y) * 0.5f;
            mob.state = slots_[entry_slot].position.y < middle ? 0 : mob.states - 1;
        }
        target = mob.state;
    }
    const int open_state = std::min(1, mob.states - 1);
    const int toggled = mob.kind == MobKind::Container ? open_state : (mob.state > 0 ? 0 : open_state);
    const int wanted = target == kMobToggle ? toggled : std::min(target, mob.states - 1);
    if (current) {
        current->target = wanted;
        current->leaving = false;
        return MobUseResult::Ok;
    }
    int32_t slot = find_slot(mob_index, actors_->actors[actor].transform.position);
    if (chosen >= 0 && static_cast<size_t>(chosen) < slots_.size() && slots_[chosen].mob == mob_index &&
        (slots_[chosen].owner < 0 || slots_[chosen].owner == static_cast<int32_t>(actor))) {
        slot = chosen;
    }
    if (slot < 0) return MobUseResult::TooFarAway;
    MobUse& use = use_for(actor);
    use.mob = static_cast<int32_t>(mob_index);
    use.slot = slot;
    slot_pose(slots_[slot], actors_->actors[actor].transform.position, use.place, use.place_yaw);
    use.target = wanted;
    use.pending = -1;
    use.leaving = false;
    use.stage = MobStage::Enter;
    slots_[slot].owner = static_cast<int32_t>(actor);
    mob.user = static_cast<int32_t>(actor);
    const std::string& scheme = slots_[slot].scheme;
    std::string entry_name = "T_" + scheme + "_STAND_2_" + mob_state_name(mob.state);
    int32_t entry = actor_animation(actor, entry_name);
    if (entry < 0) {
        entry_name = "T_" + scheme + "_STAND_2_S0";
        entry = actor_animation(actor, entry_name);
    }
    if (entry < 0) {
        entry_name = "S_" + scheme + "_" + mob_state_name(mob.state);
        entry = actor_animation(actor, entry_name);
        use.stage = MobStage::Loop;
    }
    use.interact_item = -1;
    use.hand_slot.clear();
    use.container_open = false;
    use.production = 0;
    use.ladder_direction = 0;
    use.velocity.fill(Vec3{0, 0, 0});
    use.velocity_next = 0;
    use.stepped_off = false;
    let_rays_pass(mob_index, true, actor);
    place_actor(use, entry);
    play_actor(use, entry_name);
    if (use.stage == MobStage::Loop) arrive(use, mob);
    note("use " + (mob.name.empty() ? mob.scheme : mob.name) + " as " + scheme + " from S" +
         std::to_string(mob.state) + " to S" + std::to_string(wanted));
    if (!mob.use_with_item.empty()) {
        const User* user = user_of(actor);
        const int32_t item = item_symbol(mob.use_with_item);
        if (user && user->inventory && item >= 0 && user->inventory->remove(item, 1) > 0) {
            use.interact_item = item;
            note("interact item " + mob.use_with_item);
        }
    }
    detected_[actor] = static_cast<int32_t>(mob_index);
    if (use_perception_) use_perception_(actor, mob_index);
    use.perceive_rest = kUseMobPerceptionInterval;
    return MobUseResult::Ok;
}

MobUseResult MobScene::step(uint32_t actor, int delta) {
    MobUse* use = nullptr;
    for (MobUse& candidate : uses_) {
        if (candidate.actor == actor && candidate.mob >= 0) use = &candidate;
    }
    if (!use) return MobUseResult::NotUsing;
    Mob& mob = mobs_[use->mob];
    if (mob.locked) return MobUseResult::Busy;
    const int wanted = std::clamp(mob.state + delta, 0, std::max(mob.states - 1, 0));
    use->target = wanted;
    use->leaving = false;
    return MobUseResult::Ok;
}

MobUseResult MobScene::leave(uint32_t actor) {
    MobUse* use = nullptr;
    for (MobUse& candidate : uses_) {
        if (candidate.actor == actor && candidate.mob >= 0) use = &candidate;
    }
    if (!use) return MobUseResult::NotUsing;
    const Mob& mob = mobs_[use->mob];
    if (use->container_open) {
        use->container_open = false;
        note("close container");
    }
    if (mob.rewind && mob.state != 0 && !mob.locked) {
        use->target = 0;
        use->leaving = true;
    } else {
        use->target = kMobLeave;
        use->leaving = true;
    }
    return MobUseResult::Ok;
}

int32_t MobScene::slot_at(size_t vob, const Vec3& position) const {
    const int32_t mob = find_by_vob(vob);
    if (mob < 0) return -1;
    int32_t best = -1;
    float best_distance = kSharedSlotRange * kSharedSlotRange;
    for (uint32_t index : mobs_[size_t(mob)].slots) {
        const Vec3& p = slots_[index].position;
        const float d = (p.x - position.x) * (p.x - position.x) + (p.y - position.y) * (p.y - position.y) +
                        (p.z - position.z) * (p.z - position.z);
        if (d >= best_distance) continue;
        best_distance = d;
        best = static_cast<int32_t>(index);
    }
    return best;
}

bool MobScene::slot_free(uint32_t slot, uint32_t actor) const {
    if (slot >= slots_.size()) return true;
    return slots_[slot].owner < 0 || slots_[slot].owner == static_cast<int32_t>(actor);
}

void MobScene::claim_slot(uint32_t slot, uint32_t actor) {
    if (slot < slots_.size() && slots_[slot].owner < 0) slots_[slot].owner = static_cast<int32_t>(actor);
}

void MobScene::free_slot(uint32_t slot, uint32_t actor) {
    if (slot < slots_.size() && slots_[slot].owner == static_cast<int32_t>(actor)) slots_[slot].owner = -1;
}

void MobScene::close_container(uint32_t actor) {
    for (MobUse& use : uses_) {
        if (use.actor != actor || use.mob < 0 || !use.container_open) continue;
        use.container_open = false;
        note("close container");
    }
}

void MobScene::abort(uint32_t actor) {
    for (MobUse& use : uses_) {
        if (use.actor == actor && use.mob >= 0) release(use);
    }
}

bool MobScene::on_ladder(uint32_t actor) const {
    const MobUse* use = use_of(actor);
    return use && use->mob >= 0 && mobs_[use->mob].kind == MobKind::Ladder;
}

bool MobScene::ladder_input(uint32_t actor, int direction, bool action) {
    MobUse* use = nullptr;
    for (MobUse& candidate : uses_) {
        if (candidate.actor == actor && candidate.mob >= 0) use = &candidate;
    }
    if (!use || mobs_[use->mob].kind != MobKind::Ladder || use->leaving || use->target == kMobLeave) return false;
    Mob& mob = mobs_[use->mob];
    const int top = std::max(mob.states - 1, 0);
    const bool settled = use->stage == MobStage::Loop && use->animation_name.starts_with("S_") && mob.state == use->target;
    auto step_off = [&]() {
        use->target = kMobLeave;
        use->leaving = true;
    };
    if (action) {
        if (mob.state == 0 || mob.state == top) {
            if (settled) step_off();
            return false;
        }
        if (use->slot >= 0 && slots_[use->slot].owner == static_cast<int32_t>(actor)) slots_[use->slot].owner = -1;
        if (mob.user == static_cast<int32_t>(actor)) mob.user = -1;
        let_rays_pass(static_cast<uint32_t>(use->mob), false, actor);
        note("let go of " + (mob.name.empty() ? mob.scheme : mob.name));
        use->mob = -1;
        use->slot = -1;
        use->stage = MobStage::Idle;
        use->animation = -1;
        use->animation_name.clear();
        use->time = 0;
        use->length = 0;
        use->pending = -1;
        use->leaving = false;
        if (actors_) {
            Actor& body = actors_->actors[actor];
            body.lock_root_height = false;
            body.transform.rotation = yaw_matrix(std::atan2(body.transform.rotation[2], body.transform.rotation[8]));
            body.transform.position = use->place;
        }
        return true;
    }
    if (!settled) return false;
    if (direction > 0) {
        if (mob.state < top) {
            use->ladder_direction = 1;
            use->target = mob.state + 1;
        } else {
            step_off();
        }
    } else if (direction < 0) {
        if (mob.state > 0) {
            use->ladder_direction = 2;
            use->target = mob.state - 1;
        } else {
            step_off();
        }
    } else if ((use->ladder_direction == 1 && mob.state == top) || (use->ladder_direction == 2 && mob.state == 0)) {
        step_off();
    }
    return false;
}

MobUseResult MobScene::pick_lock(uint32_t actor, bool right) {
    MobUse* use = nullptr;
    for (MobUse& candidate : uses_) {
        if (candidate.actor == actor && candidate.mob >= 0) use = &candidate;
    }
    if (!use) return MobUseResult::NotUsing;
    Mob& mob = mobs_[use->mob];
    if (!mob.locked) return MobUseResult::Ok;
    if (use->stage != MobStage::Loop || mob.state != 0) return MobUseResult::Busy;
    if (mob.pick_lock_str.empty()) return MobUseResult::NeverOpen;
    if (!can_pick(actor)) return MobUseResult::MissingLockpick;
    const std::string& scheme = slots_[use->slot].scheme;
    const size_t position = std::min(mob.pick_progress, mob.pick_lock_str.size() - 1);
    const bool correct = mob.pick_lock_str[position] == (right ? 'R' : 'L');
    play_actor(*use, "T_" + scheme + (right ? "_S0_PICKRIGHT" : "_S0_PICKLEFT"));
    use->stage = MobStage::Lock;
    if (correct) {
        ++mob.pick_progress;
        const size_t needed = pick_length_ ? pick_length_(mob.pick_lock_str) : mob.pick_lock_str.size();
        if (mob.pick_progress >= needed) {
            mob.locked = false;
            mob.pick_progress = 0;
            note("lock picked open");
        } else {
            call_pick(actor, true, false);
        }
        return MobUseResult::Ok;
    }
    mob.pick_progress = 0;
    if (!pick_breaks(actor)) {
        call_pick(actor, false, false);
        return MobUseResult::Ok;
    }
    const User* user = user_of(actor);
    const int32_t lockpick = lockpick_item();
    if (user && user->inventory && lockpick >= 0) user->inventory->remove(lockpick, 1);
    call_pick(actor, false, true);
    const bool none_left = !user || !user->inventory || lockpick < 0 || user->inventory->count(lockpick) <= 0;
    if (lock_rule() == MobLockRule::Gothic1 || none_left) {
        note("stop picking");
        leave(actor);
    }
    return MobUseResult::Ok;
}

void MobScene::release(MobUse& use) {
    if (use.mob < 0) return;
    Mob& mob = mobs_[use.mob];
    let_rays_pass(static_cast<uint32_t>(use.mob), false, use.actor);
    if (use.slot >= 0 && actors_ && use.actor < actors_->actors.size()) {
        if (mob.kind == MobKind::Ladder) {
            Actor& actor = actors_->actors[use.actor];
            actor.lock_root_height = false;
            actor.transform.rotation = yaw_matrix(std::atan2(actor.transform.rotation[2], actor.transform.rotation[8]));
            use.stepped_off = true;
            Vec3 position = use.place;
            if (ground_) {
                float height = 0;
                uint32_t light = 0;
                if (ground_->floor(Vec3{position.x, position.y + 50.0f, position.z}, 150.0f, height, light)) position.y = height;
            }
            actor.transform.position = position;
        } else {
            place_actor(use, -1);
        }
    }
    if (use.slot >= 0 && slots_[use.slot].owner == static_cast<int32_t>(use.actor)) slots_[use.slot].owner = -1;
    if (mob.user == static_cast<int32_t>(use.actor)) mob.user = -1;
    return_interact_item(use);
    unhold(use);
    if (use.container_open) note("close container");
    use.container_open = false;
    use.production = 0;
    note("leave " + (mob.name.empty() ? mob.scheme : mob.name));
    use.mob = -1;
    use.slot = -1;
    use.stage = MobStage::Idle;
    use.animation = -1;
    use.animation_name.clear();
    use.time = 0;
    use.length = 0;
    use.pending = -1;
    use.leaving = false;
}

bool MobScene::pick_breaks(uint32_t actor) {
    if (pick_breaks_) return pick_breaks_(actor);
    random_ = random_ * 1664525u + 1013904223u;
    const int32_t roll = static_cast<int32_t>((random_ >> 8) % 100u) + 1;
    return roll <= pick_break_chance(actor);
}

int32_t MobScene::production_global() const {
    if (!vm_ || vm_->script().index_of("PLAYER_MOBSI_PRODUCTION") < 0) return 0;
    return vm_->global_int("PLAYER_MOBSI_PRODUCTION");
}

void MobScene::on_entered(MobUse& use, Mob& mob) {
    if (mob.state > 0) {
        const int32_t production = production_global();
        if (production != 0) {
            use.production = production;
            note("production " + std::to_string(production));
        }
        const User* user = user_of(use.actor);
        if (mob.kind == MobKind::Container && user && user->inventory && !use.container_open && !use.leaving) {
            use.container_open = true;
            note("open container");
        }
    } else if (use.container_open) {
        use.container_open = false;
        note("close container");
    }
}

void MobScene::arrive(MobUse& use, Mob& mob) {
    if (mob.kind != MobKind::Container || mob.state <= 0 || mob.locked || use.container_open || use.leaving) return;
    const User* user = user_of(use.actor);
    if (!user || !user->inventory) return;
    use.container_open = true;
    note("open container");
}

void MobScene::check_production(MobUse& use, Mob& mob) {
    if (use.production == 0 || use.leaving || use.target == kMobLeave) return;
    if (production_global() != 0) return;
    note("production ended");
    use.production = 0;
    use.target = mob.rewind && mob.state != 0 && !mob.locked ? 0 : kMobLeave;
    use.leaving = true;
}

void MobScene::fire_item_events(MobUse& use, float from, float to, bool inclusive_end) {
    if (!actors_ || use.animation < 0 || use.actor >= actors_->actors.size()) return;
    const User* user = user_of(use.actor);
    if (!user || !user->inventory) return;
    const Actor& actor = actors_->actors[use.actor];
    const ActorAsset& asset = actors_->assets[actor.asset];
    if (static_cast<size_t>(use.animation) >= asset.animations.size()) return;
    const std::vector<AnimationEvent>& events = asset.animations[use.animation].events;
    for (const AnimationEvent& event : events) {
        if (!event.type.starts_with("DEF_")) continue;
        const bool inside = event.time >= from && (event.time < to || (inclusive_end && event.time <= to));
        if (inside) apply_item_event(use, event);
    }
}

void MobScene::apply_item_event(MobUse& use, const AnimationEvent& event) {
    const User* user = user_of(use.actor);
    if (!user || !user->inventory) return;
    if (event.type == "DEF_INSERT_ITEM") {
        if (use.interact_item >= 0) hold(use, event.slot, use.interact_item);
    } else if (event.type == "DEF_CREATE_ITEM") {
        const int32_t item = item_symbol(event.item);
        if (item < 0) return;
        unhold(use);
        use.interact_item = item;
        hold(use, event.slot, item);
        note("create " + to_upper_ascii(event.item));
    } else if (event.type == "DEF_EXCHANGE_ITEM") {
        const int32_t item = item_symbol(event.item);
        if (item < 0) return;
        const std::string slot = event.slot.empty() ? use.hand_slot : event.slot;
        unhold(use);
        use.interact_item = item;
        hold(use, slot, item);
        note("exchange " + to_upper_ascii(event.item));
    } else if (event.type == "DEF_REMOVE_ITEM") {
        return_interact_item(use);
        unhold(use);
    } else if (event.type == "DEF_DESTROY_ITEM") {
        if (use.interact_item >= 0) note("destroy interact item");
        use.interact_item = -1;
        unhold(use);
    }
}

void MobScene::return_interact_item(MobUse& use) {
    if (use.interact_item < 0) return;
    const User* user = user_of(use.actor);
    if (user && user->inventory) {
        user->inventory->add(use.interact_item, 1);
        std::string name;
        if (vm_ && static_cast<size_t>(use.interact_item) < vm_->script().symbols.size()) {
            name = vm_->script().symbols[static_cast<size_t>(use.interact_item)].name;
        }
        note("to inventory " + name);
    }
    use.interact_item = -1;
}

void MobScene::hold(MobUse& use, const std::string& slot, int32_t item) {
    if (slot.empty()) return;
    use.hand_slot = to_upper_ascii(slot);
    if (!actors_ || !actor_vfs_ || !catalog_ || use.actor >= actors_->actors.size()) return;
    const ItemDef* def = catalog_->def(item);
    if (!def || def->visual.empty()) return;
    Actor& actor = actors_->actors[use.actor];
    const int node = actors_->assets[actor.asset].hierarchy.find(use.hand_slot);
    if (node < 0) return;
    const int32_t mesh = actors_->ensure_held_mesh(*actor_vfs_, def->visual, node);
    if (mesh < 0) return;
    auto& held = actor.held;
    held.erase(std::remove_if(held.begin(), held.end(), [&](const HeldItem& h) { return h.slot == use.hand_slot; }),
               held.end());
    held.push_back(HeldItem{mesh, item, use.hand_slot});
}

void MobScene::unhold(MobUse& use) {
    if (use.hand_slot.empty()) return;
    if (actors_ && use.actor < actors_->actors.size()) {
        auto& held = actors_->actors[use.actor].held;
        held.erase(std::remove_if(held.begin(), held.end(), [&](const HeldItem& h) { return h.slot == use.hand_slot; }),
                   held.end());
    }
    use.hand_slot.clear();
}

void MobScene::register_externals(DaedalusVm& vm, std::function<int32_t(const DaedalusInstance*)> actor_of) {
    auto mob_of_actor = [this, actor_of](const DaedalusInstance* instance) -> const Mob* {
        if (!instance || !actor_of) return nullptr;
        const int32_t actor = actor_of(instance);
        if (actor < 0) return nullptr;
        const MobUse* use = use_of(static_cast<uint32_t>(actor));
        if (use) return &mobs_[static_cast<size_t>(use->mob)];
        const auto detected = detected_.find(static_cast<uint32_t>(actor));
        if (detected == detected_.end() || detected->second < 0 || size_t(detected->second) >= mobs_.size()) return nullptr;
        return &mobs_[size_t(detected->second)];
    };
    vm.register_external("NPC_GETDETECTEDMOB", [mob_of_actor](DaedalusVm& v) {
        const Mob* mob = mob_of_actor(v.pop_instance());
        v.push_string(mob ? mob_base_scheme(mob->scheme) : std::string());
    });
    vm.register_external("NPC_ISDETECTEDMOBOWNEDBYNPC", [mob_of_actor](DaedalusVm& v) {
        const DaedalusInstance* owner = v.pop_instance();
        const Mob* mob = mob_of_actor(v.pop_instance());
        bool owned = false;
        if (mob && owner && !mob->owner.empty() && owner->symbol < v.script().symbols.size()) {
            owned = v.script().symbols[owner->symbol].name == mob->owner;
        }
        v.push_int(owned ? 1 : 0);
    });
    vm.register_external("NPC_ISDETECTEDMOBOWNEDBYGUILD", [mob_of_actor](DaedalusVm& v) {
        const int32_t guild = v.pop_int();
        const Mob* mob = mob_of_actor(v.pop_instance());
        bool owned = false;
        if (mob && !mob->owner_guild.empty()) {
            const int32_t symbol = v.script().index_of(mob->owner_guild);
            if (symbol >= 0 && !v.script().symbols[static_cast<size_t>(symbol)].words.empty()) {
                owned = v.script().symbols[static_cast<size_t>(symbol)].words[0] == guild;
            }
        }
        v.push_int(owned ? 1 : 0);
    });
    vm.register_external("MOB_HASITEMS", [this](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        const int32_t mob = find_by_name(v.pop_string());
        v.push_int(mob >= 0 ? mobs_[static_cast<size_t>(mob)].contents.count(item) : 0);
    });
    vm.register_external("MOB_CREATEITEMS", [this](DaedalusVm& v) {
        const int32_t count = v.pop_int();
        const int32_t item = v.pop_int();
        const int32_t mob = find_by_name(v.pop_string());
        if (mob < 0 || item < 0 || count <= 0) return;
        Mob& target = mobs_[static_cast<size_t>(mob)];
        target.contents.add(item, count);
        sync_contains(target);
    });
    vm.register_external("WLD_GETMOBSTATE", [this, actor_of](DaedalusVm& v) {
        const std::string scheme = to_upper_ascii(v.pop_string());
        const DaedalusInstance* npc = v.pop_instance();
        int32_t state = -1;
        const int32_t actor = npc && actor_of ? actor_of(npc) : -1;
        if (actor >= 0 && actors_ && static_cast<size_t>(actor) < actors_->actors.size()) {
            const MobUse* use = use_of(static_cast<uint32_t>(actor));
            if (use && use->mob >= 0 && static_cast<size_t>(use->mob) < mobs_.size()) {
                state = mobs_[static_cast<size_t>(use->mob)].state;
            } else if (interaction_state_ && interaction_state_(static_cast<uint32_t>(actor)) >= 0) {
                state = interaction_state_(static_cast<uint32_t>(actor));
            } else {
                const int32_t mob = find_mob_inter(static_cast<uint32_t>(actor), scheme);
                if (mob >= 0) state = mobs_[static_cast<size_t>(mob)].state;
            }
        }
        v.push_int(state);
    });
}

int32_t MobScene::find_mob_inter(uint32_t actor, const std::string& scheme) const {
    const Actor& body = actors_->actors[actor];
    const Vec3& p = body.transform.position;
    float center = kNpcCenterFallback;
    if (body.asset < actors_->assets.size()) {
        const ModelHierarchy& hierarchy = actors_->assets[body.asset].hierarchy;
        const Aabb& box = hierarchy.collision_bbox;
        if (box.max.y >= box.min.y) center = (hierarchy.root_translation.y + (box.min.y + box.max.y) * 0.5f) * body.scale.y;
    }
    const Vec3 eye{p.x, p.y + center, p.z};
    int32_t best = -1;
    float best_distance = std::numeric_limits<float>::max();
    for (size_t i = 0; i < mobs_.size(); ++i) {
        const Mob& mob = mobs_[i];
        if (std::fabs(mob.position.x - eye.x) > kFindMobRange || std::fabs(mob.position.y - eye.y) > kFindMobRange ||
            std::fabs(mob.position.z - eye.z) > kFindMobRange) {
            continue;
        }
        if (mob.scheme.find(scheme) == std::string::npos) continue;
        if (mob.user >= 0 && mob.user != static_cast<int32_t>(actor)) continue;
        const Vec3 target = mob.bbox.max.x >= mob.bbox.min.x ? mob.bbox.center() : mob.position;
        const Vec3 to{eye.x + (target.x - eye.x) * kSightShare, eye.y + (target.y - eye.y) * kSightShare,
                      eye.z + (target.z - eye.z) * kSightShare};
        if (ground_ && ground_->segment_hits(eye, to)) continue;
        const float dx = mob.position.x - eye.x, dy = mob.position.y - eye.y, dz = mob.position.z - eye.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d >= best_distance) continue;
        best_distance = d;
        best = static_cast<int32_t>(i);
    }
    return best;
}

void MobScene::update(float dt) {
    for (Mob& mob : mobs_) {
        if (mob.animation < 0 || mob.asset < 0) continue;
        const ActorAsset& asset = assets_[mob.asset];
        const Animation& animation = asset.animations[mob.animation];
        mob.animation_time += dt;
        if (mob.animation_length <= 0 || mob.animation_time < mob.animation_length) continue;
        if (animation.loops()) {
            mob.animation_time = std::fmod(mob.animation_time, mob.animation_length);
            continue;
        }
        const std::string next = animation.next;
        mob.animation_time = mob.animation_length;
        if (!next.empty()) {
            const int32_t index = mob_animation(mob, next);
            if (index >= 0 && index != mob.animation) {
                mob.animation = index;
                mob.animation_time = 0;
                mob.animation_length = assets_[mob.asset].animations[index].duration();
            }
        }
    }
    for (MobUse& use : uses_) {
        if (use.mob < 0) continue;
        if (actors_ && use.actor < actors_->actors.size()) {
            Actor& actor = actors_->actors[use.actor];
            advance_blending(actor, actors_->assets[actor.asset], dt);
            actor.animation_time += dt;
        }
        const float before = use.time;
        use.time += dt;
        climb_frame(use, before, dt);
        use.perceive_rest -= dt;
        if (use.perceive_rest <= 0) {
            use.perceive_rest += kUseMobPerceptionInterval;
            detected_[use.actor] = use.mob;
            if (use_perception_) use_perception_(use.actor, uint32_t(use.mob));
        }
        if (use.animation >= 0) {
            fire_item_events(use, use.events_done, std::min(use.time, use.length), use.time >= use.length);
            use.events_done = use.time;
        }
        if (use.mob >= 0 && use.stage == MobStage::Loop) check_production(use, mobs_[use.mob]);
        if (use.mob < 0) continue;
        const Mob& current = mobs_[use.mob];
        const bool in_loop = use.stage == MobStage::Loop && use.animation_name.starts_with("S_");
        const bool wanted = use.target == kMobLeave || (use.target != current.state && !current.locked);
        if (use.animation >= 0 && use.time < use.length && !(in_loop && wanted)) continue;
        for (int guard = 0; guard < kMaxStates + 4; ++guard) {
            Mob& mob = mobs_[use.mob];
            const std::string scheme = use.slot >= 0 ? slots_[use.slot].scheme : mob.scheme;
            if (use.stage == MobStage::Leave) {
                release(use);
                break;
            }
            if (use.stage == MobStage::Change) {
                const int from = mob.state;
                mob.state = use.pending;
                use.pending = -1;
                use.stage = MobStage::Loop;
                enter_state(mob, from, mob.state);
                on_entered(use, mob);
                continue;
            }
            if (use.stage == MobStage::Enter) {
                use.stage = MobStage::Loop;
                arrive(use, mob);
            }
            if (use.stage == MobStage::Lock) use.stage = MobStage::Loop;
            if (use.target == kMobLeave) {
                play_actor(use, "T_" + scheme + "_" + mob_state_name(mob.state) + "_2_STAND");
                if (use.animation >= 0) {
                    use.stage = MobStage::Leave;
                    break;
                }
                if (mob.state <= 0) {
                    release(use);
                    break;
                }
                const int down = mob.state - 1;
                play_actor(use, "T_" + scheme + "_" + mob_state_name(mob.state) + "_2_" + mob_state_name(down));
                if (use.animation < 0) {
                    const int from = mob.state;
                    mob.state = down;
                    enter_state(mob, from, mob.state);
                    on_entered(use, mob);
                    continue;
                }
                play_mob(mob, "T_" + mob_state_name(mob.state) + "_2_" + mob_state_name(down));
                use.pending = down;
                use.stage = MobStage::Change;
                break;
            }
            if (mob.locked && !mob.key_instance.empty() && carried(use.actor, mob.key_instance) > 0) {
                mob.locked = false;
                mob.pick_progress = 0;
                note("unlock with " + mob.key_instance);
                play_actor(use, "T_" + scheme + "_S0_UNLOCK");
                play_mob(mob, "T_S0_UNLOCK");
                if (use.animation >= 0) {
                    use.stage = MobStage::Lock;
                    break;
                }
                continue;
            }
            if (mob.locked) {
                play_actor(use, "S_" + scheme + "_S" + std::to_string(mob.state));
                break;
            }
            if (mob.state == use.target) {
                if (use.leaving) {
                    use.target = kMobLeave;
                    continue;
                }
                play_actor(use, "S_" + scheme + "_S" + std::to_string(mob.state));
                break;
            }
            const int next = mob.state + (use.target > mob.state ? 1 : -1);
            const std::string transition =
                "T_" + scheme + "_" + mob_state_name(mob.state) + "_2_" + mob_state_name(next);
            play_actor(use, transition);
            if (use.animation < 0) {
                const int from = mob.state;
                mob.state = next;
                enter_state(mob, from, mob.state);
                on_entered(use, mob);
                continue;
            }
            play_mob(mob, "T_" + mob_state_name(mob.state) + "_2_" + mob_state_name(next));
            use.pending = next;
            use.stage = MobStage::Change;
            break;
        }
    }
}

std::string MobScene::describe(uint32_t index) const {
    if (index >= mobs_.size()) return {};
    const Mob& mob = mobs_[index];
    std::string text = std::string(mob_kind_name(mob.kind));
    text += " " + (mob.name.empty() ? std::string("-") : mob.name);
    text += " scheme=" + mob.scheme;
    text += " S" + std::to_string(mob.state) + "/" + std::to_string(mob.states);
    if (mob.locked) text += " locked";
    if (!mob.key_instance.empty()) text += " key=" + mob.key_instance;
    if (!mob.pick_lock_str.empty()) text += " pick=" + mob.pick_lock_str;
    if (!mob.use_with_item.empty()) text += " with=" + mob.use_with_item;
    if (!mob.condition_func.empty()) text += " cond=" + mob.condition_func;
    if (!mob.on_state_func.empty()) text += " func=" + mob.on_state_func;
    if (!mob.trigger_target.empty()) text += " trigger=" + mob.trigger_target;
    if (!mob.contains.empty()) text += " items=" + std::to_string(mob.contains.size());
    return text;
}

}
