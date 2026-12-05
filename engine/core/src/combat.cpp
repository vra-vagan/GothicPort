#include "gp/combat.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr size_t kFightLimbs = 4;

std::vector<float> numbers(const std::string& text) {
    std::vector<float> out;
    const char* p = text.c_str();
    while (*p) {
        while (*p && (*p == ' ' || *p == '\t' || *p == ',')) ++p;
        if (!*p) break;
        char* end = nullptr;
        const float value = std::strtof(p, &end);
        if (end == p) break;
        out.push_back(value);
        p = end;
    }
    return out;
}

float event_time(const ScriptAnimation& entry, const Animation& animation, float frame) {
    const float span = float(entry.last_frame - entry.first_frame);
    float position = span > 0 ? std::clamp((frame - 1.0f) / span, 0.0f, 1.0f) : 0.0f;
    if (entry.reverse) position = 1.0f - position;
    return position * animation.duration();
}

}

const char* weapon_mode_name(WeaponMode mode) {
    switch (mode) {
        case WeaponMode::None: return "NONE";
        case WeaponMode::Fist: return "FIST";
        case WeaponMode::Melee1H: return "1H";
        case WeaponMode::Melee2H: return "2H";
        case WeaponMode::Bow: return "BOW";
        case WeaponMode::Crossbow: return "CBOW";
        case WeaponMode::Magic: return "MAG";
    }
    return "?";
}

const char* weapon_mode_prefix(WeaponMode mode) {
    return mode == WeaponMode::None ? "" : weapon_mode_name(mode);
}

int32_t fight_mode_value(WeaponMode mode) {
    switch (mode) {
        case WeaponMode::None: return 0;
        case WeaponMode::Fist: return 1;
        case WeaponMode::Melee1H:
        case WeaponMode::Melee2H: return 2;
        case WeaponMode::Bow:
        case WeaponMode::Crossbow: return 5;
        case WeaponMode::Magic: return 7;
    }
    return 0;
}

WeaponMode weapon_mode_of_tag(std::string_view tag) {
    if (tag == "FIST") return WeaponMode::Fist;
    if (tag == "1H" || tag == "1HS") return WeaponMode::Melee1H;
    if (tag == "2H" || tag == "2HS") return WeaponMode::Melee2H;
    if (tag == "BOW") return WeaponMode::Bow;
    if (tag == "CBOW") return WeaponMode::Crossbow;
    if (tag == "MAG") return WeaponMode::Magic;
    return WeaponMode::None;
}

WeaponMode weapon_mode_of_item(const ItemDef& item) {
    switch (item.kind) {
        case ItemKind::MeleeOneHanded: return WeaponMode::Melee1H;
        case ItemKind::MeleeTwoHanded: return WeaponMode::Melee2H;
        case ItemKind::Bow: return WeaponMode::Bow;
        case ItemKind::Crossbow: return WeaponMode::Crossbow;
        case ItemKind::Rune:
        case ItemKind::Scroll: return WeaponMode::Magic;
        default: break;
    }
    return WeaponMode::Fist;
}

bool melee_mode(WeaponMode mode) {
    return mode == WeaponMode::Fist || mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H;
}

int AttackTiming::swing_at(float time) const {
    for (size_t i = 0; i < swings.size(); ++i) {
        if (time <= swings[i].hit_end) return int(i);
    }
    return -1;
}

bool AttackTiming::in_window(float time) const {
    for (const AttackSwing& swing : swings) {
        if (swing.window_end <= swing.window_begin) continue;
        if (time >= swing.window_begin && time <= swing.window_end) return true;
    }
    return false;
}

AttackTiming attack_timing(const ActorAsset& asset, int32_t animation) {
    AttackTiming timing;
    if (animation < 0 || size_t(animation) >= asset.animations.size()) return timing;
    const Animation& current = asset.animations[animation];
    const ScriptAnimation* entry = asset.find_entry(current.name);
    if (!entry) return timing;
    std::vector<float> hits;
    std::vector<float> ends;
    std::vector<float> windows;
    for (const ScriptEvent& event : entry->events) {
        if (event.type == "DEF_OPT_FRAME") {
            hits = numbers(event.slot);
        } else if (event.type == "DEF_HIT_END") {
            ends = numbers(event.slot);
        } else if (event.type == "DEF_WINDOW") {
            windows = numbers(event.slot);
        } else if (event.type == "DEF_HIT_LIMB") {
            timing.limb = event.slot;
            if (timing.limbs.empty()) timing.limbs.resize(kFightLimbs);
            if (!event.slot.empty()) timing.limbs[0] = event.slot;
            if (!event.item.empty()) timing.limbs[1] = event.item;
        } else if (event.type == "DEF_DIR") {
            timing.directions = event.slot;
        } else if (event.type == "DEF_DAM_MULTIPLY") {
            timing.sets_multiplier = true;
            timing.multiplier = float(std::atof(event.slot.c_str()));
        }
    }
    timing.limbs.erase(std::remove(timing.limbs.begin(), timing.limbs.end(), std::string{}), timing.limbs.end());
    const float duration = current.duration();
    if (hits.empty()) {
        if (windows.size() < 2) return timing;
        AttackSwing block;
        block.hit = -1;
        block.hit_end = duration;
        block.window_begin = event_time(*entry, current, windows[0]);
        block.window_end = event_time(*entry, current, windows[1]);
        timing.swings.push_back(block);
        return timing;
    }
    for (size_t i = 0; i < hits.size(); ++i) {
        AttackSwing swing;
        swing.hit = event_time(*entry, current, hits[i]);
        swing.hit_end = i < ends.size() ? event_time(*entry, current, ends[i]) : duration;
        if (2 * i + 1 < windows.size()) {
            swing.window_begin = event_time(*entry, current, windows[2 * i]);
            swing.window_end = event_time(*entry, current, windows[2 * i + 1]);
        }
        timing.swings.push_back(swing);
    }
    std::sort(timing.swings.begin(), timing.swings.end(),
              [](const AttackSwing& a, const AttackSwing& b) { return a.hit < b.hit; });
    return timing;
}

void apply_damages(int32_t damage_type, std::array<int32_t, kDamageIndexMax>& damage, int32_t total) {
    int32_t kinds = 0;
    for (size_t i = 0; i < kDamageIndexMax; ++i) {
        if (damage_type & (1 << i)) ++kinds;
    }
    if (kinds == 0) return;
    const int32_t share = int32_t(float(total) / float(kinds));
    for (size_t i = 0; i < kDamageIndexMax; ++i) {
        if ((damage_type & (1 << i)) && damage[i] == 0) damage[i] = share;
    }
}

Attack melee_attack(const Fighter& attacker, const ItemDef* weapon, WeaponMode mode) {
    Attack attack;
    attack.mode = mode;
    if (weapon) {
        attack.damage = weapon->damage;
        attack.damage_type = weapon->damage_type;
        attack.weapon = true;
        attack.weapon_flags = weapon->flags;
    } else {
        attack.damage = attacker.damage;
        attack.damage_type = attacker.damage_type;
    }
    int32_t total = 0;
    for (const int32_t value : attack.damage) total += value;
    attack.total = float(total);
    return attack;
}

Attack ranged_attack(const ItemDef* weapon, const ItemDef* munition, WeaponMode mode, bool gothic1) {
    Attack attack;
    attack.mode = mode;
    int32_t total = 0;
    if (weapon) {
        for (const int32_t value : weapon->damage) total += value;
    }
    attack.total = float(total);
    attack.damage_type = gothic1 ? (weapon ? weapon->damage_type : 0) : (1 << DamagePoint);
    if (munition) {
        attack.weapon = true;
        attack.weapon_flags = munition->flags;
    }
    return attack;
}

int32_t ranged_hit_chance(int32_t talent, float distance, float near, float far) {
    if (distance <= near) return int32_t(100.0f + float(talent - 100) * distance / near);
    return int32_t(float(talent) * (1.0f - distance / far));
}

namespace {

int32_t roll_percent(uint32_t& random) {
    random = random * 1664525u + 1013904223u;
    return int32_t((random >> 16) % 100);
}

constexpr int32_t kGothic1OneHanded = 0xe000;
constexpr int32_t kGothic1TwoHanded = 0x30000;
constexpr int32_t kGothic1Bow = 0x80000;
constexpr int32_t kGuildDementor = 47;
constexpr int32_t kGuildSummoned = 40;
constexpr int32_t kGuildSummonedSkeleton = 41;

}

bool ranged_hit_gothic1(int32_t dexterity, float distance, uint32_t& random) {
    const float chance = float((100 - dexterity) / 20) * distance * -0.01f + 100.0f;
    return float(roll_percent(random)) < chance;
}

int32_t critical_talent(int32_t weapon_flags, WeaponMode mode) {
    if (weapon_flags & kGothic1OneHanded) return 1;
    if (weapon_flags & kGothic1TwoHanded) return 2;
    if (weapon_flags & kGothic1Bow) return 3;
    if (mode == WeaponMode::Crossbow) return 4;
    return 0;
}

Hit resolve_hit(const Attack& attack, const Fighter& victim, uint32_t& random, const DamageRules& rules,
                const Fighter* attacker) {
    Hit result;
    result.hit = true;
    std::array<int32_t, kDamageIndexMax> damage = attack.damage;
    float total = attack.total;
    int32_t type = attack.damage_type;
    float multiplier = attack.multiplier;
    if (rules.gothic1) {
        if (attacker && !attacker->monster && attack.weapon) {
            const int32_t talent = critical_talent(attack.weapon_flags, attack.mode);
            if (talent > 0 && size_t(talent) < kHitChanceMax && roll_percent(random) < attacker->hitchance[size_t(talent)]) {
                multiplier *= float(rules.critical_multiplier);
                result.critical = true;
            }
        }
    } else if (attacker && !attacker->monster && !attack.spell &&
               (attack.mode == WeaponMode::None || attack.mode == WeaponMode::Fist || attack.mode == WeaponMode::Melee1H ||
                attack.mode == WeaponMode::Melee2H)) {
        int32_t chance = -1;
        if (attack.mode == WeaponMode::Melee1H) {
            chance = attacker->hitchance[1];
        } else if (attack.mode == WeaponMode::Melee2H) {
            chance = attacker->hitchance[2];
        } else if (attacker->true_guild == kGuildDementor || attacker->true_guild == kGuildSummoned ||
                   attacker->true_guild == kGuildSummonedSkeleton) {
            chance = 100;
        }
        if (chance < 0 || chance < roll_percent(random) + 1) result.full = false;
    }
    if (multiplier != 1.0f) {
        for (int32_t& value : damage) value = int32_t(float(value) * multiplier);
        total *= multiplier;
    }
    int32_t sum = 0;
    for (size_t i = 0; i < kDamageIndexMax; ++i) {
        if (type & (1 << i)) sum += damage[i];
    }
    const bool semi = attacker && attacker->semi_human;
    if (sum == 0) {
        if (attacker && !semi && !attack.spell && (rules.gothic1 || total == 0.0f)) {
            total = float(attacker->attribute[AttrStrength]);
        }
        apply_damages(type, damage, int32_t(total));
    }
    if (semi) {
        for (size_t i = 0; i < kDamageIndexMax; ++i) damage[i] += attacker->damage[i];
    }
    if (semi && !attack.spell) {
        const bool blunt = (type & (1 << DamageBlunt)) != 0;
        bool edge = (type & (1 << DamageEdge)) != 0;
        const bool point = (type & (1 << DamagePoint)) != 0;
        if (!blunt && !edge && !point && attacker->monster) {
            type |= 1 << DamageEdge;
            edge = true;
        }
        if (rules.gothic1) {
            const float kinds = float(int(blunt) + int(edge));
            if (kinds > 0) {
                const float share = float(attacker->attribute[AttrStrength]) / kinds;
                if (blunt) damage[DamageBlunt] = int32_t(share + float(damage[DamageBlunt]));
                if (edge) damage[DamageEdge] = int32_t(share + float(damage[DamageEdge]));
            }
        } else {
            const float kinds = float(int(blunt) + int(edge) + int(point));
            if (kinds > 0) {
                const float inverse = 1.0f / kinds;
                const float strength = float(attacker->attribute[AttrStrength]) * inverse;
                const float dexterity = float(attacker->attribute[AttrDexterity]) * inverse;
                if (blunt) damage[DamageBlunt] += int32_t(strength);
                if (edge) damage[DamageEdge] += int32_t(strength);
                if (point) damage[DamagePoint] += int32_t(dexterity);
            }
        }
    }
    bool none_protected = true;
    int32_t effective_sum = 0;
    for (size_t i = 0; i < kDamageIndexMax; ++i) {
        if ((type & (1 << i)) == 0) continue;
        const int32_t protection = victim.protection[i];
        if (protection < 1) {
            if (none_protected && protection < 0) result.immune = true;
        } else {
            none_protected = false;
        }
        const int32_t effective = std::max(0, damage[i] - protection);
        result.effective[i] = effective;
        effective_sum += effective;
    }
    int32_t dealt = std::max(0, effective_sum);
    if (rules.gothic1) {
        if (victim.player && dealt < 1) dealt = rules.minimal_damage;
    } else {
        if (!result.full) dealt = int32_t(float(dealt) * (float(rules.minimal_percent) * 0.01f));
        if (!attack.spell && dealt < rules.minimal_damage) dealt = rules.minimal_damage;
    }
    result.damage = result.immune || victim.immortal ? 0 : dealt;
    return result;
}

float FightRanges::reach(WeaponMode mode, const ItemDef* weapon) const { return base + weapon_reach(mode, weapon); }

float FightRanges::weapon_reach(WeaponMode mode, const ItemDef* weapon) const {
    if (weapon && (mode == WeaponMode::Melee1H || mode == WeaponMode::Melee2H)) return float(weapon->range);
    return fist;
}

bool in_hit_cone(const Vec3& origin, float yaw, float reach, float azimuth, float height, const Vec3& target,
                 float target_radius, float target_height) {
    const float dx = target.x - origin.x;
    const float dz = target.z - origin.z;
    const float distance = std::sqrt(dx * dx + dz * dz);
    if (distance > reach + target_radius) return false;
    if (target.y > origin.y + height) return false;
    if (target.y + target_height < origin.y) return false;
    if (distance < 1e-3f) return true;
    const float forward_x = std::sin(yaw);
    const float forward_z = std::cos(yaw);
    const float cosine = (dx * forward_x + dz * forward_z) / distance;
    const float limit = std::cos(std::clamp(azimuth, 0.0f, kPi));
    if (cosine >= limit) return true;
    const float side = std::fabs(dx * forward_z - dz * forward_x);
    const float ahead = dx * forward_x + dz * forward_z;
    return ahead > 0 && side <= target_radius;
}

void AttitudeTable::reset(int32_t guilds, int32_t humans) {
    guilds_ = std::max(guilds, 0);
    humans_ = std::clamp(humans, 0, guilds_);
    matrix_.assign(size_t(guilds_) * size_t(guilds_), int8_t(kAttitudeNeutral));
}

void AttitudeTable::seed(const std::vector<int32_t>& guild_attitudes) {
    if (humans_ <= 0) return;
    for (int32_t a = 0; a < humans_; ++a) {
        for (int32_t b = 0; b < humans_; ++b) {
            const size_t index = size_t(a) * size_t(humans_) + size_t(b);
            if (index >= guild_attitudes.size()) continue;
            set(a, b, guild_attitudes[index]);
        }
    }
}

void AttitudeTable::set(int32_t from, int32_t to, int32_t attitude) {
    if (from < 0 || to < 0 || from >= guilds_ || to >= guilds_) return;
    matrix_[size_t(from) * size_t(guilds_) + size_t(to)] = int8_t(attitude);
}

int32_t AttitudeTable::get(int32_t from, int32_t to) const {
    if (from < 0 || to < 0 || from >= guilds_ || to >= guilds_) return kAttitudeNeutral;
    return matrix_[size_t(from) * size_t(guilds_) + size_t(to)];
}

const char* attitude_name(int32_t attitude) {
    switch (attitude) {
        case kAttitudeHostile: return "HOSTILE";
        case kAttitudeAngry: return "ANGRY";
        case kAttitudeNeutral: return "NEUTRAL";
        case kAttitudeFriendly: return "FRIENDLY";
        default: break;
    }
    return "?";
}

}
