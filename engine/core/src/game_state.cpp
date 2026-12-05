#include "gp/game_state.h"
#include "gp/script_libraries.h"

#include <cstring>

namespace gp {
namespace {

constexpr char kMagic[8] = {'G', 'P', 'S', 'A', 'V', 'E', '0', '1'};

class Writer {
public:
    explicit Writer(std::vector<uint8_t>& out) : out_(out) {}
    void u32(uint32_t v) { raw(&v, 4); }
    void i32(int32_t v) { raw(&v, 4); }
    void f32(float v) { raw(&v, 4); }
    void flag(bool v) { u32(v ? 1 : 0); }
    void text(const std::string& s) {
        u32(uint32_t(s.size()));
        raw(s.data(), s.size());
    }
    void vec(const Vec3& v) {
        f32(v.x);
        f32(v.y);
        f32(v.z);
    }
    void ints(const std::vector<int32_t>& v) {
        u32(uint32_t(v.size()));
        for (int32_t x : v) i32(x);
    }
    void stacks(const std::vector<InventoryStack>& v) {
        u32(uint32_t(v.size()));
        for (const InventoryStack& s : v) {
            i32(s.item);
            i32(s.count);
        }
    }
    void raw(const void* data, size_t size) {
        const auto* bytes = static_cast<const uint8_t*>(data);
        out_.insert(out_.end(), bytes, bytes + size);
    }

private:
    std::vector<uint8_t>& out_;
};

class Reader {
public:
    explicit Reader(std::span<const uint8_t> data) : data_(data) {}
    bool ok() const { return ok_; }
    uint32_t u32() {
        uint32_t v = 0;
        raw(&v, 4);
        return v;
    }
    int32_t i32() {
        int32_t v = 0;
        raw(&v, 4);
        return v;
    }
    float f32() {
        float v = 0;
        raw(&v, 4);
        return v;
    }
    bool flag() { return u32() != 0; }
    std::string text() {
        const uint32_t n = u32();
        if (!ok_ || n > data_.size() - at_) {
            ok_ = false;
            return {};
        }
        std::string s(reinterpret_cast<const char*>(data_.data() + at_), n);
        at_ += n;
        return s;
    }
    Vec3 vec() {
        Vec3 v;
        v.x = f32();
        v.y = f32();
        v.z = f32();
        return v;
    }
    uint32_t count() {
        const uint32_t n = u32();
        if (n > (data_.size() - at_)) ok_ = false;
        return ok_ ? n : 0;
    }
    std::vector<int32_t> ints() {
        std::vector<int32_t> v(count());
        for (int32_t& x : v) x = i32();
        return v;
    }
    std::vector<InventoryStack> stacks() {
        std::vector<InventoryStack> v(count());
        for (InventoryStack& s : v) {
            s.item = i32();
            s.count = i32();
        }
        return v;
    }
    void raw(void* out, size_t size) {
        if (!ok_ || size > data_.size() - at_) {
            ok_ = false;
            std::memset(out, 0, size);
            return;
        }
        std::memcpy(out, data_.data() + at_, size);
        at_ += size;
    }

private:
    std::span<const uint8_t> data_;
    size_t at_ = 0;
    bool ok_ = true;
};

void write_npc(Writer& w, const NpcRecord& n) {
    w.i32(n.symbol);
    w.vec(n.position);
    w.vec(n.forward);
    w.ints(n.words);
    w.u32(uint32_t(n.strings.size()));
    for (const std::string& s : n.strings) w.text(s);
    w.stacks(n.items);
    for (int32_t e : n.equipped) w.i32(e);
    w.text(n.armor);
    w.u32(uint32_t(n.overlays.size()));
    for (const std::string& o : n.overlays) w.text(o);
    w.f32(n.fatness);
    w.vec(n.scale);
    w.flag(n.dead);
    for (int32_t v : n.skills) w.i32(v);
    for (int32_t v : n.values) w.i32(v);
    w.ints(n.spells);
    w.i32(n.true_guild);
    w.flag(n.has_routine);
    w.u32(uint32_t(n.routine.size()));
    for (const RoutineRecord& r : n.routine) {
        w.i32(r.start);
        w.i32(r.stop);
        w.text(r.waypoint);
        w.text(r.state);
    }
    w.i32(n.attitude);
    w.i32(n.temp_attitude);
    w.text(n.state);
    w.flag(n.state_routine);
    w.text(n.last_state);
    w.flag(n.removed);
    w.flag(n.spawn_state);
    w.flag(n.spawn_flag);
    w.flag(n.spawned_out);
    w.u32(uint32_t(n.news.size()));
    for (const NewsRecord& news : n.news) {
        w.i32(news.id);
        w.flag(news.gossip);
        w.flag(news.guild_victim);
        w.flag(news.told);
        w.i32(news.witness);
        w.i32(news.offender);
        w.i32(news.victim);
        w.f32(news.spread_time);
        w.i32(news.spread_type);
    }
    w.flag(n.in_world_known);
    w.flag(n.in_world);
    w.vec(n.home);
    w.text(n.next_state);
    w.flag(n.next_routine);
    w.flag(n.routine_pending);
    w.i32(n.enemy);
    w.i32(n.weapon);
}

NpcRecord read_npc(Reader& r, uint32_t version) {
    NpcRecord n;
    n.symbol = r.i32();
    n.position = r.vec();
    n.forward = r.vec();
    n.words = r.ints();
    n.strings.resize(r.count());
    for (std::string& s : n.strings) s = r.text();
    n.items = r.stacks();
    for (int32_t& e : n.equipped) e = r.i32();
    n.armor = r.text();
    n.overlays.resize(r.count());
    for (std::string& o : n.overlays) o = r.text();
    n.fatness = r.f32();
    n.scale = r.vec();
    n.dead = r.flag();
    for (int32_t& v : n.skills) v = r.i32();
    for (int32_t& v : n.values) v = r.i32();
    n.spells = r.ints();
    if (version < 3) return n;
    n.extended = true;
    n.true_guild = r.i32();
    n.has_routine = r.flag();
    n.routine.resize(r.count());
    for (RoutineRecord& entry : n.routine) {
        entry.start = r.i32();
        entry.stop = r.i32();
        entry.waypoint = r.text();
        entry.state = r.text();
    }
    n.attitude = r.i32();
    n.temp_attitude = r.i32();
    n.state = r.text();
    n.state_routine = r.flag();
    n.last_state = r.text();
    n.removed = r.flag();
    if (version < 4) return n;
    n.spawn_state = r.flag();
    n.spawn_flag = r.flag();
    n.spawned_out = r.flag();
    n.news.resize(r.count());
    for (NewsRecord& news : n.news) {
        news.id = r.i32();
        news.gossip = r.flag();
        news.guild_victim = r.flag();
        news.told = r.flag();
        news.witness = r.i32();
        news.offender = r.i32();
        news.victim = r.i32();
        news.spread_time = r.f32();
        news.spread_type = r.i32();
    }
    if (version < 5) return n;
    n.in_world_known = r.flag();
    n.in_world = r.flag();
    n.home = r.vec();
    n.next_state = r.text();
    n.next_routine = r.flag();
    n.routine_pending = r.flag();
    n.enemy = r.i32();
    n.weapon = r.i32();
    return n;
}

void write_world(Writer& w, const WorldRecord& world) {
    w.text(world.world);
    w.u32(uint32_t(world.npcs.size()));
    for (const NpcRecord& n : world.npcs) write_npc(w, n);
    w.u32(uint32_t(world.taken.size()));
    for (uint32_t t : world.taken) w.u32(t);
    w.u32(uint32_t(world.dropped.size()));
    for (const DroppedRecord& d : world.dropped) {
        w.i32(d.item);
        w.i32(d.amount);
        w.vec(d.position);
    }
    w.u32(uint32_t(world.mobs.size()));
    for (const MobRecord& m : world.mobs) {
        w.u32(m.vob);
        w.i32(m.state);
        w.flag(m.locked);
        w.flag(m.destroyed);
        w.stacks(m.contents);
    }
    w.u32(uint32_t(world.triggers.size()));
    for (const TriggerRecord& t : world.triggers) {
        w.u32(t.vob);
        w.flag(t.enabled);
        w.i32(t.count);
        w.flag(t.fired);
        w.u32(t.list_act);
        w.i32(t.state);
        w.f32(t.frame);
        w.f32(t.dir);
        w.i32(t.act);
        w.i32(t.next);
        w.i32(t.events);
        w.flag(t.locked);
        w.u32(t.code_count);
        w.u32(t.filled);
    }
}

WorldRecord read_world(Reader& r, uint32_t version) {
    WorldRecord world;
    world.world = r.text();
    world.npcs.resize(r.count());
    for (NpcRecord& n : world.npcs) n = read_npc(r, version);
    world.taken.resize(r.count());
    for (uint32_t& t : world.taken) t = r.u32();
    world.dropped.resize(r.count());
    for (DroppedRecord& d : world.dropped) {
        d.item = r.i32();
        d.amount = r.i32();
        d.position = r.vec();
    }
    world.mobs.resize(r.count());
    for (MobRecord& m : world.mobs) {
        m.vob = r.u32();
        m.state = r.i32();
        m.locked = r.flag();
        m.destroyed = r.flag();
        m.contents = r.stacks();
    }
    world.triggers.resize(r.count());
    for (TriggerRecord& t : world.triggers) {
        t.vob = r.u32();
        t.enabled = r.flag();
        t.count = r.i32();
        t.fired = r.flag();
        t.list_act = r.u32();
        t.state = r.i32();
        t.frame = r.f32();
        t.dir = r.f32();
        t.act = r.i32();
        t.next = r.i32();
        t.events = r.i32();
        t.locked = r.flag();
        t.code_count = r.u32();
        t.filled = r.u32();
    }
    return world;
}

}

std::vector<std::pair<std::string, std::vector<int32_t>>> capture_int_globals(const DaedalusVm& vm) {
    std::vector<std::pair<std::string, std::vector<int32_t>>> out;
    const DaedalusScript& script = vm.script();
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (s.type != DaedalusType::Int || s.flags != 0 || s.count == 0 || s.name.empty()) continue;
        out.emplace_back(s.name, vm.symbol_words(i));
    }
    vm.libraries().capture(vm, out);
    return out;
}

void restore_int_globals(DaedalusVm& vm, const std::vector<std::pair<std::string, std::vector<int32_t>>>& globals) {
    const DaedalusScript& script = vm.script();
    for (const auto& [name, words] : globals) {
        const int32_t symbol = script.index_of(name);
        if (symbol < 0) continue;
        const DaedalusSymbol& s = script.symbols[size_t(symbol)];
        if (s.type != DaedalusType::Int || s.flags != 0) continue;
        std::vector<int32_t>& target = vm.symbol_words(uint32_t(symbol));
        for (size_t k = 0; k < words.size() && k < target.size(); ++k) target[k] = words[k];
    }
    vm.libraries().restore(vm, globals);
}

NpcRecord capture_npc(const Npc& npc) {
    NpcRecord record;
    record.symbol = int32_t(npc.instance);
    if (npc.script_instance) {
        record.words = npc.script_instance->words;
        record.strings = npc.script_instance->strings;
    }
    record.items = npc.inventory.stacks();
    for (size_t slot = 0; slot < kEquipSlots; ++slot) record.equipped[slot] = npc.inventory.equipped(EquipSlot(slot));
    record.armor = npc.visual.armor;
    record.overlays = npc.visual.overlays;
    record.fatness = npc.visual.fatness;
    record.scale = npc.visual.scale;
    record.extended = true;
    record.true_guild = npc.true_guild;
    record.has_routine = !npc.routine.empty();
    for (const RoutineEntry& entry : npc.routine) {
        record.routine.push_back(RoutineRecord{entry.start, entry.stop, entry.waypoint, entry.state});
    }
    return record;
}

void apply_npc(const NpcRecord& record, Npc& npc) {
    if (npc.script_instance) {
        if (record.words.size() == npc.script_instance->words.size()) npc.script_instance->words = record.words;
        if (record.strings.size() == npc.script_instance->strings.size()) npc.script_instance->strings = record.strings;
    }
    npc.inventory.clear();
    for (const InventoryStack& s : record.items) npc.inventory.add(s.item, s.count, false);
    for (size_t slot = 0; slot < kEquipSlots; ++slot) {
        if (record.equipped[slot] >= 0) npc.inventory.equip(EquipSlot(slot), record.equipped[slot], true);
    }
    npc.inventory.assume_effects_applied();
    npc.visual.armor = record.armor;
    npc.visual.overlays = record.overlays;
    npc.visual.fatness = record.fatness;
    npc.visual.scale = record.scale;
    if (record.extended && record.true_guild >= 0) npc.true_guild = record.true_guild;
}

void apply_npc_routine(const DaedalusScript& script, const NpcRecord& record, Npc& npc) {
    if (!record.extended) return;
    npc.routine.clear();
    for (const RoutineRecord& entry : record.routine) {
        npc.routine.push_back(RoutineEntry{entry.start, entry.stop, entry.waypoint, entry.state, script.index_of(entry.state)});
    }
}

bool write_game_state(const GameState& state, std::vector<uint8_t>& out) {
    out.clear();
    Writer w(out);
    w.raw(kMagic, sizeof(kMagic));
    w.u32(kGameStateVersion);
    w.text(state.title);
    w.text(state.world);
    w.text(state.start);
    w.i32(state.day);
    w.f32(state.minutes);
    w.f32(state.play_seconds);
    w.text(state.saved);
    w.u32(uint32_t(state.globals.size()));
    for (const auto& [name, words] : state.globals) {
        w.text(name);
        w.ints(words);
    }
    w.u32(uint32_t(state.known_infos.size()));
    for (const std::string& info : state.known_infos) w.text(info);
    w.u32(uint32_t(state.journal.size()));
    for (const JournalRecordTopic& topic : state.journal) {
        w.text(topic.name);
        w.flag(topic.mission);
        w.u32(topic.status);
        w.u32(uint32_t(topic.entries.size()));
        for (const JournalRecordEntry& e : topic.entries) {
            w.text(e.text);
            w.i32(e.day);
            w.i32(e.hour);
            w.i32(e.minute);
        }
    }
    w.u32(state.attitude_size);
    w.ints(state.attitudes);
    w.flag(state.has_hero);
    if (state.has_hero) write_npc(w, state.hero);
    w.u32(uint32_t(state.worlds.size()));
    for (const auto& [name, world] : state.worlds) write_world(w, world);
    w.ints(state.quick_slots);
    w.flag(state.sky.valid);
    w.u32(state.sky.day);
    w.f32(state.sky.rain_start);
    w.f32(state.sky.rain_stop);
    w.flag(state.sky.lightning);
    w.i32(state.sky.rains);
    w.flag(state.sky.raining);
    w.f32(state.sky.last_time);
    w.f32(state.sky.wet_ground);
    w.f32(state.sky.wet_puddles);
    return true;
}

bool read_game_state(std::span<const uint8_t> data, GameState& state, std::string* error) {
    if (data.size() < sizeof(kMagic) || std::memcmp(data.data(), kMagic, sizeof(kMagic)) != 0) {
        if (error) *error = "not a GothicPort save";
        return false;
    }
    Reader r(data.subspan(sizeof(kMagic)));
    state = GameState{};
    state.version = r.u32();
    if (state.version < 1 || state.version > kGameStateVersion) {
        if (error) *error = "unsupported save version";
        return false;
    }
    state.title = r.text();
    state.world = r.text();
    state.start = r.text();
    state.day = r.i32();
    state.minutes = r.f32();
    state.play_seconds = r.f32();
    state.saved = r.text();
    state.globals.resize(r.count());
    for (auto& [name, words] : state.globals) {
        name = r.text();
        words = r.ints();
    }
    state.known_infos.resize(r.count());
    for (std::string& info : state.known_infos) info = r.text();
    state.journal.resize(r.count());
    for (JournalRecordTopic& topic : state.journal) {
        topic.name = r.text();
        topic.mission = r.flag();
        topic.status = uint8_t(r.u32());
        topic.entries.resize(r.count());
        for (JournalRecordEntry& e : topic.entries) {
            e.text = r.text();
            e.day = r.i32();
            e.hour = r.i32();
            e.minute = r.i32();
        }
    }
    state.attitude_size = r.u32();
    state.attitudes = r.ints();
    state.has_hero = r.flag();
    if (state.has_hero) state.hero = read_npc(r, state.version);
    const uint32_t worlds = r.count();
    for (uint32_t i = 0; i < worlds && r.ok(); ++i) {
        WorldRecord world = read_world(r, state.version);
        state.worlds[world.world] = std::move(world);
    }
    if (state.version >= 2) state.quick_slots = r.ints();
    if (state.version >= 4) {
        state.sky.valid = r.flag();
        state.sky.day = r.u32();
        state.sky.rain_start = r.f32();
        state.sky.rain_stop = r.f32();
        state.sky.lightning = r.flag();
        state.sky.rains = r.i32();
        state.sky.raining = r.flag();
        state.sky.last_time = r.f32();
        state.sky.wet_ground = r.f32();
        state.sky.wet_puddles = r.f32();
    }
    state.version = kGameStateVersion;
    if (!r.ok()) {
        if (error) *error = "save file is cut short";
        return false;
    }
    return true;
}

}
