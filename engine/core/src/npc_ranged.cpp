#include "gp/npc_ai.h"
#include "gp/audio.h"

#include <algorithm>
#include <cmath>

namespace gp {

namespace {

constexpr float kPi = 3.14159265f;
constexpr float kDegrees = kPi / 180.0f;
constexpr float kArrowSpeed = 2000.0f;
constexpr float kTrailSegmentTime = 100.0f;
constexpr float kTrailFade = 0.3f;
constexpr float kTrailAlpha = 255.0f;
constexpr size_t kTrailSegments = 64;
constexpr float kArrowGravity = 981.0f;
constexpr float kArrowFade = 0.05f;
constexpr float kArrowNpcLife = 0.05f;
constexpr float kArrowStick = 15.0f;
constexpr float kArrowBounce = 0.8f;
constexpr float kMinRadius = 20.0f;
constexpr float kHandHeight = 150.0f;
constexpr float kFocusAzimuth = 30.0f * kDegrees;
constexpr float kFocusElevation = 50.0f * kDegrees;
constexpr float kFocusRange = 3000.0f;
constexpr float kShootAzimuth = 5.0f * kDegrees;
constexpr float kAttackTimer = 3.0f;
constexpr double kThreatInterval = 1.0;
constexpr int32_t kTalentBow = 3;
constexpr int32_t kTalentCrossbow = 4;
constexpr float kArrowLifeCut = 0.1f;
constexpr int32_t kMetalArmour = 2;

Vec3 sub(const Vec3& a, const Vec3& b) { return Vec3{a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 add(const Vec3& a, const Vec3& b) { return Vec3{a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 scaled(const Vec3& a, float k) { return Vec3{a.x * k, a.y * k, a.z * k}; }
float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length(const Vec3& a) { return std::sqrt(dot(a, a)); }

const char* bow_prefix(WeaponMode mode) { return mode == WeaponMode::Crossbow ? "CBOW" : "BOW"; }

}

Npc* NpcSimulation::npc_of_actor(uint32_t actor) {
    if (actor == hero_body_actor()) return population_.hero < population_.npcs.size() ? &population_.npcs[population_.hero] : nullptr;
    for (Agent& agent : agents_) {
        if (agent.actor == actor) return agent.npc < population_.npcs.size() ? &population_.npcs[agent.npc] : nullptr;
    }
    return nullptr;
}

const Npc* NpcSimulation::npc_of_actor(uint32_t actor) const {
    return const_cast<NpcSimulation*>(this)->npc_of_actor(actor);
}

GuildMovement NpcSimulation::movement_of_actor(uint32_t actor) const {
    const Npc* npc = npc_of_actor(actor);
    return npc ? population_.movement_of(*npc) : GuildMovement{};
}

const ItemDef* NpcSimulation::ranged_weapon(uint32_t actor) const {
    const Npc* npc = npc_of_actor(actor);
    if (!npc || !catalog_) return nullptr;
    const int32_t item = npc->inventory.equipped(EquipSlot::Ranged);
    return item >= 0 ? catalog_->def(item) : nullptr;
}

WeaponMode NpcSimulation::actor_weapon(uint32_t actor) const {
    if (actor == hero_actor_) return hero_ ? hero_->weapon() : WeaponMode::None;
    for (const Agent& agent : agents_) {
        if (agent.actor == actor) return agent.weapon;
    }
    return WeaponMode::None;
}

Vec3 NpcSimulation::actor_center(uint32_t actor) const {
    const Actor& a = scene_.actors[actor];
    const ModelHierarchy& hierarchy = scene_.assets[a.asset].hierarchy;
    const Aabb& box = hierarchy.bbox;
    const float middle = box.max.y > box.min.y ? hierarchy.root_translation.y + (box.min.y + box.max.y) * 0.5f : 90.0f;
    return Vec3{a.transform.position.x, a.transform.position.y + middle * a.scale.y, a.transform.position.z};
}

Vec3 NpcSimulation::actor_origin(uint32_t actor) const {
    const Actor& a = scene_.actors[actor];
    const ActorAsset& asset = scene_.assets[a.asset];
    const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
    return Vec3{a.transform.position.x, a.transform.position.y + root * a.scale.y, a.transform.position.z};
}

bool NpcSimulation::has_munition(uint32_t actor) const {
    const ItemDef* weapon = ranged_weapon(actor);
    if (!weapon || !catalog_) return false;
    if ((weapon->flags & catalog_->constants().create_ammo) != 0) return true;
    if (munition_in_hand(actor, weapon->munition)) return true;
    const Npc* npc = npc_of_actor(actor);
    return npc && weapon->munition >= 0 && npc->inventory.count(weapon->munition) > 0;
}

void NpcSimulation::trail_step(Arrow& arrow, float dt) {
    const float fade = dt * 1000.0f * kTrailFade;
    for (TrailPoint& point : arrow.trail) point.alpha -= fade;
    while (!arrow.trail.empty() && arrow.trail.front().alpha < 0) arrow.trail.erase(arrow.trail.begin());
    arrow.trail_timer -= dt * 1000.0f;
    if (arrow.trail_timer > 0) return;
    arrow.trail_timer = kTrailSegmentTime;
    if (arrow.trail.size() < kTrailSegments) arrow.trail.push_back(TrailPoint{arrow.position, kTrailAlpha});
}

bool NpcSimulation::munition_in_hand(uint32_t actor, int32_t munition) const {
    if (actor >= scene_.actors.size() || munition < 0) return false;
    for (const HeldItem& held : scene_.actors[actor].held) {
        if (held.item == munition && (held.slot == "ZS_RIGHTHAND" || held.slot == "ZS_LEFTHAND")) return true;
    }
    return false;
}

void NpcSimulation::munition_event(uint32_t actor, const AnimationEvent& event) {
    if (actor >= scene_.actors.size() || !catalog_) return;
    const ItemDef* weapon = ranged_weapon(actor);
    if (!weapon || weapon->munition < 0) return;
    const int32_t munition = weapon->munition;
    const bool create = (weapon->flags & catalog_->constants().create_ammo) != 0;
    Npc* npc = npc_of_actor(actor);
    Actor& body = scene_.actors[actor];
    if (event.type == "DEF_PLACE_MUNITION") {
        if (event.slot != "ZS_RIGHTHAND" && event.slot != "ZS_LEFTHAND") return;
        if (munition_in_hand(actor, munition)) return;
        for (const HeldItem& held : body.held) {
            if (held.slot == event.slot) return;
        }
        const ItemDef* def = catalog_->def(munition);
        const int node = scene_.assets[body.asset].hierarchy.find(event.slot);
        if (!def || node < 0) return;
        const int32_t mesh = scene_.ensure_held_mesh(vfs_, def->visual, node);
        if (mesh < 0) return;
        if (!create) {
            if (!npc || npc->inventory.count(munition) <= 0) return;
            npc->inventory.remove(munition, 1);
        }
        body.held.push_back(scene_.make_held(mesh, munition, event.slot));
        return;
    }
    for (size_t i = 0; i < body.held.size(); ++i) {
        const HeldItem& held = body.held[i];
        if (held.item != munition || (held.slot != "ZS_RIGHTHAND" && held.slot != "ZS_LEFTHAND")) continue;
        body.held.erase(body.held.begin() + std::ptrdiff_t(i));
        if (!create && npc) npc->inventory.add(munition, 1);
        return;
    }
}

void NpcSimulation::aim_threat(uint32_t shooter, uint32_t target) {
    if (target == kNone || target == hero_actor_) return;
    if (target != threat_target_) {
        threat_target_ = target;
        threat_time_ = -1000;
    }
    if (threat_clock_ - threat_time_ < kThreatInterval) return;
    threat_time_ = threat_clock_;
    const int32_t perception = constant("PERC_ASSESSTHREAT", 10);
    for (Agent& agent : agents_) {
        if (agent.actor == target && !agent.dead) send_perception(agent, perception, shooter, target);
    }
}

bool NpcSimulation::shoot_arrow(uint32_t shooter, uint32_t target) {
    if (shooter >= scene_.actors.size() || !catalog_) return false;
    const WeaponMode mode = actor_weapon(shooter);
    if (mode != WeaponMode::Bow && mode != WeaponMode::Crossbow) return false;
    const ItemDef* weapon = ranged_weapon(shooter);
    Npc* npc = npc_of_actor(shooter);
    if (!weapon || !npc || weapon->munition < 0) return false;
    const ItemDef* munition = catalog_->def(weapon->munition);
    if (!munition) return false;
    const char* slot = mode == WeaponMode::Bow ? "ZS_RIGHTHAND" : "ZS_LEFTHAND";
    auto& held = scene_.actors[shooter].held;
    const auto loaded = std::find_if(held.begin(), held.end(), [&](const HeldItem& item) {
        return item.item == weapon->munition && item.slot == slot;
    });
    if (loaded == held.end()) return false;
    held.erase(loaded);
    const Actor& actor = scene_.actors[shooter];
    const ActorAsset& asset = scene_.assets[actor.asset];
    Vec3 start{actor.transform.position.x, actor.transform.position.y + kHandHeight * actor.scale.y,
               actor.transform.position.z};
    const auto& r = actor.transform.rotation;
    Vec3 direction{r[2], r[5], r[8]};
    const int node = asset.hierarchy.find("ZS_RIGHTHAND");
    if (node >= 0) {
        const auto pose = actor_pose(asset, actor);
        if (size_t(node) < pose.size()) {
            const Matrix4& m = pose[size_t(node)];
            const Vec3 local = m.translation();
            const Vec3& k = actor.scale;
            start = Vec3{actor.transform.position.x + r[0] * local.x * k.x + r[1] * local.y * k.y + r[2] * local.z * k.z,
                         actor.transform.position.y + r[3] * local.x * k.x + r[4] * local.y * k.y + r[5] * local.z * k.z,
                         actor.transform.position.z + r[6] * local.x * k.x + r[7] * local.y * k.y + r[8] * local.z * k.z};
            const Vec3 axis{-m.m[0], -m.m[4], -m.m[8]};
            const Vec3 world{r[0] * axis.x + r[1] * axis.y + r[2] * axis.z, r[3] * axis.x + r[4] * axis.y + r[5] * axis.z,
                             r[6] * axis.x + r[7] * axis.y + r[8] * axis.z};
            if (length(world) > 1e-4f) direction = world;
        }
    }
    if (target != kNone && target < scene_.actors.size()) {
        const Vec3 to = sub(actor_origin(target), start);
        if (length(to) > 1.0f) direction = to;
    }
    const float l = length(direction);
    direction = l > 0 ? scaled(direction, 1.0f / l) : Vec3{0, 0, 1};
    Arrow arrow;
    arrow.visual = munition->visual;
    arrow.position = start;
    arrow.direction = direction;
    arrow.velocity = scaled(direction, kArrowSpeed);
    arrow.shooter = shooter;
    arrow.target = target;
    arrow.attack = ranged_attack(weapon, munition, mode, gothic1_);
    arrow.talent = mode == WeaponMode::Bow ? kTalentBow : kTalentCrossbow;
    arrow.material = munition->material;
    arrow.ignore.push_back(shooter);
    arrow.trail_timer = kTrailSegmentTime;
    arrows_.push_back(std::move(arrow));
    if (shooter == hero_actor_) ++hero_rumble_.shots;
    return true;
}

void NpcSimulation::update_arrows(float dt) {
    threat_clock_ += dt;
    const float near = float(constant("RANGED_CHANCE_MINDIST", 1000));
    const float far = float(constant("RANGED_CHANCE_MAXDIST", 10000));
    for (Arrow& arrow : arrows_) {
        if (arrow.collided) {
            arrow.life -= dt * kArrowFade;
            arrow.alpha = (std::sin(std::max(arrow.life, 0.0f) * kPi - kPi * 0.5f) + 1.0f) * 0.5f;
        }
        trail_step(arrow, dt);
        if (!arrow.flying) continue;
        if (arrow.gravity) arrow.velocity.y -= kArrowGravity * dt;
        const Vec3 from = arrow.position;
        const Vec3 step = scaled(arrow.velocity, dt);
        const Vec3 to = add(from, step);
        const float step_length = length(step);
        if (step_length <= 0.0f) continue;
        if (projectile_hook_) projectile_hook_(from, to, arrow.shooter);
        float best = 1.0f;
        uint32_t victim = kNone;
        const bool any = arrow.shooter == hero_actor_ || arrow.target == kNone;
        for (uint32_t i = 0; i < scene_.actors.size(); ++i) {
            if (std::find(arrow.ignore.begin(), arrow.ignore.end(), i) != arrow.ignore.end()) continue;
            if (!any && i != arrow.target) {
                const Npc* npc = npc_of_actor(i);
                if (!npc || !monster_guild(npc->true_guild)) continue;
            }
            const Actor& a = scene_.actors[i];
            const ModelHierarchy& hierarchy = scene_.assets[a.asset].hierarchy;
            const Aabb& box = hierarchy.collision_bbox;
            float radius = kMinRadius;
            float bottom = 0;
            float top = 180.0f * a.scale.y;
            if (box.max.x > box.min.x) {
                radius = std::max(kMinRadius, std::max(box.max.x - box.min.x, box.max.z - box.min.z) * 0.5f *
                                                  std::max(a.scale.x, a.scale.z));
                bottom = (hierarchy.root_translation.y + box.min.y) * a.scale.y;
                top = (hierarchy.root_translation.y + box.max.y) * a.scale.y;
            }
            const Vec3& p = a.transform.position;
            const float dx = step.x;
            const float dz = step.z;
            const float denom = dx * dx + dz * dz;
            float t = denom > 0 ? ((p.x - from.x) * dx + (p.z - from.z) * dz) / denom : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            const Vec3 at = add(from, scaled(step, t));
            if (std::hypot(at.x - p.x, at.z - p.z) > radius || at.y < p.y + bottom || at.y > p.y + top) continue;
            if (t < best) {
                best = t;
                victim = i;
            }
        }
        Vec3 hit;
        Vec3 normal{0, 1, 0};
        MaterialGroup group = MaterialGroup::Undefined;
        bool wall = light_->trace(from, to, hit, normal, false, nullptr, &group);
        float wall_t = wall ? length(sub(hit, from)) / step_length : 1.0f;
        float object_t = 2.0f;
        Vec3 object_normal{0, 1, 0};
        uint32_t object = 0;
        const bool on_object = collision_ && collision_->first_hit(from, to, object_t, &object_normal, &object) &&
                               (!wall || object_t < wall_t);
        if (victim != kNone && (!wall || best <= wall_t) && (!on_object || best <= object_t)) {
            arrow.ignore.push_back(victim);
            arrow.position = add(from, scaled(step, best));
            arrow_sound(arrow, arrow.position, 1, armour_sound_material(victim), false);
            const Vec3 shooter_at = arrow.shooter < scene_.actors.size() ? actor_origin(arrow.shooter) : arrow.position;
            const float distance = length(sub(actor_origin(victim), shooter_at));
            const Fighter shooter = fighter_of_actor(arrow.shooter);
            bool struck = false;
            if (gothic1_) {
                struck = ranged_hit_gothic1(shooter.attribute[AttrDexterity], distance, random_);
            } else {
                const bool bow = arrow.shooter < scene_.actors.size() && actor_weapon(arrow.shooter) == WeaponMode::Bow;
                const int32_t talent = bow ? kTalentBow : kTalentCrossbow;
                const int32_t chance = ranged_hit_chance(shooter.hitchance[size_t(talent)], distance, near, far);
                struck = int32_t(random01() * 100.0f) < chance;
            }
            if (struck) {
                apply_hit(arrow.shooter, victim, arrow.attack, std::atan2(arrow.direction.x, arrow.direction.z), false);
            } else if (gothic1_ && instance_of_actor(victim)) {
                sound_perception(perc_fight_sound_, arrow.shooter, scene_.actors[victim].transform.position, arrow.shooter,
                                 victim);
            }
            arrow.collided = true;
            arrow_dust_.push_back(arrow.position);
            if (!gothic1_ && !struck && armour_sound_material(victim) == kMetalArmour) {
                const Vec3 centre = actor_center(victim);
                Vec3 away = sub(arrow.position, centre);
                away.y = 0;
                const float l = length(away);
                const Vec3 n = l > 0.0f ? scaled(away, 1.0f / l) : scaled(arrow.direction, -1.0f);
                const float along = dot(arrow.velocity, n);
                arrow.velocity = sub(arrow.velocity, scaled(n, 2.0f * along));
                arrow.gravity = true;
                continue;
            }
            arrow.flying = false;
            if (arrow.life > kArrowLifeCut) arrow.life = kArrowNpcLife;
            continue;
        }
        if (on_object) {
            bool wood = false;
            int32_t medium = 1;
            int32_t material = kNoSoundMaterial;
            arrow_object(object, wood, medium, material);
            const Vec3 at = add(from, scaled(step, object_t));
            arrow_sound(arrow, at, medium, material, false);
            if (gothic1_) arrow_damages_object(arrow, object);
            const bool first = !arrow.collided;
            arrow.collided = true;
            arrow_dust_.push_back(at);
            if (first && wood) {
                arrow.position = add(at, scaled(arrow.direction, kArrowStick));
                arrow.flying = false;
                continue;
            }
            const float along = dot(arrow.velocity, object_normal);
            arrow.velocity = sub(arrow.velocity, scaled(object_normal, 2.0f * along));
            arrow.gravity = true;
            arrow.position = add(at, object_normal);
            continue;
        }
        if (wall) {
            arrow_sound(arrow, hit, 3, sound_material(group), true);
            const bool first = !arrow.collided;
            arrow.collided = true;
            arrow_dust_.push_back(hit);
            if (first && group == MaterialGroup::Wood) {
                arrow.position = add(hit, scaled(arrow.direction, kArrowStick));
                arrow.flying = false;
                continue;
            }
            const float along = dot(arrow.velocity, normal);
            arrow.velocity = scaled(sub(arrow.velocity, scaled(normal, 2.0f * along)), kArrowBounce);
            arrow.gravity = true;
            arrow.position = add(hit, normal);
            continue;
        }
        arrow.position = to;
        const float speed = length(arrow.velocity);
        if (speed > 1.0f) arrow.direction = scaled(arrow.velocity, 1.0f / speed);
    }
    arrows_.erase(std::remove_if(arrows_.begin(), arrows_.end(), [](const Arrow& a) { return a.collided && a.life <= 0.0f; }),
                  arrows_.end());
}

void NpcSimulation::arrow_damages_object(const Arrow& arrow, uint32_t instance) {
    const SceneGeometry* scene = collision_ ? collision_->scene() : nullptr;
    if (!vob_damage_hook_ || !scene || instance >= scene->instance_vob.size()) return;
    const uint32_t vob = scene->instance_vob[instance];
    if (vob == kNoVob) return;
    int32_t sum = 0;
    for (const int32_t value : arrow.attack.damage) sum += value;
    vob_damage_hook_(vob, float(sum), uint32_t(arrow.attack.damage_type), arrow.shooter);
}

void NpcSimulation::arrow_sound(const Arrow& arrow, const Vec3& at, int32_t medium, int32_t material, bool level) {
    HitSound sound;
    sound.position = at;
    sound.velocity = arrow.velocity;
    sound.medium = 1;
    sound.material = arrow.material;
    sound.other_medium = medium;
    sound.other_material = material;
    sound.level = level;
    hit_sounds_.push_back(sound);
}

int32_t NpcSimulation::armour_sound_material(uint32_t actor) const {
    const Npc* npc = npc_of_actor(actor);
    if (!npc || !catalog_) return 0;
    const int32_t armour = npc->inventory.equipped(EquipSlot::Armor);
    const ItemDef* def = armour >= 0 ? catalog_->def(armour) : nullptr;
    return def ? def->material : 0;
}

bool NpcSimulation::arrow_object(uint32_t instance, bool& wood, int32_t& medium, int32_t& material) const {
    wood = false;
    medium = 1;
    material = kNoSoundMaterial;
    const SceneGeometry* scene = collision_ ? collision_->scene() : nullptr;
    if (!scene || instance >= scene->instances.size()) return false;
    const uint32_t vob = instance < scene->instance_vob.size() ? scene->instance_vob[instance] : kNoVob;
    if (mob_scene_ && vob != kNoVob) {
        for (const gp::Mob& mob : mob_scene_->mobs()) {
            if (mob.vob != vob) continue;
            material = int32_t(mob.material);
            break;
        }
    }
    const MeshAsset& asset = scene->assets[scene->instances[instance].asset];
    if (visual_kind(asset.name) != VisualKind::Mesh) return true;
    bool first = material == kNoSoundMaterial;
    for (uint32_t r = 0; r < asset.range_count; ++r) {
        const DrawRange& range = scene->asset_ranges[asset.first_range + r];
        if (range.material >= scene->materials.size()) continue;
        const Material& m = scene->materials[range.material];
        if (m.group == MaterialGroup::Wood) wood = true;
        if (first && !m.disable_collision) {
            material = sound_material(m.group);
            first = false;
        }
    }
    return true;
}

void NpcSimulation::leave_aim(Agent& agent) {
    if (agent.bow_stage == 0) return;
    Actor& actor = scene_.actors[agent.actor];
    stop_combine(actor.point);
    const std::string p = bow_prefix(agent.weapon);
    const int32_t out = animation(agent, "T_" + p + "AIM_2_" + p + "RUN");
    if (agent.bow_stage == 2 && out >= 0) {
        play(agent, out);
    } else {
        play_stand(agent);
    }
    agent.bow_stage = 0;
}

bool NpcSimulation::ranged_fight(Agent& agent, float dt) {
    if (!has_munition(agent.actor)) {
        leave_aim(agent);
        set_fight_mode(agent, WeaponMode::None);
        return true;
    }
    if (agent.bow_stage == 1 || agent.bow_stage >= 3) return bow_attack(agent, dt);
    if (!can_see(agent.actor, agent.enemy, true)) {
        leave_aim(agent);
        start_fight_move(agent, FightMove::Run);
        if (agent.move == FightMove::Run && run_move(agent, dt)) agent.move = FightMove::None;
        return false;
    }
    const Vec3 p = actor_origin(agent.actor);
    const Vec3 e = actor_origin(agent.enemy);
    const float azimuth = std::remainder(std::atan2(e.x - p.x, e.z - p.z) - agent.yaw, 2.0f * kPi);
    const float elevation = std::atan2(e.y - p.y, std::hypot(e.x - p.x, e.z - p.z));
    const bool focus = std::fabs(azimuth) < kFocusAzimuth && std::fabs(elevation) < kFocusElevation &&
                       length(sub(e, p)) < kFocusRange;
    if (!focus) {
        leave_aim(agent);
        start_fight_move(agent, FightMove::Turn);
        return false;
    }
    if (agent.bow_stage == 0) agent.bow_timer = kAttackTimer;
    return bow_attack(agent, dt);
}

bool NpcSimulation::bow_attack(Agent& agent, float dt) {
    Actor& actor = scene_.actors[agent.actor];
    const std::string p = bow_prefix(agent.weapon);
    switch (agent.bow_stage) {
        case 0: {
            const int32_t in = animation(agent, "T_" + p + "RUN_2_" + p + "AIM");
            agent.bow_stage = 1;
            if (in >= 0) {
                play(agent, in);
                return false;
            }
            [[fallthrough]];
        }
        case 1: {
            const int32_t in = animation(agent, "T_" + p + "RUN_2_" + p + "AIM");
            if (in >= 0 && playing(agent, in)) return false;
            play_stand(agent);
            prepare_combine(scene_.assets[actor.asset], vfs_, "S_" + p + "AIM", actor.point);
            agent.bow_stage = 2;
            return false;
        }
        case 2: {
            if (agent.enemy == kNone || agent.enemy >= scene_.actors.size()) {
                leave_aim(agent);
                return true;
            }
            aim_threat(agent.actor, agent.enemy);
            const Vec3 at = actor_origin(agent.actor);
            const Vec3 e = actor_origin(agent.enemy);
            const float yaw = std::atan2(e.x - at.x, e.z - at.z);
            const float azimuth = std::remainder(yaw - agent.yaw, 2.0f * kPi);
            const float elevation = std::atan2(e.y - at.y, std::hypot(e.x - at.x, e.z - at.z));
            const float x = azimuth / kDegrees / 90.0f + 0.5f;
            const float y = 1.0f - (elevation / kDegrees / 90.0f + 0.5f);
            if (x >= 0 && x <= 1 && y >= 0 && y <= 1) {
                aim_combine(actor.point, x, y);
            } else {
                turn_to(agent, yaw, dt);
            }
            bool shoot = false;
            uint32_t target = agent.enemy;
            if (std::fabs(azimuth) < kShootAzimuth && can_see(agent.actor, agent.enemy, true)) {
                shoot = true;
            } else {
                turn_to(agent, yaw, dt);
                agent.bow_timer -= dt;
                if (agent.bow_timer <= 0) shoot = true;
            }
            if (!shoot) return false;
            shoot_arrow(agent.actor, target);
            stop_combine(actor.point);
            const int32_t shot = animation(agent, "S_" + p + "SHOOT");
            if (shot >= 0) play(agent, shot);
            agent.bow_stage = 3;
            return false;
        }
        case 3: {
            const int32_t reload = animation(agent, "T_" + p + "RELOAD");
            agent.bow_stage = 4;
            if (reload >= 0) {
                play(agent, reload);
                return false;
            }
            [[fallthrough]];
        }
        default: {
            const int32_t reload = animation(agent, "T_" + p + "RELOAD");
            if (reload >= 0 && playing(agent, reload)) return false;
            play_stand(agent);
            prepare_combine(scene_.assets[actor.asset], vfs_, "S_" + p + "AIM", actor.point);
            agent.bow_stage = 2;
            agent.bow_timer = kAttackTimer;
            return true;
        }
    }
}

}
