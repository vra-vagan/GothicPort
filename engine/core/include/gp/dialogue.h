#pragma once

#include "gp/daedalus.h"
#include "gp/inventory.h"
#include "gp/item.h"
#include "gp/output_units.h"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gp {

struct InfoDef {
    int32_t symbol = -1;
    std::string instance;
    std::string description;
    int32_t npc = -1;
    int32_t nr = 0;
    int32_t condition = -1;
    int32_t information = -1;
    bool important = false;
    bool permanent = false;
    bool trade = false;
};

struct DialogueTopic {
    int32_t info = -1;
    std::string instance;
    std::string description;
    int32_t nr = 0;
    bool important = false;
    bool permanent = false;
    bool trade = false;
};

struct DialogueChoice {
    int32_t info = -1;
    int32_t function = -1;
    std::string text;
};

enum class DialogueEventKind : uint8_t {
    Line,
    GiveItem,
    TakeItem,
    JournalTopic,
    JournalEntry,
    JournalStatus,
    Trade,
    Talk,
    Stop,
};

struct DialogueEvent {
    DialogueEventKind kind = DialogueEventKind::Line;
    int32_t npc = -1;
    int32_t other = -1;
    int32_t item = -1;
    int32_t amount = 0;
    int32_t value = 0;
    std::string name;
    std::string text;
    std::string sound;
    uint64_t serial = 0;
};

struct DialogueQueue {
    std::function<bool(DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& name, bool svm,
                       uint64_t serial)>
        line;
    std::function<bool(DaedalusInstance* npc, uint64_t serial)> stop;
    std::function<bool(DaedalusInstance* npc)> process;
    std::function<bool(DaedalusInstance* npc)> idle;
    std::function<bool(uint64_t serial)> pending;
    std::function<void()> detach;
};

class Dialogue {
public:
    using InventoryLookup = std::function<Inventory*(DaedalusInstance*)>;
    using BarkSink = std::function<void(const DialogueEvent&)>;

    Dialogue(DaedalusVm& vm, ItemCatalog& catalog, const OutputUnits* units = nullptr);
    ~Dialogue();
    Dialogue(const Dialogue&) = delete;
    Dialogue& operator=(const Dialogue&) = delete;

    void set_queue(DialogueQueue queue);
    void release(uint64_t serial);
    bool released(uint64_t serial) const;
    void finish_line(uint64_t serial) { done_.insert(serial); }
    bool line_done(uint64_t serial) const { return !open_ || done_.count(serial) != 0; }
    bool idle(DaedalusInstance* npc) const { return !queue_.idle || queue_.idle(npc); }
    void request_talk(DaedalusInstance* npc);
    bool talk_active() const { return open_ || talk_request_ != nullptr; }
    uint64_t stop_serial() const { return stop_serial_; }

    void install();
    void set_output_units(const OutputUnits* units) { units_ = units; }
    const OutputUnits* output_units() const { return units_; }
    void set_hero(DaedalusInstance* hero);
    DaedalusInstance* hero() const { return hero_; }
    void set_inventory_lookup(InventoryLookup lookup) { lookup_ = std::move(lookup); }
    Inventory* inventory_of(DaedalusInstance* npc);

    const std::vector<InfoDef>& infos();
    const InfoDef* info(int32_t symbol);
    DaedalusInstance* instance_of(int32_t symbol);
    std::vector<DialogueTopic> topics(DaedalusInstance* npc, bool important_only = false);
    std::vector<DialogueTopic> topics(int32_t npc_symbol, bool important_only = false);

    bool run(DaedalusInstance* npc, int32_t info_symbol);
    int32_t condition(DaedalusInstance* npc, int32_t info_symbol);
    bool has_info(DaedalusInstance* npc, bool important);

    DaedalusInstance* talk_request() const { return talk_request_; }
    DaedalusInstance* take_talk_request();
    void set_open(bool open);
    bool open() const { return open_; }
    bool run_choice(DaedalusInstance* npc, size_t index);
    bool say(DaedalusInstance* speaker, std::string_view function);

    void set_bark_sink(BarkSink sink) { bark_ = std::move(sink); }
    const DialogueEvent& last_bark() const { return last_bark_; }

    const std::vector<DialogueEvent>& events() const { return events_; }
    const std::vector<DialogueChoice>& choices() const { return choices_; }
    void clear_choices() { choices_.clear(); }
    void clear_events();
    bool finished() const { return finished_; }

    bool known(int32_t info_symbol) const { return known_.count(info_symbol) != 0; }
    void set_known(int32_t info_symbol, bool value = true);
    const std::unordered_set<int32_t>& known_infos() const { return known_; }
    void restore_known(std::unordered_set<int32_t> known) { known_ = std::move(known); }

    const std::string& last_error() const { return error_; }

private:
    void ensure_infos();
    void refresh_info(InfoDef& def);
    int32_t call(DaedalusInstance* npc, int32_t function);
    DialogueEvent make_line(DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& name,
                            bool svm) const;
    std::string svm_output(DaedalusInstance* speaker, const std::string& field) const;
    void transfer(DaedalusVm& vm, bool create, bool with_amount);

    DaedalusVm& vm_;
    ItemCatalog& catalog_;
    const OutputUnits* units_ = nullptr;
    DaedalusInstance* hero_ = nullptr;
    InventoryLookup lookup_;
    std::unordered_map<uint32_t, Inventory> inventories_;
    std::vector<InfoDef> infos_;
    std::unordered_map<int32_t, size_t> info_index_;
    std::unordered_map<int32_t, std::vector<size_t>> by_npc_;
    std::vector<DialogueEvent> events_;
    std::vector<DialogueChoice> choices_;
    std::unordered_set<int32_t> known_;
    BarkSink bark_;
    DialogueEvent last_bark_;
    bool installed_ = false;
    DaedalusVm::External previous_output_;
    DaedalusVm::External previous_output_svm_;
    DaedalusVm::External previous_output_svm_overlay_;
    uint32_t random_ = 0x2545F491u;
    int32_t info_class_ = -1;
    bool infos_loaded_ = false;
    DaedalusInstance* talk_request_ = nullptr;
    bool active_ = false;
    bool open_ = false;
    bool finished_ = false;
    bool permanent_untold_ = false;
    DialogueQueue queue_;
    uint64_t serial_ = 0;
    uint64_t stop_serial_ = 0;
    std::unordered_set<uint64_t> released_;
    std::unordered_set<uint64_t> done_;
    std::string error_;
};

const char* dialogue_event_name(DialogueEventKind kind);

}
