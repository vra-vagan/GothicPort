#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

class DaedalusVm;

struct MusicTrack {
    std::string name;
    std::string file;
    int32_t loop_offset_ms = 0;
    int32_t fade_out_ms = 0;
    int32_t fade_in_ms = 0;
};

struct MusicTrackZone {
    std::string name;
    MusicTrack day;
    MusicTrack night;
    MusicTrack day_fight;
    MusicTrack night_fight;
};

class MusicTrackTable {
public:
    bool load(DaedalusVm& vm, std::string* error = nullptr);
    bool empty() const { return zones_.empty(); }
    const std::vector<MusicTrackZone>& zones() const { return zones_; }
    const MusicTrack* for_theme(std::string_view theme, std::string* error = nullptr) const;
    bool track(int32_t symbol, MusicTrack& track, std::string* error = nullptr) const;
    static std::string file_name(const MusicTrack& track);

private:
    std::vector<MusicTrackZone> zones_;
    std::unordered_map<int32_t, MusicTrack> tracks_;
};

class TrackDecoder {
public:
    virtual ~TrackDecoder() = default;
    virtual uint64_t frames() const = 0;
    virtual size_t read(float* stereo, size_t frames) = 0;
    virtual bool rewind() = 0;
};

using TrackOpener =
    std::function<std::unique_ptr<TrackDecoder>(const std::string& file, uint32_t rate, std::string* error)>;

struct TrackMusicStats {
    std::string file;
    size_t voices = 0;
    size_t underruns = 0;
    float gain = 0;
};

class TrackMusic {
public:
    TrackMusic();
    ~TrackMusic();
    TrackMusic(const TrackMusic&) = delete;
    TrackMusic& operator=(const TrackMusic&) = delete;

    void set_table(std::shared_ptr<const MusicTrackTable> table);
    void set_opener(TrackOpener opener);
    void set_sample_rate(uint32_t rate) { rate_ = rate; }
    void set_volume(float volume, bool enabled = true);
    void set_paused(bool paused) { paused_.store(paused); }
    void set_log(std::function<void(const std::string&)> log) { log_ = std::move(log); }
    bool active() const { return table_ && !table_->empty(); }

    bool play_theme(const std::string& theme);
    void override_track(const MusicTrack& track);
    void disable_override();
    void stop();

    void service();
    void render(float* stereo, size_t frames);

    const std::string& requested_file() const { return requested_file_; }
    const std::string& last_theme() const { return last_theme_; }
    bool overriding() const { return override_; }
    TrackMusicStats stats() const;

private:
    struct Voice;

    void play_track(const MusicTrack* track);
    std::shared_ptr<Voice> open_voice(const MusicTrack& track, std::string* error);
    void stop_voice(Voice& voice);
    void fill(Voice& voice);
    void render_voice(Voice& voice, float* stereo, size_t frames, size_t offset);
    float slide_step(float from, float to, int32_t ms) const;

    std::shared_ptr<const MusicTrackTable> table_;
    TrackOpener opener_;
    std::mutex opener_mutex_;
    std::function<void(const std::string&)> log_;
    uint32_t rate_ = 44100;
    std::atomic<bool> paused_{false};

    mutable std::mutex mutex_;
    std::vector<std::shared_ptr<Voice>> voices_;
    std::shared_ptr<Voice> current_;
    std::vector<std::shared_ptr<Voice>> dropped_;
    bool have_start_ = false;
    MusicTrack start_;
    float volume_ = 0.5f;
    uint64_t render_serial_ = 0;
    size_t underruns_ = 0;

    std::string last_theme_;
    std::string requested_file_;
    bool override_ = false;
};

}
