#pragma once

#include "gp/actor.h"
#include "gp/item.h"
#include "gp/math.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace gp {

constexpr size_t kDamageIndexMax = 8;
constexpr size_t kAttributeMax = 8;
constexpr size_t kHitChanceMax = 5;

enum DamageIndex : size_t {
    DamageBarrier = 0,
    DamageBlunt = 1,
    DamageEdge = 2,
    DamageFire = 3,
    DamageFly = 4,
    DamageMagic = 5,
    DamagePoint = 6,
    DamageFall = 7,
};

enum AttributeIndex : size_t {
    AttrHitpoints = 0,
    AttrHitpointsMax = 1,
    AttrMana = 2,
    AttrManaMax = 3,
    AttrStrength = 4,
    AttrDexterity = 5,
};

enum class WeaponMode : uint8_t { None, Fist, Melee1H, Melee2H, Bow, Crossbow, Magic };

const char* weapon_mode_name(WeaponMode mode);
const char* weapon_mode_prefix(WeaponMode mode);
int32_t fight_mode_value(WeaponMode mode);
WeaponMode weapon_mode_of_tag(std::string_view tag);
WeaponMode weapon_mode_of_item(const ItemDef& item);
bool melee_mode(WeaponMode mode);

struct AttackSwing {
    float hit = 0;
    float hit_end = 0;
    float window_begin = 0;
    float window_end = 0;
};

struct AttackTiming {
    std::vector<AttackSwing> swings;
    std::string limb;
    std::vector<std::string> limbs;
    std::string directions;
    bool sets_multiplier = false;
    float multiplier = 1.0f;

    bool valid() const { return !swings.empty(); }
    float duration() const { return swings.empty() ? 0 : swings.back().hit_end; }
    int swing_at(float time) const;
    bool in_window(float time) const;
};

AttackTiming attack_timing(const ActorAsset& asset, int32_t animation);

struct Fighter {
    std::array<int32_t, kAttributeMax> attribute{};
    std::array<int32_t, kDamageIndexMax> protection{};
    std::array<int32_t, kDamageIndexMax> damage{};
    std::array<int32_t, kHitChanceMax> hitchance{};
    int32_t damage_type = 0;
    int32_t guild = 0;
    int32_t true_guild = 0;
    int32_t level = 0;
    bool monster = false;
    bool semi_human = true;
    bool human = true;
    bool immortal = false;
    bool player = false;

    bool alive() const { return attribute[AttrHitpoints] > 0; }
};

struct DamageRules {
    bool gothic1 = false;
    int32_t minimal_damage = 0;
    int32_t minimal_percent = 100;
    int32_t critical_multiplier = 1;
};

struct Attack {
    std::array<int32_t, kDamageIndexMax> damage{};
    float total = 0;
    int32_t damage_type = 0;
    float multiplier = 1.0f;
    WeaponMode mode = WeaponMode::None;
    int32_t weapon_flags = 0;
    bool weapon = false;
    bool spell = false;
    bool dont_kill = false;
    bool directed = false;
    Vec3 direction{};
};

struct Hit {
    bool hit = false;
    bool immune = false;
    bool full = true;
    bool critical = false;
    int32_t damage = 0;
    std::array<int32_t, kDamageIndexMax> effective{};
};

void apply_damages(int32_t damage_type, std::array<int32_t, kDamageIndexMax>& damage, int32_t total);
Attack melee_attack(const Fighter& attacker, const ItemDef* weapon, WeaponMode mode);
Attack ranged_attack(const ItemDef* weapon, const ItemDef* munition, WeaponMode mode, bool gothic1);
int32_t ranged_hit_chance(int32_t talent, float distance, float near, float far);
bool ranged_hit_gothic1(int32_t dexterity, float distance, uint32_t& random);
int32_t critical_talent(int32_t weapon_flags, WeaponMode mode);
Hit resolve_hit(const Attack& attack, const Fighter& victim, uint32_t& random, const DamageRules& rules = {},
                const Fighter* attacker = nullptr);

struct FightRanges {
    float base = 0;
    float fist = 0;
    float away = 0;
    float sword_1h = 0;
    float axe_1h = 0;
    float sword_2h = 0;
    float axe_2h = 0;

    float reach(WeaponMode mode, const ItemDef* weapon) const;
    float weapon_reach(WeaponMode mode, const ItemDef* weapon) const;
    float approach() const { return base + away; }
};

bool in_hit_cone(const Vec3& origin, float yaw, float reach, float azimuth, float height, const Vec3& target,
                 float target_radius, float target_height);

class AttitudeTable {
public:
    void reset(int32_t guilds, int32_t humans);
    void seed(const std::vector<int32_t>& guild_attitudes);
    void set(int32_t from, int32_t to, int32_t attitude);
    int32_t get(int32_t from, int32_t to) const;
    int32_t guilds() const { return guilds_; }

private:
    int32_t guilds_ = 0;
    int32_t humans_ = 0;
    std::vector<int8_t> matrix_;
};

constexpr int32_t kAttitudeHostile = 0;
constexpr int32_t kAttitudeAngry = 1;
constexpr int32_t kAttitudeNeutral = 2;
constexpr int32_t kAttitudeFriendly = 3;

const char* attitude_name(int32_t attitude);

}
