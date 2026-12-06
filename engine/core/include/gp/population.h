#pragma once

#include "gp/actor.h"
#include "gp/daedalus.h"
#include "gp/inventory.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace gp {

class ItemCatalog;
class StaticLight;
struct ItemDef;

struct RoutineEntry {
    int start = 0;
    int stop = 0;
    std::string waypoint;
    std::string state;
    int32_t state_symbol = -1;
};

struct NpcVisual {
    std::string model;
    std::string body;
    std::string head;
    std::string armor;
    int body_texture = -1;
    int head_texture = -1;
    int skin = -1;
    int teeth = -1;
    Vec3 scale{1, 1, 1};
    float fatness = 0;
    struct FaceRandom {
        std::string name;
        float min = 0;
        float min_variation = 0;
        float max = 0;
        float max_variation = 0;
        float probability = 0;
    };
    std::vector<FaceRandom> face_randoms;
    std::vector<std::pair<std::string, std::string>> attachments;
    std::vector<std::string> overlays;
};

struct WorldItem {
    std::string visual;
    std::string spawnpoint;
    std::string name;
    int32_t instance = -1;
    int32_t count = 1;
};

struct GuildMovement {
    float step_height = 0;
    float jump_low = 0;
    float jump_mid = 0;
    float jump_up = 0;
    float slide_angle = 0;
    float slide_angle2 = 0;
    float fall_down_height = 0;
    float fall_down_damage = 0;
    float water_knee = 0;
    float water_chest = 0;
    float swim_time = 0;
    float dive_time = 0;
    float dive_damage_interval = 0;
    float turn_speed = 0;
    float fight_range_base = 0;
    float fight_range_fist = 0;
    float fight_range_away = 0;
    float fight_range_1hs = 0;
    float fight_range_1ha = 0;
    float fight_range_2hs = 0;
    float fight_range_2ha = 0;
    float disable_autoroll = 0;
    float climb_heading = 0;
    float climb_horizontal = 0;
    float climb_ground = 0;
    bool gothic1 = false;
};

struct GuildBloodRow {
    int32_t disabled = 0;
    int32_t distance = 0;
    int32_t amount = 0;
    int32_t flow = 0;
    std::string emitter;
    std::string texture;
};

struct GuildBlood {
    bool enabled = true;
    float distance = 1000.0f;
    float amount = 10.0f;
    bool flow = false;
    std::string emitter = "PFX_BLOOD";
    std::string texture = "ZBLOODSPLAT2.TGA";
};

bool guild_can_swim(const GuildMovement& movement);
bool guild_can_dive(const GuildMovement& movement);

struct Npc {
    uint32_t instance = 0;
    std::string name;
    std::string spawnpoint;
    int32_t guild = 0;
    int32_t true_guild = 0;
    int32_t start_state = -1;
    DaedalusInstance* script_instance = nullptr;
    NpcVisual visual;
    std::vector<RoutineEntry> routine;
    Inventory inventory;
    std::vector<int32_t> shown_equipment;
    bool equipment_seen = false;
    uint32_t body_revision = 0;
    uint32_t shown_body_revision = 0;
    bool respawn = false;
    bool fist_mode = false;
    int32_t fight_item = -1;
    bool placed = false;
    Vec3 placed_position;
    Vec3 placed_forward{0, 0, 1};
};

struct RoomAssignment {
    std::string name;
    int32_t guild = 0;
};

struct RoomOwner {
    std::string name;
    std::string npc;
};

struct MobRoutine {
    int minutes = 0;
    std::string scheme;
    int state = 0;
};

struct ObjectRoutine {
    int minutes = 0;
    std::string vob;
    int state = 0;
};

int mob_routine_state(const std::vector<MobRoutine>& routines, const std::string& scheme, float minutes_of_day);

constexpr size_t kNoHero = static_cast<size_t>(-1);

bool world_time_between(float minutes, int start, int stop);

struct LoadTalent {
    const DaedalusInstance* npc = nullptr;
    int32_t talent = 0;
    int32_t value = 0;
    bool skill = false;
};

struct LoadVideo {
    std::string name;
    bool screen_blend = false;
    bool exit_session = false;
};

struct LoadChapter {
    std::string title;
    std::string subtitle;
    std::string texture;
    std::string sound;
    int32_t wait_ms = 0;
};

struct Population {
    std::deque<Npc> npcs;
    size_t hero = kNoHero;
    std::vector<MobRoutine> mob_routines;
    std::vector<ObjectRoutine> object_routines;
    std::vector<RoomAssignment> rooms;
    std::vector<RoomOwner> room_owners;
    std::vector<WorldItem> items;
    std::vector<std::pair<std::string, size_t>> stubbed;
    std::vector<int32_t> turn_speed;
    std::vector<LoadTalent> talents;
    std::vector<LoadVideo> videos;
    std::vector<LoadChapter> chapters;
    std::string hero_start;
    std::string world;
    int32_t guild_human = 1;
    int32_t guild_human_last = 0;
    size_t instructions = 0;
    std::string error;

    float turn_speed_of(const Npc& npc) const;
    GuildMovement movement_of(const Npc& npc) const;
    std::vector<GuildMovement> movement;
    std::vector<GuildBloodRow> blood;
    int32_t blood_damage_max = 0;
    int32_t blood_size_divisor = 1;
    GuildBlood blood_of(const Npc& npc) const;
    std::vector<std::string> blood_visuals() const;
};

struct OverlayChange {
    std::string name;
    bool add = false;
};

constexpr int32_t kTalentAcrobatic = 11;

std::vector<OverlayChange> talent_skill_overlays(const std::string& model, int32_t talent, int32_t old_skill,
                                                 int32_t new_skill);
void apply_overlay_changes(NpcVisual& visual, const std::vector<OverlayChange>& changes);

bool populate_world(const DaedalusScript& script, const std::string& world_file, Population& population);
struct WorldRecord;
struct NpcRecord;

struct PopulateOptions {
    bool startup = true;
    const WorldRecord* world = nullptr;
    const NpcRecord* hero = nullptr;
    bool hero_placed = false;
    const std::vector<std::pair<std::string, std::vector<int32_t>>>* globals = nullptr;
    std::string hero_start;
    std::shared_ptr<const Vfs> vfs;
    std::string game_dir;
};

bool populate_world(DaedalusVm& vm, const std::string& world_file, Population& population);
bool populate_world(DaedalusVm& vm, const std::string& world_file, Population& population, const PopulateOptions& options);
std::string find_packed_script(const std::string& game_dir, const std::string& file_name);
std::string find_compiled_script(const std::string& game_dir, const std::string& file_name);

inline Npc* npc_of_instance(DaedalusInstance* instance) { return instance ? static_cast<Npc*>(instance->user) : nullptr; }
bool construct_npc(DaedalusVm& vm, uint32_t instance, const std::string& spawn, Npc& npc);
void restore_npc_state(DaedalusVm& vm, const NpcRecord& record, Npc& npc, int32_t built_routine);
void register_npc_visual_externals(DaedalusVm& vm, std::shared_ptr<ItemCatalog> catalog);
void apply_equip_visual(const ItemDef& def, NpcVisual& visual);
void equipment_visuals(ItemCatalog& catalog, Npc& npc);
void refresh_equipment_visual(ItemCatalog& catalog, Npc& npc);
int64_t npc_asset(ActorScene& scene, const Vfs& vfs, const NpcVisual& visual);
void dress_npc(ActorScene& scene, const Vfs& vfs, const NpcVisual& visual, Actor& actor);

struct PlacementStats {
    size_t placed = 0;
    size_t on_routine = 0;
    size_t at_spawn = 0;
    size_t unresolved = 0;
    size_t missing_visual = 0;
};

const RoutineEntry* active_routine(const Npc& npc, int minutes_of_day);
std::vector<Vob> item_vobs(const Population& population, const World& world, size_t* unresolved = nullptr,
                           std::vector<size_t>* item_indices = nullptr);
void place_npcs(const Population& population, const World& world, const Vfs& vfs, int minutes_of_day,
                ActorScene& scene, PlacementStats* stats = nullptr, std::vector<size_t>* actor_npcs = nullptr,
                const StaticLight* ground = nullptr);

}
