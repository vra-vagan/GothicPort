#pragma once

#include "gp/actor.h"
#include "gp/daedalus.h"
#include "gp/math.h"
#include "gp/mesh.h"
#include "gp/vob.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gp {

struct AudioClip {
    uint32_t sample_rate = 22050;
    uint32_t channels = 1;
    std::vector<int16_t> samples;

    size_t frames() const { return channels > 0 ? samples.size() / channels : 0; }
    float duration() const { return sample_rate > 0 ? float(frames()) / float(sample_rate) : 0.0f; }
};

struct WaveFormat {
    uint16_t format = 1;
    uint16_t channels = 1;
    uint32_t sample_rate = 22050;
    uint16_t block_align = 0;
    uint16_t bits = 16;
    std::vector<int16_t> coefficients;
};

class SampleBuffer {
public:
    SampleBuffer() = default;
    SampleBuffer(SampleBuffer&&) noexcept = default;
    SampleBuffer& operator=(SampleBuffer&&) noexcept = default;

    bool allocate(size_t count);
    void truncate(size_t count) { size_ = count < size_ ? count : size_; }
    void clear();

    int16_t* data() { return data_.get(); }
    const int16_t* data() const { return data_.get(); }
    size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }
    size_t bytes() const { return size_ * sizeof(int16_t); }
    int16_t operator[](size_t index) const { return data_[index]; }

private:
    std::unique_ptr<int16_t[]> data_;
    size_t size_ = 0;
};

struct PcmClip {
    uint32_t sample_rate = 22050;
    uint32_t channels = 1;
    SampleBuffer samples;

    size_t frames() const { return channels > 0 ? samples.size() / channels : 0; }
    float duration() const { return sample_rate > 0 ? float(frames()) / float(sample_rate) : 0.0f; }
    size_t bytes() const { return samples.bytes(); }
};

enum class ClipLoad : uint8_t { Loaded, Invalid, TooLarge, OutOfMemory };

bool read_wave_format(std::span<const std::byte> chunk, WaveFormat& format, std::string* error = nullptr);
bool decode_wave_into(const WaveFormat& format, std::span<const std::byte> data, int16_t* out, size_t capacity,
                      size_t& written, std::string* error = nullptr);
bool decode_wave_data(const WaveFormat& format, std::span<const std::byte> data, AudioClip& clip,
                      std::string* error = nullptr);
size_t wave_frame_count(const WaveFormat& format, size_t data_size);
bool decode_wav(std::span<const std::byte> data, AudioClip& clip, std::string* error = nullptr);
bool wav_info(std::span<const std::byte> data, WaveFormat& format, size_t& frames, std::string* error = nullptr);
ClipLoad load_pcm_clip(std::span<const std::byte> data, size_t max_bytes, PcmClip& clip, std::string* error = nullptr);
bool wav_duration(std::span<const std::byte> data, float& seconds, std::string* error = nullptr);
float subtitle_seconds(float clip_seconds, size_t text_length);

constexpr uint32_t kNoVariant = 0xFFFFFFFFu;

struct SfxDefinition {
    std::string name;
    std::string file;
    float volume = 1.0f;
    bool loop = false;
    int32_t loop_start = 0;
    int32_t loop_end = -1;
    int32_t pitch_offset = 0;
    int32_t pitch_variance = 0;
    float reverb = 0;
    std::string pfx;
    uint32_t first_variant = 0;
    uint32_t variant_count = 1;
};

enum class SoundMedium : uint8_t { Model = 0, Item = 1, Object = 2, Level = 3 };
enum class HitContact : uint8_t { None, Level, Object };
constexpr int kNoSoundMaterial = 99;

int sound_material(MaterialGroup group);

class SfxTable {
public:
    bool load(const std::string& game_dir, std::string* error = nullptr);
    bool load_script(const DaedalusScript& script, std::string* error = nullptr);

    const SfxDefinition* find(std::string_view name) const;
    const SfxDefinition* pick(std::string_view name, uint32_t& random) const;
    std::string medium_code(std::string_view key, int index) const;
    std::string collision_sound(char action, SoundMedium first, int first_material, SoundMedium second,
                                int second_material) const;

    size_t size() const { return entries_.size(); }
    const std::vector<SfxDefinition>& entries() const { return entries_; }

private:
    std::vector<SfxDefinition> entries_;
    std::vector<uint32_t> variants_;
    std::unordered_map<std::string, uint32_t> by_name_;
    std::unordered_map<std::string, std::string> medium_codes_;
};

const char* material_group_name(MaterialGroup group);
std::string step_sound_name(std::string_view base, MaterialGroup group);

enum class SoundMode : uint8_t { Loop, Once, Random };

struct SoundSource {
    int32_t vob = -1;
    std::string name;
    std::string name_night;
    Vec3 position;
    Vec3 forward{0, 0, 1};
    float radius = 0;
    float volume = 1.0f;
    SoundMode mode = SoundMode::Loop;
    float random_delay = 0;
    float random_delay_var = 0;
    bool ambient_3d = false;
    bool obstruction = false;
    float cone_angle = 0;
    bool volume_box = false;
    bool start_on = true;
    bool daytime = false;
    float start_hour = 0;
    float end_hour = 24;
    Aabb zone;
};

std::vector<SoundSource> collect_sound_sources(const std::vector<Vob>& vobs);

enum class SoundCommandKind : uint8_t { Start, Update, Stop };

struct SoundCommand {
    SoundCommandKind kind = SoundCommandKind::Start;
    uint32_t voice = 0;
    std::string sfx;
    std::string file;
    bool loop = false;
    bool positional = true;
    float gain = 1.0f;
    float pan = 0;
    float pitch = 1.0f;
    Vec3 position;
    float reverb = 0;
    bool immediate = false;
};

struct ReverbPreset {
    float decay = 0;
    float hf_ratio = 1.0f;
    float gain = 0;
};

bool reverb_preset(int preset, ReverbPreset& params);

struct SoundStats {
    size_t sources = 0;
    size_t audible = 0;
    size_t voices = 0;
    size_t starved = 0;
};

float distance_gain(const Vec3& offset, float radius);
float sound_box_volume(const Aabb& box, const Vec3& listener, float radius);
bool sound_time_fraction(float start, float end, float hours, float& fraction);
float sound_daytime_fade(float fraction);

class SoundWorld {
public:
    SoundWorld();

    void set_sfx(std::shared_ptr<const SfxTable> table);
    void set_sources(std::vector<SoundSource> sources);
    void set_listener(const Vec3& position, const Vec3& forward, const Vec3& up);
    void set_max_voices(size_t count);
    void set_master_volume(float volume);
    void set_ground_material(std::function<MaterialGroup(const Vec3&)> ground);
    void set_obstruction_test(std::function<bool(const Vec3&, const Vec3&)> test);
    void update_rain(float weight, bool damped, bool snow, float dt);
    void set_sector_lookup(std::function<int32_t(const Vec3&)> lookup);
    void set_camera_location(int hint) { camera_location_ = hint; }
    void set_reverb_preset(int preset, float level);
    int reverb_preset_index() const { return reverb_preset_; }
    void set_seed(uint32_t seed);

    uint32_t play(std::string_view name, const Vec3& position, float radius = 0, float volume = 1.0f);
    uint32_t play_step(std::string_view base, const Vec3& position, float radius = 0, float volume = 1.0f);
    uint32_t play_file(std::string_view file, const Vec3& position, float radius = 0, float volume = 1.0f);
    uint32_t play_speech(std::string_view file, const Vec3& position, float duration = 0);
    uint32_t play_interface(std::string_view name);
    uint32_t play_hit(const Vec3& position, const Vec3& velocity, SoundMedium medium, int material,
                      SoundMedium other_medium, int other_material, HitContact contact = HitContact::None,
                      const Vec3& other_velocity = {});
    uint32_t play_attack(const Vec3& position, SoundMedium attacker, int attacker_material, SoundMedium target,
                         int target_material);
    bool playing(uint32_t voice) const;
    void stop(uint32_t voice);
    void stop_all();
    void trigger_vob(int32_t vob, bool on);
    void finished(uint32_t voice);

    void update(float dt, float hours);

    const std::vector<SoundCommand>& commands() const { return commands_; }
    const std::vector<SoundSource>& sources() const { return sources_; }
    SoundStats stats() const { return stats_; }
    const Vec3& listener() const { return listener_; }

private:
    struct Voice {
        uint32_t id = 0;
        uint32_t source = kNoVariant;
        std::string sfx;
        std::string file;
        bool loop = false;
        bool positional = true;
        bool stopping = false;
        bool no_distance = false;
        bool ambient = false;
        bool speech = false;
        float reverb_level = 1.0f;
        uint32_t age = 0;
        float gain = 0;
        float target = 0;
        float pan = 0;
        float pitch = 1.0f;
        float volume = 1.0f;
        float radius = 0;
        float remaining = 0;
        Vec3 position;
    };

    struct SourceState {
        uint32_t voice = 0;
        double next_random = 0;
        int section = -1;
        bool pending_start = true;
        float obstruction_timer = 0;
        float obstruction_from = -1.0f;
        float obstruction_to = 0;
        int32_t sector = -3;
        float auto_timer = 0;
        float auto_volume = 1.0f;
        float auto_target = 0;
        float auto_obstruction = 0;
    };

    bool audible(const Vec3& position, float radius) const;
    float random01();
    bool resolve(std::string_view name, std::string& sfx, std::string& file, float& volume, bool& loop, float& pitch);
    uint32_t add_voice(Voice voice);
    uint32_t play_collision(const std::string& name, const Vec3& position, float volume);
    bool request_channel();
    float voice_level(const Voice& voice) const;
    float source_obstruction(uint32_t index, float milliseconds);
    float auto_obstruction(uint32_t index, float volume, int32_t camera_sector, float milliseconds, bool starting);
    void place(Voice& voice) const;
    bool voice_playing(uint32_t voice) const;
    uint32_t start_source(uint32_t index, const std::string& name, float volume);

    std::shared_ptr<const SfxTable> sfx_;
    std::vector<SoundSource> sources_;
    std::vector<SourceState> states_;
    std::vector<Voice> voices_;
    std::vector<SoundCommand> commands_;
    std::function<MaterialGroup(const Vec3&)> ground_;
    std::function<bool(const Vec3&, const Vec3&)> obstructed_;
    std::function<int32_t(const Vec3&)> sector_at_;
    int camera_location_ = 0;
    int reverb_preset_ = 0;
    float reverb_level_ = 0;
    uint32_t rain_voice_ = 0;
    float rain_level_ = 0;
    float rain_weight_ = 0;
    int rain_snow_ = -1;
    std::string rain_file_;
    Vec3 listener_;
    Vec3 forward_{0, 0, 1};
    Vec3 right_{1, 0, 0};
    size_t max_voices_ = 24;
    float master_ = 1.0f;
    uint32_t next_voice_ = 1;
    uint32_t random_ = 0x2545F491u;
    double clock_ = 0;
    SoundStats stats_;
};

class ActorSounds {
public:
    void set_range_scale(float scale) { range_scale_ = scale > 0 ? scale : 1.0f; }
    void update(const ActorScene& scene, float dt, SoundWorld& sound);
    void reset() { actors_.clear(); }
    void set_hero(size_t actor) { hero_ = actor; }
    std::vector<std::string> take_hero_sounds() { return std::exchange(hero_sounds_, {}); }

private:
    struct State {
        uint32_t animation = 0xFFFFFFFFu;
        float time = 0;
        int32_t overlay = -1;
        float overlay_time = 0;
    };

    void fire(const Animation& animation, const Vec3& position, float from, float to, bool inclusive_end,
              SoundWorld& sound, bool hero);
    void advance(const Animation& animation, const Vec3& position, float phase, float previous, float now,
                 SoundWorld& sound, bool hero);

    std::vector<State> actors_;
    float range_scale_ = 1.0f;
    size_t hero_ = SIZE_MAX;
    std::vector<std::string> hero_sounds_;
};

}
