#include "gp/journal.h"

namespace gp {

namespace {

int32_t constant(const DaedalusScript& script, const char* name, int32_t fallback) {
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[symbol].words.empty()) return fallback;
    return script.symbols[symbol].words[0];
}

}

void Journal::install(DaedalusVm& vm) {
    if (installed_) return;
    installed_ = true;
    const DaedalusScript& script = vm.script();
    mission_section_ = constant(script, "LOG_MISSION", 0);
    running_ = constant(script, "LOG_RUNNING", 1);
    success_ = constant(script, "LOG_SUCCESS", 2);
    failed_ = constant(script, "LOG_FAILED", 3);
    obsolete_ = constant(script, "LOG_OBSOLETE", 4);

    previous_create_ = vm.external("LOG_CREATETOPIC");
    previous_entry_ = vm.external("LOG_ADDENTRY");
    previous_status_ = vm.external("LOG_SETTOPICSTATUS");

    vm.register_external("LOG_CREATETOPIC", [this](DaedalusVm& v) {
        const int32_t section = v.pop_int();
        const std::string name = v.pop_string();
        if (previous_create_) {
            v.push_string(name);
            v.push_int(section);
            previous_create_(v);
        }
        create(name, section == mission_section_);
    });
    vm.register_external("LOG_ADDENTRY", [this](DaedalusVm& v) {
        const std::string text = v.pop_string();
        const std::string name = v.pop_string();
        if (previous_entry_) {
            v.push_string(name);
            v.push_string(text);
            previous_entry_(v);
        }
        add_entry(name, text);
    });
    vm.register_external("LOG_SETTOPICSTATUS", [this](DaedalusVm& v) {
        const int32_t value = v.pop_int();
        const std::string name = v.pop_string();
        if (previous_status_) {
            v.push_string(name);
            v.push_int(value);
            previous_status_(v);
        }
        set_status(name, status_of(value));
    });
}

void Journal::set_time(int day, int hour, int minute) {
    day_ = day;
    hour_ = hour;
    minute_ = minute;
}

JournalStatus Journal::status_of(int32_t script_value) const {
    if (script_value == running_) return JournalStatus::Running;
    if (script_value == success_) return JournalStatus::Success;
    if (script_value == failed_) return JournalStatus::Failed;
    if (script_value == obsolete_) return JournalStatus::Obsolete;
    return JournalStatus::Free;
}

JournalTopic* Journal::find(const std::string& name) {
    const auto it = index_.find(name);
    return it == index_.end() ? nullptr : &topics_[it->second];
}

const JournalTopic* Journal::topic(const std::string& name) const {
    const auto it = index_.find(name);
    return it == index_.end() ? nullptr : &topics_[it->second];
}

JournalTopic& Journal::create(const std::string& name, bool mission) {
    if (JournalTopic* existing = find(name)) return *existing;
    index_.emplace(name, topics_.size());
    JournalTopic topic;
    topic.name = name;
    topic.mission = mission;
    topic.status = JournalStatus::Free;
    topics_.push_back(std::move(topic));
    return topics_.back();
}

bool Journal::add_entry(const std::string& name, const std::string& text) {
    if (text.empty()) return false;
    JournalTopic* topic = find(name);
    if (!topic) return false;
    for (const JournalEntry& entry : topic->entries) {
        if (entry.text == text) return false;
    }
    JournalEntry entry;
    entry.text = text;
    entry.day = day_;
    entry.hour = hour_;
    entry.minute = minute_;
    topic->entries.push_back(std::move(entry));
    return true;
}

bool Journal::set_status(const std::string& name, JournalStatus status) {
    JournalTopic* topic = find(name);
    if (!topic) return false;
    topic->status = status;
    return true;
}

std::vector<const JournalTopic*> Journal::by_status(JournalStatus status, bool mission) const {
    std::vector<const JournalTopic*> out;
    for (const JournalTopic& topic : topics_) {
        if (topic.mission != mission || topic.status != status) continue;
        out.push_back(&topic);
    }
    return out;
}

size_t Journal::entry_count() const {
    size_t count = 0;
    for (const JournalTopic& topic : topics_) count += topic.entries.size();
    return count;
}

void Journal::clear() {
    topics_.clear();
    index_.clear();
}

const char* journal_status_name(JournalStatus status) {
    switch (status) {
        case JournalStatus::Running: return "running";
        case JournalStatus::Success: return "success";
        case JournalStatus::Failed: return "failed";
        case JournalStatus::Obsolete: return "obsolete";
        case JournalStatus::Free: return "free";
    }
    return "?";
}

}
