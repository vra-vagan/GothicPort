#pragma once

#include "gp/daedalus.h"
#include "gp/dls.h"
#include "gp/geometry.h"
#include "gp/math.h"
#include "gp/reverb.h"
#include "gp/sgt.h"
#include "gp/vob.h"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace gp {

enum class MusicTransition : uint8_t { None, Groove, Fill, Break, Intro, End, EndAndIntro };
enum class MusicTransitionTime : uint8_t { Immediate, Beat, Measure };
enum class MusicSituation : uint8_t { Standard, Threat, Fight };
enum class MusicWeather : int8_t { Unset = -1, Snow = 0, Rain = 1 };

struct MusicTheme {
    std::string name;
    std::string file;
    float volume = 1.0f;
    bool loop = true;
    float reverb_mix = 0;
    float reverb_time = 0;
    MusicTransition transition = MusicTransition::None;
    MusicTransitionTime transition_time = MusicTransitionTime::Measure;
};

struct MusicSettings {
    float volume = 1.0f;
    uint32_t sample_rate = 44100;
    uint32_t channels = 32;
    bool reverb = true;
};

class MusicThemes {
public:
    bool load(const std::string& game_dir, std::string* error = nullptr);
    bool load_script(const DaedalusScript& script, std::string* error = nullptr);

    void add(MusicTheme theme);
    const MusicTheme* find(std::string_view name) const;
    const std::vector<MusicTheme>& entries() const { return entries_; }
    const MusicSettings& settings() const { return settings_; }
    size_t size() const { return entries_.size(); }

private:
    std::vector<MusicTheme> entries_;
    std::unordered_map<std::string, uint32_t> by_name_;
    MusicSettings settings_;
};

struct MusicZone {
    int32_t vob = -1;
    std::string name;
    std::string prefix;
    Aabb box;
    int32_t priority = 0;
    bool ellipsoid = false;
    bool enabled = true;
    bool loop = true;
    bool fallback = false;
    float reverb_level = 0;
    float volume_level = 1.0f;
};

std::vector<MusicZone> collect_music_zones(const std::vector<Vob>& vobs);
std::vector<const MusicZone*> music_zone_list(const std::vector<MusicZone>& zones, const Vec3& point);
const MusicZone* music_zone_at(const std::vector<MusicZone>& zones, const Vec3& point);
float music_zone_weight(const MusicZone& zone, const Vec3& point);
std::string music_theme_prefix(std::string_view zone_name, int rounds = 2);
std::string music_theme_name(std::string_view prefix, bool night, MusicSituation situation);
bool music_is_night(float hours);

class MusicDirectory {
public:
    bool scan(const std::string& game_dir, std::string* error = nullptr);
    std::string resolve(std::string_view file) const;
    size_t size() const { return files_.size(); }
    const std::string& root() const { return root_; }

private:
    std::string root_;
    std::unordered_map<std::string, std::string> files_;
};

class DlsCache {
public:
    void set_budget(size_t bytes) { budget_ = bytes; }
    size_t size() const;
    std::shared_ptr<const DlsCollection> get(const MusicDirectory& directory, const std::string& file);
    void trim();
    size_t bytes() const;

private:
    size_t total() const;

    mutable std::mutex mutex_;
    std::unordered_map<std::string, std::shared_ptr<const DlsCollection>> entries_;
    size_t budget_ = 96u * 1024u * 1024u;
};

struct MusicStats {
    size_t voices = 0;
    size_t notes = 0;
    size_t instruments = 0;
    size_t collections = 0;
    size_t sample_bytes = 0;
    float length = 0;
    float position = 0;
    uint8_t low_note = 127;
    uint8_t high_note = 0;
};

class MusicPerformance {
public:
    bool load(const MusicDirectory& directory, DlsCache& cache, const MusicTheme& theme, uint32_t sample_rate,
              std::string* error = nullptr);

    void set_max_voices(size_t count) { max_voices_ = count > 0 ? count : 1; }
    void set_seed(uint32_t seed) { random_ = seed; }
    void render(float* stereo, size_t frames, float gain);
    void release();
    bool finished() const;

    const std::string& theme() const { return name_; }
    float length() const;
    float position() const;
    float seconds_to_boundary(MusicTransitionTime when) const;
    MusicStats stats() const;

private:
    struct Event {
        uint32_t tick = 0;
        uint32_t duration = 0;
        uint32_t channel = 0;
        uint8_t note = 60;
        uint8_t velocity = 100;
    };

    struct Channel {
        std::shared_ptr<const DlsCollection> collection;
        const DlsInstrument* instrument = nullptr;
        float gain_left = 0.5f;
        float gain_right = 0.5f;
        int16_t transpose = 0;
    };

    enum class VoiceStage : uint8_t { Attack, Decay, Sustain, Release };

    struct Voice {
        const DlsWave* wave = nullptr;
        double position = 0;
        double step = 0;
        float gain_left = 0;
        float gain_right = 0;
        float level = 0;
        float sustain = 1.0f;
        float attack_step = 1.0f;
        float decay_step = 1.0f;
        float release_factor = 0.5f;
        double remaining = 0;
        VoiceStage stage = VoiceStage::Attack;
        bool loop = false;
        uint32_t loop_start = 0;
        uint32_t loop_length = 0;
    };

    void build_events(const DmStyle& style);
    void start_voice(const Event& event);
    void advance_voices(float* stereo, size_t frames, float gain);

    std::string name_;
    DmSegment segment_;
    std::vector<Event> events_;
    std::vector<Channel> channels_;
    std::vector<Voice> voices_;
    std::vector<float> mix_;
    Reverb reverb_;
    uint32_t sample_rate_ = 44100;
    double tick_ = 0;
    double ticks_per_second_ = 1;
    uint32_t loop_ticks_ = 0;
    uint32_t loop_start_ = 0;
    size_t loop_event_ = 0;
    size_t next_event_ = 0;
    size_t max_voices_ = 48;
    size_t collections_ = 0;
    size_t sample_bytes_ = 0;
    uint8_t low_note_ = 127;
    uint8_t high_note_ = 0;
    uint32_t random_ = 0x2545F491u;
    float volume_ = 1.0f;
    bool loop_ = true;
    bool released_ = false;
};

class MusicPlayer {
public:
    void set_themes(std::shared_ptr<const MusicThemes> themes);
    void set_directory(std::shared_ptr<const MusicDirectory> directory);
    void set_zones(std::vector<MusicZone> zones);
    void set_zone_enabled(int32_t vob, bool enabled);
    void set_sample_rate(uint32_t rate) { sample_rate_ = rate; }
    void set_volume(float volume);
    void set_enabled(bool enabled);
    void set_autochange(bool autochange) { autochange_ = autochange; }
    void set_listener(const Vec3& point) { listener_ = point; }
    void set_situation(MusicSituation situation) { situation_ = situation; }
    void set_hours(float hours) { hours_ = hours; }
    void request(std::string_view theme);
    void clear_request();
    void set_variation_hook(std::function<bool(const std::string&)> hook) { variation_hook_ = std::move(hook); }
    void set_zone_hook(std::function<void(const std::string&)> hook) { zone_hook_ = std::move(hook); }

    void update(float dt);
    bool take_pending(MusicTheme& theme);
    void submit(std::unique_ptr<MusicPerformance> performance);
    void render(float* stereo, size_t frames);

    const std::string& playing() const { return playing_; }
    const std::string& wanted() const { return wanted_; }
    const MusicZone* zone() const { return zone_; }
    MusicWeather weather() const { return weather_; }
    bool take_weather(MusicWeather& weather);
    bool enabled() const { return enabled_; }
    MusicStats stats() const;
    DlsCache& cache() { return cache_; }
    uint32_t sample_rate() const { return sample_rate_; }

private:
    void process_zones();
    std::string new_theme(const MusicZone& zone);
    bool theme_available(std::string_view name) const;
    bool play_theme(const std::string& name, bool end_transition, bool no_transition);
    bool play_variation(const std::string& name, bool end_transition, bool no_transition);
    void stop_playback();
    int next_random();

    std::shared_ptr<const MusicThemes> themes_;
    std::shared_ptr<const MusicDirectory> directory_;
    std::function<bool(const std::string&)> variation_hook_;
    std::function<void(const std::string&)> zone_hook_;
    std::vector<MusicZone> zones_;
    DlsCache cache_;
    std::unique_ptr<MusicPerformance> current_;
    std::unique_ptr<MusicPerformance> previous_;
    std::unique_ptr<MusicPerformance> pending_;
    std::vector<std::unique_ptr<MusicPerformance>> retired_;
    mutable std::mutex mutex_;
    MusicTheme pending_theme_;
    std::string playing_;
    std::string wanted_;
    std::string loading_;
    std::string requested_;
    std::vector<std::string> failed_;
    const MusicZone* zone_ = nullptr;
    const MusicZone* old_zone_ = nullptr;
    std::vector<uint8_t> entrance_done_;
    Vec3 listener_;
    MusicSituation situation_ = MusicSituation::Standard;
    MusicTransitionTime switch_when_ = MusicTransitionTime::Measure;
    float hours_ = 12.0f;
    float volume_ = 1.0f;
    float fade_in_ = 0;
    float fade_out_ = 1.0f;
    double switch_countdown_ = 0;
    uint32_t sample_rate_ = 44100;
    MusicSituation status_ = MusicSituation::Standard;
    MusicWeather weather_ = MusicWeather::Unset;
    bool weather_decided_ = false;
    uint32_t random_ = 1;
    bool day_ = true;
    bool autochange_ = true;
    bool enabled_ = true;
    bool have_pending_ = false;
    bool pending_requested_ = false;
};

const char* music_situation_name(MusicSituation situation);
const char* music_transition_name(MusicTransition transition);

}
