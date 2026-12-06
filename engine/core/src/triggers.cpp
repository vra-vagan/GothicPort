#include "gp/triggers.h"

#include "gp/zones.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace gp {
namespace {

constexpr float kPi = 3.14159265f;
constexpr int kMaxDepth = 64;
constexpr float kNoTimer = -1.0f;
constexpr int32_t kProjectileCause = -2;

constexpr uint8_t kStartEnabled = 1;
constexpr uint8_t kSendUntrigger = 4;
constexpr uint8_t kReactTrigger = 1;
constexpr uint8_t kReactTouch = 2;
constexpr uint8_t kReactDamage = 4;
constexpr uint32_t kDamageFire = 8;
constexpr uint8_t kRespondObject = 8;
constexpr uint8_t kRespondPlayer = 16;
constexpr uint8_t kRespondNpc = 32;

constexpr uint32_t kToggle = 0;
constexpr uint32_t kTriggerControl = 1;
constexpr uint32_t kOpenTime = 2;
constexpr uint32_t kLoop = 3;
constexpr uint32_t kSingleKeys = 4;

constexpr size_t kSfxOpenStart = 0;
constexpr size_t kSfxOpenEnd = 1;
constexpr size_t kSfxMoving = 2;
constexpr size_t kSfxCloseStart = 3;
constexpr size_t kSfxCloseEnd = 4;
constexpr size_t kSfxUnlock = 6;
constexpr size_t kSfxUseLocked = 7;

using Rows = std::array<float, 12>;

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

Rows rows_of(const Transform& t) {
    const auto& r = t.rotation;
    return Rows{r[0], r[1], r[2], t.position.x, r[3], r[4], r[5], t.position.y, r[6], r[7], r[8], t.position.z};
}

Transform transform_of(const Rows& m) {
    Transform t;
    t.rotation = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
    t.position = Vec3{m[3], m[7], m[11]};
    return t;
}

Rows multiply(const Rows& a, const Rows& b) {
    Rows out{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            float v = a[size_t(r) * 4 + 0] * b[size_t(c)] + a[size_t(r) * 4 + 1] * b[4 + size_t(c)] +
                      a[size_t(r) * 4 + 2] * b[8 + size_t(c)];
            if (c == 3) v += a[size_t(r) * 4 + 3];
            out[size_t(r) * 4 + size_t(c)] = v;
        }
    }
    return out;
}

Rows inverse(const Rows& m) {
    const float a = m[0], b = m[1], c = m[2], d = m[4], e = m[5], f = m[6], g = m[8], h = m[9], i = m[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::fabs(det) < 1e-12f) return Rows{1, 0, 0, -m[3], 0, 1, 0, -m[7], 0, 0, 1, -m[11]};
    const float s = 1.0f / det;
    const float n[9] = {(e * i - f * h) * s, (c * h - b * i) * s, (b * f - c * e) * s,
                        (f * g - d * i) * s, (a * i - c * g) * s, (c * d - a * f) * s,
                        (d * h - e * g) * s, (b * g - a * h) * s, (a * e - b * d) * s};
    Rows out{};
    for (int r = 0; r < 3; ++r) {
        out[size_t(r) * 4 + 0] = n[r * 3 + 0];
        out[size_t(r) * 4 + 1] = n[r * 3 + 1];
        out[size_t(r) * 4 + 2] = n[r * 3 + 2];
        out[size_t(r) * 4 + 3] = -(n[r * 3 + 0] * m[3] + n[r * 3 + 1] * m[7] + n[r * 3 + 2] * m[11]);
    }
    return out;
}

Vec3 apply(const Rows& m, const Vec3& p) {
    return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
                m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11]};
}

Aabb transform_box(const Rows& m, const Aabb& box) {
    Aabb out;
    if (box.empty()) return out;
    for (int k = 0; k < 8; ++k) {
        const Vec3 p{(k & 1) ? box.max.x : box.min.x, (k & 2) ? box.max.y : box.min.y, (k & 4) ? box.max.z : box.min.z};
        out.extend(apply(m, p));
    }
    return out;
}

bool overlaps(const Aabb& a, const Aabb& b) {
    return !a.empty() && !b.empty() && a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.y <= b.max.y &&
           a.max.y >= b.min.y && a.min.z <= b.max.z && a.max.z >= b.min.z;
}

Aabb scaled(const Aabb& box, float scale) {
    const Vec3 c{(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
    Aabb out;
    out.min = Vec3{c.x + (box.min.x - c.x) * scale, c.y + (box.min.y - c.y) * scale, c.z + (box.min.z - c.z) * scale};
    out.max = Vec3{c.x + (box.max.x - c.x) * scale, c.y + (box.max.y - c.y) * scale, c.z + (box.max.z - c.z) * scale};
    return out;
}

std::array<float, 9> quat_matrix(const std::array<float, 4>& q) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    return {1 - 2 * (y * y + z * z), 2 * (x * y + z * w),     2 * (x * z - y * w),
            2 * (x * y - z * w),     1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
            2 * (x * z + y * w),     2 * (y * z - x * w),     1 - 2 * (x * x + y * y)};
}

std::array<float, 4> slerp(float t, std::array<float, 4> a, std::array<float, 4> b) {
    float cosine = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (cosine < 0) {
        cosine = -cosine;
        for (float& v : b) v = -v;
    }
    const float angle = std::acos(std::min(cosine, 1.0f));
    const float sine = std::sin(angle);
    if (sine < 0.001f) return a;
    const float wa = std::sin((1 - t) * angle) / sine;
    const float wb = std::sin(t * angle) / sine;
    return {a[0] * wa + b[0] * wb, a[1] * wa + b[1] * wb, a[2] * wa + b[2] * wb, a[3] * wa + b[3] * wb};
}

Vec3 quat_axis(const std::array<float, 4>& q) {
    const float length2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
    if (length2 < 1e-12f) return Vec3{0, 0, 1};
    const float length = std::sqrt(length2);
    return Vec3{q[0] / length, q[1] / length, q[2] / length};
}

bool trigger_family(TriggerKind kind) {
    return kind == TriggerKind::Trigger || kind == TriggerKind::List || kind == TriggerKind::Script ||
           kind == TriggerKind::ChangeLevel;
}

}

void WorldTriggers::build(const World& world, SceneGeometry& scene) {
    world_ = &world;
    scene_ = &scene;
    mirror_ = nullptr;
    const size_t count = world.vobs.size();
    entities_.clear();
    entity_index_.assign(count, -1);
    names_.clear();
    children_.assign(count, {});
    vob_names_.assign(count, {});
    vob_instances_.assign(count, {});
    instance_local_.assign(scene.instances.size(), Rows{});
    mover_instance_.assign(scene.instances.size(), 0);
    moved_.clear();
    previous_.clear();
    for (size_t v = 0; v < count; ++v) {
        const Vob& vob = world.vobs[v];
        if (vob.reference) continue;
        vob_names_[v] = upper(vob.name);
        if (!vob_names_[v].empty()) names_[vob_names_[v]].push_back(int32_t(v));
        if (vob.parent >= 0 && size_t(vob.parent) < count) {
            const Rows parent = rows_of(world.vobs[size_t(vob.parent)].transform);
            children_[size_t(vob.parent)].push_back(Child{int32_t(v), multiply(inverse(parent), rows_of(vob.transform))});
        }
        if (vob.trigger->kind == TriggerKind::None) continue;
        Entity e;
        e.vob = int32_t(v);
        e.info = *vob.trigger;
        e.name = vob_names_[v];
        e.transform = vob.transform;
        e.origin = vob.transform;
        e.box = vob.bbox;
        e.local_box = transform_box(inverse(rows_of(vob.transform)), vob.bbox);
        e.enabled = (e.info.flags & kStartEnabled) != 0;
        e.count = e.info.can_activate;
        e.timer = kNoTimer;
        e.damage_timer = kNoTimer;
        entity_index_[v] = int32_t(entities_.size());
        entities_.push_back(std::move(e));
    }
    for (uint32_t i = 0; i < scene.instances.size() && i < scene.instance_vob.size(); ++i) {
        const uint32_t vob = scene.instance_vob[i];
        if (vob >= count) continue;
        vob_instances_[vob].push_back(i);
        instance_local_[i] = multiply(inverse(rows_of(world.vobs[vob].transform)), scene.instances[i].rows);
    }
    std::vector<uint8_t> moves(count, 0);
    std::vector<int32_t> stack;
    for (const Entity& e : entities_) {
        if (e.info.kind == TriggerKind::Mover) stack.push_back(e.vob);
    }
    while (!stack.empty()) {
        const int32_t v = stack.back();
        stack.pop_back();
        if (moves[size_t(v)]) continue;
        moves[size_t(v)] = 1;
        for (const Child& child : children_[size_t(v)]) stack.push_back(child.vob);
    }
    for (size_t v = 0; v < count; ++v) {
        if (!moves[v]) continue;
        for (uint32_t i : vob_instances_[v]) {
            scene.instances[i].moving = true;
            mover_instance_[i] = 1;
        }
    }
    for (Entity& e : entities_) {
        if (e.info.kind != TriggerKind::Mover || e.info.keys.empty()) continue;
        e.state = Mover::Closed;
        mover_set(e, 0, 0);
    }
    moved_.clear();
    cameras_.build(world.vobs, world.bsp_version == kBspVersionGothic1);
    camera_lookup();
}

void WorldTriggers::send_to_vob(const std::string& name, bool on) {
    const auto found = names_.find(upper(name));
    if (found == names_.end() || found->second.empty()) return;
    const int32_t vob = found->second.front();
    const TriggerCause self{vob, -1, 0};
    receive(vob, on, self, self);
}

void WorldTriggers::send_routine(const std::string& name, bool on) {
    const auto found = names_.find(upper(name));
    if (found == names_.end() || found->second.empty()) return;
    receive(found->second.front(), on, TriggerCause{}, TriggerCause{});
}

void WorldTriggers::camera_lookup() {
    CameraLookup lookup;
    lookup.vob_by_name = [this](const std::string& name, int32_t& vob) {
        const auto found = names_.find(upper(name));
        if (found == names_.end() || found->second.empty()) return false;
        vob = found->second.front();
        return true;
    };
    lookup.transform_of = [this](int32_t vob, int32_t actor, Transform& transform) {
        if (actor >= 0 && actors_ && size_t(actor) < actors_->actors.size()) {
            const Actor& body = actors_->actors[size_t(actor)];
            transform = body.transform;
            if (body.asset < actors_->assets.size()) {
                const ActorAsset& asset = actors_->assets[body.asset];
                const float root = asset.hierarchy.root_translation.y > 0 ? asset.hierarchy.root_translation.y : asset.stand_root.y;
                transform.position.y += root * body.scale.y;
            }
            return true;
        }
        if (vob < 0 || !world_ || size_t(vob) >= world_->vobs.size()) return false;
        if (const Entity* e = entity_of(vob)) {
            transform = e->transform;
        } else {
            transform = world_->vobs[size_t(vob)].transform;
        }
        return true;
    };
    lookup.player = [this](int32_t& actor) {
        if (hero_ < 0) return false;
        actor = hero_;
        return true;
    };
    lookup.blocked = [this](const Vec3& from, const Vec3& to) { return hooks_.blocked && hooks_.blocked(from, to); };
    lookup.trace = [this](const Vec3& from, const Vec3& to, Vec3& hit) { return hooks_.trace && hooks_.trace(from, to, hit); };
    cameras_.set_lookup(std::move(lookup));
}

void WorldTriggers::mirror_scene(SceneGeometry* scene) {
    mirror_ = scene == scene_ ? nullptr : scene;
    if (!mirror_ || !scene_) return;
    const size_t count = std::min({scene_->instances.size(), mirror_->instances.size(), mover_instance_.size()});
    for (size_t i = 0; i < count; ++i) {
        if (!mover_instance_[i]) continue;
        mirror_->instances[i].rows = scene_->instances[i].rows;
        mirror_->instances[i].bounds = scene_->instances[i].bounds;
        mirror_->instances[i].moving = scene_->instances[i].moving;
    }
}

bool WorldTriggers::is_mover_instance(uint32_t instance) const {
    return instance < mover_instance_.size() && mover_instance_[instance] != 0;
}

void WorldTriggers::name_index(int32_t vob, const std::string& name) {
    if (vob < 0 || size_t(vob) >= vob_names_.size() || name.empty()) return;
    vob_names_[size_t(vob)] = upper(name);
    names_[vob_names_[size_t(vob)]].push_back(vob);
}

const WorldTriggers::Entity* WorldTriggers::entity_of(int32_t vob) const {
    if (vob < 0 || size_t(vob) >= entity_index_.size() || entity_index_[size_t(vob)] < 0) return nullptr;
    return &entities_[size_t(entity_index_[size_t(vob)])];
}

int32_t WorldTriggers::find_vob(const std::string& name) const {
    const auto found = names_.find(upper(name));
    return found == names_.end() || found->second.empty() ? -1 : found->second.front();
}

int32_t WorldTriggers::mover_state(int32_t vob) const {
    const Entity* e = entity_of(vob);
    return e && e->info.kind == TriggerKind::Mover ? int32_t(e->state) : -1;
}

bool WorldTriggers::vob_transform(int32_t vob, Transform& out) const {
    if (const Entity* e = entity_of(vob)) {
        out = e->transform;
        return true;
    }
    if (!world_ || vob < 0 || size_t(vob) >= world_->vobs.size()) return false;
    out = world_->vobs[size_t(vob)].transform;
    return true;
}

std::string WorldTriggers::vob_class(int32_t vob) const {
    if (!world_ || vob < 0 || size_t(vob) >= world_->vobs.size()) return {};
    return world_->vobs[size_t(vob)].class_name;
}

WorldTriggers::Entity* WorldTriggers::entity_of(int32_t vob) {
    if (vob < 0 || size_t(vob) >= entity_index_.size() || entity_index_[size_t(vob)] < 0) return nullptr;
    return &entities_[size_t(entity_index_[size_t(vob)])];
}

void WorldTriggers::start_world() {
    for (Entity& e : entities_) {
        if (e.info.kind != TriggerKind::WorldStart) continue;
        if (e.info.fire_only_first && e.fired) continue;
        e.fired = true;
        fire(e.info.target, true, e.vob, TriggerCause{e.vob, -1, 0});
    }
}

void WorldTriggers::send(const std::string& target, bool on, const TriggerCause& other, const TriggerCause& instigator) {
    const auto it = names_.find(upper(target));
    if (it == names_.end() || it->second.empty()) return;
    receive(it->second.front(), on, other, instigator);
}

void WorldTriggers::mob_changed(int32_t mob_vob, int, int to, int32_t actor) {
    if (mob_vob < 0 || size_t(mob_vob) >= world_->vobs.size() || (to != 0 && to != 1)) return;
    const TriggerCause cause{-1, actor, actor < 0 ? 0 : actor == hero_ ? 1 : 2};
    fire(upper(world_->vobs[size_t(mob_vob)].mob->trigger_target), to == 1, mob_vob, cause);
}

void WorldTriggers::projectile(const Vec3& from, const Vec3& to) {
    auto inside = [](const Aabb& b, const Vec3& p) {
        return p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y && p.z >= b.min.z && p.z <= b.max.z;
    };
    auto crosses = [](const Aabb& b, const Vec3& a, const Vec3& c) {
        float t0 = 0;
        float t1 = 1;
        const float o[3] = {a.x, a.y, a.z};
        const float d[3] = {c.x - a.x, c.y - a.y, c.z - a.z};
        const float lo[3] = {b.min.x, b.min.y, b.min.z};
        const float hi[3] = {b.max.x, b.max.y, b.max.z};
        for (int k = 0; k < 3; ++k) {
            if (std::fabs(d[k]) < 1e-6f) {
                if (o[k] < lo[k] || o[k] > hi[k]) return false;
                continue;
            }
            float u = (lo[k] - o[k]) / d[k];
            float v = (hi[k] - o[k]) / d[k];
            if (u > v) std::swap(u, v);
            t0 = std::max(t0, u);
            t1 = std::min(t1, v);
            if (t0 > t1) return false;
        }
        return true;
    };
    for (size_t i = 0; i < entities_.size(); ++i) {
        Entity& e = entities_[i];
        if (!trigger_family(e.info.kind) || !world_->vobs[size_t(e.vob)].cd_dyn) continue;
        if (inside(e.box, from) || !crosses(e.box, from, to)) continue;
        touch(entities_[i], TriggerCause{kProjectileCause, -1, 0}, true);
    }
}

bool WorldTriggers::is_fire(int32_t vob) const {
    return world_ && vob >= 0 && size_t(vob) < world_->vobs.size() && world_->vobs[size_t(vob)].mob->present &&
           world_->vobs[size_t(vob)].class_name.starts_with("oCMobFire");
}

void WorldTriggers::damage(int32_t vob, float amount, uint32_t types, int32_t actor) {
    if (!world_ || vob < 0 || size_t(vob) >= world_->vobs.size() || amount <= 0) return;
    const TriggerCause cause{-1, actor, actor < 0 ? 0 : actor == hero_ ? 1 : 2};
    if (is_fire(vob)) {
        if ((types & kDamageFire) == kDamageFire) receive(vob, true, cause, cause);
        return;
    }
    Entity* e = entity_of(vob);
    if (!e || !(e->info.filter & kReactDamage) || amount <= e->info.damage_threshold) return;
    if (trigger_family(e->info.kind)) {
        activate(*e, cause);
    } else if (e->info.kind == TriggerKind::Mover && e->enabled) {
        mover_trigger(*e, cause);
    }
}

std::vector<TriggerRecord> WorldTriggers::capture() const {
    std::vector<TriggerRecord> records;
    records.reserve(entities_.size());
    for (const Entity& e : entities_) {
        TriggerRecord r;
        r.vob = uint32_t(e.vob);
        r.enabled = e.enabled;
        r.count = e.count;
        r.fired = e.fired;
        r.list_act = uint32_t(e.list_act);
        r.state = int32_t(e.state);
        r.frame = e.frame;
        r.dir = e.dir;
        r.act = e.act;
        r.next = e.next;
        r.events = e.events;
        r.locked = e.info.locked;
        r.code_count = uint32_t(e.code_count);
        for (size_t s = 0; s < 6; ++s) {
            if (e.filled[s]) r.filled |= 1u << s;
        }
        records.push_back(r);
    }
    return records;
}

void WorldTriggers::restore(const std::vector<TriggerRecord>& records) {
    for (const TriggerRecord& r : records) {
        Entity* e = entity_of(int32_t(r.vob));
        if (!e) continue;
        e->enabled = r.enabled;
        e->count = r.count;
        e->fired = r.fired;
        e->list_act = std::min<size_t>(r.list_act, 5);
        e->code_count = r.code_count;
        for (size_t s = 0; s < 6; ++s) e->filled[s] = (r.filled >> s) & 1u;
        if (e->info.kind != TriggerKind::Mover) continue;
        e->info.locked = r.locked;
        e->state = Mover(std::clamp(r.state, 0, 3));
        e->events = r.events;
        const int n = int(e->info.keys.size());
        if (n == 0) continue;
        e->act = std::clamp(r.act, 0, n - 1);
        e->next = std::clamp(r.next, 0, n - 1);
        e->frame = std::clamp(r.frame, 0.0f, float(n) - 1e-5f);
        e->dir = r.dir;
        mover_interpolate(*e);
        e->awake = e->dir != 0;
        if (e->state == Mover::Opening || e->state == Mover::Closing) {
            e->awake = true;
            if (e->dir == 0) e->dir = e->state == Mover::Opening ? 1.0f : -1.0f;
            mover_frame(*e, e->frame);
        }
    }
}

void WorldTriggers::item_left(const Vec3& position) {
    for (size_t i = 0; i < entities_.size(); ++i) {
        Entity& e = entities_[i];
        if (e.info.kind != TriggerKind::Untouch) continue;
        const Aabb& b = e.box;
        if (position.x < b.min.x || position.x > b.max.x || position.y < b.min.y || position.y > b.max.y ||
            position.z < b.min.z || position.z > b.max.z) {
            continue;
        }
        bool other_inside = false;
        for (const Entity& m : entities_) {
            if (m.info.kind == TriggerKind::Mover && overlaps(m.box, b)) other_inside = true;
        }
        if (!other_inside) continue;
        fire(entities_[i].info.target, true, entities_[i].vob, TriggerCause{-1, -1, 0});
    }
}

void WorldTriggers::fire(const std::string& target, bool on, int32_t from, const TriggerCause& instigator) {
    if (target.empty()) return;
    const auto it = names_.find(target);
    if (it == names_.end()) return;
    const std::vector<int32_t> receivers = it->second;
    for (int32_t vob : receivers) receive(vob, on, TriggerCause{from, -1, 0}, instigator);
}

void WorldTriggers::receive(int32_t vob, bool on, const TriggerCause& other, const TriggerCause& instigator) {
    if (depth_ >= kMaxDepth) return;
    ++depth_;
    Entity* e = entity_of(vob);
    if (!e) {
        const Vob& target = world_->vobs[size_t(vob)];
        if (is_fire(vob)) {
            if (hooks_.mob) hooks_.mob(vob, on, instigator);
        } else if (target.mob->present) {
            const TriggerCause cause = instigator.vob < 0 && instigator.actor < 0 ? TriggerCause{vob, -1, 0} : instigator;
            fire(upper(target.mob->trigger_target), on, vob, cause);
        } else if (cameras_.is_camera(vob)) {
            if (on) {
                cameras_.trigger(vob, other.vob, other.actor, instigator.vob, instigator.actor);
            } else {
                cameras_.untrigger(vob);
            }
        } else if (hooks_.other) {
            hooks_.other(vob, on);
        }
        --depth_;
        return;
    }
    switch (e->info.kind) {
        case TriggerKind::Trigger:
        case TriggerKind::List:
        case TriggerKind::Script:
        case TriggerKind::ChangeLevel:
            if (e->info.filter & kReactTrigger) {
                if (on) {
                    activate(*e, instigator);
                } else {
                    deactivate(*e, instigator);
                }
            }
            break;
        case TriggerKind::WorldStart:
            if (on) {
                e->fired = true;
                fire(e->info.target, true, e->vob, instigator);
            }
            break;
        case TriggerKind::Filter: {
            const uint32_t action = on ? e->info.on_trigger : e->info.on_untrigger;
            const int32_t self = e->vob;
            const std::string target = e->info.target;
            if (action == 1 || action == 2) {
                fire(target, action == 1, self, instigator);
            } else if (action >= 3 && action <= 6) {
                const auto it = names_.find(target);
                if (it != names_.end()) {
                    const std::vector<int32_t> receivers = it->second;
                    for (int32_t r : receivers) message(r, action == 6 ? 3 : int(action) - 3, self);
                }
            }
            break;
        }
        case TriggerKind::CodeMaster:
            if (on) {
                code_trigger(*e, other.vob, instigator);
            } else if (!e->info.order_relevant && e->info.untrigger_cancels && other.vob >= 0) {
                for (size_t s = 0; s < 6; ++s) {
                    if (!e->info.slaves[s].empty() && e->info.slaves[s] == vob_names_[size_t(other.vob)]) e->filled[s] = false;
                }
            }
            break;
        case TriggerKind::Mover:
            if (on) {
                if (e->enabled && (e->info.filter & kReactTrigger)) mover_trigger(*e, instigator);
            } else if (e->enabled && e->info.behavior == kTriggerControl) {
                mover_untrigger(*e);
            }
            break;
        case TriggerKind::Earthquake:
            if (hooks_.tremor) {
                hooks_.tremor(e->transform.position, e->info.quake_radius * e->info.quake_radius,
                              e->info.quake_time * 1000.0f, e->info.quake_amplitude);
            }
            break;
        default:
            break;
    }
    --depth_;
}

void WorldTriggers::message(int32_t vob, int subtype, int32_t) {
    Entity* e = entity_of(vob);
    if (!e) return;
    if (trigger_family(e->info.kind) || e->info.kind == TriggerKind::Mover) {
        if (subtype == 0) e->enabled = true;
        if (subtype == 1) e->enabled = false;
        if (subtype == 2) e->enabled = !e->enabled;
    }
    if (subtype != 3) return;
    if (e->info.kind == TriggerKind::CodeMaster) {
        e->filled.fill(false);
        e->code_count = 0;
    } else if (e->info.kind == TriggerKind::Mover) {
        if (e->info.behavior == kToggle) {
            if (e->state == Mover::Open) {
                mover_close(*e);
            } else {
                mover_invert(*e);
            }
        }
    }
}

bool WorldTriggers::can_activate(const Entity& e, const TriggerCause& cause) const {
    if (!e.enabled || e.count == 0 || e.timer >= 0 || now_ < e.next_time) return false;
    if (cause.vob == -1 && cause.actor < 0) return true;
    const uint8_t f = e.info.filter;
    if (((f & kRespondObject) && cause.character == 0) || ((f & kRespondPlayer) && cause.character == 1) ||
        ((f & kRespondNpc) && cause.character == 2)) {
        return true;
    }
    if (!e.info.respond_to.empty() && cause.vob >= 0) return vob_names_[size_t(cause.vob)] == e.info.respond_to;
    return false;
}

void WorldTriggers::activate(Entity& e, const TriggerCause& cause) {
    if (e.timer >= 0 || !can_activate(e, cause)) return;
    if (e.info.fire_delay > 0) {
        e.saved = cause;
        e.timer = now_ + e.info.fire_delay * 1000.0;
        return;
    }
    trigger_target(e, cause);
    if (e.count > 0) --e.count;
    e.next_time = now_ + e.info.retrigger_wait * 1000.0;
}

void WorldTriggers::deactivate(Entity& e, const TriggerCause& cause) {
    if (e.timer < 0 && e.enabled && (e.info.flags & kSendUntrigger)) untrigger_target(e, cause);
}

void WorldTriggers::trigger_target(Entity& e, const TriggerCause& cause) {
    switch (e.info.kind) {
        case TriggerKind::List:
            e.list_on = true;
            list_run(e, cause);
            break;
        case TriggerKind::Script: {
            const std::string function = e.info.script_func;
            fire(e.info.target, true, e.vob, cause);
            if (hooks_.call_script && !function.empty()) hooks_.call_script(function, cause.character != 0 ? cause.actor : -1);
            break;
        }
        case TriggerKind::ChangeLevel: {
            const std::string level = e.info.level_name;
            const std::string start = e.info.start_vob;
            fire(e.info.target, true, e.vob, cause);
            if (cause.character == 1 && hooks_.change_level) hooks_.change_level(level, start);
            break;
        }
        default:
            fire(e.info.target, true, e.vob, cause);
            break;
    }
}

void WorldTriggers::untrigger_target(Entity& e, const TriggerCause& cause) {
    if (e.info.kind == TriggerKind::List) {
        if (!(e.info.flags & kSendUntrigger)) return;
        e.list_on = false;
        list_run(e, cause);
        return;
    }
    fire(e.info.target, false, e.vob, cause);
}

void WorldTriggers::list_finish(Entity& e) {
    e.saved = TriggerCause{};
    if (e.count > 0) --e.count;
    e.next_time = now_ + e.info.retrigger_wait * 1000.0;
}

void WorldTriggers::list_run(Entity& e, const TriggerCause& cause) {
    if (!e.enabled || e.timer >= 0) return;
    auto fire_slot = [&](size_t slot) { fire(e.info.list_targets[slot], e.list_on, e.vob, cause); };
    if (e.info.list_process == 0) {
        for (; e.list_act < 6; ++e.list_act) {
            if (e.info.list_targets[e.list_act].empty()) continue;
            if (e.info.list_delays[e.list_act] > 0) {
                e.saved = cause;
                e.timer = now_ + e.info.list_delays[e.list_act] * 1000.0;
                return;
            }
            fire_slot(e.list_act);
        }
        e.list_act = 0;
        list_finish(e);
        return;
    }
    std::array<bool, 6> visited{};
    size_t marked = 0;
    if (e.info.list_process == 1) {
        while (e.info.list_targets[e.list_act].empty()) {
            if (!visited[e.list_act]) {
                visited[e.list_act] = true;
                if (++marked == 6) return;
            }
            e.list_act = (e.list_act + 1) % 6;
        }
    } else {
        size_t previous = e.list_act;
        do {
            if (!visited[e.list_act]) {
                visited[e.list_act] = true;
                if (++marked == 6) return;
            }
            size_t pick = previous;
            for (int guard = 0; guard < 32 && pick == previous; ++guard) {
                random_ = random_ * 1103515245u + 12345u;
                pick = (random_ >> 16) % 6;
            }
            previous = e.list_act;
            e.list_act = pick;
        } while (e.info.list_targets[e.list_act].empty());
    }
    if (e.info.list_delays[e.list_act] > 0) {
        e.saved = cause;
        e.timer = now_ + e.info.list_delays[e.list_act] * 1000.0;
        return;
    }
    fire_slot(e.list_act);
    if (e.info.list_process == 1) e.list_act = (e.list_act + 1) % 6;
    list_finish(e);
}

void WorldTriggers::code_trigger(Entity& e, int32_t from, const TriggerCause& instigator) {
    if (from < 0 || size_t(from) >= vob_names_.size() || vob_names_[size_t(from)].empty()) return;
    const std::string& name = vob_names_[size_t(from)];
    size_t slot = 6;
    for (size_t s = 0; s < 6; ++s) {
        if (!e.info.slaves[s].empty() && e.info.slaves[s] == name) {
            slot = s;
            break;
        }
    }
    if (slot == 6) return;
    size_t needed = 0;
    for (const std::string& s : e.info.slaves) needed += !s.empty();
    bool success = false;
    bool failure = false;
    if (!e.info.order_relevant) {
        e.filled[slot] = true;
        e.slots[slot] = TriggerCause{from, -1, 0};
        success = true;
        for (size_t s = 0; s < 6; ++s) {
            if (!e.info.slaves[s].empty() && !e.filled[s]) success = false;
        }
    } else {
        const size_t at = std::min<size_t>(e.code_count, 5);
        e.slots[at] = TriggerCause{from, -1, 0};
        e.filled[at] = true;
        bool ok = true;
        for (size_t j = 0; j <= at; ++j) {
            const int32_t v = e.slots[j].vob;
            if (!e.filled[j] || v < 0 || vob_names_[size_t(v)] != e.info.slaves[j]) ok = false;
        }
        ++e.code_count;
        if (ok && e.code_count == needed) success = true;
        if (!ok && (e.code_count == needed || e.info.first_false_failure)) failure = true;
        if (e.code_count >= 6) e.code_count = 0;
    }
    if (!success && !failure) return;
    e.filled.fill(false);
    e.code_count = 0;
    const std::string target = success ? e.info.target : e.info.failure_target;
    fire(target, true, e.vob, instigator);
}

void WorldTriggers::on_timer(Entity& e) {
    e.timer = kNoTimer;
    if (e.info.kind == TriggerKind::List) {
        const TriggerCause cause = e.saved;
        fire(e.info.list_targets[e.list_act], e.list_on, e.vob, cause);
        if (e.info.list_process == 0) {
            ++e.list_act;
            list_run(e, cause);
            return;
        }
        if (e.info.list_process == 1) e.list_act = (e.list_act + 1) % 6;
        list_finish(e);
        return;
    }
    if (trigger_family(e.info.kind) && e.info.fire_delay > 0) {
        const TriggerCause cause = e.saved;
        trigger_target(e, cause);
        if (e.count > 0) --e.count;
        e.next_time = now_ + e.info.retrigger_wait * 1000.0;
        e.saved = TriggerCause{};
    }
}

bool WorldTriggers::damage_test(const Entity& e, int32_t actor) const {
    if (!actors_ || actor < 0 || size_t(actor) >= actors_->actors.size()) return false;
    const Aabb box = actor_box(size_t(actor), actors_->actors[size_t(actor)].transform.position);
    if (e.info.damage_shape == 1) return overlaps(scaled(e.box, e.info.damage_scale), box);
    if (e.info.damage_shape == 2) {
        const Aabb own = scaled(box, e.info.damage_scale);
        const Vec3& p = e.transform.position;
        return p.x >= own.min.x && p.x <= own.max.x && p.y >= own.min.y && p.y <= own.max.y && p.z >= own.min.z &&
               p.z <= own.max.z;
    }
    return false;
}

void WorldTriggers::touch_damage(Entity& e, const TriggerCause& cause) {
    if (!damage_test(e, cause.actor) || !hooks_.damage) return;
    hooks_.damage(cause.actor, e.info.damage, e.info.damage_mask ? e.info.damage_mask : 1u);
}

void WorldTriggers::touch(Entity& e, const TriggerCause& cause, bool on) {
    if (trigger_family(e.info.kind)) {
        if (!(e.info.filter & kReactTouch)) return;
        if (on) {
            activate(e, cause);
        } else {
            deactivate(e, cause);
        }
        return;
    }
    if (e.info.kind == TriggerKind::TouchDamage && on) {
        touch_damage(e, cause);
        if (e.info.damage_repeat > 0 && e.damage_timer < 0) e.damage_timer = now_ + e.info.damage_repeat * 1000.0;
    }
}

Aabb WorldTriggers::actor_box(size_t actor, const Vec3& at) const {
    Aabb box;
    const Actor& a = actors_->actors[actor];
    float half = 30;
    float height = 180;
    if (a.asset < actors_->assets.size()) {
        const Aabb& b = actors_->assets[a.asset].hierarchy.bbox;
        if (b.max.x >= b.min.x) {
            half = std::max(b.max.x - b.min.x, b.max.z - b.min.z) * 0.5f * std::max(a.scale.x, a.scale.z);
            height = (b.max.y - b.min.y) * a.scale.y;
        }
    }
    box.extend(Vec3{at.x - half, at.y, at.z - half});
    box.extend(Vec3{at.x + half, at.y + height, at.z + half});
    return box;
}

void WorldTriggers::touches(float) {
    if (!actors_) return;
    const size_t count = actors_->actors.size();
    if (previous_.size() != count) {
        previous_.resize(count);
        for (size_t a = 0; a < count; ++a) previous_[a] = actors_->actors[a].transform.position;
    }
    for (size_t a = 0; a < count; ++a) {
        const Actor& actor = actors_->actors[a];
        const Vec3 now = actor.transform.position;
        const Vec3 before = previous_[a];
        previous_[a] = now;
        const bool moved = now.x != before.x || now.y != before.y || now.z != before.z;
        const bool gone = actor.hidden || actor.dead;
        const TriggerCause cause{-1, int32_t(a), int32_t(a) == hero_ ? 1 : 2};
        Aabb swept = actor_box(a, before);
        const Aabb end = actor_box(a, now);
        swept.extend(end.min);
        swept.extend(end.max);
        for (Entity& e : entities_) {
            const bool touchable = trigger_family(e.info.kind) || e.info.kind == TriggerKind::TouchDamage;
            if (!touchable || !world_->vobs[size_t(e.vob)].cd_dyn) continue;
            auto it = std::find(e.touching.begin(), e.touching.end(), int32_t(a));
            const bool inside_before = it != e.touching.end();
            if (!moved && !gone && !inside_before) continue;
            const bool inside = !gone && overlaps(end, e.box);
            if (inside == inside_before) {
                if (!inside && !gone && moved && overlaps(swept, e.box)) {
                    touch(e, cause, true);
                    touch(e, cause, false);
                }
                continue;
            }
            if (inside) {
                e.touching.push_back(int32_t(a));
                touch(e, cause, true);
            } else {
                e.touching.erase(it);
                touch(e, cause, false);
            }
        }
    }
}

void WorldTriggers::update(float seconds) {
    if (!world_) return;
    const float ms = seconds * 1000.0f;
    now_ += ms;
    cameras_.update(seconds);
    for (size_t i = 0; i < entities_.size(); ++i) {
        Entity& e = entities_[i];
        if (e.timer >= 0 && e.timer <= now_) on_timer(e);
        if (e.info.kind == TriggerKind::TouchDamage && e.damage_timer >= 0 && e.damage_timer <= now_) {
            e.damage_timer = kNoTimer;
            if (!e.touching.empty()) {
                const std::vector<int32_t> touching = e.touching;
                for (int32_t actor : touching) touch_damage(e, TriggerCause{-1, actor, actor == hero_ ? 1 : 2});
                if (e.info.damage_repeat > 0) e.damage_timer = now_ + e.info.damage_repeat * 1000.0;
            }
        }
        if (e.info.kind == TriggerKind::Mover && e.awake) mover_tick(e, ms);
    }
    touches(ms);
}

void WorldTriggers::play(Entity& e, size_t sfx) {
    if (sfx >= e.info.sfx.size() || e.info.sfx[sfx].empty() || !hooks_.play_sound) return;
    const uint32_t voice = hooks_.play_sound(e.info.sfx[sfx], e.transform.position);
    if (sfx == kSfxMoving) e.moving_voice = voice;
}

void WorldTriggers::mover_open(Entity& e) {
    e.awake = true;
    e.state = Mover::Opening;
    mover_set(e, 0, 1);
    play(e, kSfxOpenStart);
    play(e, kSfxMoving);
}

void WorldTriggers::mover_close(Entity& e) {
    e.awake = true;
    e.state = Mover::Closing;
    mover_set(e, float(std::max<size_t>(e.info.keys.size(), 1) - 1), -1);
    play(e, kSfxCloseStart);
    play(e, kSfxMoving);
}

void WorldTriggers::mover_invert(Entity& e) {
    if (e.info.behavior < kLoop) {
        if (e.state == Mover::Opening) {
            e.state = Mover::Closing;
        } else if (e.state == Mover::Closing) {
            e.state = Mover::Opening;
        }
    }
    mover_set(e, e.frame, -e.dir);
}

void WorldTriggers::mover_trigger(Entity& e, const TriggerCause& cause) {
    if (e.info.locked && !e.info.respond_to.empty() &&
        (cause.vob < 0 || vob_names_[size_t(cause.vob)] != e.info.respond_to)) {
        play(e, kSfxUseLocked);
        return;
    }
    if (!can_activate(e, cause)) return;
    if (e.info.locked && e.state == Mover::Closed) {
        if (e.info.respond_to.empty() || (cause.vob >= 0 && vob_names_[size_t(cause.vob)] == e.info.respond_to)) {
            play(e, kSfxUnlock);
            e.info.locked = false;
        }
    }
    if (e.info.locked || e.info.behavior == kSingleKeys) return;
    switch (e.info.behavior) {
        case kLoop:
            if (e.dir == 0) {
                mover_open(e);
            } else {
                mover_invert(e);
            }
            break;
        case kTriggerControl:
            ++e.events;
            if (e.state == Mover::Closed) mover_open(e);
            break;
        case kToggle:
            if (e.state == Mover::Closed) {
                mover_open(e);
            } else if (e.state == Mover::Open) {
                mover_close(e);
            } else {
                mover_invert(e);
            }
            break;
        case kOpenTime:
            if (e.state == Mover::Closed) {
                mover_open(e);
            } else if (e.state == Mover::Open) {
                e.open_until = now_ + (e.info.stay_open > 0 ? e.info.stay_open * 1000.0 : 1.0);
            } else {
                mover_invert(e);
            }
            break;
        default:
            break;
    }
}

void WorldTriggers::mover_untrigger(Entity& e) {
    --e.events;
    if (e.events >= 1) return;
    if (e.state == Mover::Opening) {
        mover_invert(e);
    } else if (e.state == Mover::Open) {
        mover_close(e);
    }
}

void WorldTriggers::mover_set(Entity& e, float frame, float dir) {
    e.dir = dir;
    mover_frame(e, frame);
    if (dir == 0) {
        mover_frame(e, e.frame);
        mover_interpolate(e);
    }
}

void WorldTriggers::mover_frame(Entity& e, float f) {
    const int n = int(e.info.keys.size());
    if (n < 2) return;
    const uint32_t b = e.info.behavior;
    e.frame = f;
    if (e.dir <= 0) {
        if (b <= kOpenTime) {
            if (e.frame < 0) {
                e.frame = 0;
                e.dir = 0;
            }
        } else if (b == kLoop) {
            if (e.frame < 0) e.frame = float(n) - 1e-5f;
        } else if (e.frame <= float(e.next)) {
            e.frame = float(e.next);
            e.dir = 0;
        }
    } else {
        if (b <= kOpenTime) {
            if (e.frame >= float(n - 1)) {
                e.frame = float(n - 1);
                e.dir = 0;
            }
        } else if (b == kLoop) {
            if (e.frame >= float(n)) e.frame = 0;
        } else if (int(std::floor(e.frame)) != e.act) {
            e.frame = float(e.next);
            e.dir = 0;
        }
    }
    auto wrap = [n](int k) { return k < 0 ? n - 1 : k >= n ? 0 : k; };
    e.act = wrap(e.dir <= 0 ? int(std::ceil(e.frame)) : int(std::floor(e.frame)));
    if (b != kSingleKeys) e.next = wrap(e.act + int(std::lround(e.dir)));
    const Vec3& a = e.info.keys[size_t(e.act)].position;
    const Vec3& c = e.info.keys[size_t(e.next)].position;
    float d = approx_length(Vec3{c.x - a.x, c.y - a.y, c.z - a.z});
    if (d <= 0.01f) {
        const Vec3 x = quat_axis(e.info.keys[size_t(e.act)].rotation);
        const Vec3 y = quat_axis(e.info.keys[size_t(e.next)].rotation);
        d = 500.0f * (1.0f - (x.x * y.x + x.y * y.y + x.z * y.z));
        if (d <= 0) d = e.info.move_speed * 10000.0f;
    }
    e.unit = d > 0 ? e.info.move_speed / d : 0;
    if (e.dir == 0) {
        e.next = e.act;
        mover_finished(e);
    }
}

void WorldTriggers::mover_finished(Entity& e) {
    if (e.state == Mover::Opening) {
        e.awake = false;
        e.state = Mover::Open;
        if (e.moving_voice && hooks_.stop_sound) hooks_.stop_sound(e.moving_voice);
        e.moving_voice = 0;
        play(e, kSfxOpenEnd);
        if (e.info.behavior == kOpenTime) {
            e.open_until = now_ + e.info.stay_open * 1000.0;
            e.awake = true;
        }
        fire(e.info.target, true, e.vob, TriggerCause{e.vob, -1, 0});
    } else if (e.state == Mover::Closing) {
        e.awake = false;
        e.state = Mover::Closed;
        play(e, kSfxCloseEnd);
        if (e.moving_voice && hooks_.stop_sound) hooks_.stop_sound(e.moving_voice);
        e.moving_voice = 0;
        fire(e.info.target, false, e.vob, TriggerCause{e.vob, -1, 0});
    }
}

void WorldTriggers::mover_interpolate(Entity& e) {
    const int n = int(e.info.keys.size());
    if (n < 2) {
        if (n == 1) {
            Transform t;
            t.position = e.info.keys[0].position;
            t.rotation = quat_matrix(e.info.keys[0].rotation);
            place_vob(e.vob, t);
        }
        return;
    }
    float t = e.frame - std::floor(e.frame);
    const uint32_t speed = e.info.speed_type;
    auto both = [](float x) { return (std::sin(x * kPi - kPi * 0.5f) + 1.0f) * 0.5f; };
    auto start = [](float x) { return 1.0f - std::cos(x * kPi * 0.5f); };
    auto end = [](float x) { return std::sin(x * kPi * 0.5f); };
    if (speed == 4) {
        t = both(t);
    } else if (speed == 5) {
        t = start(t);
    } else if (speed == 6) {
        t = end(t);
    } else if (speed >= 1 && speed <= 3 && e.info.behavior != kLoop) {
        const bool first = e.frame < 1.0f;
        const bool last = e.frame >= float(n - 2);
        if (speed == 1) {
            t = first && last ? both(t) : first ? start(t) : last ? end(t) : t;
        } else if (speed == 2) {
            t = first ? start(t) : t;
        } else {
            t = last ? end(t) : t;
        }
    }
    if (e.dir < 0) t = 1.0f - t;
    auto wrap = [n](int k) { return ((k % n) + n) % n; };
    const int step = int(std::lround(e.dir));
    const Vec3& A = e.info.keys[size_t(wrap(e.act - step))].position;
    const Vec3& B = e.info.keys[size_t(e.act)].position;
    const Vec3& C = e.info.keys[size_t(e.next)].position;
    const Vec3& D = e.info.keys[size_t(wrap(e.next + step))].position;
    Vec3 p;
    if (e.info.lerp == 1 && n > 2) {
        const Vec3 k{(D.x - C.x) - (A.x - B.x), (D.y - C.y) - (A.y - B.y), (D.z - C.z) - (A.z - B.z)};
        const Vec3 m{(A.x - B.x) - k.x, (A.y - B.y) - k.y, (A.z - B.z) - k.z};
        const float t2 = t * t;
        const float t3 = t2 * t;
        p = Vec3{B.x + (C.x - A.x) * t + m.x * t2 + k.x * t3, B.y + (C.y - A.y) * t + m.y * t2 + k.y * t3,
                 B.z + (C.z - A.z) * t + m.z * t2 + k.z * t3};
    } else {
        p = Vec3{B.x + (C.x - B.x) * t, B.y + (C.y - B.y) * t, B.z + (C.z - B.z) * t};
    }
    Transform next = e.transform;
    const Vec3& current = e.transform.position;
    const Vec3 heading{p.x - current.x, p.y - current.y, p.z - current.z};
    const float length = std::sqrt(heading.x * heading.x + heading.y * heading.y + heading.z * heading.z);
    if (e.info.auto_rotate) {
        if (length > 1e-4f) {
            const Vec3 at{heading.x / length, heading.y / length, heading.z / length};
            Vec3 right{at.z, 0, -at.x};
            const float rl = std::sqrt(right.x * right.x + right.z * right.z);
            right = rl > 1e-5f ? Vec3{right.x / rl, 0, right.z / rl} : Vec3{1, 0, 0};
            const Vec3 up{at.y * right.z - at.z * right.y, at.z * right.x - at.x * right.z, at.x * right.y - at.y * right.x};
            next.rotation = {right.x, up.x, at.x, right.y, up.y, at.y, right.z, up.z, at.z};
        }
    } else {
        next.rotation = quat_matrix(slerp(t, e.info.keys[size_t(e.act)].rotation, e.info.keys[size_t(e.next)].rotation));
    }
    next.position = p;
    place_vob(e.vob, next);
}

void WorldTriggers::mover_tick(Entity& e, float ms) {
    if (e.state == Mover::Open && e.open_until != 0 && e.open_until <= now_) {
        e.open_until = 0;
        mover_close(e);
    }
    if (e.dir == 0 || e.info.keys.empty()) return;
    mover_frame(e, e.frame + ms * e.unit * e.dir);
    mover_interpolate(e);
}

void WorldTriggers::place_vob(int32_t vob, const Transform& transform) {
    if (vob < 0 || size_t(vob) >= vob_instances_.size()) return;
    const Rows world = rows_of(transform);
    if (Entity* e = entity_of(vob)) {
        e->transform = transform;
        e->box = transform_box(world, e->local_box);
    }
    for (uint32_t i : vob_instances_[size_t(vob)]) {
        MeshInstance& instance = scene_->instances[i];
        instance.rows = multiply(world, instance_local_[i]);
        if (instance.asset < scene_->assets.size()) instance.bounds = transform_box(instance.rows, scene_->assets[instance.asset].bounds);
        if (mirror_ && i < mirror_->instances.size()) {
            mirror_->instances[i].rows = instance.rows;
            mirror_->instances[i].bounds = instance.bounds;
        }
        moved_.push_back(i);
    }
    for (const Child& child : children_[size_t(vob)]) place_vob(child.vob, transform_of(multiply(world, child.local)));
}

}
