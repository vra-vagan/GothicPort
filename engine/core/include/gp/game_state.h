#pragma once

#include "gp/daedalus.h"
#include "gp/geometry.h"
#include "gp/inventory.h"
#include "gp/population.h"

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace gp {

constexpr uint32_t kGameStateVersion = 5;
constexpr size_t kSavedTalents = 32;

struct RoutineRecord {
    int32_t start = 0;
    int32_t stop = 0;
    std::string waypoint;
    std::string state;
};

struct NewsRecord {
    int32_t id = 0;
    bool gossip = false;
    bool guild_victim = false;
    bool told = false;
    int32_t witness = -1;
    int32_t offender = -1;
    int32_t victim = -1;
    float spread_time = 0;
    int32_t spread_type = 0;
};

struct NpcRecord {
    int32_t symbol = -1;
    Vec3 position;
    Vec3 forward{0, 0, 1};
    std::vector<int32_t> words;
    std::vector<std::string> strings;
    std::vector<InventoryStack> items;
    std::array<int32_t, kEquipSlots> equipped{};
    std::string armor;
    std::vector<std::string> overlays;
    float fatness = 0;
    Vec3 scale{1, 1, 1};
    bool dead = false;
    std::array<int32_t, kSavedTalents> skills{};
    std::array<int32_t, kSavedTalents> values{};
    std::vector<int32_t> spells;
    bool extended = false;
    int32_t true_guild = -1;
    bool has_routine = false;
    std::vector<RoutineRecord> routine;
    int32_t attitude = -1;
    int32_t temp_attitude = -1;
    std::string state;
    bool state_routine = false;
    std::string last_state;
    bool removed = false;
    bool spawn_state = false;
    bool spawn_flag = true;
    bool spawned_out = false;
    std::vector<NewsRecord> news;
    bool in_world_known = false;
    bool in_world = false;
    Vec3 home;
    std::string next_state;
    bool next_routine = false;
    bool routine_pending = false;
    int32_t enemy = -1;
    int32_t weapon = 0;
};

struct DroppedRecord {
    int32_t item = -1;
    int32_t amount = 1;
    Vec3 position;
};

struct MobRecord {
    uint32_t vob = 0;
    int32_t state = 0;
    bool locked = false;
    bool destroyed = false;
    std::vector<InventoryStack> contents;
};

struct TriggerRecord {
    uint32_t vob = 0;
    bool enabled = true;
    int32_t count = -1;
    bool fired = false;
    uint32_t list_act = 0;
    int32_t state = 0;
    float frame = 0;
    float dir = 0;
    int32_t act = 0;
    int32_t next = 0;
    int32_t events = 0;
    bool locked = false;
    uint32_t code_count = 0;
    uint32_t filled = 0;
};

struct WorldRecord {
    std::string world;
    std::vector<NpcRecord> npcs;
    std::vector<uint32_t> taken;
    std::vector<DroppedRecord> dropped;
    std::vector<MobRecord> mobs;
    std::vector<TriggerRecord> triggers;
};

struct JournalRecordEntry {
    std::string text;
    int32_t day = 0;
    int32_t hour = 0;
    int32_t minute = 0;
};

struct JournalRecordTopic {
    std::string name;
    bool mission = false;
    uint8_t status = 0;
    std::vector<JournalRecordEntry> entries;
};

struct SkyRecord {
    bool valid = false;
    uint32_t day = 0;
    float rain_start = 0;
    float rain_stop = 0;
    bool lightning = false;
    int32_t rains = 0;
    bool raining = false;
    float last_time = -1;
    float wet_ground = 0;
    float wet_puddles = 0;
};

struct GameState {
    uint32_t version = kGameStateVersion;
    std::string title;
    std::string world;
    std::string start;
    int32_t day = 0;
    float minutes = 600;
    float play_seconds = 0;
    std::string saved;
    std::vector<std::pair<std::string, std::vector<int32_t>>> globals;
    std::vector<std::string> known_infos;
    std::vector<JournalRecordTopic> journal;
    std::vector<int32_t> attitudes;
    uint32_t attitude_size = 0;
    NpcRecord hero;
    bool has_hero = false;
    std::map<std::string, WorldRecord> worlds;
    std::vector<int32_t> quick_slots;
    SkyRecord sky;
};

std::vector<std::pair<std::string, std::vector<int32_t>>> capture_int_globals(const DaedalusVm& vm);
void restore_int_globals(DaedalusVm& vm, const std::vector<std::pair<std::string, std::vector<int32_t>>>& globals);
NpcRecord capture_npc(const Npc& npc);
void apply_npc(const NpcRecord& record, Npc& npc);
void apply_npc_routine(const DaedalusScript& script, const NpcRecord& record, Npc& npc);

bool write_game_state(const GameState& state, std::vector<uint8_t>& out);
bool read_game_state(std::span<const uint8_t> data, GameState& state, std::string* error = nullptr);

}
