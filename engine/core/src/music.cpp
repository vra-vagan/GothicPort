#include "gp/music.h"

#include "gp/mapped_file.h"
#include "gp/population.h"
#include "gp/zones.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace gp {

namespace {

constexpr float kCrossfadeSeconds = 0.75f;
constexpr float kHeadroom = 0.7f;
constexpr float kDayStart = 6.5f;
constexpr float kDayEnd = 18.5f;
constexpr uint32_t kVariationChordMask = 0x001FFFFFu;
constexpr size_t kMaxChannels = 256;


std::string upper(std::string_view text) { return to_upper_ascii(text); }

float soft_clip(float value) {
    constexpr float knee = 0.75f;
    if (value > knee) return knee + (1.0f - knee) * std::tanh((value - knee) / (1.0f - knee));
    if (value < -knee) return -knee - (1.0f - knee) * std::tanh((-value - knee) / (1.0f - knee));
    return value;
}

float member_float(const DaedalusScript& script, const DaedalusVm& vm, const DaedalusInstance& instance,
                   const char* name) {
    const int32_t index = script.index_of(name);
    if (index >= 0 && script.symbols[size_t(index)].type == DaedalusType::Int) {
        return float(vm.get_int(instance, name));
    }
    return vm.get_float(instance, name);
}

int32_t constant_value(const DaedalusScript& script, const char* name, int32_t fallback) {
    const int32_t index = script.index_of(name);
    if (index < 0) return fallback;
    const DaedalusSymbol& symbol = script.symbols[size_t(index)];
    return symbol.words.empty() ? fallback : symbol.words[0];
}

struct TransitionConstants {
    int32_t types[7] = {1, 2, 3, 4, 5, 6, 7};
    int32_t subtypes[3] = {1, 2, 3};

    explicit TransitionConstants(const DaedalusScript& script) {
        static const char* type_names[7] = {"TRANSITION_TYPE_NONE",   "TRANSITION_TYPE_GROOVE",
                                            "TRANSITION_TYPE_FILL",   "TRANSITION_TYPE_BREAK",
                                            "TRANSITION_TYPE_INTRO",  "TRANSITION_TYPE_END",
                                            "TRANSITION_TYPE_ENDANDINTRO"};
        static const char* sub_names[3] = {"TRANSITION_SUB_TYPE_IMMEDIATE", "TRANSITION_SUB_TYPE_BEAT",
                                           "TRANSITION_SUB_TYPE_MEASURE"};
        for (int i = 0; i < 7; ++i) types[i] = constant_value(script, type_names[i], types[i]);
        for (int i = 0; i < 3; ++i) subtypes[i] = constant_value(script, sub_names[i], subtypes[i]);
    }

    MusicTransition transition(int32_t value) const {
        for (int i = 0; i < 7; ++i) {
            if (types[i] == value) return MusicTransition(i);
        }
        return MusicTransition::None;
    }

    MusicTransitionTime time(int32_t value) const {
        for (int i = 0; i < 3; ++i) {
            if (subtypes[i] == value) return MusicTransitionTime(i);
        }
        return MusicTransitionTime::Measure;
    }
};

bool inside(const MusicZone& zone, const Vec3& point) {
    const Aabb& box = zone.box;
    if (point.x < box.min.x || point.x > box.max.x) return false;
    if (point.y < box.min.y || point.y > box.max.y) return false;
    if (point.z < box.min.z || point.z > box.max.z) return false;
    return !zone.ellipsoid || music_zone_weight(zone, point) <= 1.0f;
}

float zone_volume(const Vob& vob) {
    return vob.zone.inner_range > 0 ? vob.zone.inner_range : 1.0f;
}

}

bool MusicThemes::load(const std::string& game_dir, std::string* error) {
    const std::string path = find_compiled_script(game_dir, "MUSIC.DAT");
    if (path.empty()) {
        if (error) *error = "no MUSIC.DAT in " + game_dir;
        return false;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return false;
    DaedalusScript script;
    if (!script.load(file->bytes(), error)) return false;
    return load_script(script, error);
}

bool MusicThemes::load_script(const DaedalusScript& script, std::string* error) {
    entries_.clear();
    by_name_.clear();
    settings_ = MusicSettings{};
    const int32_t theme_class = script.index_of("C_MUSICTHEME");
    if (theme_class < 0) {
        if (error) *error = "no C_MUSICTHEME class in the script";
        return false;
    }
    const int32_t config_class = script.index_of("C_MUSICSYS_CFG");
    const TransitionConstants constants(script);
    DaedalusVm vm(script);
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& symbol = script.symbols[i];
        if (symbol.type != DaedalusType::Instance) continue;
        const DaedalusInstance* values = vm.init_instance(i);
        if (!values) continue;
        if (config_class >= 0 && values->class_symbol == static_cast<uint32_t>(config_class)) {
            settings_.volume = std::clamp(member_float(script, vm, *values, "C_MUSICSYS_CFG.VOLUME"), 0.0f, 1.0f);
            const int32_t rate = vm.get_int(*values, "C_MUSICSYS_CFG.SAMPLERATE");
            if (rate >= 8000 && rate <= 48000) settings_.sample_rate = uint32_t(rate);
            const int32_t channels = vm.get_int(*values, "C_MUSICSYS_CFG.NUMCHANNELS");
            if (channels > 0) settings_.channels = uint32_t(channels);
            settings_.reverb = vm.get_int(*values, "C_MUSICSYS_CFG.GLOBALREVERBENABLED") != 0;
            continue;
        }
        if (values->class_symbol != static_cast<uint32_t>(theme_class)) continue;
        MusicTheme theme;
        theme.name = symbol.name;
        theme.file = vm.get_string(*values, "C_MUSICTHEME.FILE");
        theme.volume = std::clamp(member_float(script, vm, *values, "C_MUSICTHEME.VOL"), 0.0f, 1.0f);
        theme.loop = vm.get_int(*values, "C_MUSICTHEME.LOOP") != 0;
        theme.reverb_mix = member_float(script, vm, *values, "C_MUSICTHEME.REVERBMIX");
        theme.reverb_time = member_float(script, vm, *values, "C_MUSICTHEME.REVERBTIME");
        theme.transition = constants.transition(vm.get_int(*values, "C_MUSICTHEME.TRANSTYPE"));
        theme.transition_time = constants.time(vm.get_int(*values, "C_MUSICTHEME.TRANSSUBTYPE"));
        by_name_.emplace(upper(theme.name), uint32_t(entries_.size()));
        entries_.push_back(std::move(theme));
    }
    return !entries_.empty();
}

void MusicThemes::add(MusicTheme theme) {
    by_name_[upper(theme.name)] = uint32_t(entries_.size());
    entries_.push_back(std::move(theme));
}

const MusicTheme* MusicThemes::find(std::string_view name) const {
    const auto it = by_name_.find(upper(name));
    return it == by_name_.end() ? nullptr : &entries_[it->second];
}

std::string music_theme_prefix(std::string_view zone_name, int rounds) {
    std::string name = upper(zone_name);
    for (int round = 0; round < rounds; ++round) {
        const size_t mark = name.find('_');
        if (mark == std::string::npos) break;
        name.erase(0, mark + 1);
    }
    return name;
}

std::string music_theme_name(std::string_view prefix, bool night, MusicSituation situation) {
    std::string name = upper(prefix);
    name += night ? "_NGT_" : "_DAY_";
    switch (situation) {
        case MusicSituation::Threat: name += "THR"; break;
        case MusicSituation::Fight: name += "FGT"; break;
        default: name += "STD"; break;
    }
    return name;
}

bool music_is_night(float hours) {
    hours = std::fmod(hours, 24.0f);
    if (hours < 0) hours += 24.0f;
    return hours < kDayStart || hours > kDayEnd;
}

float music_zone_weight(const MusicZone& zone, const Vec3& point) {
    const Aabb& box = zone.box;
    const float half[3] = {(box.max.x - box.min.x) * 0.5f, (box.max.y - box.min.y) * 0.5f,
                           (box.max.z - box.min.z) * 0.5f};
    for (float extent : half) {
        if (extent <= 0) return 0;
    }
    const Vec3 offset{(point.x - (box.min.x + box.max.x) * 0.5f) / half[0],
                      (point.y - (box.min.y + box.max.y) * 0.5f) / half[1],
                      (point.z - (box.min.z + box.max.z) * 0.5f) / half[2]};
    return approx_length(offset);
}

std::vector<MusicZone> collect_music_zones(const std::vector<Vob>& vobs) {
    std::vector<MusicZone> zones;
    for (size_t v = 0; v < vobs.size(); ++v) {
        const Vob& vob = vobs[v];
        if (!vob.class_name.starts_with("oCZoneMusic")) continue;
        MusicZone zone;
        zone.vob = int32_t(v);
        zone.name = vob.name;
        zone.prefix = music_theme_prefix(vob.name);
        zone.box = vob.bbox;
        zone.fallback = vob.class_name.starts_with("oCZoneMusicDefault");
        zone.enabled = vob.music.enabled;
        zone.loop = vob.music.loop;
        zone.ellipsoid = vob.music.ellipsoid;
        zone.priority = vob.music.priority;
        zone.reverb_level = vob.music.reverb_level;
        zone.volume_level = vob.music.volume_level > 0 ? vob.music.volume_level : zone_volume(vob);
        zones.push_back(std::move(zone));
    }
    return zones;
}

std::vector<const MusicZone*> music_zone_list(const std::vector<MusicZone>& zones, const Vec3& point) {
    std::vector<const MusicZone*> list;
    std::vector<float> weights;
    const MusicZone* fallback = nullptr;
    for (const MusicZone& zone : zones) {
        if (zone.fallback) {
            if (!fallback) fallback = &zone;
            continue;
        }
        if (!zone.enabled || !inside(zone, point)) continue;
        const float weight = music_zone_weight(zone, point);
        size_t at = 0;
        while (at < list.size() && (list[at]->priority > zone.priority ||
                                    (list[at]->priority == zone.priority && weight > weights[at]))) {
            ++at;
        }
        list.insert(list.begin() + std::ptrdiff_t(at), &zone);
        weights.insert(weights.begin() + std::ptrdiff_t(at), weight);
    }
    if (fallback) list.push_back(fallback);
    return list;
}

const MusicZone* music_zone_at(const std::vector<MusicZone>& zones, const Vec3& point) {
    const std::vector<const MusicZone*> list = music_zone_list(zones, point);
    return list.empty() ? nullptr : list.front();
}

bool MusicDirectory::scan(const std::string& game_dir, std::string* error) {
    files_.clear();
    root_.clear();
    std::error_code code;
    const std::filesystem::path base(game_dir);
    std::filesystem::path music;
    for (const auto& candidate : {"_work/Data/Music", "_work/data/music", "_WORK/DATA/MUSIC"}) {
        const std::filesystem::path path = base / candidate;
        if (std::filesystem::is_directory(path, code)) {
            music = path;
            break;
        }
    }
    if (music.empty()) {
        for (const auto& entry : std::filesystem::directory_iterator(base, code)) {
            if (!entry.is_directory(code)) continue;
            const std::filesystem::path path = entry.path() / "Data" / "Music";
            if (std::filesystem::is_directory(path, code)) {
                music = path;
                break;
            }
        }
    }
    if (music.empty()) {
        if (error) *error = "no _work/Data/Music in " + game_dir;
        return false;
    }
    root_ = music.string();
    for (const auto& entry : std::filesystem::recursive_directory_iterator(music, code)) {
        if (code) break;
        if (!entry.is_regular_file(code)) continue;
        files_.emplace(upper(entry.path().filename().string()), entry.path().string());
    }
    return !files_.empty();
}

std::string MusicDirectory::resolve(std::string_view file) const {
    const auto it = files_.find(upper(file));
    return it == files_.end() ? std::string() : it->second;
}

std::shared_ptr<const DlsCollection> DlsCache::get(const MusicDirectory& directory, const std::string& file) {
    const std::string key = upper(file);
    {
        std::lock_guard<std::mutex> guard(mutex_);
        const auto it = entries_.find(key);
        if (it != entries_.end()) return it->second;
    }
    const std::string path = directory.resolve(file);
    if (path.empty()) return nullptr;
    auto mapped = MappedFile::open(path, nullptr);
    if (!mapped) return nullptr;
    auto collection = std::make_shared<DlsCollection>();
    if (!collection->load(mapped->bytes(), nullptr)) return nullptr;
    std::lock_guard<std::mutex> guard(mutex_);
    const auto known = entries_.find(key);
    if (known != entries_.end()) return known->second;
    entries_.emplace(key, collection);
    return collection;
}

void DlsCache::trim() {
    std::lock_guard<std::mutex> guard(mutex_);
    if (total() <= budget_) return;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->second.use_count() == 1) {
            it = entries_.erase(it);
            if (total() <= budget_) return;
        } else {
            ++it;
        }
    }
}

size_t DlsCache::bytes() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return total();
}

size_t DlsCache::size() const {
    std::lock_guard<std::mutex> guard(mutex_);
    return entries_.size();
}

size_t DlsCache::total() const {
    size_t sum = 0;
    for (const auto& entry : entries_) sum += entry.second->sample_bytes();
    return sum;
}


bool MusicPerformance::load(const MusicDirectory& directory, DlsCache& cache, const MusicTheme& theme,
                            uint32_t sample_rate, std::string* error) {
    name_ = theme.name;
    sample_rate_ = sample_rate > 0 ? sample_rate : 44100;
    volume_ = theme.volume;
    loop_ = theme.loop;
    const std::string path = directory.resolve(theme.file);
    if (path.empty()) {
        if (error) *error = "segment " + theme.file + " not found";
        return false;
    }
    auto segment_file = MappedFile::open(path, error);
    if (!segment_file) return false;
    if (!load_dm_segment(segment_file->bytes(), segment_, error)) return false;
    const std::string style_path = directory.resolve(segment_.style_file);
    if (style_path.empty()) {
        if (error) *error = "style " + segment_.style_file + " not found";
        return false;
    }
    auto style_file = MappedFile::open(style_path, error);
    if (!style_file) return false;
    DmStyle style;
    if (!load_dm_style(style_file->bytes(), style, error)) return false;
    if (segment_.tempo <= 1.0) segment_.tempo = style.tempo;
    if (segment_.tempo <= 1.0) segment_.tempo = 100.0;
    segment_.time_signature = style.time_signature;
    ticks_per_second_ = segment_.tempo * double(kMusicTicksPerQuarter) / 60.0;

    channels_.clear();
    size_t highest = 0;
    for (const DmInstrument& instrument : segment_.band) highest = std::max<size_t>(highest, instrument.pchannel);
    channels_.resize(std::min(highest + 1, kMaxChannels));
    for (const DmInstrument& instrument : segment_.band) {
        if (instrument.pchannel >= channels_.size()) continue;
        Channel& channel = channels_[instrument.pchannel];
        channel.collection = cache.get(directory, instrument.collection);
        if (!channel.collection && !directory.resolve(instrument.collection).empty()) {
            if (error) *error = "collection " + instrument.collection + " could not be loaded";
            channels_.clear();
            return false;
        }
        if (channel.collection) channel.instrument = channel.collection->find(instrument.patch);
        const float level = float(instrument.volume) * float(instrument.volume) / (127.0f * 127.0f);
        const float angle = float(instrument.pan) / 127.0f * 1.5707963f;
        channel.gain_left = std::cos(angle) * level;
        channel.gain_right = std::sin(angle) * level;
        channel.transpose = instrument.transpose;
    }
    std::vector<const DlsCollection*> seen;
    for (const Channel& channel : channels_) {
        if (!channel.collection) continue;
        if (std::find(seen.begin(), seen.end(), channel.collection.get()) != seen.end()) continue;
        seen.push_back(channel.collection.get());
        sample_bytes_ += channel.collection->sample_bytes();
    }
    collections_ = seen.size();

    build_events(style);
    if (events_.empty()) {
        if (error) *error = "segment " + theme.file + " produced no notes";
        return false;
    }
    loop_ticks_ = segment_.loop_end > segment_.loop_start ? segment_.loop_end : segment_.length;
    if (loop_ticks_ == 0) loop_ticks_ = events_.back().tick + events_.back().duration;
    loop_start_ = segment_.loop_end > segment_.loop_start ? segment_.loop_start : 0;
    loop_event_ = 0;
    while (loop_event_ < events_.size() && events_[loop_event_].tick < loop_start_) ++loop_event_;
    voices_.reserve(max_voices_);
    mix_.assign(8192, 0.0f);
    const float wet = theme.reverb_mix < 0 ? std::pow(10.0f, theme.reverb_mix / 20.0f) : 0.0f;
    reverb_.configure(sample_rate_, theme.reverb_time / 1000.0f, wet);
    return true;
}

void MusicPerformance::build_events(const DmStyle& style) {
    events_.clear();
    const uint32_t measure_ticks = segment_.time_signature.ticks_per_measure();
    const uint32_t length = segment_.length > 0 ? segment_.length : measure_ticks;
    uint32_t position = 0;
    size_t guard = 0;
    while (position < length && guard++ < 4096) {
        const uint8_t groove = groove_at(segment_, position);
        const DmPattern* pattern = pick_dm_pattern(style, groove, 0, random_);
        if (!pattern) break;
        const uint32_t pattern_ticks = uint32_t(pattern->measures) * measure_ticks;
        for (const DmPartRef& reference : pattern->refs) {
            if (reference.part >= style.parts.size()) continue;
            const DmPart& part = style.parts[reference.part];
            if (part.notes.empty()) continue;
            uint32_t variation = 0;
            for (size_t i = 0; i < part.variation_choices.size(); ++i) {
                if ((part.variation_choices[i] & kVariationChordMask) == 0) continue;
                variation |= 1u << i;
            }
            if (variation == 0) variation = 0xFFFFFFFFu;
            const uint32_t part_ticks = uint32_t(part.measures) * part.time_signature.ticks_per_measure();
            const uint32_t grid = part.time_signature.ticks_per_grid();
            for (uint32_t offset = 0; offset < pattern_ticks; offset += std::max(part_ticks, 1u)) {
                for (const DmNote& note : part.notes) {
                    if ((note.variation & variation) == 0) continue;
                    const int64_t tick =
                        int64_t(position) + offset + int64_t(note.grid) * grid + note.time_offset;
                    if (tick < int64_t(position) || tick >= int64_t(position) + pattern_ticks) continue;
                    const uint8_t mode = note.play_mode == 16 ? part.play_mode : note.play_mode;
                    const DmChord& chord = chord_at(segment_, uint32_t(tick));
                    Event event;
                    event.tick = uint32_t(tick);
                    event.duration = note.duration > 0 ? note.duration : grid;
                    event.channel = reference.pchannel;
                    event.note = uint8_t(music_value_note(note.music_value, mode, chord));
                    event.velocity = note.velocity;
                    events_.push_back(event);
                }
            }
        }
        position += pattern_ticks;
    }
    std::sort(events_.begin(), events_.end(),
              [](const Event& a, const Event& b) { return a.tick < b.tick; });
    for (const Event& event : events_) {
        low_note_ = std::min(low_note_, event.note);
        high_note_ = std::max(high_note_, event.note);
    }
}

void MusicPerformance::start_voice(const Event& event) {
    if (event.channel >= channels_.size()) return;
    const Channel& channel = channels_[event.channel];
    if (!channel.instrument) return;
    const int note = std::clamp(int(event.note) + channel.transpose, 0, 127);
    const DlsRegion* region = channel.instrument->region_for(uint8_t(note), event.velocity);
    if (!region) return;
    const DlsWave* wave = channel.collection->wave(region->wave);
    if (!wave || wave->samples.empty()) return;
    const DlsSampler& sampler = region->own_sampler ? region->sampler : wave->sampler;
    Voice voice;
    voice.wave = wave;
    const float cents = float(note - int(sampler.unity_note)) * 100.0f + float(sampler.fine_tune);
    voice.step = double(wave->sample_rate) / double(sample_rate_) * std::pow(2.0f, cents / 1200.0f);
    const float velocity = float(event.velocity) / 127.0f;
    const float level = velocity * velocity * dls_gain(-sampler.attenuation * 10.0f);
    voice.gain_left = channel.gain_left * level * volume_ * kHeadroom;
    voice.gain_right = channel.gain_right * level * volume_ * kHeadroom;
    voice.sustain = std::clamp(region->envelope.sustain, 0.0f, 1.0f);
    const float rate = float(sample_rate_);
    voice.attack_step = region->envelope.attack > 0.001f ? 1.0f / (region->envelope.attack * rate) : 1.0f;
    voice.decay_step = region->envelope.decay > 0.001f
                           ? std::max(1.0f - voice.sustain, 0.0f) / (region->envelope.decay * rate)
                           : 1.0f;
    const float release = std::max(region->envelope.release, 0.02f);
    voice.release_factor = std::exp(-6.9077f / (release * rate));
    voice.remaining = double(event.duration) / ticks_per_second_ * double(sample_rate_);
    voice.loop = sampler.loop && sampler.loop_length > 1;
    voice.loop_start = sampler.loop_start;
    voice.loop_length = sampler.loop_length;
    if (voice.loop && size_t(voice.loop_start) + voice.loop_length > wave->samples.size()) voice.loop = false;
    if (voices_.size() >= max_voices_) {
        size_t quietest = 0;
        for (size_t i = 1; i < voices_.size(); ++i) {
            if (voices_[i].level * (voices_[i].gain_left + voices_[i].gain_right) <
                voices_[quietest].level * (voices_[quietest].gain_left + voices_[quietest].gain_right)) {
                quietest = i;
            }
        }
        voices_[quietest] = voice;
        return;
    }
    voices_.push_back(voice);
}

void MusicPerformance::advance_voices(float* stereo, size_t frames, float gain) {
    for (size_t v = 0; v < voices_.size();) {
        Voice& voice = voices_[v];
        const SampleBuffer& samples = voice.wave->samples;
        const double limit = double(samples.size() - 1);
        for (size_t i = 0; i < frames; ++i) {
            if (voice.stage == VoiceStage::Attack) {
                voice.level += voice.attack_step;
                if (voice.level >= 1.0f) {
                    voice.level = 1.0f;
                    voice.stage = VoiceStage::Decay;
                }
            } else if (voice.stage == VoiceStage::Decay) {
                voice.level -= voice.decay_step;
                if (voice.level <= voice.sustain) {
                    voice.level = voice.sustain;
                    voice.stage = VoiceStage::Sustain;
                }
            } else if (voice.stage == VoiceStage::Release) {
                voice.level *= voice.release_factor;
            }
            if (voice.stage != VoiceStage::Release) {
                voice.remaining -= 1.0;
                if (voice.remaining <= 0) voice.stage = VoiceStage::Release;
            } else if (voice.level < 0.0005f) {
                voice.wave = nullptr;
                break;
            }
            const size_t index = size_t(voice.position);
            const float fraction = float(voice.position - double(index));
            const float a = float(samples[index]);
            const float b = float(samples[index + 1 < samples.size() ? index + 1 : index]);
            const float value = (a + (b - a) * fraction) * (1.0f / 32768.0f) * voice.level * gain;
            stereo[i * 2] += value * voice.gain_left;
            stereo[i * 2 + 1] += value * voice.gain_right;
            voice.position += voice.step;
            if (voice.loop) {
                const double end = double(voice.loop_start) + double(voice.loop_length);
                while (voice.position >= end) voice.position -= double(voice.loop_length);
            } else if (voice.position >= limit) {
                voice.wave = nullptr;
                break;
            }
        }
        if (!voice.wave) {
            voices_[v] = voices_.back();
            voices_.pop_back();
        } else {
            ++v;
        }
    }
}

void MusicPerformance::render(float* stereo, size_t frames, float gain) {
    if (frames == 0) return;
    if (mix_.size() < frames * 2) mix_.assign(frames * 2, 0.0f);
    std::fill(mix_.begin(), mix_.begin() + long(frames * 2), 0.0f);
    const double ticks_per_frame = ticks_per_second_ / double(sample_rate_);
    size_t done = 0;
    size_t guard = 0;
    const size_t limit = frames * 4 + events_.size() + 64;
    const bool looping = !released_ && loop_ && loop_ticks_ > 0;
    while (done < frames && guard++ < limit) {
        if (looping && tick_ >= double(loop_ticks_)) {
            tick_ = double(loop_start_);
            next_event_ = loop_event_;
            continue;
        }
        size_t block = frames - done;
        if (!released_ && next_event_ < events_.size()) {
            const double delta = double(events_[next_event_].tick) - tick_;
            if (delta <= 0) {
                start_voice(events_[next_event_++]);
                continue;
            }
            block = std::min(block, std::max<size_t>(size_t(delta / ticks_per_frame), 1));
        }
        if (looping) {
            const double delta = double(loop_ticks_) - tick_;
            block = std::min(block, std::max<size_t>(size_t(delta / ticks_per_frame), 1));
        }
        advance_voices(mix_.data() + done * 2, block, gain);
        tick_ += double(block) * ticks_per_frame;
        done += block;
    }
    reverb_.process(mix_.data(), frames);
    for (size_t i = 0; i < frames * 2; ++i) stereo[i] += soft_clip(mix_[i]);
}

void MusicPerformance::release() {
    released_ = true;
    for (Voice& voice : voices_) voice.stage = VoiceStage::Release;
}

bool MusicPerformance::finished() const {
    if (!released_) return !loop_ && next_event_ >= events_.size() && voices_.empty();
    return voices_.empty();
}

float MusicPerformance::length() const {
    return ticks_per_second_ > 0 ? float(double(loop_ticks_) / ticks_per_second_) : 0.0f;
}

float MusicPerformance::position() const {
    return ticks_per_second_ > 0 ? float(tick_ / ticks_per_second_) : 0.0f;
}

float MusicPerformance::seconds_to_boundary(MusicTransitionTime when) const {
    if (when == MusicTransitionTime::Immediate || ticks_per_second_ <= 0) return 0;
    const uint32_t step = when == MusicTransitionTime::Beat ? segment_.time_signature.ticks_per_beat()
                                                            : segment_.time_signature.ticks_per_measure();
    if (step == 0) return 0;
    const double within = std::fmod(tick_, double(step));
    return float((double(step) - within) / ticks_per_second_);
}

MusicStats MusicPerformance::stats() const {
    MusicStats stats;
    stats.voices = voices_.size();
    stats.notes = events_.size();
    stats.low_note = low_note_;
    stats.high_note = high_note_;
    stats.instruments = 0;
    for (const Channel& channel : channels_) {
        if (channel.instrument) ++stats.instruments;
    }
    stats.collections = collections_;
    stats.sample_bytes = sample_bytes_;
    stats.length = length();
    stats.position = position();
    return stats;
}

void MusicPlayer::set_themes(std::shared_ptr<const MusicThemes> themes) {
    themes_ = std::move(themes);
    if (themes_) volume_ = themes_->settings().volume;
}

void MusicPlayer::set_directory(std::shared_ptr<const MusicDirectory> directory) {
    directory_ = std::move(directory);
}

void MusicPlayer::set_zone_enabled(int32_t vob, bool enabled) {
    for (MusicZone& zone : zones_) {
        if (zone.vob == vob) zone.enabled = enabled;
    }
}

void MusicPlayer::set_zones(std::vector<MusicZone> zones) {
    zones_ = std::move(zones);
    entrance_done_.assign(zones_.size(), 0);
    zone_ = nullptr;
    old_zone_ = nullptr;
}

void MusicPlayer::set_volume(float volume) { volume_ = std::clamp(volume, 0.0f, 1.0f); }

void MusicPlayer::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled) stop_playback();
}

void MusicPlayer::stop_playback() {
    std::vector<std::unique_ptr<MusicPerformance>> dropped;
    {
        std::lock_guard<std::mutex> guard(mutex_);
        dropped.swap(retired_);
        dropped.push_back(std::move(current_));
        dropped.push_back(std::move(previous_));
        dropped.push_back(std::move(pending_));
        have_pending_ = false;
    }
    dropped.clear();
    playing_.clear();
    loading_.clear();
}

void MusicPlayer::request(std::string_view theme) { requested_ = upper(theme); }

void MusicPlayer::clear_request() {
    if (requested_.empty()) return;
    requested_.clear();
    zone_ = nullptr;
    old_zone_ = nullptr;
}

bool MusicPlayer::take_weather(MusicWeather& weather) {
    if (!weather_decided_) return false;
    weather_decided_ = false;
    weather = weather_;
    return true;
}

int MusicPlayer::next_random() {
    random_ = random_ * 214013u + 2531011u;
    return int((random_ >> 16) & 0x7FFFu);
}

bool MusicPlayer::theme_available(std::string_view name) const {
    if (!themes_ || !themes_->find(name)) return false;
    return std::find(failed_.begin(), failed_.end(), upper(name)) == failed_.end();
}

std::string MusicPlayer::new_theme(const MusicZone& zone) {
    std::string name = music_theme_prefix(zone.name, 2);
    name += day_ ? "_DAY" : "_NGT";
    switch (status_) {
        case MusicSituation::Threat: return name + "_THR";
        case MusicSituation::Fight: return name + "_FGT";
        default: break;
    }
    const size_t index = size_t(&zone - zones_.data());
    const uint8_t flag = day_ ? 1 : 2;
    if (index < entrance_done_.size() && !(entrance_done_[index] & flag)) {
        entrance_done_[index] |= flag;
        if (theme_available(name + "_ENT")) return name + "_ENT";
    }
    return name + "_STD";
}

bool MusicPlayer::play_theme(const std::string& name, bool end_transition, bool no_transition) {
    const std::string id = upper(name);
    if (id.empty() || id == playing_ || id == loading_) return true;
    const MusicTheme* theme = themes_ ? themes_->find(id) : nullptr;
    if (!theme || std::find(failed_.begin(), failed_.end(), id) != failed_.end()) {
        zone_ = old_zone_;
        return false;
    }
    pending_theme_ = *theme;
    if (end_transition) pending_theme_.transition = MusicTransition::End;
    if (no_transition) pending_theme_.transition = MusicTransition::None;
    switch_when_ = pending_theme_.transition_time;
    loading_ = id;
    wanted_ = id;
    pending_requested_ = true;
    return true;
}

bool MusicPlayer::play_variation(const std::string& name, bool end_transition, bool no_transition) {
    if (variation_hook_) return variation_hook_(name);
    if (theme_available(name)) return play_theme(name, end_transition, no_transition);
    if (!theme_available(name + "_A0")) return false;
    int count = 1;
    while (theme_available(name + "_A" + std::to_string(count))) ++count;
    const std::string variation = name + "_A" + std::to_string(next_random() % count);
    if (play_theme(variation, end_transition, no_transition)) return true;
    zone_ = nullptr;
    return true;
}

void MusicPlayer::process_zones() {
    if (!autochange_) {
        zone_ = nullptr;
        old_zone_ = nullptr;
        return;
    }
    const bool day = !music_is_night(hours_);
    const bool day_changed = day != day_;
    day_ = day;
    const bool status_changed = situation_ != status_;
    status_ = situation_;
    const std::vector<const MusicZone*> list = music_zone_list(zones_, listener_);
    if (list.empty()) {
        if (!playing_.empty() || !loading_.empty()) stop_playback();
        pending_requested_ = false;
        zone_ = nullptr;
        old_zone_ = nullptr;
        wanted_.clear();
        return;
    }
    bool zone_changed = false;
    if (list.front() != zone_) {
        old_zone_ = zone_;
        zone_ = list.front();
        zone_changed = true;
    }
    std::string theme = new_theme(*zone_);
    if (day_changed || status_changed || zone_changed) {
        const bool snow = theme.find("NCI_") != std::string::npos || theme.find("NCO_") != std::string::npos;
        weather_ = snow ? MusicWeather::Snow : MusicWeather::Rain;
        weather_decided_ = true;
    }
    if (day_changed || status_changed) {
        for (size_t node = 0; node < list.size(); ++node) {
            if (day_changed && play_variation(theme, false, true)) return;
            if (status_changed && play_variation(theme, false, false)) return;
            if (day_changed && !status_changed) return;
            const size_t mark = theme.find('_');
            if (mark != std::string::npos) theme.erase(0, mark);
            theme.insert(0, music_theme_prefix(list.front()->name, 1));
        }
        return;
    }
    if (!zone_changed) return;
    if (zone_hook_) zone_hook_(theme);
    if (play_variation(theme, true, false)) return;
    if (!day_) {
        const size_t at = theme.rfind("_NGT");
        if (at != std::string::npos) theme.replace(at, 4, "_DAY");
        if (play_variation(theme, true, false)) return;
    }
    if (status_ == MusicSituation::Fight) {
        if (playing_.rfind("_FGT") != std::string::npos) return;
        const size_t at = theme.rfind("_FGT");
        if (at != std::string::npos) theme.replace(at, 4, "_THR");
        if (play_variation(theme, true, false)) return;
    }
    const size_t at = theme.rfind('_');
    if (at != std::string::npos) theme.replace(at, theme.size() - at, "_STD");
    play_variation(theme, true, false);
}

void MusicPlayer::update(float) {
    std::vector<std::unique_ptr<MusicPerformance>> retired;
    {
        std::lock_guard<std::mutex> guard(mutex_);
        retired.swap(retired_);
    }
    retired.clear();
    if (!enabled_ || (!variation_hook_ && (!themes_ || !directory_))) return;
    if (requested_.empty()) {
        process_zones();
        return;
    }
    if (!themes_ || !directory_) return;
    zone_ = music_zone_at(zones_, listener_);
    wanted_ = requested_;
    if (wanted_ == playing_ || wanted_ == loading_) return;
    if (std::find(failed_.begin(), failed_.end(), wanted_) != failed_.end()) return;
    const MusicTheme* theme = themes_->find(wanted_);
    if (!theme) return;
    pending_theme_ = *theme;
    switch_when_ = theme->transition_time;
    loading_ = wanted_;
    pending_requested_ = true;
}

bool MusicPlayer::take_pending(MusicTheme& theme) {
    if (!pending_requested_) return false;
    pending_requested_ = false;
    theme = pending_theme_;
    return true;
}

void MusicPlayer::submit(std::unique_ptr<MusicPerformance> performance) {
    if (!performance) {
        if (!loading_.empty()) failed_.push_back(loading_);
        loading_.clear();
        if (requested_.empty()) zone_ = old_zone_;
        return;
    }
    if (loading_.empty() || upper(performance->theme()) != loading_) return;
    const std::string name = performance->theme();
    double countdown = 0;
    {
        std::lock_guard<std::mutex> guard(mutex_);
        if (current_) countdown = double(current_->seconds_to_boundary(switch_when_)) * double(sample_rate_);
        pending_ = std::move(performance);
        switch_countdown_ = countdown;
        retired_.reserve(retired_.size() + 2);
        have_pending_ = true;
    }
    playing_ = name;
    loading_.clear();
    cache_.trim();
}

void MusicPlayer::render(float* stereo, size_t frames) {
    std::fill(stereo, stereo + frames * 2, 0.0f);
    if (!enabled_) return;
    std::lock_guard<std::mutex> guard(mutex_);
    if (have_pending_) {
        switch_countdown_ -= double(frames);
        if (switch_countdown_ <= 0) {
            if (current_) {
                current_->release();
                if (previous_ && retired_.size() < retired_.capacity()) {
                    retired_.push_back(std::move(previous_));
                }
                previous_ = std::move(current_);
                fade_out_ = 1.0f;
            }
            current_ = std::move(pending_);
            have_pending_ = false;
            fade_in_ = previous_ ? 0.0f : 1.0f;
        }
    }
    const float step = float(frames) / (kCrossfadeSeconds * float(sample_rate_));
    if (current_) {
        fade_in_ = std::min(1.0f, fade_in_ + step);
        current_->render(stereo, frames, volume_ * fade_in_);
    }
    if (previous_) {
        fade_out_ = std::max(0.0f, fade_out_ - step);
        previous_->render(stereo, frames, volume_ * fade_out_);
        if (fade_out_ <= 0.0f || previous_->finished()) {
            if (retired_.size() < retired_.capacity()) {
                retired_.push_back(std::move(previous_));
            }
            previous_.reset();
        }
    }
}

MusicStats MusicPlayer::stats() const {
    MusicStats stats;
    std::lock_guard<std::mutex> guard(mutex_);
    if (current_) stats = current_->stats();
    stats.collections = cache_.size();
    return stats;
}

const char* music_situation_name(MusicSituation situation) {
    switch (situation) {
        case MusicSituation::Threat: return "threat";
        case MusicSituation::Fight: return "fight";
        default: return "standard";
    }
}

const char* music_transition_name(MusicTransition transition) {
    switch (transition) {
        case MusicTransition::Groove: return "groove";
        case MusicTransition::Fill: return "fill";
        case MusicTransition::Break: return "break";
        case MusicTransition::Intro: return "intro";
        case MusicTransition::End: return "end";
        case MusicTransition::EndAndIntro: return "end+intro";
        default: return "none";
    }
}

}
