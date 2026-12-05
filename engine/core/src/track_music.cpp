#include "gp/track_music.h"

#include "gp/daedalus.h"

#include <algorithm>
#include <limits>

namespace gp {

namespace {

constexpr double kRingSeconds = 2.0;
constexpr double kArmSeconds = 3.0;
constexpr size_t kFillChunk = 4096;

int32_t class_of(const DaedalusScript& script, uint32_t symbol) {
    int32_t parent = script.symbols[symbol].parent;
    for (int guard = 0; guard < 4 && parent >= 0 && size_t(parent) < script.symbols.size(); ++guard) {
        const DaedalusSymbol& s = script.symbols[size_t(parent)];
        if (s.type == DaedalusType::Class) return parent;
        if (s.type != DaedalusType::Prototype) return -1;
        parent = s.parent;
    }
    return -1;
}

int32_t class_index(const DaedalusScript& script, const char* name) {
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (s.type == DaedalusType::Class && s.name == name) return int32_t(i);
    }
    return -1;
}

}

bool MusicTrackTable::load(DaedalusVm& vm, std::string* error) {
    zones_.clear();
    tracks_.clear();
    const DaedalusScript& script = vm.script();
    const int32_t zone_class = class_index(script, "MUSICZONE");
    const int32_t track_class = class_index(script, "MUSICTRACK");
    if (zone_class < 0 || track_class < 0) {
        if (error) *error = "no MUSICZONE and MUSICTRACK classes";
        return false;
    }
    std::vector<uint32_t> zone_symbols;
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& s = script.symbols[i];
        if (s.type != DaedalusType::Instance) continue;
        const int32_t cls = class_of(script, i);
        if (cls == zone_class) zone_symbols.push_back(i);
        if (cls != track_class) continue;
        DaedalusInstance* instance = vm.init_instance(i);
        if (!instance) continue;
        MusicTrack track;
        track.name = s.name;
        track.file = vm.get_string(*instance, "MUSICTRACK.FILENAME");
        track.loop_offset_ms = vm.get_int(*instance, "MUSICTRACK.LOOPOFFSETDURATION");
        track.fade_out_ms = vm.get_int(*instance, "MUSICTRACK.FADEOUTSLIDEDURATION");
        track.fade_in_ms = vm.get_int(*instance, "MUSICTRACK.FADEINSLIDEDURATION");
        tracks_[int32_t(i)] = std::move(track);
    }
    for (uint32_t i : zone_symbols) {
        DaedalusInstance* instance = vm.init_instance(i);
        if (!instance) continue;
        MusicTrackZone zone;
        zone.name = script.symbols[i].name;
        track(vm.get_int(*instance, "MUSICZONE.DAY"), zone.day);
        track(vm.get_int(*instance, "MUSICZONE.NIGHT"), zone.night);
        track(vm.get_int(*instance, "MUSICZONE.DAYFIGHT"), zone.day_fight);
        track(vm.get_int(*instance, "MUSICZONE.NIGHTFIGHT"), zone.night_fight);
        zones_.push_back(std::move(zone));
    }
    if (zones_.empty() && error) *error = "no MUSICZONE instances";
    return !zones_.empty();
}

bool MusicTrackTable::track(int32_t symbol, MusicTrack& track, std::string* error) const {
    const auto found = tracks_.find(symbol);
    if (found == tracks_.end()) {
        track = MusicTrack{};
        if (error) *error = "no music track for symbol " + std::to_string(symbol);
        return false;
    }
    track = found->second;
    return true;
}

const MusicTrack* MusicTrackTable::for_theme(std::string_view theme, std::string* error) const {
    if (theme.size() < 8) {
        if (error) *error = "bad theme name " + std::string(theme);
        return nullptr;
    }
    const std::string_view prefix = theme.substr(0, 3);
    const std::string_view time = theme.substr(4, 3);
    const std::string_view situation = theme.substr(8, std::min<size_t>(3, theme.size() - 8));
    const MusicTrackZone* zone = nullptr;
    for (const MusicTrackZone& candidate : zones_) {
        if (candidate.name == prefix) {
            zone = &candidate;
            break;
        }
    }
    if (!zone) {
        if (error) *error = "no music zone definition found for " + std::string(prefix);
        return nullptr;
    }
    const bool calm = situation == "STD" || situation == "THR";
    const bool fight = situation == "FGT";
    if (calm && time == "DAY") return &zone->day;
    if (calm && time == "NGT") return &zone->night;
    if (fight && time == "DAY") return &zone->day_fight;
    if (fight && time == "NGT") return &zone->night_fight;
    if (error) *error = "this should never happen! theme: " + std::string(prefix) + "_" + std::string(time) + "_" +
                        std::string(situation);
    return nullptr;
}

std::string MusicTrackTable::file_name(const MusicTrack& track) { return track.file + ".OGG"; }

struct TrackMusic::Voice {
    MusicTrack track;
    std::unique_ptr<TrackDecoder> decoder;
    std::vector<float> ring;
    size_t capacity = 0;
    std::atomic<uint64_t> written{0};
    std::atomic<uint64_t> consumed{0};
    std::atomic<bool> ended{false};
    bool loop_whole = false;
    uint64_t loop_at = 0;
    bool started = false;
    bool finished = false;
    bool looped = false;
    bool loop_due = false;
    bool free_on_silence = false;
    std::shared_ptr<Voice> next;
    float gain = 0;
    float target = 0;
    float step = 0;
    uint64_t position = 0;
    uint64_t serial = 0;
};

TrackMusic::TrackMusic() = default;

TrackMusic::~TrackMusic() = default;

void TrackMusic::set_table(std::shared_ptr<const MusicTrackTable> table) { table_ = std::move(table); }

void TrackMusic::set_opener(TrackOpener opener) {
    std::lock_guard<std::mutex> guard(opener_mutex_);
    opener_ = std::move(opener);
}

float TrackMusic::slide_step(float from, float to, int32_t ms) const {
    const double frames = std::max(1.0, double(ms) * double(rate_) / 1000.0);
    return float(double(to - from) / frames);
}

void TrackMusic::set_volume(float volume, bool enabled) {
    std::lock_guard<std::mutex> guard(mutex_);
    volume_ = enabled ? std::clamp(volume, 0.0f, 1.0f) * 0.5f : 0.0f;
    if (current_ && !current_->free_on_silence) {
        current_->gain = volume_;
        current_->target = volume_;
        current_->step = 0;
    }
}

bool TrackMusic::play_theme(const std::string& theme) {
    last_theme_ = theme;
    if (override_ || !table_) return true;
    std::string error;
    const MusicTrack* track = table_->for_theme(theme, &error);
    if (!track && log_) log_(error);
    play_track(track);
    return true;
}

void TrackMusic::override_track(const MusicTrack& track) {
    override_ = true;
    play_track(&track);
}

void TrackMusic::disable_override() {
    override_ = false;
    if (last_theme_.empty()) return;
    const std::string theme = last_theme_;
    play_theme(theme);
}

void TrackMusic::play_track(const MusicTrack* track) {
    const std::string file = track ? track->file : std::string();
    if (file == requested_file_) return;
    requested_file_ = file;
    std::lock_guard<std::mutex> guard(mutex_);
    start_ = track ? *track : MusicTrack{};
    have_start_ = true;
}

void TrackMusic::stop() {
    std::lock_guard<std::mutex> guard(mutex_);
    for (const std::shared_ptr<Voice>& voice : voices_) voice->finished = true;
    current_.reset();
    have_start_ = false;
    requested_file_.clear();
}

void TrackMusic::stop_voice(Voice& voice) {
    if (voice.next && !voice.next->started) voice.next->finished = true;
    voice.next.reset();
    if (voice.track.fade_out_ms < 1) {
        voice.finished = true;
        return;
    }
    voice.target = 0;
    voice.step = slide_step(voice.gain, 0.0f, voice.track.fade_out_ms);
    voice.free_on_silence = true;
}

std::shared_ptr<TrackMusic::Voice> TrackMusic::open_voice(const MusicTrack& track, std::string* error) {
    TrackOpener opener;
    {
        std::lock_guard<std::mutex> guard(opener_mutex_);
        opener = opener_;
    }
    if (!opener) {
        if (error) *error = "no music decoder";
        return nullptr;
    }
    std::unique_ptr<TrackDecoder> decoder = opener(MusicTrackTable::file_name(track), rate_, error);
    if (!decoder) return nullptr;
    auto voice = std::make_shared<Voice>();
    voice->track = track;
    voice->decoder = std::move(decoder);
    voice->capacity = size_t(kRingSeconds * double(rate_));
    voice->ring.assign(voice->capacity * 2, 0.0f);
    voice->loop_whole = track.loop_offset_ms == 0;
    if (!voice->loop_whole) {
        const uint64_t offset = uint64_t(int64_t(track.loop_offset_ms) * int64_t(rate_) / 1000);
        const uint64_t length = voice->decoder->frames();
        voice->loop_at = length > offset ? length - offset : 1;
    }
    fill(*voice);
    return voice;
}

void TrackMusic::fill(Voice& voice) {
    if (voice.ended.load(std::memory_order_relaxed) || !voice.decoder) return;
    uint64_t written = voice.written.load(std::memory_order_relaxed);
    bool rewound = false;
    for (;;) {
        const uint64_t consumed = voice.consumed.load(std::memory_order_acquire);
        const uint64_t used = written - consumed;
        if (used >= voice.capacity) return;
        const size_t index = size_t(written % voice.capacity);
        const size_t chunk = std::min({size_t(voice.capacity - used), kFillChunk, voice.capacity - index});
        const size_t got = voice.decoder->read(voice.ring.data() + index * 2, chunk);
        if (got == 0) {
            if (voice.loop_whole && !rewound && voice.decoder->rewind()) {
                rewound = true;
                continue;
            }
            voice.ended.store(true, std::memory_order_release);
            return;
        }
        rewound = false;
        written += got;
        voice.written.store(written, std::memory_order_release);
    }
}

void TrackMusic::service() {
    bool have_start = false;
    MusicTrack start;
    std::vector<std::shared_ptr<Voice>> dropped;
    std::vector<std::shared_ptr<Voice>> voices;
    std::shared_ptr<Voice> arm;
    {
        std::lock_guard<std::mutex> guard(mutex_);
        dropped.swap(dropped_);
        dropped_.reserve(voices_.size() + 4);
        have_start = have_start_;
        have_start_ = false;
        start = start_;
        voices = voices_;
        if (current_ && current_->loop_at && !current_->next && !current_->looped && !current_->free_on_silence) {
            const uint64_t left = current_->loop_at > current_->position ? current_->loop_at - current_->position : 0;
            if (double(left) < kArmSeconds * double(rate_)) arm = current_;
        }
    }
    dropped.clear();
    if (have_start) {
        std::string error;
        std::shared_ptr<Voice> voice = start.file.empty() && start.name.empty() ? nullptr : open_voice(start, &error);
        if (!voice && !start.file.empty() && log_) log_("music " + MusicTrackTable::file_name(start) + ": " + error);
        std::lock_guard<std::mutex> guard(mutex_);
        if (current_) stop_voice(*current_);
        current_.reset();
        if (voice) {
            if (start.fade_in_ms >= 1) {
                voice->gain = 0;
                voice->target = volume_;
                voice->step = slide_step(0.0f, volume_, start.fade_in_ms);
            } else {
                voice->gain = volume_;
                voice->target = volume_;
            }
            voice->started = true;
            voices_.push_back(voice);
            current_ = voice;
            voices.push_back(voice);
        }
        dropped_.reserve(voices_.size() + 4);
        arm.reset();
    }
    if (arm) {
        std::string error;
        std::shared_ptr<Voice> copy = open_voice(arm->track, &error);
        if (!copy && log_) log_("music loop " + MusicTrackTable::file_name(arm->track) + ": " + error);
        std::lock_guard<std::mutex> guard(mutex_);
        if (copy && current_ == arm && !arm->next && !arm->free_on_silence) {
            copy->gain = volume_;
            copy->target = volume_;
            arm->next = copy;
            voices_.push_back(copy);
            voices.push_back(copy);
            if (arm->loop_due) {
                copy->started = true;
                current_ = copy;
            }
            dropped_.reserve(voices_.size() + 4);
        }
    }
    for (const std::shared_ptr<Voice>& voice : voices) fill(*voice);
}

void TrackMusic::render_voice(Voice& voice, float* stereo, size_t frames, size_t offset) {
    if (voice.serial == render_serial_ || voice.finished) return;
    voice.serial = render_serial_;
    const size_t want = frames - offset;
    const uint64_t written = voice.written.load(std::memory_order_acquire);
    const size_t count = size_t(std::min<uint64_t>(want, written - voice.position));
    size_t trigger = std::numeric_limits<size_t>::max();
    if (voice.loop_at && !voice.looped && current_.get() == &voice && !voice.free_on_silence) {
        const uint64_t until = voice.loop_at > voice.position ? voice.loop_at - voice.position : 0;
        if (until <= count) trigger = offset + size_t(until);
    }
    float* out = stereo + offset * 2;
    for (size_t i = 0; i < count; ++i) {
        if (voice.step != 0) {
            voice.gain += voice.step;
            if ((voice.step > 0 && voice.gain >= voice.target) || (voice.step < 0 && voice.gain <= voice.target)) {
                voice.gain = voice.target;
                voice.step = 0;
            }
        }
        const size_t index = size_t((voice.position + i) % voice.capacity);
        out[i * 2] += voice.ring[index * 2] * voice.gain;
        out[i * 2 + 1] += voice.ring[index * 2 + 1] * voice.gain;
    }
    voice.position += count;
    voice.consumed.store(voice.position, std::memory_order_release);
    const bool ended = voice.ended.load(std::memory_order_acquire);
    if (count < want && !ended) ++underruns_;
    if (ended && voice.position >= voice.written.load(std::memory_order_acquire)) voice.finished = true;
    if (voice.free_on_silence && voice.step == 0 && voice.gain <= 0) voice.finished = true;
    if (trigger == std::numeric_limits<size_t>::max()) return;
    voice.looped = true;
    if (!voice.next) {
        voice.loop_due = true;
        return;
    }
    voice.next->started = true;
    current_ = voice.next;
    render_voice(*voice.next, stereo, frames, trigger);
}

void TrackMusic::render(float* stereo, size_t frames) {
    std::fill(stereo, stereo + frames * 2, 0.0f);
    if (paused_.load(std::memory_order_relaxed)) return;
    std::unique_lock<std::mutex> guard(mutex_, std::try_to_lock);
    if (!guard.owns_lock()) return;
    ++render_serial_;
    for (size_t i = 0; i < voices_.size(); ++i) {
        Voice& voice = *voices_[i];
        if (voice.started) render_voice(voice, stereo, frames, 0);
    }
    for (size_t i = 0; i < voices_.size();) {
        if (!voices_[i]->finished || dropped_.size() >= dropped_.capacity()) {
            ++i;
            continue;
        }
        if (current_ == voices_[i]) current_.reset();
        dropped_.push_back(std::move(voices_[i]));
        voices_.erase(voices_.begin() + std::ptrdiff_t(i));
    }
}

TrackMusicStats TrackMusic::stats() const {
    TrackMusicStats stats;
    std::lock_guard<std::mutex> guard(mutex_);
    stats.voices = voices_.size();
    stats.underruns = underruns_;
    if (current_) {
        stats.file = current_->track.file;
        stats.gain = current_->gain;
    }
    return stats;
}

}
