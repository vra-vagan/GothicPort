#include "gp/dialogue.h"

#include "gp/vfs.h"

#include <algorithm>

namespace gp {

namespace {

int32_t class_of(const DaedalusScript& script, int32_t symbol) {
    if (symbol < 0 || static_cast<size_t>(symbol) >= script.symbols.size()) return -1;
    int32_t parent = script.symbols[symbol].parent;
    while (parent >= 0 && static_cast<size_t>(parent) < script.symbols.size() &&
           script.symbols[parent].type == DaedalusType::Prototype) {
        parent = script.symbols[parent].parent;
    }
    return parent;
}

int32_t function_symbol(int32_t value) { return value > 0 ? value : -1; }

}

Dialogue::Dialogue(DaedalusVm& vm, ItemCatalog& catalog, const OutputUnits* units)
    : vm_(vm), catalog_(catalog), units_(units) {
    info_class_ = vm.script().index_of("C_INFO");
    permanent_untold_ = vm.script().index_of("C_NPC.HITCHANCE") >= 0;
    install();
}

Dialogue::~Dialogue() {
    if (queue_.detach) queue_.detach();
}

void Dialogue::set_queue(DialogueQueue queue) {
    if (queue_.detach) queue_.detach();
    queue_ = std::move(queue);
}

void Dialogue::set_open(bool open) {
    open_ = open;
    released_.clear();
    done_.clear();
    stop_serial_ = 0;
    finished_ = false;
}

void Dialogue::release(uint64_t serial) {
    released_.insert(serial);
    if (serial != 0 && serial == stop_serial_) finished_ = true;
}

bool Dialogue::released(uint64_t serial) const {
    if (released_.count(serial) != 0) return true;
    return !queue_.pending || !queue_.pending(serial);
}

void Dialogue::request_talk(DaedalusInstance* npc) {
    if (!open_ && !talk_request_ && npc) talk_request_ = npc;
}

void Dialogue::set_hero(DaedalusInstance* hero) {
    hero_ = hero;
    vm_.set_global_instance("HERO", hero);
}

Inventory* Dialogue::inventory_of(DaedalusInstance* npc) {
    if (!npc) return nullptr;
    if (lookup_) {
        if (Inventory* own = lookup_(npc)) return own;
    }
    return &inventories_[npc->symbol];
}

void Dialogue::clear_events() { events_.clear(); }

void Dialogue::set_known(int32_t info_symbol, bool value) {
    if (value) {
        known_.insert(info_symbol);
    } else {
        known_.erase(info_symbol);
    }
}

std::string Dialogue::svm_output(DaedalusInstance* speaker, const std::string& field) const {
    if (!speaker) return {};
    const int32_t voice = vm_.get_int(*speaker, "C_NPC.VOICE");
    const int32_t symbol = vm_.script().index_of("SVM_" + std::to_string(voice));
    if (symbol < 0) return {};
    DaedalusInstance* instance = vm_.instance_of(static_cast<uint32_t>(symbol));
    if (!instance) instance = vm_.init_instance(static_cast<uint32_t>(symbol));
    if (!instance) return {};
    return vm_.get_string(*instance, "C_SVM." + field);
}

DialogueEvent Dialogue::make_line(DaedalusInstance* speaker, DaedalusInstance* listener, const std::string& output,
                                  bool svm) const {
    DialogueEvent event;
    event.kind = DialogueEventKind::Line;
    std::string name = output;
    if (svm) {
        const std::string field = name.starts_with("$") ? name.substr(1) : name;
        name = svm_output(speaker, to_upper_ascii(field));
    }
    if (name.empty()) return event;
    event.npc = speaker ? static_cast<int32_t>(speaker->symbol) : -1;
    event.other = listener ? static_cast<int32_t>(listener->symbol) : -1;
    event.name = name;
    event.sound = to_upper_ascii(name) + ".WAV";
    if (units_) {
        if (const OutputUnit* unit = units_->find(name)) {
            event.text = unit->text;
            if (!unit->sound.empty()) event.sound = to_upper_ascii(unit->sound);
        }
    }
    return event;
}

void Dialogue::transfer(DaedalusVm& vm, bool create, bool with_amount) {
    const int32_t amount = with_amount ? vm.pop_int() : 1;
    const int32_t item = vm.pop_int();
    DaedalusInstance* owner = vm.pop_instance();
    int32_t moved = 0;
    if (Inventory* inventory = inventory_of(owner)) {
        moved = create ? inventory->add(item, amount) : inventory->remove(item, amount);
        if (!create) moved = moved > 0 ? 1 : 0;
        if (create && !with_amount && item >= 0 && catalog_.def(item)) {
            vm.set_global_instance("ITEM", vm.instance_of(uint32_t(item)));
        }
    }
    DialogueEvent event;
    event.kind = create ? DialogueEventKind::GiveItem : DialogueEventKind::TakeItem;
    event.npc = owner ? static_cast<int32_t>(owner->symbol) : -1;
    event.item = item;
    event.amount = amount;
    if (const ItemDef* def = catalog_.def(item)) {
        event.name = def->instance;
        event.text = def->name;
    }
    events_.push_back(std::move(event));
    if (!create) vm.push_int(moved);
}

void Dialogue::install() {
    if (installed_) return;
    installed_ = true;
    previous_output_ = vm_.external("AI_OUTPUT");
    previous_output_svm_ = vm_.external("AI_OUTPUTSVM");
    previous_output_svm_overlay_ = vm_.external("AI_OUTPUTSVM_OVERLAY");

    auto output = [this](bool svm, DaedalusVm::External* previous) {
        return [this, svm, previous](DaedalusVm& v) {
            std::string name = v.pop_string();
            DaedalusInstance* listener = v.pop_instance();
            DaedalusInstance* speaker = v.pop_instance();
            DialogueEvent line = make_line(speaker, listener, name, svm);
            if (active_) {
                if (line.name.empty()) return;
                line.serial = ++serial_;
                if (!(queue_.line && queue_.line(speaker, listener, name, svm, line.serial))) release(line.serial);
                events_.push_back(std::move(line));
                return;
            }
            if (!line.name.empty()) {
                last_bark_ = line;
                if (bark_) bark_(last_bark_);
            }
            if (*previous) {
                v.push_instance(speaker);
                v.push_instance(listener);
                v.push_string(std::move(name));
                (*previous)(v);
            }
        };
    };
    vm_.register_external("AI_OUTPUT", output(false, &previous_output_));
    vm_.register_external("AI_OUTPUTSVM", output(true, &previous_output_svm_));
    vm_.register_external("AI_OUTPUTSVM_OVERLAY", output(true, &previous_output_svm_overlay_));

    vm_.register_external("INFO_ADDCHOICE", [this](DaedalusVm& v) {
        DialogueChoice choice;
        choice.function = function_symbol(v.pop_int());
        choice.text = v.pop_string();
        choice.info = v.pop_int();
        choices_.insert(choices_.begin(), std::move(choice));
    });
    vm_.register_external("INFO_CLEARCHOICES", [this](DaedalusVm& v) {
        const int32_t info_symbol = v.pop_int();
        choices_.erase(std::remove_if(choices_.begin(), choices_.end(),
                                      [&](const DialogueChoice& c) { return c.info == info_symbol; }),
                       choices_.end());
    });
    vm_.register_external("AI_STOPPROCESSINFOS", [this](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        DialogueEvent event;
        event.kind = DialogueEventKind::Stop;
        event.npc = npc ? static_cast<int32_t>(npc->symbol) : -1;
        event.serial = ++serial_;
        stop_serial_ = event.serial;
        events_.push_back(std::move(event));
        if (!(queue_.stop && npc && queue_.stop(npc, stop_serial_))) release(stop_serial_);
    });
    vm_.register_external("AI_PROCESSINFOS", [this](DaedalusVm& v) {
        DaedalusInstance* npc = v.pop_instance();
        if (open_ || talk_request_ || !npc) return;
        if (queue_.process && queue_.process(npc)) return;
        talk_request_ = npc;
    });
    vm_.register_external("NPC_CHECKINFO", [this](DaedalusVm& v) {
        const int32_t important = v.pop_int();
        DaedalusInstance* npc = v.pop_instance();
        v.push_int(has_info(npc, important != 0) ? 1 : 0);
    });
    vm_.register_external("INFOMANAGER_HASFINISHED", [this](DaedalusVm& v) {
        v.push_int(open_ || talk_request_ ? 0 : 1);
    });
    vm_.register_external("NPC_KNOWSINFO", [this](DaedalusVm& v) {
        const int32_t info_symbol = v.pop_int();
        v.pop_instance();
        bool told = known(info_symbol);
        if (told && permanent_untold_) {
            const InfoDef* def = info(info_symbol);
            if (def && def->permanent) told = false;
        }
        v.push_int(told ? 1 : 0);
    });

    vm_.register_external("CREATEINVITEM", [this](DaedalusVm& v) { transfer(v, true, false); });
    vm_.register_external("CREATEINVITEMS", [this](DaedalusVm& v) { transfer(v, true, true); });
    vm_.register_external("NPC_REMOVEINVITEM", [this](DaedalusVm& v) { transfer(v, false, false); });
    vm_.register_external("NPC_REMOVEINVITEMS", [this](DaedalusVm& v) { transfer(v, false, true); });
    vm_.register_external("NPC_HASITEMS", [this](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        Inventory* inventory = inventory_of(v.pop_instance());
        v.push_int(inventory ? inventory->count(item) : 0);
    });
    vm_.register_external("NPC_GETINVITEM", [this](DaedalusVm& v) {
        const int32_t item = v.pop_int();
        Inventory* inventory = inventory_of(v.pop_instance());
        DaedalusInstance* instance = nullptr;
        if (inventory && inventory->count(item) > 0 && catalog_.def(item)) {
            instance = vm_.instance_of(static_cast<uint32_t>(item));
        }
        v.set_global_instance("ITEM", instance);
        v.push_instance(instance);
    });
    auto equip = [this](DaedalusVm& v, bool create) {
        const int32_t item = v.pop_int();
        Inventory* inventory = inventory_of(v.pop_instance());
        if (!inventory) return;
        if (create && catalog_.def(item)) inventory->add(item, 1);
        inventory->equip(catalog_, item);
    };
    vm_.register_external("EQUIPITEM", [equip](DaedalusVm& v) { equip(v, true); });
    vm_.register_external("AI_EQUIPARMOR", [equip](DaedalusVm& v) { equip(v, false); });

    auto journal = [this](DialogueEventKind kind, DaedalusVm::External previous) {
        return [this, kind, previous](DaedalusVm& v) {
            DialogueEvent event;
            event.kind = kind;
            if (kind == DialogueEventKind::JournalEntry) {
                event.text = v.pop_string();
            } else {
                event.value = v.pop_int();
            }
            event.name = v.pop_string();
            if (previous) {
                v.push_string(event.name);
                if (kind == DialogueEventKind::JournalEntry) {
                    v.push_string(event.text);
                } else {
                    v.push_int(event.value);
                }
                previous(v);
            }
            events_.push_back(std::move(event));
        };
    };
    vm_.register_external("LOG_CREATETOPIC",
                          journal(DialogueEventKind::JournalTopic, vm_.external("LOG_CREATETOPIC")));
    vm_.register_external("LOG_ADDENTRY", journal(DialogueEventKind::JournalEntry, vm_.external("LOG_ADDENTRY")));
    vm_.register_external("LOG_SETTOPICSTATUS",
                          journal(DialogueEventKind::JournalStatus, vm_.external("LOG_SETTOPICSTATUS")));

    auto fallback = [this](std::string_view name, DaedalusVm::External handler) {
        if (!vm_.external(name)) vm_.register_external(name, std::move(handler));
    };
    fallback("NPC_ISPLAYER", [this](DaedalusVm& v) { v.push_int(v.pop_instance() == hero_ && hero_ != nullptr); });
    fallback("HLP_GETNPC", [](DaedalusVm& v) {
        const int32_t symbol = v.pop_int();
        v.push_instance(symbol >= 0 ? v.instance_of(static_cast<uint32_t>(symbol)) : nullptr);
    });
    fallback("HLP_ISVALIDNPC", [](DaedalusVm& v) { v.push_int(v.pop_instance() != nullptr); });
    fallback("HLP_ISVALIDITEM", [](DaedalusVm& v) { v.push_int(v.pop_instance() != nullptr); });
    fallback("HLP_GETINSTANCEID", [](DaedalusVm& v) {
        DaedalusInstance* instance = v.pop_instance();
        v.push_int(instance ? static_cast<int32_t>(instance->symbol) : -1);
    });
    fallback("HLP_STRCMP", [](DaedalusVm& v) {
        const std::string b = v.pop_string();
        const std::string a = v.pop_string();
        v.push_int(to_upper_ascii(a) == to_upper_ascii(b));
    });
    fallback("HLP_RANDOM", [this](DaedalusVm& v) {
        const int32_t bound = v.pop_int();
        random_ = random_ * 1103515245u + 12345u;
        v.push_int(bound > 0 ? static_cast<int32_t>((random_ >> 8) % static_cast<uint32_t>(bound)) : 0);
    });
    fallback("CONCATSTRINGS", [](DaedalusVm& v) {
        const std::string b = v.pop_string();
        const std::string a = v.pop_string();
        v.push_string(a + b);
    });
    fallback("INTTOSTRING", [](DaedalusVm& v) { v.push_string(std::to_string(v.pop_int())); });
    fallback("FLOATTOSTRING", [](DaedalusVm& v) { v.push_string(std::to_string(v.pop_float())); });
    fallback("INTTOFLOAT", [](DaedalusVm& v) { v.push_float(static_cast<float>(v.pop_int())); });
    fallback("FLOATTOINT", [](DaedalusVm& v) { v.push_int(static_cast<int32_t>(v.pop_float())); });
}

void Dialogue::refresh_info(InfoDef& def) {
    DaedalusInstance* values = vm_.instance_of(static_cast<uint32_t>(def.symbol));
    if (!values || static_cast<int32_t>(values->class_symbol) != info_class_) return;
    def.description = vm_.get_string(*values, "C_INFO.DESCRIPTION");
    def.important = vm_.get_int(*values, "C_INFO.IMPORTANT") != 0;
    def.permanent = vm_.get_int(*values, "C_INFO.PERMANENT") != 0;
    def.trade = vm_.get_int(*values, "C_INFO.TRADE") != 0;
}

void Dialogue::ensure_infos() {
    if (infos_loaded_) return;
    infos_loaded_ = true;
    if (info_class_ < 0) {
        error_ = "no C_INFO in the script";
        return;
    }
    const DaedalusScript& script = vm_.script();
    for (size_t i = 0; i < script.symbols.size(); ++i) {
        const auto symbol = static_cast<int32_t>(i);
        if (script.symbols[i].type != DaedalusType::Instance) continue;
        if (class_of(script, symbol) != info_class_) continue;
        DaedalusInstance* values = vm_.instance_of(static_cast<uint32_t>(symbol));
        if (!values || static_cast<int32_t>(values->class_symbol) != info_class_) {
            values = vm_.init_instance(static_cast<uint32_t>(symbol));
        }
        if (!values) continue;
        InfoDef def;
        def.symbol = symbol;
        def.instance = script.symbols[i].name;
        def.npc = vm_.get_int(*values, "C_INFO.NPC");
        def.nr = vm_.get_int(*values, "C_INFO.NR");
        def.condition = function_symbol(vm_.get_int(*values, "C_INFO.CONDITION"));
        def.information = function_symbol(vm_.get_int(*values, "C_INFO.INFORMATION"));
        def.description = vm_.get_string(*values, "C_INFO.DESCRIPTION");
        def.important = vm_.get_int(*values, "C_INFO.IMPORTANT") != 0;
        def.permanent = vm_.get_int(*values, "C_INFO.PERMANENT") != 0;
        def.trade = vm_.get_int(*values, "C_INFO.TRADE") != 0;
        info_index_.emplace(symbol, infos_.size());
        by_npc_[def.npc].push_back(infos_.size());
        infos_.push_back(std::move(def));
    }
}

const std::vector<InfoDef>& Dialogue::infos() {
    ensure_infos();
    return infos_;
}

const InfoDef* Dialogue::info(int32_t symbol) {
    ensure_infos();
    const auto it = info_index_.find(symbol);
    return it == info_index_.end() ? nullptr : &infos_[it->second];
}

DaedalusInstance* Dialogue::instance_of(int32_t symbol) {
    if (symbol < 0 || static_cast<size_t>(symbol) >= vm_.script().symbols.size()) return nullptr;
    if (vm_.script().symbols[symbol].type != DaedalusType::Instance) return nullptr;
    DaedalusInstance* instance = vm_.instance_of(static_cast<uint32_t>(symbol));
    return instance ? instance : vm_.init_instance(static_cast<uint32_t>(symbol));
}

int32_t Dialogue::call(DaedalusInstance* npc, int32_t function) {
    if (function < 0 || static_cast<size_t>(function) >= vm_.script().symbols.size()) return 0;
    const size_t depth = vm_.stack_size();
    DaedalusInstance* previous_self = vm_.global_instance("SELF");
    DaedalusInstance* previous_other = vm_.global_instance("OTHER");
    vm_.set_global_instance("SELF", npc);
    vm_.set_global_instance("OTHER", hero_);
    vm_.clear_error();
    int32_t result = 0;
    const bool ok = vm_.call(static_cast<uint32_t>(function));
    if (ok && (vm_.script().symbols[function].flags & kDaedalusReturn) && vm_.stack_size() > depth) {
        result = vm_.pop_int();
    }
    vm_.truncate_stack(depth);
    vm_.set_global_instance("SELF", previous_self);
    vm_.set_global_instance("OTHER", previous_other);
    if (!ok) error_ = vm_.last_error().empty() ? "script call failed" : vm_.last_error();
    return result;
}

std::vector<DialogueTopic> Dialogue::topics(int32_t npc_symbol, bool important_only) {
    return topics(instance_of(npc_symbol), important_only);
}

std::vector<DialogueTopic> Dialogue::topics(DaedalusInstance* npc, bool important_only) {
    ensure_infos();
    std::vector<DialogueTopic> out;
    if (!npc) return out;
    const auto it = by_npc_.find(static_cast<int32_t>(npc->symbol));
    if (it == by_npc_.end()) return out;
    for (size_t index : it->second) {
        InfoDef& def = infos_[index];
        refresh_info(def);
        if (important_only != def.important) continue;
        if (!def.permanent && known(def.symbol)) continue;
        if (def.condition >= 0 && call(npc, def.condition) != 1) continue;
        DialogueTopic topic;
        topic.info = def.symbol;
        topic.instance = def.instance;
        topic.description = def.description;
        topic.nr = def.nr;
        topic.important = def.important;
        topic.permanent = def.permanent;
        topic.trade = def.trade;
        out.push_back(std::move(topic));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const DialogueTopic& a, const DialogueTopic& b) { return a.nr < b.nr; });
    return out;
}

bool Dialogue::has_info(DaedalusInstance* npc, bool important) {
    ensure_infos();
    if (!npc) return false;
    const auto it = by_npc_.find(static_cast<int32_t>(npc->symbol));
    if (it == by_npc_.end()) return false;
    for (size_t index : it->second) {
        InfoDef& def = infos_[index];
        refresh_info(def);
        if (important != def.important) continue;
        if (!def.permanent && known(def.symbol)) continue;
        if (def.condition >= 0 && call(npc, def.condition) != 1) continue;
        return true;
    }
    return false;
}

DaedalusInstance* Dialogue::take_talk_request() {
    DaedalusInstance* npc = talk_request_;
    talk_request_ = nullptr;
    return npc;
}

bool Dialogue::run(DaedalusInstance* npc, int32_t info_symbol) {
    ensure_infos();
    InfoDef* def = info_index_.count(info_symbol) ? &infos_[info_index_[info_symbol]] : nullptr;
    if (!def) {
        error_ = "no dialogue info for symbol " + std::to_string(info_symbol);
        return false;
    }
    refresh_info(*def);
    error_.clear();
    events_.clear();
    choices_.clear();
    active_ = true;
    call(npc, def->information);
    active_ = false;
    set_known(info_symbol);
    if (def->trade) {
        DialogueEvent event;
        event.kind = DialogueEventKind::Trade;
        event.npc = npc ? static_cast<int32_t>(npc->symbol) : -1;
        event.other = hero_ ? static_cast<int32_t>(hero_->symbol) : -1;
        events_.push_back(std::move(event));
    }
    return error_.empty();
}

int32_t Dialogue::condition(DaedalusInstance* npc, int32_t info_symbol) {
    ensure_infos();
    const InfoDef* def = info(info_symbol);
    if (!def) return 0;
    if (def->condition < 0) return 1;
    return call(npc, def->condition);
}

bool Dialogue::say(DaedalusInstance* speaker, std::string_view function) {
    const int32_t symbol = vm_.script().index_of(to_upper_ascii(function));
    if (symbol < 0 || vm_.script().symbols[symbol].type != DaedalusType::Function) {
        error_ = "no script function " + std::string(function);
        return false;
    }
    last_bark_ = DialogueEvent{};
    error_.clear();
    call(speaker, symbol);
    return error_.empty();
}

bool Dialogue::run_choice(DaedalusInstance* npc, size_t index) {
    if (index >= choices_.size()) {
        error_ = "no dialogue choice " + std::to_string(index);
        return false;
    }
    const int32_t function = choices_[index].function;
    const std::string text = choices_[index].text;
    for (auto it = choices_.begin(); it != choices_.end(); ++it) {
        if (it->text == text) {
            choices_.erase(it);
            break;
        }
    }
    error_.clear();
    events_.clear();
    active_ = true;
    call(npc, function);
    active_ = false;
    return error_.empty();
}

const char* dialogue_event_name(DialogueEventKind kind) {
    switch (kind) {
        case DialogueEventKind::Line: return "line";
        case DialogueEventKind::GiveItem: return "give";
        case DialogueEventKind::TakeItem: return "take";
        case DialogueEventKind::JournalTopic: return "topic";
        case DialogueEventKind::JournalEntry: return "entry";
        case DialogueEventKind::JournalStatus: return "status";
        case DialogueEventKind::Trade: return "trade";
        case DialogueEventKind::Talk: return "talk";
        case DialogueEventKind::Stop: return "stop";
    }
    return "?";
}

}
