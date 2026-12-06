#include "gp/npc_ai.h"
#include "gp/interaction.h"
#include "gp/visual_fx.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr int32_t kSplDontInvest = 0;
constexpr int32_t kSplReceiveInvest = 1;
constexpr int32_t kSplSendCast = 2;
constexpr int32_t kSplSendStop = 3;
constexpr int32_t kSplNextLevel = 4;
constexpr int32_t kSplNoManaDec = 8;
constexpr int32_t kSplForceInvest = 65536;
constexpr uint32_t kAttrMana = 2;
constexpr uint32_t kAttrManaMax = 3;
constexpr int kMaxSpells = 7;
constexpr int32_t kNoKey = 32565;
constexpr int32_t kItemMulti = 0x200000;
constexpr int32_t kTypeAll = 1;
constexpr int32_t kTypeItems = 2;
constexpr int32_t kTypeNpcs = 4;
constexpr int32_t kTypeOrcs = 8;
constexpr int32_t kTypeHumans = 16;
constexpr int32_t kTypeUndead = 32;
constexpr int32_t kUndead[] = {31, 34, 20, 21, 32, 37};
constexpr int32_t kGuildOrcAfter = 58;
constexpr int32_t kGuildHumanBefore = 16;
constexpr int32_t kGuildSkeletonMage = 33;
constexpr float kSpawnAhead = 150.0f;
constexpr float kSightShare = 0.95f;
constexpr int kSummonTries = 20;
constexpr float kSummonReach = 100.0f;
constexpr float kSummonStep = 18.0f;
constexpr float kSummonTurnLimit = 90.0f;
constexpr int32_t kLightGothic2 = 18;
constexpr int32_t kPalLightGothic2 = 0;
constexpr int32_t kTransformFirstGothic2 = 47;
constexpr int32_t kTransformLastGothic2 = 58;
constexpr int32_t kLightGothic1 = 0;
constexpr int32_t kTransformTargetGothic1 = 2;
constexpr int32_t kTransformFirstGothic1 = 26;
constexpr int32_t kTransformLastGothic1 = 39;
constexpr int32_t kControlGothic1 = 15;
constexpr int32_t kThunderboltGothic1 = 41;
constexpr int32_t kBreathOfDeathGothic1 = 49;
constexpr int32_t kTelekinesisGothic1 = 10;
constexpr int32_t kTelekinesisAltGothic1 = 48;
constexpr float kTelekinesisNear = 100.0f;
constexpr float kTelekinesisSpeed = 0.075f;
constexpr float kTelekinesisLift = 150.0f;
constexpr float kTelekinesisHover = 5.0f;
constexpr float kTelekinesisHoverShare = 0.25f;
constexpr float kTelekinesisDropSpeed = 100.0f;
constexpr int32_t kBodyModControlled = 0x800;
constexpr int32_t kBodyModControlling = 0x2000;

enum Transition { ToInvest, ToCast, ToStand };

struct FrontierPoint {
    float x;
    float z;
};

constexpr FrontierPoint kFrontierNewWorld[] = {
    {2239.8f, -26038.0508f},      {-2414.8999f, -29257.1504f},  {-9273.8096f, -42421.2617f}, {-17719.9004f, -35231.3906f},
    {-22401.2207f, -20667.8105f}, {-28248.8594f, -11513.1904f}, {-33772.4883f, -6360.2402f}, {-34328.6406f, 6643.3901f},
    {-29140.4102f, 10423.1396f},  {-25256.5703f, 17571.0996f},  {-18392.1797f, 35872.6406f}, {-8837.5303f, 45658.9219f},
    {2936.05f, 49561.9688f},      {14839.6104f, 56497.8203f},   {23767.3906f, 38923.9805f},
};
constexpr FrontierPoint kFrontierDragonIsland[] = {
    {-27690.0293f, -24083.8301f}, {-27581.3203f, -34736.6094f}, {-20461.3496f, -40660.8594f},
    {-6982.3198f, -41965.2891f},  {1550.78f, -39247.7383f},     {4322.6699f, -31095.0996f},
};
constexpr FrontierPoint kFrontierAddonWorld[] = {
    {-25000.0f, 46000.0f}, {-34000.0f, 44000.0f}, {-41000.0f, 39000.0f},
    {-46000.0f, 30000.0f}, {-50000.0f, 20000.0f}, {-51000.0f, 13000.0f},
};
constexpr FrontierPoint kFrontierWorld[] = {
    {57939.2f, 1280.28f},   {55954.4f, 5421.51f},   {52856.8f, 10047.0f},   {49451.9f, 14908.2f},  {44199.8f, 20513.3f},
    {37684.2f, 26271.2f},   {30434.0f, 31462.4f},   {25573.6f, 32692.7f},   {21248.3f, 35176.1f},  {19450.7f, 35205.0f},
    {16263.1f, 32799.6f},   {10755.6f, 34744.4f},   {9736.9f, 37990.5f},    {8218.6f, 38393.1f},   {4065.0f, 39018.4f},
    {839.9f, 39079.3f},     {-9312.9f, 38694.2f},   {-19258.3f, 40991.4f},  {-29684.1f, 40535.7f}, {-39313.7f, 36558.8f},
    {-49319.6f, 31970.2f},  {-54137.3f, 26761.7f},  {-62089.3f, 21598.1f},  {-66193.7f, 12999.2f}, {-66132.3f, 6204.0f},
    {-63855.2f, -5700.8f},  {-59385.1f, -10081.5f}, {-56013.8f, -22393.4f}, {-47250.3f, -28502.0f}, {-37136.5f, -38319.2f},
    {-24664.7f, -46687.9f}, {-7860.6f, -48966.6f},  {4876.6f, -49691.0f},   {23147.8f, -47875.1f}, {48722.3f, -39488.8f},
    {55902.4f, -31909.8f},  {61238.6f, -23412.8f},  {60230.1f, -6641.9f},
};
constexpr float kFrontierFar = 1e7f;
constexpr float kFrontierSeaLevel = 200.0f;
constexpr float kFrontierWarn = 3000.0f;
constexpr float kFrontierDeath = 1500.0f;
constexpr float kBarrierOrigin = 60000.0f;
constexpr float kBarrierInner = 20000.0f;
constexpr float kBarrierInside = 35000.0f;
constexpr float kBarrierWarn = 1200.0f;
constexpr float kBarrierShoot = 650.0f;
constexpr float kBarrierLevelSpan = 550.0f;
constexpr float kBarrierShootDamage = 5.0f;
constexpr float kBarrierShootHeight = 10000.0f;
constexpr float kBarrierFlashReach = 1000.0f;
constexpr float kBarrierFlashLift = 1000.0f;
constexpr float kBarrierMarkRay = 10000.0f;
constexpr float kBarrierMarkSize = 100.0f;
constexpr float kQuadAxisLimit = 0.99f;
constexpr float kSearchStep = 100.0f;
constexpr float kSearchGrow = 1.5f;
constexpr int kSearchRings = 6;
constexpr float kSearchLift = 50.0f;
constexpr float kSearchDrop = 400.0f;

template <size_t N>
float frontier_distance(const FrontierPoint (&line)[N], float x, float z) {
    float best = kFrontierFar;
    for (size_t i = 0; i + 1 < N; ++i) {
        const FrontierPoint& a = line[i];
        const FrontierPoint& b = line[i + 1];
        FrontierPoint nearest = a;
        const int32_t along_a = int32_t((x - a.x) * (b.x - a.x) + (z - a.z) * (b.z - a.z));
        if (along_a >= 1) {
            const int32_t along_b = int32_t((a.z - b.z) * (z - b.z) + (a.x - b.x) * (x - b.x));
            if (along_b < 1) {
                nearest = b;
            } else {
                const float sum = float(along_a + along_b);
                nearest = FrontierPoint{float(along_a) * (b.x - a.x) / sum + a.x, (b.z - a.z) * float(along_a) / sum + a.z};
            }
        }
        best = std::min(best, std::sqrt((nearest.x - x) * (nearest.x - x) + (nearest.z - z) * (nearest.z - z)));
    }
    return best;
}

}

bool NpcSimulation::spell_light(int32_t id) const {
    if (gothic1_) return id == kLightGothic1;
    return id == kLightGothic2 || id == kPalLightGothic2;
}

bool NpcSimulation::spell_transform(int32_t id) const {
    if (gothic1_) return id == kTransformTargetGothic1 || (id >= kTransformFirstGothic1 && id <= kTransformLastGothic1);
    return id >= kTransformFirstGothic2 && id <= kTransformLastGothic2;
}

int32_t NpcSimulation::script_call(DaedalusInstance* self, DaedalusInstance* other, int32_t function,
                                   std::initializer_list<int32_t> args) {
    if (function < 0) return 0;
    const size_t depth = vm_->stack_size();
    vm_->set_global_instance("SELF", self);
    vm_->set_global_instance("OTHER", other);
    for (const int32_t value : args) vm_->push_int(value);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(static_cast<uint32_t>(function)) && (script_->symbols[size_t(function)].flags & kDaedalusReturn) &&
        vm_->stack_size() > depth) {
        result = vm_->pop_int();
    }
    vm_->truncate_stack(depth);
    vm_->clear_error();
    return result;
}

int32_t NpcSimulation::mana_of(uint32_t actor) const {
    DaedalusInstance* npc = instance_of_actor(actor);
    return npc ? vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrMana) : 0;
}

void NpcSimulation::take_mana(uint32_t actor, int32_t amount) {
    DaedalusInstance* npc = instance_of_actor(actor);
    if (!npc || amount <= 0) return;
    vm_->set_int(*npc, "C_NPC.ATTRIBUTE", std::max(0, vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrMana) - amount), kAttrMana);
}

std::string NpcSimulation::spell_letters(int32_t id) const {
    const int32_t symbol = script_->index_of("SPELLFXANILETTERS");
    if (symbol < 0 || id < 0 || size_t(id) >= script_->symbols[size_t(symbol)].strings.size()) return {};
    return to_upper_ascii(script_->symbols[size_t(symbol)].strings[size_t(id)]);
}

std::string NpcSimulation::spell_name_of(int32_t id) const {
    const int32_t names = script_->index_of("SPELLFXINSTANCENAMES");
    if (names < 0 || id < 0 || size_t(id) >= script_->symbols[size_t(names)].strings.size()) return {};
    return to_upper_ascii(script_->symbols[size_t(names)].strings[size_t(id)]);
}

NpcSimulation::Spell NpcSimulation::make_spell(int32_t id, int32_t item) {
    Spell spell;
    spell.id = id;
    spell.item = item;
    spell.key = kNoKey;
    spell.name = spell_name_of(id);
    const int32_t instance = script_->index_of("SPELL_" + spell.name);
    if (instance >= 0) {
        if (DaedalusInstance* values = vm_->init_instance(static_cast<uint32_t>(instance))) {
            spell.time_per_mana = vm_->get_float(*values, "C_SPELL.TIME_PER_MANA");
            spell.damage_per_level = vm_->get_int(*values, "C_SPELL.DAMAGE_PER_LEVEL");
            spell.damage_type = vm_->get_int(*values, "C_SPELL.DAMAGETYPE");
            spell.spell_type = vm_->get_int(*values, "C_SPELL.SPELLTYPE");
            spell.can_turn = vm_->get_int(*values, "C_SPELL.CANTURNDURINGINVEST") != 0;
            spell.can_change_target = vm_->get_int(*values, "C_SPELL.CANCHANGETARGETDURINGINVEST") != 0;
            spell.multi = vm_->get_int(*values, "C_SPELL.ISMULTIEFFECT") != 0;
            spell.algo = vm_->get_int(*values, "C_SPELL.TARGETCOLLECTALGO");
            spell.types = vm_->get_int(*values, "C_SPELL.TARGETCOLLECTTYPE");
            spell.range = vm_->get_int(*values, "C_SPELL.TARGETCOLLECTRANGE");
            spell.azimuth = vm_->get_int(*values, "C_SPELL.TARGETCOLLECTAZI");
            spell.elevation = vm_->get_int(*values, "C_SPELL.TARGETCOLLECTELEV");
        }
    }
    if (fx_) {
        spell.fx = fx_->create();
        fx_->set_spell_target_types(spell.fx, spell.types);
        fx_->set_damage(spell.fx, float(spell.damage_per_level));
        fx_->set_damage_type(spell.fx, spell.damage_type);
        fx_->set_spell_type(spell.fx, spell.id);
        fx_->set_spell_cat(spell.fx, spell.spell_type);
        fx_->set_by_script(spell.fx, "SPELLFX_" + spell.name);
    }
    return spell;
}

NpcSimulation::MagicBook* NpcSimulation::book_of(uint32_t actor, bool create) {
    const auto found = books_.find(actor);
    if (found != books_.end()) return &found->second;
    if (!create) return nullptr;
    DaedalusInstance* npc = instance_of_actor(actor);
    if (!npc || vm_->get_int(*npc, "C_NPC.ATTRIBUTE", kAttrManaMax) <= 0) return nullptr;
    return &books_[actor];
}

bool NpcSimulation::register_spell(uint32_t actor, int32_t item) {
    MagicBook* book = book_of(actor, true);
    if (!book || !catalog_ || int(book->spells.size()) >= kMaxSpells) return false;
    const ItemDef* def = catalog_->def(item);
    if (!def) return false;
    for (const Spell& spell : book->spells) {
        if (spell.item == item) return true;
    }
    int32_t key = 1;
    while (key <= 32 && (book->keys & (1u << (key - 1))) != 0) ++key;
    Spell spell = make_spell(def->spell, item);
    spell.key = key;
    book->keys |= 1u << (key - 1);
    book->spells.push_back(std::move(spell));
    return true;
}

bool NpcSimulation::spell_target_type(uint32_t actor, int32_t types) const {
    if (types == kTypeAll) return true;
    DaedalusInstance* npc = actor < scene_.actors.size() ? instance_of_actor(actor) : nullptr;
    const bool alive = npc && vm_->get_int(*npc, "C_NPC.ATTRIBUTE", 0) > 0;
    const Npc* data = npc_of_instance(npc);
    const int32_t guild = data ? data->true_guild : 0;
    if ((types & kTypeItems) != 0 && !npc) return true;
    if ((types & kTypeNpcs) != 0 && npc && alive) return true;
    const int32_t orc_after = gothic1_ ? constant("GIL_SEPERATOR_ORC", 37) : kGuildOrcAfter;
    const int32_t human_before = gothic1_ ? constant("GIL_SEPERATOR_HUM", 16) : kGuildHumanBefore;
    if ((types & kTypeOrcs) != 0 && alive && guild > orc_after) return true;
    if ((types & kTypeHumans) != 0 && alive && guild < human_before) return true;
    if ((types & kTypeUndead) != 0 && alive) {
        if (gothic1_) {
            for (const char* name : {"GIL_ZOMBIE", "GIL_UNDEADORC", "GIL_SKELETON"}) {
                if (guild == constant(name, -1)) return true;
            }
        } else if (std::find(std::begin(kUndead), std::end(kUndead), guild) != std::end(kUndead)) {
            return true;
        }
    }
    return false;
}

bool NpcSimulation::spell_valid_target(const Spell& spell, uint32_t target) const {
    if (spell.algo == 1) return target == spell.caster;
    if (target == kNone || target >= scene_.actors.size() || spell.caster >= scene_.actors.size()) return false;
    const Actor& caster = scene_.actors[spell.caster];
    const Vec3& p = caster.transform.position;
    const Vec3 q = actor_center(target);
    const float yaw = std::atan2(caster.transform.rotation[2], caster.transform.rotation[8]);
    const float azimuth = std::remainder(std::atan2(q.x - p.x, q.z - p.z) - yaw, 2.0f * kPi) * 180.0f / kPi;
    const Vec3& at = scene_.actors[target].transform.position;
    const float elevation = std::atan2(at.y - p.y, std::hypot(at.x - p.x, at.z - p.z)) * 180.0f / kPi;
    if (std::fabs(azimuth) > float(spell.azimuth) || std::fabs(elevation) > float(spell.elevation)) return false;
    const float dx = q.x - p.x;
    const float dy = q.y - p.y;
    const float dz = q.z - p.z;
    if (dx * dx + dy * dy + dz * dz > float(spell.range) * float(spell.range)) return false;
    if (!spell_line_of_sight(spell.caster, target)) return false;
    return spell_target_type(target, spell.types);
}

bool NpcSimulation::spell_line_of_sight(uint32_t caster, uint32_t target) const {
    if (caster >= scene_.actors.size() || target >= scene_.actors.size()) return false;
    const Vec3 from = actor_center(caster);
    const Vec3 to = actor_center(target);
    const Vec3 end{from.x + (to.x - from.x) * kSightShare, from.y + (to.y - from.y) * kSightShare,
                   from.z + (to.z - from.z) * kSightShare};
    return !segment_blocked(from, end);
}

void NpcSimulation::spell_setup(Spell& spell, uint32_t caster, uint32_t target, bool force) {
    if (!fx_ || spell.fx < 0) return;
    if (spell.status == kSplSendCast && !force) return;
    if (spell.init_done && target != kNone && target == spell.target) return;
    if (spell.target != kNone && !spell.can_change_target && spell.mana_timer > 0) return;
    const uint32_t item = caster == hero_actor_ && target == kNone && spell.algo == 2 ? hero_focus_item_ : kNoItem;
    if (spell.init_done && item != kNoItem && item == spell.target_vob) return;
    if (spell.target_vob != kNoItem && !spell.can_change_target && spell.mana_timer > 0) return;
    const uint32_t mob = caster == hero_actor_ && target == kNone && spell.algo == 2 && hero_spell_accepts_mob(hero_focus_mob_)
                             ? hero_focus_mob_
                             : kNoItem;
    if (spell.init_done && mob != kNoItem && mob == spell.target_mob) return;
    if (spell.target_mob != kNoItem && !spell.can_change_target && spell.mana_timer > 0) return;
    telekinesis_drop(spell);
    spell.target = target;
    spell.caster = caster;
    spell.target_vob = kNoItem;
    spell.target_item = 0;
    spell.target_mob = kNoItem;
    if (spell_light(spell.id)) {
        const auto light = active_lights_.find(caster);
        if (light != active_lights_.end() && fx_->alive(light->second) && !fx_->can_be_deleted(light->second)) {
            spell.status = kSplDontInvest;
            spell.target = kNone;
            if (!spell.init_done) fx_->init(spell.fx, VisualFxVob::of_actor(int32_t(caster)), VisualFxVob{}, VisualFxVob{});
            spell.init_done = false;
            return;
        }
    }
    const VisualFxVob origin = VisualFxVob::of_actor(int32_t(caster));
    const VisualFxVob none;
    bool ok = true;
    switch (spell.algo) {
        case 0: fx_->init(spell.fx, origin, none, none); break;
        case 1: fx_->init(spell.fx, origin, origin, none); break;
        case 2: {
            Vec3 at;
            if (spell_valid_target(spell, target)) {
                fx_->init(spell.fx, origin, VisualFxVob::of_actor(int32_t(target)), none);
            } else if (item != kNoItem && spell_item_target(spell, caster, item, at)) {
                Transform where;
                where.position = at;
                fx_->init(spell.fx, origin, VisualFxVob::at(where), none);
                spell.target_vob = item;
            } else if (mob != kNoItem && mob_scene_) {
                const int32_t index = mob_scene_->find_by_vob(mob);
                Transform where;
                if (index >= 0) where.position = mob_scene_->mobs()[size_t(index)].position;
                fx_->init(spell.fx, origin, VisualFxVob::at(where), none);
                spell.target_mob = mob;
            } else {
                ok = false;
            }
            break;
        }
        case 4:
            fx_->init(spell.fx, origin, spell_valid_target(spell, target) ? VisualFxVob::of_actor(int32_t(target)) : none, none);
            break;
        case 5:
            fx_->init(spell.fx, origin, spell_valid_target(spell, target) ? VisualFxVob::of_actor(int32_t(target)) : origin, none);
            break;
        case 3:
        case 6:
        case 7: {
            std::vector<int32_t> list{int32_t(caster)};
            if (spell_valid_target(spell, target)) list.push_back(int32_t(target));
            const Vec3& p = scene_.actors[caster].transform.position;
            const float r = float(spell.range);
            for (uint32_t i = 0; i < scene_.actors.size(); ++i) {
                if (i == caster || i == target || !instance_of_actor(i)) continue;
                const Vec3& q = scene_.actors[i].transform.position;
                if (std::fabs(q.x - p.x) > r || std::fabs(q.y - p.y) > r || std::fabs(q.z - p.z) > r) continue;
                if (spell_valid_target(spell, i)) list.push_back(int32_t(i));
            }
            if (list.size() < 2) {
                if (spell.algo == 7) list.push_back(int32_t(caster));
                if (spell.algo == 3) ok = false;
            }
            if (ok) {
                if (spell.multi) {
                    std::vector<VisualFxVob> vobs;
                    for (const int32_t a : list) vobs.push_back(VisualFxVob::of_actor(a));
                    fx_->init(spell.fx, vobs);
                } else {
                    fx_->init(spell.fx, origin, none, none);
                    fx_->set_collision_candidates(spell.fx, list);
                }
            }
            break;
        }
        default: break;
    }
    if (ok) {
        spell.status = kSplReceiveInvest;
        spell.init_done = true;
        return;
    }
    spell.status = kSplDontInvest;
    spell.target = kNone;
    if (!spell.init_done) fx_->init(spell.fx, origin, none, none);
    spell.init_done = false;
}

bool NpcSimulation::spell_item_target(const Spell& spell, uint32_t caster, uint32_t vob, Vec3& position) const {
    if (!interaction_ || caster >= scene_.actors.size()) return false;
    if (spell.types != kTypeAll && (spell.types & kTypeItems) == 0) return false;
    int32_t item = -1;
    if (!interaction_->vob_item(vob, item, position)) return false;
    const Actor& body = scene_.actors[caster];
    const Vec3& p = body.transform.position;
    const float yaw = std::atan2(body.transform.rotation[2], body.transform.rotation[8]);
    const float azimuth = std::remainder(std::atan2(position.x - p.x, position.z - p.z) - yaw, 2.0f * kPi) * 180.0f / kPi;
    const float elevation = std::atan2(position.y - p.y, std::hypot(position.x - p.x, position.z - p.z)) * 180.0f / kPi;
    if (std::fabs(azimuth) > float(spell.azimuth) || std::fabs(elevation) > float(spell.elevation)) return false;
    const Vec3 from = actor_center(caster);
    const Vec3 d{position.x - from.x, position.y - from.y, position.z - from.z};
    if (d.x * d.x + d.y * d.y + d.z * d.z > float(spell.range) * float(spell.range)) return false;
    const Vec3 end{from.x + d.x * kSightShare, from.y + d.y * kSightShare, from.z + d.z * kSightShare};
    return !segment_blocked(from, end);
}

bool NpcSimulation::hero_spell_accepts_actor(uint32_t actor) const {
    const auto book = books_.find(hero_actor_);
    if (book == books_.end() || book->second.selected < 0 || book->second.selected >= int(book->second.spells.size())) return false;
    Spell spell = book->second.spells[size_t(book->second.selected)];
    spell.caster = hero_actor_;
    return spell_valid_target(spell, actor);
}

bool NpcSimulation::hero_spell_accepts_item(uint32_t vob) const {
    const auto book = books_.find(hero_actor_);
    if (book == books_.end() || book->second.selected < 0 || book->second.selected >= int(book->second.spells.size())) return false;
    const Spell& spell = book->second.spells[size_t(book->second.selected)];
    Vec3 at;
    return spell.algo != 1 && spell_item_target(spell, hero_actor_, vob, at);
}

bool NpcSimulation::hero_spell_accepts_mob(uint32_t vob) const {
    if (!mod_.picklock_focus || vob == kNoItem) return false;
    const auto book = books_.find(hero_actor_);
    if (book == books_.end() || book->second.selected < 0 || book->second.selected >= int(book->second.spells.size())) return false;
    if (book->second.spells[size_t(book->second.selected)].types != constant("TARGET_TYPE_MOB", 128)) return false;
    return mod_lockable_locked(vob);
}

int32_t NpcSimulation::hero_magic_mob_priority(int32_t base) const {
    if (!mod_.picklock_prio) return base;
    const auto book = books_.find(hero_actor_);
    if (book == books_.end() || book->second.selected < 0 || book->second.selected >= int(book->second.spells.size())) return base;
    return book->second.spells[size_t(book->second.selected)].id == mod_.picklock_spell ? 1 : base;
}

void NpcSimulation::telekinesis_step(Spell& spell, uint32_t actor, float dt) {
    if (!gothic1_ || (spell.id != kTelekinesisGothic1 && spell.id != kTelekinesisAltGothic1) || spell.target_vob == kNoItem ||
        !interaction_ || actor >= scene_.actors.size()) {
        return;
    }
    if (spell.mana_invested == 0) {
        int32_t item = -1;
        Vec3 at;
        if (interaction_->vob_item(spell.target_vob, item, at) && item >= 0 && size_t(item) < script_->symbols.size()) {
            DaedalusInstance* instance = vm_->instance_of(static_cast<uint32_t>(item));
            if (!instance) instance = vm_->init_instance(static_cast<uint32_t>(item));
            if (instance) {
                DaedalusInstance* const saved = vm_->global_instance("ITEM");
                vm_->set_global_instance("ITEM", instance);
                passive_perception(perc_theft_, actor, actor, kNone);
                vm_->set_global_instance("ITEM", saved);
            }
        }
    }
    if (!magic_active(actor, "S_TELSHOOT")) return;
    if (spell.target_item == 0) spell.target_item = interaction_->hold_item(spell.target_vob);
    int32_t item = -1;
    Vec3 at;
    if (!interaction_->held_item(spell.target_item, item, at)) return;
    const Vec3& caster = scene_.actors[actor].transform.position;
    const float dx = at.x - caster.x;
    const float dz = at.z - caster.z;
    const float distance = std::sqrt(dx * dx + dz * dz);
    const float nx = distance > 0.0f ? dx / distance : 0.0f;
    const float nz = distance > 0.0f ? dz / distance : 0.0f;
    Vec3 dir = distance > kTelekinesisNear ? Vec3{-nx, 0.0f, -nz} : Vec3{};
    if (actor == hero_actor_ && hero_steer_ < 0.0f) {
        dir = Vec3{dir.x - nz, dir.y, dir.z + nx};
    } else if (actor == hero_actor_ && hero_steer_ > 0.0f) {
        dir = Vec3{dir.x + nz, dir.y, dir.z - nx};
    }
    const float frame_ms = dt * 1000.0f;
    const float step = frame_ms * kTelekinesisSpeed;
    if (spell.lift < kTelekinesisLift) {
        dir.y += 1.0f;
        spell.lift += step;
    }
    const float rise = dir.y * step;
    if (spell.lift >= kTelekinesisLift) {
        spell.hover += frame_ms * spell.hover_sign * kTelekinesisSpeed * kTelekinesisHoverShare;
        if (std::fabs(spell.hover) >= kTelekinesisHover) spell.hover_sign = -spell.hover_sign;
        dir.y += spell.hover - spell.hover_last;
        spell.hover_last = spell.hover;
    }
    interaction_->move_held_item(spell.target_item, Vec3{dir.x + step * dir.x + at.x, rise + at.y + dir.y, dir.z * step + at.z + dir.z});
}

void NpcSimulation::spell_invest(Spell& spell, float dt) {
    if (!fx_ || spell.fx < 0 || spell.caster == kNone) return;
    if (mana_of(spell.caster) <= 0) {
        if (spell.mana_invested > 0) spell_release(spell);
        return;
    }
    telekinesis_step(spell, spell.caster, dt);
    if (spell.mana_invested == 0) {
        sound_perception(constant("PERC_ASSESSCASTER", 29), spell.caster, scene_.actors[spell.caster].transform.position,
                         spell.caster, spell.caster);
        spell.mana_timer += spell.time_per_mana;
    } else {
        spell.mana_timer += dt * 1000.0f;
    }
    if (spell.mana_timer < spell.time_per_mana) return;
    spell.mana_timer -= spell.time_per_mana;
    if (spell.status != kSplReceiveInvest && spell.status != kSplNoManaDec) return;
    const int32_t process = script_->index_of("SPELL_PROCESSMANA");
    if (process >= 0) {
        spell.status = script_call(instance_of_actor(spell.caster),
                                   spell.target != kNone ? instance_of_actor(spell.target) : nullptr, process,
                                   {spell.mana_invested});
    }
    const int32_t result = spell.status;
    if ((result & kSplForceInvest) != 0) {
        spell.mana_invested = result - kSplForceInvest;
        take_mana(spell.caster, spell.mana_invested);
        spell.status = kSplReceiveInvest;
    } else if (result == kSplReceiveInvest || result == kSplSendCast || result == kSplNextLevel || result == kSplNoManaDec) {
        if (result == kSplReceiveInvest && spell.mana_invested > 0) take_mana(spell.caster, 1);
        ++spell.mana_invested;
    }
    if (spell.status == kSplNextLevel) {
        spell.status = kSplReceiveInvest;
        ++spell.level;
        fx_->invest_next(spell.fx);
    }
}

void NpcSimulation::spell_release(Spell& spell) {
    const int32_t release = script_->index_of("SPELL_PROCESSMANA_RELEASE");
    if (release >= 0) {
        spell.status = script_call(instance_of_actor(spell.caster),
                                   spell.target != kNone ? instance_of_actor(spell.target) : nullptr, release,
                                   {spell.mana_invested});
    }
    if (spell.status != kSplSendCast && spell.status != kSplSendStop) spell.status = kSplSendStop;
}

void NpcSimulation::telekinesis_drop(const Spell& spell) {
    if (!gothic1_ || (spell.id != kTelekinesisGothic1 && spell.id != kTelekinesisAltGothic1) || spell.target_item == 0 ||
        !interaction_) {
        return;
    }
    interaction_->release_held_item(spell.target_item, Vec3{0.0f, -kTelekinesisDropSpeed, 0.0f});
}

void NpcSimulation::book_stop(MagicBook& book, int index) {
    if (index < 0 || index >= int(book.spells.size())) return;
    Spell& old = book.spells[size_t(index)];
    telekinesis_drop(old);
    if (fx_ && old.fx >= 0) fx_->stop(old.fx);
    const int32_t key = old.key;
    Spell fresh = make_spell(old.id, old.item);
    fresh.key = key;
    old = std::move(fresh);
}

void NpcSimulation::book_hand(uint32_t actor, MagicBook& book, bool on) {
    if (book.hand && !on) book_stop(book, book.selected);
    book.hand = on;
    if (on && book.selected >= 0 && book.selected < int(book.spells.size())) {
        spell_setup(book.spells[size_t(book.selected)], actor, kNone, false);
    }
}

bool NpcSimulation::book_cast(uint32_t actor, MagicBook& book) {
    if (book.selected < 0 || book.selected >= int(book.spells.size())) return false;
    Spell spell = book.spells[size_t(book.selected)];
    if (actor == hero_actor_) ++hero_rumble_.casts;
    const int32_t cast = script_->index_of("SPELL_CAST_" + spell.name);
    if (cast >= 0) {
        DaedalusInstance* self = instance_of_actor(actor);
        DaedalusInstance* other = spell.target != kNone ? instance_of_actor(spell.target) : nullptr;
        if (script_->symbols[size_t(cast)].count > 0) {
            script_call(self, other, cast, {spell.level});
        } else {
            script_call(self, other, cast, {});
        }
    }
    const ItemDef* def = catalog_ ? catalog_->def(spell.item) : nullptr;
    const bool scroll = def && (def->flags & kItemMulti) != 0;
    Npc* npc = npc_of_actor(actor);
    const int32_t stack = npc ? npc->inventory.count(spell.item) : 0;
    const bool resetup = !(scroll && spell.mana_invested != 0 && stack <= 1);
    if (spell.mana_invested < 1) {
        book.spells[size_t(book.selected)].status = kSplReceiveInvest;
        book.spells[size_t(book.selected)].mana_timer = 0;
        return false;
    }
    if (fx_ && spell.fx >= 0) fx_->cast(spell.fx);
    telekinesis_drop(spell);
    if (spell_light(spell.id) && spell.status == kSplSendCast) active_lights_[actor] = spell.fx;
    if (spell_transform(spell.id) && spell.status == kSplSendCast && actor == hero_actor_ && !transform_.active) {
        int32_t instance = spell.info;
        if (gothic1_ && spell.id == kTransformTargetGothic1) {
            const Npc* target = spell.target != kNone ? npc_of_actor(spell.target) : nullptr;
            instance = target ? int32_t(target->instance) : -1;
        }
        if (instance >= 0) {
            transform_.pending = instance;
            transform_.pending_spell = spell.id;
        }
    }
    if (gothic1_ && spell.id == kControlGothic1 && spell.status == kSplSendCast && actor == hero_actor_ &&
        !transform_.active && !control_.active && spell.target != kNone && spell.target != actor) {
        control_.pending = spell.target;
        control_.level = spell.level;
    }
    Spell fresh = make_spell(spell.id, spell.item);
    fresh.key = spell.key;
    book.spells[size_t(book.selected)] = std::move(fresh);
    if (book.hand && resetup) spell_setup(book.spells[size_t(book.selected)], actor, kNone, false);
    if (scroll && spell.mana_invested != 0 && npc) {
        npc->inventory.remove(spell.item, 1);
        if (npc->inventory.count(spell.item) <= 0) {
            book.keys &= ~(1u << (spell.key - 1));
            const size_t index = size_t(book.selected);
            book.spells[index] = std::move(book.spells.back());
            book.spells.pop_back();
            if (book.spells.empty()) {
                for (Agent& agent : agents_) {
                    if (agent.actor == actor) set_fight_mode(agent, WeaponMode::None);
                }
                if (actor == hero_actor_ && hero_) hero_->script_weapon(false);
                return true;
            }
            book.selected = 0;
            spell_setup(book.spells[0], actor, kNone, false);
        }
    }
    return true;
}

bool NpcSimulation::magic_active(uint32_t actor, const std::string& name) const {
    if (actor == hero_actor_) return hero_ && actor < scene_.actors.size() && hero_->animation_is(scene_.actors[actor], name);
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        const ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
        const int32_t index = asset.find_animation(name);
        return index >= 0 && int32_t(scene_.actors[actor].animation) == index;
    }
    return false;
}

void NpcSimulation::magic_play(uint32_t actor, const std::string& name, bool stand_fallback) {
    if (actor == hero_actor_) {
        if (!hero_ || actor >= scene_.actors.size()) return;
        if (!hero_->magic_play(scene_.actors[actor], name) && stand_fallback) hero_->magic_play(scene_.actors[actor], "");
        return;
    }
    for (Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        const int32_t index = name.empty() ? -1 : animation(agent, name);
        if (index >= 0) {
            play(agent, index);
        } else if (stand_fallback) {
            play_stand(agent);
        }
        return;
    }
}

bool NpcSimulation::magic_walking(uint32_t actor) const {
    if (actor >= scene_.actors.size()) return false;
    if (actor == hero_actor_) return hero_ && hero_->in_walk_cycle(scene_.actors[actor]);
    const int32_t current = int32_t(scene_.actors[actor].animation);
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        if (current == agent.walk || current == agent.run) return true;
        for (const Gait* gait : {&agent.walk_gait, &agent.run_gait}) {
            if (current == gait->loop || current == gait->start.animation || current == gait->stop_left.animation ||
                current == gait->stop_right.animation) {
                return true;
            }
        }
        return false;
    }
    return false;
}

bool NpcSimulation::magic_standing(uint32_t actor) const {
    return magic_active(actor, "S_MAGRUN") || magic_active(actor, "S_MAGWALK") || magic_active(actor, "S_MAGSNEAK");
}

bool NpcSimulation::magic_transition(uint32_t actor, const Spell& spell, int kind) {
    const std::string l = spell_letters(spell.id);
    const std::string cast_in = "T_MAGRUN_2_" + l + "CAST";
    const std::string cast = "S_" + l + "CAST";
    const std::string to_shoot = "T_" + l + "CAST_2_" + l + "SHOOT";
    const std::string shoot = "S_" + l + "SHOOT";
    const std::string shoot_out = "T_" + l + "SHOOT_2_STAND";
    const std::string cast_out = "T_" + l + "CAST_2_STAND";
    const bool standing = magic_standing(actor);
    switch (kind) {
        case ToInvest:
            if (standing) {
                const ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
                magic_play(actor, asset.find_animation(cast_in) >= 0 ? cast_in : "T_MAGRUN_2_" + l + "SHOOT", false);
            } else if (magic_active(actor, shoot_out)) {
                magic_play(actor, cast_in, false);
            }
            return magic_active(actor, cast);
        case ToCast:
            if (magic_active(actor, cast)) {
                magic_play(actor, to_shoot, false);
            } else if (magic_active(actor, shoot)) {
                magic_play(actor, shoot_out, true);
            }
            return magic_active(actor, shoot);
        default:
            if (magic_active(actor, shoot)) {
                magic_play(actor, shoot_out, true);
            } else if (magic_active(actor, cast)) {
                magic_play(actor, cast_out, true);
            } else if (magic_active(actor, cast_in)) {
                magic_play(actor, "", true);
            }
            return standing;
    }
}

bool NpcSimulation::magic_invest(uint32_t actor, MagicBook& book, uint32_t focus, float dt) {
    if (book.selected < 0 || book.selected >= int(book.spells.size())) return false;
    Spell& spell = book.spells[size_t(book.selected)];
    spell_setup(spell, actor, focus, false);
    const bool walking = magic_walking(actor);
    auto cast_fail = [&]() {
        if (actor == hero_actor_ && hero_ && !hero_cast_failed_ && actor < scene_.actors.size()) {
            hero_->script_animation(scene_.actors[actor], "T_CASTFAIL", false);
            hero_cast_failed_ = true;
        }
    };
    if (spell.status == kSplDontInvest && spell.mana_invested == 0 && !(gothic1_ && walking)) cast_fail();
    if (walking || (spell.status != kSplReceiveInvest && spell.status != kSplNoManaDec)) return false;
    if (gothic1_ && actor == hero_actor_ && (spell.id == kThunderboltGothic1 || spell.id == kBreathOfDeathGothic1)) {
        const std::string l = spell_letters(spell.id);
        if (magic_active(actor, "T_" + l + "CAST_2_" + l + "SHOOT") || magic_active(actor, "S_" + l + "SHOOT")) return false;
    }
    spell_invest(spell, dt);
    if (spell.mana_invested == 0) {
        cast_fail();
    } else if (spell.status != kSplDontInvest) {
        magic_transition(actor, spell, ToInvest);
        sound_perception(constant("PERC_ASSESSCASTER", 29), actor, scene_.actors[actor].transform.position, actor, actor);
    }
    book.release_done = spell.status == kSplSendCast || spell.status == kSplSendStop;
    return true;
}

void NpcSimulation::magic_check(uint32_t actor, MagicBook& book, bool pressed, uint32_t focus) {
    if (book.selected < 0 || book.selected >= int(book.spells.size())) return;
    Spell& spell = book.spells[size_t(book.selected)];
    const std::string l = spell_letters(spell.id);
    const std::string shoot = "S_" + l + "SHOOT";
    if (spell.status == kSplSendCast && spell.mana_invested != 0) {
        ActorAsset& asset = scene_.assets[scene_.actors[actor].asset];
        if (asset.ensure_animation(vfs_, shoot) < 0) {
            book_cast(actor, book);
            book.cast_done = true;
            if (book.selected < int(book.spells.size())) magic_transition(actor, book.spells[size_t(book.selected)], ToCast);
        } else if (magic_active(actor, shoot)) {
            if (spell.can_change_target && fx_ && fx_->projectile(spell.fx) && fx_->target_actor(spell.fx) != int32_t(focus)) {
                spell_setup(spell, actor, focus, true);
            }
            book_cast(actor, book);
            book.cast_done = true;
            if (book.selected < int(book.spells.size())) magic_transition(actor, book.spells[size_t(book.selected)], ToCast);
        } else if (magic_standing(actor)) {
            spell.status = kSplReceiveInvest;
            magic_transition(actor, spell, ToCast);
        } else {
            magic_transition(actor, spell, ToCast);
        }
        return;
    }
    if (spell.status == kSplSendCast) {
        spell.status = kSplReceiveInvest;
        magic_transition(actor, spell, ToStand);
        return;
    }
    if (spell.status == kSplSendStop) {
        magic_transition(actor, spell, ToStand);
        if (spell.mana_invested < 1) {
            spell.status = kSplReceiveInvest;
        } else {
            book_stop(book, book.selected);
            if (fx_ && book.spells[size_t(book.selected)].fx >= 0) fx_->open(book.spells[size_t(book.selected)].fx);
        }
        return;
    }
    if (pressed) return;
    if (!book.release_done) {
        spell_release(spell);
        book.release_done = true;
    }
    if (magic_active(actor, shoot)) magic_transition(actor, spell, ToStand);
}

bool NpcSimulation::ready_spell(Agent& agent, int32_t spell_id, int32_t invest) {
    MagicBook* book = book_of(agent.actor, true);
    if (!book || !catalog_) return false;
    Npc& npc = population_.npcs[agent.npc];
    int32_t item = -1;
    for (const InventoryStack& stack : npc.inventory.stacks()) {
        const ItemDef* def = catalog_->def(stack.item);
        if (def && (def->main_flag & catalog_->constants().kat_rune) != 0 && def->spell == spell_id) {
            item = stack.item;
            break;
        }
    }
    if (item < 0) return false;
    if (!register_spell(agent.actor, item)) return false;
    int index = -1;
    for (size_t i = 0; i < book->spells.size(); ++i) {
        if (book->spells[i].item == item) index = int(i);
    }
    if (index < 0) return false;
    if (agent.weapon == WeaponMode::Magic && index != book->selected) book_stop(*book, book->selected);
    book->selected = index;
    book->invest_limit = invest;
    if (agent.weapon != WeaponMode::Magic) {
        set_fight_mode(agent, WeaponMode::Magic);
        book_hand(agent.actor, *book, true);
    } else {
        spell_setup(book->spells[size_t(index)], agent.actor, kNone, false);
    }
    return true;
}

bool NpcSimulation::cast_spell_step(Agent& agent, float dt) {
    MagicBook* book = book_of(agent.actor, false);
    if (!book || book->selected < 0 || book->selected >= int(book->spells.size())) return true;
    const uint32_t focus = agent.enemy;
    if (!book->in_use) {
        Spell& spell = book->spells[size_t(book->selected)];
        bool pressed = false;
        if (book->invest_limit < spell.mana_invested) {
            magic_invest(agent.actor, *book, focus, dt);
        } else {
            pressed = magic_invest(agent.actor, *book, focus, dt);
        }
        const int32_t status = book->spells[size_t(book->selected)].status;
        if (status == kSplSendCast || status == kSplSendStop || status == kSplDontInvest) {
            book->in_use = true;
            pressed = false;
        }
        magic_check(agent.actor, *book, pressed, focus);
    } else {
        magic_check(agent.actor, *book, false, focus);
    }
    const Npc* npc = npc_of_actor(agent.actor);
    const bool skeleton_mage = !gothic1_ && npc && npc->true_guild == kGuildSkeletonMage;
    const bool done = skeleton_mage ? magic_active(agent.actor, "S_MAGRUN") : magic_walking(agent.actor);
    if (done || (book->in_use && magic_standing(agent.actor))) {
        book->in_use = false;
        book->cast_done = false;
        book->release_done = false;
        return true;
    }
    return false;
}

int NpcSimulation::hero_spell_key() const {
    const auto it = books_.find(hero_actor_);
    if (it == books_.end()) return 0;
    const MagicBook& book = it->second;
    if (book.selected < 0 || book.selected >= int(book.spells.size())) return 0;
    return book.spells[size_t(book.selected)].key;
}

std::string NpcSimulation::hero_spell_name() const {
    const auto it = books_.find(hero_actor_);
    if (it == books_.end()) return {};
    const MagicBook& book = it->second;
    if (book.selected < 0 || book.selected >= int(book.spells.size())) return {};
    const int32_t id = book.spells[size_t(book.selected)].id;
    const int32_t names = script_->index_of("TXT_SPELLS");
    if (names < 0 || id < 0 || size_t(id) >= script_->symbols[size_t(names)].strings.size()) return {};
    return script_->symbols[size_t(names)].strings[size_t(id)];
}

bool NpcSimulation::select_hero_spell_key(int key) {
    const auto it = books_.find(hero_actor_);
    if (it == books_.end()) return false;
    for (size_t i = 0; i < it->second.spells.size(); ++i) {
        if (it->second.spells[i].key == key) return select_hero_spell(int(i));
    }
    return false;
}

bool NpcSimulation::select_hero_spell(int index) {
    MagicBook* book = book_of(hero_actor_, false);
    if (!book || index < 0 || index >= int(book->spells.size())) return false;
    if (index == book->selected) return true;
    if (hero_ && hero_->weapon() == WeaponMode::Magic) {
        book_stop(*book, book->selected);
        book->selected = index;
        spell_setup(book->spells[size_t(index)], hero_actor_, kNone, false);
    } else {
        book->selected = index;
    }
    return true;
}

void NpcSimulation::hero_magic_step(float dt) {
    if (transform_.pending >= 0) {
        const int32_t instance = transform_.pending;
        transform_.pending = -1;
        begin_transform(instance);
    }
    if (control_.pending != kNone) {
        const uint32_t target = control_.pending;
        control_.pending = kNone;
        begin_control(target);
    }
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size() || !catalog_) return;
    MagicBook* book = book_of(hero_actor_, true);
    if (book && population_.hero < population_.npcs.size()) {
        const Inventory& bag = population_.npcs[population_.hero].inventory;
        const auto slotted = [&](int32_t key) {
            if (key < 1 || key > int32_t(kSpellSlots)) return int32_t(-1);
            const int32_t item = bag.equipped(static_cast<EquipSlot>(static_cast<size_t>(EquipSlot::Spell0) + size_t(key - 1)));
            return item >= 0 && bag.count(item) > 0 ? item : int32_t(-1);
        };
        const int32_t selected_item =
            book->selected >= 0 && book->selected < int(book->spells.size()) ? book->spells[size_t(book->selected)].item : -1;
        for (size_t i = 0; i < book->spells.size();) {
            if (slotted(book->spells[i].key) == book->spells[i].item) {
                ++i;
                continue;
            }
            book->keys &= ~(1u << (book->spells[i].key - 1));
            if (fx_ && book->spells[i].fx >= 0) fx_->kill(book->spells[i].fx);
            book->spells.erase(book->spells.begin() + std::ptrdiff_t(i));
        }
        for (int32_t key = 1; key <= int32_t(kSpellSlots); ++key) {
            const int32_t item = slotted(key);
            if (item < 0 || (book->keys & (1u << (key - 1))) != 0) continue;
            const ItemDef* def = catalog_->def(item);
            if (!def) continue;
            Spell spell = make_spell(def->spell, item);
            spell.key = key;
            book->keys |= 1u << (key - 1);
            book->spells.push_back(std::move(spell));
        }
        std::sort(book->spells.begin(), book->spells.end(), [](const Spell& a, const Spell& b) { return a.key < b.key; });
        book->selected = 0;
        for (size_t i = 0; i < book->spells.size(); ++i) {
            if (book->spells[i].item == selected_item) book->selected = int(i);
        }
    }
    hero_->set_magic_available(book && !book->spells.empty());
    if (!book || book->spells.empty() || hero_->weapon() != WeaponMode::Magic || hero_->status().dead ||
        hero_->status().down) {
        if (book && book->hand) book_hand(hero_actor_, *book, false);
        hero_->set_casting(false);
        return;
    }
    if (book->selected < 0 || book->selected >= int(book->spells.size())) book->selected = 0;
    if (!book->hand) book_hand(hero_actor_, *book, true);
    Spell& spell = book->spells[size_t(book->selected)];
    if (fx_ && fx_->state(spell.fx) < 2) spell_setup(spell, hero_actor_, kNone, false);
    if (spell.can_turn && hero_focus_ != kNone && hero_focus_ < scene_.actors.size()) {
        const Vec3& p = scene_.actors[hero_actor_].transform.position;
        const Vec3& q = scene_.actors[hero_focus_].transform.position;
        if (std::hypot(q.x - p.x, q.z - p.z) > 1.0f) hero_->script_turn(std::atan2(q.x - p.x, q.z - p.z));
    }
    bool pressed = false;
    if (!hero_cast_held_) {
        book->cast_done = false;
        hero_cast_failed_ = false;
    } else if (!book->cast_done) {
        pressed = true;
        magic_invest(hero_actor_, *book, hero_focus_, dt);
    }
    magic_check(hero_actor_, *book, pressed, hero_focus_);
    const Actor& actor = scene_.actors[hero_actor_];
    const bool standing = hero_->animation_is(actor, "S_MAGRUN") || hero_->animation_is(actor, "S_MAGWALK") ||
                          hero_->animation_is(actor, "S_MAGSNEAK");
    const Spell& now = book->spells[size_t(std::min<int>(book->selected, int(book->spells.size()) - 1))];
    const auto& animations = scene_.assets[actor.asset].animations;
    const bool magic_animation = actor.animation < animations.size() &&
                                 (animations[actor.animation].name.find("CAST") != std::string::npos ||
                                  animations[actor.animation].name.find("SHOOT") != std::string::npos);
    hero_->set_casting(now.mana_invested > 0 || (!standing && magic_animation));
}

void NpcSimulation::magic_hands_step() {
    if (!fx_) return;
    for (auto& [actor, book] : books_) {
        if (!book.hand || book.selected < 0 || book.selected >= int(book.spells.size()) || actor >= scene_.actors.size()) continue;
        const VisualFxSystem::Handle effect = book.spells[size_t(book.selected)].fx;
        if (effect < 0 || !fx_->alive(effect)) continue;
        const Actor& body = scene_.actors[actor];
        const ActorAsset& asset = scene_.assets[body.asset];
        const int node = asset.hierarchy.find("ZS_RIGHTHAND");
        if (node < 0) continue;
        const auto pose = actor_pose(asset, body);
        if (size_t(node) >= pose.size()) continue;
        const Vec3 local = pose[size_t(node)].translation();
        const auto& r = body.transform.rotation;
        const Vec3& k = body.scale;
        const Vec3& p = body.transform.position;
        fx_->set_position(effect, Vec3{p.x + r[0] * local.x * k.x + r[1] * local.y * k.y + r[2] * local.z * k.z,
                                       p.y + r[3] * local.x * k.x + r[4] * local.y * k.y + r[5] * local.z * k.z,
                                       p.z + r[6] * local.x * k.x + r[7] * local.y * k.y + r[8] * local.z * k.z});
    }
}

void NpcSimulation::copy_invariants(DaedalusInstance* from, DaedalusInstance* to) {
    if (!from || !to) return;
    for (const char* member : {"C_NPC.LEVEL", "C_NPC.LP", "C_NPC.EXP", "C_NPC.EXP_NEXT"}) {
        vm_->set_int(*to, member, vm_->get_int(*from, member));
    }
    const int32_t hp = vm_->get_int(*from, "C_NPC.ATTRIBUTE", 0);
    const int32_t hp_max = std::max(1, vm_->get_int(*from, "C_NPC.ATTRIBUTE", 1));
    const int32_t to_max = vm_->get_int(*to, "C_NPC.ATTRIBUTE", 1);
    vm_->set_int(*to, "C_NPC.ATTRIBUTE", int32_t(float(hp) / float(hp_max) * float(to_max)), 0);
}

void NpcSimulation::begin_transform(int32_t instance) {
    if (!hero_ || hero_actor_ == kNoHero || instance < 0 || size_t(instance) >= script_->symbols.size()) return;
    const uint32_t hero = uint32_t(hero_actor_);
    population_.npcs.emplace_back();
    Npc& npc = population_.npcs.back();
    if (!construct_npc(*vm_, static_cast<uint32_t>(instance), "", npc)) {
        population_.npcs.pop_back();
        return;
    }
    const Actor& source = scene_.actors[hero];
    const float yaw = std::atan2(source.transform.rotation[2], source.transform.rotation[8]);
    const Vec3 at = source.transform.position;
    const uint32_t monster = spawn_one(population_.npcs.size() - 1, at, yaw);
    if (monster == kNone) {
        if (fx_) {
            const gp::Transform where = source.transform;
            fx_->create_and_play("TRANSFORM_NOPLACEFX", VisualFxVob::at(where), VisualFxVob{}, 1, 0, 0, false);
        }
        return;
    }
    copy_invariants(hero_instance(), npc.script_instance);
    if (MagicBook* book = book_of(hero, false)) book_hand(hero, *book, false);
    for (Agent& agent : agents_) {
        if (agent.actor != monster) continue;
        set_in_world(agent, true);
        agent.controlled = true;
        agent.body_state |= constant("BS_MOD_TRANSFORMED", 4096);
    }
    scene_.actors[hero].hidden = true;
    hero_focus_ = kNone;
    hero_queue_.clear();
    transform_ = TransformState{true, hero, monster, -1, transform_.pending_spell, -1, vm_->global_instance("HERO")};
    if (npc.script_instance) vm_->set_global_instance("HERO", npc.script_instance);
    if (hero_switch_) hero_switch_(monster);
    sound_perception(constant("PERC_ASSESSFAKEGUILD", 21), monster, scene_.actors[monster].transform.position, monster, monster);
}

bool NpcSimulation::spell_active(uint32_t actor, int32_t id) const {
    if (actor == kNone) return false;
    if (spell_light(id)) {
        const auto light = active_lights_.find(actor);
        if (light != active_lights_.end() && fx_ && fx_->alive(light->second) && !fx_->can_be_deleted(light->second)) {
            return true;
        }
    }
    if (gothic1_ && transform_.active && actor == transform_.monster && id == transform_.spell) return true;
    if (gothic1_ && control_.active && actor == control_.target && id == kControlGothic1) return true;
    return false;
}

void NpcSimulation::begin_control(uint32_t target) {
    if (!hero_ || hero_actor_ == kNoHero || target >= scene_.actors.size()) return;
    Agent* controlled = nullptr;
    for (Agent& agent : agents_) {
        if (agent.actor == target && !agent.dead && !agent.removed && agent.self) controlled = &agent;
    }
    if (!controlled) return;
    const uint32_t hero = uint32_t(hero_actor_);
    hero_body_modifiers_ |= kBodyModControlling;
    if (MagicBook* book = book_of(hero, false)) book_hand(hero, *book, false);
    hero_->script_weapon(false);
    Agent& agent = *controlled;
    agent.queue.clear();
    agent.path.clear();
    agent.body_state |= kBodyModControlled;
    agent.controlled = true;
    control_.active = true;
    control_.caster = hero;
    control_.target = target;
    hero_focus_ = kNone;
    if (hero_switch_) hero_switch_(target);
    const int32_t state = script_->index_of("ZS_CONTROLLED");
    if (state >= 0) {
        if (agent.state >= 0 && agent.state_started && agent.state_end >= 0) call(agent, agent.state_end);
        agent.last_state = agent.left_state;
        agent.state = state;
        agent.left_state = state;
        agent.next_state = -1;
        agent.state_routine = false;
        agent.state_loop = script_->index_of("ZS_CONTROLLED_LOOP");
        agent.state_end = script_->index_of("ZS_CONTROLLED_END");
        agent.state_time = 0;
        agent.state_ending = false;
        agent.state_started = true;
        call(agent, state);
    }
}

void NpcSimulation::end_control() {
    if (!control_.active) return;
    const uint32_t hero = control_.caster;
    const uint32_t target = control_.target;
    const int32_t level = control_.level;
    control_ = ControlState{};
    if (hero_switch_) hero_switch_(hero);
    hero_body_modifiers_ &= ~kBodyModControlling;
    for (Agent& agent : agents_) {
        if (agent.actor != target) continue;
        agent.controlled = false;
        if (agent.state >= 0 && agent.state_started) {
            if (agent.state_end >= 0) call(agent, agent.state_end);
            end_state(agent);
        }
    }
    hero_state_ = -1;
    hero_state_loop_ = -1;
    hero_state_end_ = -1;
    hero_state_time_ = 0;
    hero_state_other_ = nullptr;
    if (fx_ && hero < scene_.actors.size()) {
        const std::string name = "SPELLFX_" + spell_name_of(kControlGothic1);
        fx_->create_and_play(name, VisualFxVob::of_actor(int32_t(hero)), VisualFxVob{}, level, 0, 0, false);
    }
}

void NpcSimulation::end_transform() {
    if (control_.active) {
        end_control();
        return;
    }
    if (!transform_.active) return;
    const uint32_t hero = transform_.hero;
    const uint32_t monster = transform_.monster;
    Actor& body = scene_.actors[hero];
    const Actor& beast = scene_.actors[monster];
    Vec3 place = beast.transform.position;
    if (!search_npc_position(hero, monster, place)) {
        if (fx_) fx_->create_and_play("TRANSFORM_NOPLACEFX", VisualFxVob::at(beast.transform), VisualFxVob{}, 1, 0, 0, false);
        return;
    }
    body.transform = beast.transform;
    body.transform.position = place;
    body.hidden = false;
    DaedalusInstance* monster_instance = instance_of_actor(monster);
    for (Agent& agent : agents_) {
        if (agent.actor != monster) continue;
        copy_invariants(agent.self, population_.hero < population_.npcs.size() ? population_.npcs[population_.hero].script_instance : nullptr);
        agent.controlled = false;
        agent.dead = true;
        agent.removed = true;
        agent.active = false;
        agent.queue.clear();
    }
    (void)monster_instance;
    scene_.actors[monster].hidden = true;
    DaedalusInstance* hero_global = transform_.hero_global ? transform_.hero_global : hero_instance();
    transform_ = TransformState{};
    if (hero_global) vm_->set_global_instance("HERO", hero_global);
    if (hero_switch_) hero_switch_(hero);
    if (fx_) {
        const VisualFxSystem::Handle h = fx_->create_and_play("SPELLFX_TRANSFORM", VisualFxVob::of_actor(int32_t(hero)), VisualFxVob{}, 1, 0, 0, false);
        (void)h;
    }
    if (hero_ && hero < scene_.actors.size()) hero_->script_animation(scene_.actors[hero], "T_TRFSHOOT_2_STAND", false);
    sound_perception(constant("PERC_ASSESSSURPRISE", 30), hero, scene_.actors[hero].transform.position, hero, hero);
}

bool NpcSimulation::place_summon(uint32_t actor, const Summon& summon) {
    if (actor >= scene_.actors.size() || summon.caster >= scene_.actors.size()) return true;
    const Actor& caster = scene_.actors[summon.caster];
    const Vec3 origin = caster.transform.position;
    const float caster_yaw = std::atan2(caster.transform.rotation[2], caster.transform.rotation[8]);
    float frame_yaw = caster_yaw;
    float turned = 0;
    float direction = 1;
    Vec3 point = summon.at;
    for (int attempt = 0; attempt < kSummonTries; ++attempt) {
        Vec3 found = point;
        if (search_npc_position(actor, kNone, found)) {
            scene_.actors[actor].transform.position = found;
            return true;
        }
        const float reach = kSummonReach + summon.radius * random01();
        point = Vec3{origin.x + std::sin(frame_yaw) * reach, origin.y, origin.z + std::cos(frame_yaw) * reach};
        const float step = kSummonStep * direction;
        frame_yaw += step * kPi / 180.0f;
        turned += step;
        if (turned >= kSummonTurnLimit) {
            frame_yaw = caster_yaw - kSummonStep * kPi / 180.0f;
            turned = -kSummonStep;
            direction = -1;
            point = origin;
        }
    }
    return false;
}

bool NpcSimulation::npc_space_at(uint32_t actor, uint32_t ignore, const Vec3& at) const {
    const Actor& self = scene_.actors[actor];
    const ModelHierarchy& hierarchy = scene_.assets[self.asset].hierarchy;
    const Aabb& box = hierarchy.collision_bbox;
    if (box.max.x <= box.min.x) return true;
    const float root = hierarchy.root_translation.y;
    const Vec3 low{box.min.x * self.scale.x, (root + box.min.y) * self.scale.y, box.min.z * self.scale.z};
    const Vec3 high{box.max.x * self.scale.x, (root + box.max.y) * self.scale.y, box.max.z * self.scale.z};
    const Vec3 centre{at.x + (low.x + high.x) * 0.5f, at.y + (low.y + high.y) * 0.5f, at.z + (low.z + high.z) * 0.5f};
    for (int axis = 0; axis < 3; ++axis) {
        Vec3 from = centre;
        Vec3 to = centre;
        if (axis == 0) {
            from.x = at.x + low.x;
            to.x = at.x + high.x;
        } else if (axis == 1) {
            from.y = at.y + low.y;
            to.y = at.y + high.y;
        } else {
            from.z = at.z + low.z;
            to.z = at.z + high.z;
        }
        if (light_->segment_hits(from, to)) return false;
        if (collision_ && collision_->segment_hits(from, to)) return false;
        for (uint32_t i = 0; i < scene_.actors.size(); ++i) {
            if (i == actor || i == ignore || scene_.actors[i].hidden || actor_dead(i)) continue;
            const Actor& other = scene_.actors[i];
            const ModelHierarchy& other_hierarchy = scene_.assets[other.asset].hierarchy;
            const Aabb& b = other_hierarchy.collision_bbox;
            if (b.max.x <= b.min.x) continue;
            const Vec3& q = other.transform.position;
            const float lift = other_hierarchy.root_translation.y;
            const Vec3 lo{q.x + b.min.x * other.scale.x, q.y + (lift + b.min.y) * other.scale.y, q.z + b.min.z * other.scale.z};
            const Vec3 hi{q.x + b.max.x * other.scale.x, q.y + (lift + b.max.y) * other.scale.y, q.z + b.max.z * other.scale.z};
            const bool inside = std::max(from.x, to.x) >= lo.x && std::min(from.x, to.x) <= hi.x &&
                                std::max(from.y, to.y) >= lo.y && std::min(from.y, to.y) <= hi.y &&
                                std::max(from.z, to.z) >= lo.z && std::min(from.z, to.z) <= hi.z;
            if (inside) return false;
        }
    }
    return true;
}

bool NpcSimulation::search_npc_position(uint32_t actor, uint32_t ignore, Vec3& position) const {
    if (actor >= scene_.actors.size()) return false;
    const Actor& self = scene_.actors[actor];
    const Aabb& box = scene_.assets[self.asset].hierarchy.collision_bbox;
    const float width = std::max((box.max.z - box.min.z) * self.scale.z, (box.max.x - box.min.x) * self.scale.x);
    const float grow = width * kSearchGrow;
    const Vec3 start = position;
    float x_step = kSearchStep;
    float z_step = kSearchStep;
    for (int ring = 0; ring < kSearchRings; ++ring) {
        const Vec3 candidates[] = {
            start,
            Vec3{start.x, start.y, start.z + z_step},
            Vec3{start.x + x_step, start.y, start.z},
            Vec3{start.x, start.y, start.z - z_step},
            Vec3{start.x - x_step, start.y, start.z},
            Vec3{start.x + x_step, start.y, start.z + z_step},
            Vec3{start.x - x_step, start.y, start.z + z_step},
            Vec3{start.x - x_step, start.y, start.z - z_step},
            Vec3{start.x + x_step, start.y, start.z - z_step},
        };
        for (Vec3 candidate : candidates) {
            float floor = 0;
            uint32_t light = 0;
            if (!light_->floor(Vec3{candidate.x, candidate.y + kSearchLift, candidate.z}, kSearchDrop, floor, light)) continue;
            candidate.y = floor;
            if (!npc_space_at(actor, ignore, candidate)) continue;
            position = candidate;
            return true;
        }
        x_step += grow;
        z_step += grow;
    }
    return false;
}

void NpcSimulation::call_external(const char* name, const std::string& text, std::initializer_list<int32_t> numbers) {
    const int32_t symbol = script_->index_of(name);
    if (symbol < 0) return;
    const size_t depth = vm_->stack_size();
    vm_->push_string(text);
    for (const int32_t number : numbers) vm_->push_int(number);
    vm_->call(uint32_t(symbol));
    vm_->truncate_stack(depth);
    vm_->clear_error();
}

void NpcSimulation::frontier_step(float dt) {
    const float now_ms = float(clock_ * 1000.0);
    for (LightningFlash& flash : frontier_flashes_) flash.update(dt * 1000.0f, now_ms);
    std::erase_if(frontier_flashes_, [](const LightningFlash& flash) { return flash.died(); });
    if (!hero_ || hero_actor_ == kNoHero || hero_actor_ >= scene_.actors.size() || transform_.active || control_.active) {
        return;
    }
    DaedalusInstance* hero = hero_instance();
    if (!hero || vm_->get_int(*hero, "C_NPC.ATTRIBUTE", AttrHitpoints) < 1 || hero_->status().dead) return;
    const Vec3 p = scene_.actors[hero_actor_].transform.position;
    if (gothic1_) {
        frontier_gothic1(p);
    } else {
        frontier_gothic2(p);
    }
}

void NpcSimulation::frontier_gothic2(const Vec3& p) {
    const std::string& world = population_.world;
    const bool new_world = world == "NEWWORLD";
    const bool dragon = world == "DRAGONISLAND";
    if (!new_world && !dragon && world != "ADDONWORLD") return;
    float distance = kFrontierFar;
    if (p.x != 0.0f || p.z != 0.0f) {
        if (new_world) {
            if (p.y <= kFrontierSeaLevel) distance = frontier_distance(kFrontierNewWorld, p.x, p.z);
        } else if (dragon) {
            distance = frontier_distance(kFrontierDragonIsland, p.x, p.z);
        } else {
            distance = frontier_distance(kFrontierAddonWorld, p.x, p.z);
        }
    }
    if (!(distance < kFrontierWarn) || distance < 0.0f) {
        frontier_state_ = 0;
        return;
    }
    if (distance < kFrontierDeath) {
        if (frontier_state_ != 2 && !god_mode_) {
            if (DaedalusInstance* hero = hero_instance()) vm_->set_int(*hero, "C_NPC.ATTRIBUTE", 0, AttrHitpoints);
            hero_dies(kNone, hero_->yaw());
            call_external("PLAYVIDEOEX", "FishFood.bik", {0, 1});
        }
        frontier_state_ = 2;
        return;
    }
    if (frontier_state_ == 1) return;
    script_sounds_.push_back(ScriptSound{"OCEAN_WARN", p});
    frontier_state_ = 1;
}

void NpcSimulation::frontier_dispose_warning() {
    if (fx_ && frontier_warning_ >= 0) fx_->stop(frontier_warning_);
    frontier_warning_ = -1;
    frontier_level_ = 0;
}

void NpcSimulation::frontier_dispose_shoot() {
    if (fx_ && frontier_shoot_ >= 0) fx_->stop(frontier_shoot_);
    frontier_shoot_ = -1;
}

void NpcSimulation::frontier_gothic1(const Vec3& p) {
    if (population_.world != "WORLD") return;
    float distance = kBarrierInside;
    if (p.x == 0.0f && p.z == 0.0f) {
        distance = kBarrierOrigin;
    } else if (std::sqrt(p.x * p.x + p.z * p.z) >= kBarrierInner) {
        float best = 1e7f;
        float second = 2e7f;
        FrontierPoint first{0, 0};
        FrontierPoint next{0, 0};
        for (const FrontierPoint& point : kFrontierWorld) {
            const float d = std::sqrt((p.z - point.z) * (p.z - point.z) + (p.x - point.x) * (p.x - point.x));
            if (d < best) {
                next = first;
                second = best;
                first = point;
                best = d;
            } else if (d < second) {
                next = point;
                second = d;
            }
        }
        const float dx = first.x - next.x;
        const float dz = first.z - next.z;
        const float inverse = 1.0f / std::sqrt(dz * dz + dx * dx);
        distance = std::fabs((first.z - p.z) * -(dx * inverse) + dz * inverse * (first.x - p.x));
    }
    if (distance > kBarrierWarn || distance < 0.0f) {
        frontier_dispose_shoot();
        frontier_dispose_warning();
        return;
    }
    const float scaled = (kBarrierWarn - distance) * 10.0f / kBarrierLevelSpan;
    int32_t level = int32_t(scaled + (scaled <= 0.0f ? -0.5f : 0.5f));
    if (level < 2) level = 1;
    const uint32_t hero = uint32_t(hero_actor_);
    if (fx_) {
        if (frontier_warning_ < 0 || !fx_->alive(frontier_warning_)) {
            frontier_warning_ =
                fx_->create_and_play("BARRIERE_PC_WARNING", VisualFxVob::of_actor(int32_t(hero)), VisualFxVob{}, 1, 0, 0, false);
            frontier_level_ = 1;
        } else if (frontier_level_ != level) {
            fx_->set_level(frontier_warning_, level, true);
            frontier_level_ = level;
        }
    }
    if (distance > kBarrierShoot) {
        frontier_dispose_shoot();
        return;
    }
    if (frontier_shoot_ >= 0) return;
    frontier_shoot_ = 0;
    if (fx_) {
        frontier_shoot_ =
            fx_->create_and_play("BARRIERE_PC_SHOOT", VisualFxVob::of_actor(int32_t(hero)), VisualFxVob{}, 1, 0, 0, false);
    }
    const Vec3 vob = actor_origin(hero);
    Attack attack;
    attack.damage_type = (1 << DamageBarrier) | (1 << DamageFly);
    attack.total = kBarrierShootDamage;
    attack.spell = true;
    const Vec3 to{-vob.x, kBarrierShootHeight - vob.y, -vob.z};
    const float l = std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
    attack.directed = l > 0.0f;
    attack.direction = l > 0.0f ? Vec3{to.x / l, to.y / l, to.z / l} : Vec3{};
    apply_hit(hero, hero, attack, hero_->yaw(), false);
    frontier_lightning(vob);
}

void NpcSimulation::frontier_lightning(const Vec3& hero) {
    const float l = std::sqrt(hero.x * hero.x + hero.y * hero.y + hero.z * hero.z);
    const float k = l > 0.0f ? kBarrierFlashReach / l : 0.0f;
    const Vec3 start{hero.x + hero.x * k, hero.y + kBarrierFlashLift + hero.y * k, hero.z};
    frontier_seed_ = frontier_seed_ * 1103515245u + 12345u;
    LightningFlash flash(frontier_seed_);
    flash.create(start, hero);
    frontier_flashes_.push_back(std::move(flash));
    const Vec3 ray{hero.x - start.x, hero.y - start.y, hero.z - start.z};
    const float r = std::sqrt(ray.x * ray.x + ray.y * ray.y + ray.z * ray.z);
    if (r <= 0.0f || !light_) return;
    const Vec3 end{start.x + ray.x / r * kBarrierMarkRay, start.y + ray.y / r * kBarrierMarkRay, start.z + ray.z / r * kBarrierMarkRay};
    Vec3 hit;
    Vec3 normal;
    if (!light_->trace(start, end, hit, normal, true)) return;
    Vec3 v{0, 1, 0};
    if (std::fabs(normal.y) >= kQuadAxisLimit) v = std::fabs(normal.x) >= kQuadAxisLimit ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    const float along = -(normal.x * v.x + normal.y * v.y + normal.z * v.z);
    v = Vec3{v.x + normal.x * along, v.y + normal.y * along, v.z + normal.z * along};
    const float vl = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (vl <= 0.0f) return;
    v = Vec3{v.x / vl, v.y / vl, v.z / vl};
    const Vec3 u{normal.z * v.y - normal.y * v.z, normal.x * v.z - normal.z * v.x, normal.y * v.x - normal.x * v.y};
    QuadMark mark;
    mark.position = Vec3{hit.x + normal.x, hit.y + normal.y, hit.z + normal.z};
    mark.axis_u = Vec3{u.x * kBarrierMarkSize, u.y * kBarrierMarkSize, u.z * kBarrierMarkSize};
    mark.axis_v = Vec3{v.x * kBarrierMarkSize, v.y * kBarrierMarkSize, v.z * kBarrierMarkSize};
    frontier_marks_.push_back(mark);
}

void NpcSimulation::register_magic_externals() {
    DaedalusVm& vm = *vm_;
    auto selected = [this](DaedalusInstance* instance) -> Spell* {
        const uint32_t actor = actor_of(instance);
        if (actor == kNone || actor_weapon(actor) != WeaponMode::Magic) return nullptr;
        MagicBook* book = book_of(actor, false);
        if (!book || book->selected < 0 || book->selected >= int(book->spells.size())) return nullptr;
        return &book->spells[size_t(book->selected)];
    };
    vm.register_external("NPC_GETACTIVESPELL", [selected](DaedalusVm& v) {
        const Spell* spell = selected(v.pop_instance());
        v.push_int(spell ? spell->id : -1);
    });
    vm.register_external("NPC_GETACTIVESPELLCAT", [selected](DaedalusVm& v) {
        const Spell* spell = selected(v.pop_instance());
        v.push_int(spell ? spell->spell_type : -1);
    });
    vm.register_external("NPC_GETACTIVESPELLLEVEL", [selected](DaedalusVm& v) {
        const Spell* spell = selected(v.pop_instance());
        v.push_int(spell ? spell->level : -1);
    });
    vm.register_external("NPC_GETACTIVESPELLISSCROLL", [this, selected](DaedalusVm& v) {
        const Spell* spell = selected(v.pop_instance());
        const ItemDef* def = spell && catalog_ ? catalog_->def(spell->item) : nullptr;
        v.push_int(def && (def->flags & kItemMulti) != 0 ? 1 : 0);
    });
    vm.register_external("NPC_SETACTIVESPELLINFO", [selected](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        if (Spell* spell = selected(v.pop_instance())) spell->info = value;
    });
    vm.register_external("AI_READYSPELL", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::ReadySpell;
        message.b = v.pop_int();
        message.a = v.pop_int();
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("AI_UNREADYSPELL", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::UnreadySpell;
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("NPC_ISDRAWINGSPELL", [this](DaedalusVm& v) {
        const Agent* agent = agent_of(v.pop_instance());
        int32_t spell = -1;
        if (agent) {
            for (const Message& message : agent->queue) {
                if (message.kind != Ai::ReadySpell) continue;
                spell = message.a;
                break;
            }
        }
        v.push_int(spell);
    });
    vm.register_external("NPC_HASSPELL", [this](DaedalusVm& v) {
        const int32_t id = v.pop_int();
        const Npc* npc = npc_of_instance(v.pop_instance());
        bool found = false;
        if (npc && catalog_) {
            for (const InventoryStack& stack : npc->inventory.stacks()) {
                const ItemDef* def = catalog_->def(stack.item);
                if (def && (def->main_flag & catalog_->constants().kat_rune) != 0 && def->spell == id) found = true;
            }
        }
        v.push_int(found ? 1 : 0);
    });
    vm.register_external("NPC_HASBODYFLAG", [this](DaedalusVm& v) {
        const int32_t flags = v.pop_int();
        DaedalusInstance* instance = v.pop_instance();
        int32_t state = 0;
        if (const Agent* agent = agent_of(instance)) {
            state = agent->body_state;
        } else if (instance && instance == hero_instance()) {
            state = hero_body_state();
        }
        v.push_int((flags & state) != 0 ? 1 : 0);
    });
    vm.register_external("NPC_PLAYANI", [this](DaedalusVm& v) {
        const std::string name = to_upper_ascii(v.pop_string());
        DaedalusInstance* instance = v.pop_instance();
        if (Agent* agent = agent_of(instance)) {
            const int32_t index = animation(*agent, name);
            if (index >= 0) play(*agent, index);
        } else if (hero_ && instance && instance == hero_instance() && hero_actor_ < scene_.actors.size()) {
            hero_->script_animation(scene_.actors[hero_actor_], name, false);
        }
    });
    vm.register_external("AI_SETNPCSTOSTATE", [this](DaedalusVm& v) {
        Message message;
        message.kind = Ai::SetNpcsToState;
        message.b = v.pop_int();
        message.a = v.pop_int();
        enqueue(v.pop_instance(), std::move(message));
    });
    vm.register_external("WLD_SPAWNNPCRANGE", [this](DaedalusVm& v) {
        const float radius = v.pop_float();
        const int32_t count = v.pop_int();
        const int32_t instance = v.pop_int();
        const uint32_t caster = actor_of(v.pop_instance());
        if (caster == kNone || caster >= scene_.actors.size() || count < 1) return;
        const Actor& actor = scene_.actors[caster];
        const auto& r = actor.transform.rotation;
        const Vec3& p = actor.transform.position;
        const Vec3 at{p.x + r[2] * kSpawnAhead, p.y + r[5] * kSpawnAhead, p.z + r[8] * kSpawnAhead};
        for (int32_t i = 0; i < count; ++i) {
            if (instance < 0 || static_cast<size_t>(instance) >= script_->symbols.size()) return;
            population_.npcs.emplace_back();
            Npc& npc = population_.npcs.back();
            if (!construct_npc(*vm_, static_cast<uint32_t>(instance), "", npc)) {
                population_.npcs.pop_back();
                return;
            }
            pending_spawns_.push_back(population_.npcs.size() - 1);
            pending_points_[population_.npcs.size() - 1] = Summon{at, caster, radius};
        }
    });
}

}
