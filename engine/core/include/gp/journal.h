#pragma once

#include "gp/daedalus.h"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

enum class JournalStatus : uint8_t { Running, Success, Failed, Obsolete, Free };

struct JournalEntry {
    std::string text;
    int day = 0;
    int hour = 0;
    int minute = 0;
};

struct JournalTopic {
    std::string name;
    bool mission = false;
    JournalStatus status = JournalStatus::Free;
    std::vector<JournalEntry> entries;
};

class Journal {
public:
    void install(DaedalusVm& vm);
    void set_time(int day, int hour, int minute);
    const std::vector<JournalTopic>& topics() const { return topics_; }
    const JournalTopic* topic(const std::string& name) const;

    JournalTopic& create(const std::string& name, bool mission);
    bool add_entry(const std::string& name, const std::string& text);
    bool set_status(const std::string& name, JournalStatus status);
    std::vector<const JournalTopic*> by_status(JournalStatus status, bool mission) const;

    size_t size() const { return topics_.size(); }
    size_t entry_count() const;
    void clear();
    void restore(std::vector<JournalTopic> topics) { topics_ = std::move(topics); }
    int day() const { return day_; }
    int hour() const { return hour_; }
    int minute() const { return minute_; }
    JournalStatus status_of(int32_t script_value) const;

private:
    JournalTopic* find(const std::string& name);

    std::vector<JournalTopic> topics_;
    std::unordered_map<std::string, size_t> index_;
    bool installed_ = false;
    DaedalusVm::External previous_create_;
    DaedalusVm::External previous_entry_;
    DaedalusVm::External previous_status_;
    int32_t mission_section_ = 0;
    int32_t running_ = 1;
    int32_t success_ = 2;
    int32_t failed_ = 3;
    int32_t obsolete_ = 4;
    int day_ = 0;
    int hour_ = 0;
    int minute_ = 0;
};

const char* journal_status_name(JournalStatus status);

}
