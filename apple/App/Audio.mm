#import "Audio.h"

#import "GameOptions.h"
#import "Haptics.h"
#import "GameVideo.h"
#import "TrackDecoder.h"

#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>

#include "gp/audio.h"
#include "gp/music.h"
#include "gp/sound_mixer.h"
#include "gp/track_music.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

constexpr double kSoundRate = 44100.0;
constexpr size_t kDefaultVoices = 24;
constexpr int kIndoorReverbPreset = 2;
constexpr float kIndoorReverbLevel = 0.6f;
#if TARGET_OS_MACCATALYST
constexpr size_t kClipBudgetBytes = 128u * 1024u * 1024u;
#else
constexpr size_t kClipBudgetBytes = 32u * 1024u * 1024u;
#endif
constexpr size_t kMaxClipBytes = 16u * 1024u * 1024u;
constexpr size_t kRenderBlockFrames = 4096;
constexpr float kSpeechStartSlack = 1.0f;
constexpr double kTrackServiceSeconds = 0.05;

float environment_float(const char* name, float fallback) {
    const char* value = std::getenv(name);
    return value ? std::strtof(value, nullptr) : fallback;
}

gp::Vec3 from_simd(simd_float3 v) { return gp::Vec3{v.x, v.y, v.z}; }

simd_float3 to_simd(const gp::Vec3& v) { return simd_make_float3(v.x, v.y, v.z); }

struct VoiceRequest {
    uint32_t voice = 0;
    bool loop = false;
    bool positional = true;
    float gain = 1.0f;
    float pan = 0;
    float pitch = 1.0f;
    float send = 0;
};

VoiceRequest request_of(const gp::SoundCommand& command) {
    return VoiceRequest{command.voice, command.loop,  command.positional, command.gain,
                        command.pan,   command.pitch, command.reverb};
}

struct ClipEntry {
    std::shared_ptr<const gp::PcmClip> clip;
    uint64_t used = 0;
};

struct SourceRender {
    std::function<void(float*, size_t)> render;
    std::vector<float> scratch;
};

AVAudioSourceNode* stereo_source(AVAudioFormat* format, std::shared_ptr<SourceRender> state) {
    return [[AVAudioSourceNode alloc]
        initWithFormat:format
           renderBlock:^OSStatus(BOOL* silence, const AudioTimeStamp* when, AVAudioFrameCount count,
                                 AudioBufferList* output) {
               (void)when;
               if (output->mNumberBuffers < 2) {
                   *silence = YES;
                   return noErr;
               }
               float* left = static_cast<float*>(output->mBuffers[0].mData);
               float* right = static_cast<float*>(output->mBuffers[1].mData);
               if (!left || !right) {
                   *silence = YES;
                   return noErr;
               }
               AVAudioFrameCount done = 0;
               while (done < count) {
                   const AVAudioFrameCount block =
                       std::min<AVAudioFrameCount>(count - done, AVAudioFrameCount(kRenderBlockFrames));
                   state->render(state->scratch.data(), block);
                   for (AVAudioFrameCount i = 0; i < block; ++i) {
                       left[done + i] = state->scratch[i * 2];
                       right[done + i] = state->scratch[i * 2 + 1];
                   }
                   done += block;
               }
               *silence = NO;
               return noErr;
           }];
}

}

@implementation GameAudio {
    AVAudioEngine* _engine;
    dispatch_queue_t _loader;
    dispatch_queue_t _musicLoader;
    dispatch_queue_t _trackQueue;
    AVAudioSourceNode* _soundNode;
    AVAudioSourceNode* _musicNode;
    AVAudioSourceNode* _trackNode;
    dispatch_source_t _trackTimer;
    NSString* _gameDirectory;
    NSMutableDictionary<NSString*, NSNumber*>* _durations;
    size_t _clipBytes;
    size_t _reservedBytes;
    uint64_t _clipClock;
    uint32_t _speechVoice;
    uint32_t _barkVoice;
    CADisplayLink* _idleTicker;
    CFTimeInterval _lastWorldUpdate;
    CFTimeInterval _lastIdleTick;
    simd_float3 _listenerPosition;
    simd_float3 _listenerForward;
    simd_float3 _listenerUp;
    BOOL _running;
    BOOL _musicLoading;
    BOOL _gameStartPlayed;
    BOOL _menuMusic;
    float _rainWeight;
    BOOL _rainSnow;
    BOOL _rainDamped;
    BOOL _reverbEnabled;
    BOOL _reverbSuspended;
    NSInteger _locationHint;

    gp::UiDialogueSession* _dialogue;
    gp::Dialogue* _barks;
    NSString* _spoken;

    std::shared_ptr<const gp::Vfs> _vfs;
    std::shared_ptr<const gp::World> _world;
    std::shared_ptr<const gp::ActorScene> _actorScene;
    std::shared_ptr<const gp::StaticLight> _ground;
    std::shared_ptr<const gp::NpcSimulation> _simulation;
    std::shared_ptr<gp::SfxTable> _sfx;
    std::shared_ptr<gp::MusicThemes> _themes;
    std::shared_ptr<gp::MusicDirectory> _musicDirectory;
    gp::SoundWorld _sound;
    gp::ActorSounds _actorSounds;
    gp::MusicPlayer _music;
    gp::TrackMusic _tracks;
    std::shared_ptr<const gp::MusicTrackTable> _trackTable;
    gp::SoundMixer _mixer;
    std::unordered_map<std::string, ClipEntry> _clipCache;
    std::unordered_map<std::string, std::vector<VoiceRequest>> _waiting;
    std::unordered_map<uint32_t, std::string> _pendingFile;
    std::unordered_set<std::string> _missing;
    std::vector<uint32_t> _finished;
}

+ (GameAudio*)shared {
    static GameAudio* instance;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        instance = [[GameAudio alloc] init];
    });
    return instance;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _durations = [NSMutableDictionary dictionary];
        _reverbEnabled = YES;
        _finished.reserve(gp::SoundMixer::kMaxVoices * 2);
        _loader = dispatch_queue_create("dev.gothicport.audio.load", DISPATCH_QUEUE_SERIAL);
        _musicLoader = dispatch_queue_create("dev.gothicport.music.load", DISPATCH_QUEUE_SERIAL);
        _trackQueue = dispatch_queue_create("dev.gothicport.music.tracks", DISPATCH_QUEUE_SERIAL);
    }
    return self;
}

- (BOOL)running {
    return _running;
}

- (void)startWithVfs:(std::shared_ptr<const gp::Vfs>)vfs gameDirectory:(NSString*)directory {
    [GameVideo.shared setGameDirectory:directory vfs:vfs];
    if (std::getenv("GP_NO_AUDIO")) return;
    if (_running) {
        [self useVfs:std::move(vfs) gameDirectory:directory];
        return;
    }
    _vfs = std::move(vfs);
    _gameDirectory = [directory copy];
    [self loadSoundTable:directory];
    [self readReverbOption];

    float volume = [NSUserDefaults.standardUserDefaults objectForKey:@"sound_volume"]
                       ? [NSUserDefaults.standardUserDefaults floatForKey:@"sound_volume"]
                       : 1.0f;
    volume = std::clamp(environment_float("GP_AUDIO_VOLUME", volume), 0.0f, 1.0f);
    _sound.set_master_volume(volume);
    const size_t voices = size_t(std::max(1.0f, environment_float("GP_AUDIO_VOICES", float(kDefaultVoices))));
    _sound.set_max_voices(voices);

    NSError* sessionError = nil;
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryAmbient
                                   withOptions:AVAudioSessionCategoryOptionMixWithOthers
                                         error:&sessionError];
    [AVAudioSession.sharedInstance setActive:YES error:&sessionError];

    _engine = [[AVAudioEngine alloc] init];
    _mixer.set_sample_rate(uint32_t(kSoundRate));
    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:kSoundRate channels:2];
    auto state = std::make_shared<SourceRender>();
    gp::SoundMixer* mixer = &_mixer;
    state->render = [mixer](float* stereo, size_t frames) { mixer->render(stereo, frames); };
    state->scratch.assign(kRenderBlockFrames * 2, 0.0f);
    _soundNode = stereo_source(format, state);
    [_engine attachNode:_soundNode];
    [_engine connect:_soundNode to:_engine.mainMixerNode format:format];
    [self startMusic:directory];
    [self startTracks];
    NSError* engineError = nil;
    if (![_engine startAndReturnError:&engineError]) {
        NSLog(@"GothicPort: audio engine did not start: %@", engineError.localizedDescription);
        _engine = nil;
        return;
    }
    _running = YES;
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(handleInterruption:)
                                               name:AVAudioSessionInterruptionNotification
                                             object:nil];
}

- (void)loadSoundTable:(NSString*)directory {
    auto table = std::make_shared<gp::SfxTable>();
    std::string error;
    if (!table->load(directory.UTF8String, &error)) {
        NSLog(@"GothicPort: no sound effects: %s", error.c_str());
    }
    _sfx = std::move(table);
    _sound.set_sfx(_sfx);
}

- (void)useVfs:(std::shared_ptr<const gp::Vfs>)vfs gameDirectory:(NSString*)directory {
    _vfs = std::move(vfs);
    _tracks.set_opener(gp_track_opener(_vfs));
    if ([_gameDirectory isEqualToString:directory]) return;
    _gameDirectory = [directory copy];
    [self loadSoundTable:directory];
    [self readReverbOption];
    _clipCache.clear();
    _clipBytes = 0;
    _missing.clear();
    [_durations removeAllObjects];
    if (!_musicNode) return;
    auto themes = std::make_shared<gp::MusicThemes>();
    auto music = std::make_shared<gp::MusicDirectory>();
    std::string error;
    if (!themes->load(directory.UTF8String, &error) || !music->scan(directory.UTF8String, &error)) {
        NSLog(@"GothicPort: no music for %@: %s", directory, error.c_str());
        _themes.reset();
        _musicDirectory.reset();
        _music.set_themes(nullptr);
        _music.set_directory(nullptr);
        return;
    }
    _themes = std::move(themes);
    _musicDirectory = std::move(music);
    _music.set_themes(_themes);
    _music.set_directory(_musicDirectory);
}

- (float)musicVolumeSetting:(float)fallback {
    float volume = [NSUserDefaults.standardUserDefaults objectForKey:@"music_volume"]
                       ? [NSUserDefaults.standardUserDefaults floatForKey:@"music_volume"]
                       : fallback;
    return std::clamp(environment_float("GP_MUSIC_VOLUME", volume), 0.0f, 1.0f);
}

- (BOOL)musicEnabledSetting {
#if TARGET_OS_MACCATALYST
    NSString* value = game_option(_gameDirectory, "SOUND", "musicEnabled");
    return !value || value.intValue != 0;
#else
    return YES;
#endif
}

- (void)refreshMusicEnabled {
    const BOOL enabled = [self musicEnabledSetting];
    if (_themes) _music.set_volume(enabled ? [self musicVolumeSetting:_themes->settings().volume] : 0.0f);
    _tracks.set_volume(enabled ? [self musicVolumeSetting:1.0f] : 0.0f);
}

- (void)startTracks {
    if (std::getenv("GP_NO_MUSIC")) return;
    _tracks.set_sample_rate(uint32_t(kSoundRate));
    _tracks.set_opener(gp_track_opener(_vfs));
    _tracks.set_log([](const std::string& text) { NSLog(@"GothicPort: %s", text.c_str()); });
    _tracks.set_volume([self musicEnabledSetting] ? [self musicVolumeSetting:1.0f] : 0.0f);
    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:kSoundRate channels:2];
    auto state = std::make_shared<SourceRender>();
    gp::TrackMusic* tracks = &_tracks;
    state->render = [tracks](float* stereo, size_t frames) { tracks->render(stereo, frames); };
    state->scratch.assign(kRenderBlockFrames * 2, 0.0f);
    _trackNode = stereo_source(format, state);
    [_engine attachNode:_trackNode];
    [_engine connect:_trackNode to:_engine.mainMixerNode format:format];
    _trackTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, _trackQueue);
    const uint64_t interval = uint64_t(kTrackServiceSeconds * double(NSEC_PER_SEC));
    dispatch_source_set_timer(_trackTimer, dispatch_time(DISPATCH_TIME_NOW, int64_t(interval)), interval,
                              interval / 4);
    dispatch_source_set_event_handler(_trackTimer, ^{
        tracks->service();
    });
    dispatch_resume(_trackTimer);
}

- (void)setMusicTracks:(std::shared_ptr<const gp::MusicTrackTable>)table {
    _trackTable = std::move(table);
    _tracks.set_table(_trackTable);
    if (!_trackTable || _trackTable->empty()) {
        _music.set_variation_hook(nullptr);
        return;
    }
    gp::TrackMusic* tracks = &_tracks;
    _music.set_variation_hook([tracks](const std::string& theme) { return tracks->play_theme(theme); });
    if (_running && _world) {
        _music.set_zones(gp::collect_music_zones(_world->vobs));
        _music.set_enabled(true);
    }
}

- (void)setMusicZoneHook:(std::function<void(const std::string&)>)hook {
    _music.set_zone_hook(std::move(hook));
}

- (void)overrideMusicTrack:(const gp::MusicTrack&)track {
    _tracks.override_track(track);
}

- (void)disableMusicOverride {
    _tracks.disable_override();
}

- (void)startMusic:(NSString*)directory {
    if (std::getenv("GP_NO_MUSIC")) return;
    auto themes = std::make_shared<gp::MusicThemes>();
    std::string error;
    if (!themes->load(directory.UTF8String, &error)) {
        NSLog(@"GothicPort: no music themes: %s", error.c_str());
        return;
    }
    auto music = std::make_shared<gp::MusicDirectory>();
    if (!music->scan(directory.UTF8String, &error)) {
        NSLog(@"GothicPort: no music files: %s", error.c_str());
        return;
    }
    _themes = std::move(themes);
    _musicDirectory = std::move(music);
    _music.set_themes(_themes);
    _music.set_directory(_musicDirectory);
    const uint32_t rate = _themes->settings().sample_rate;
    _music.set_sample_rate(rate);
    const float volume = [self musicVolumeSetting:_themes->settings().volume];
    if (volume <= 0.0f) {
        _themes.reset();
        _musicDirectory.reset();
        _music.set_themes(nullptr);
        _music.set_directory(nullptr);
        return;
    }
    _music.set_volume([self musicEnabledSetting] ? volume : 0.0f);

    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:double(rate) channels:2];
    auto state = std::make_shared<SourceRender>();
    gp::MusicPlayer* player = &_music;
    state->render = [player](float* stereo, size_t frames) { player->render(stereo, frames); };
    state->scratch.assign(kRenderBlockFrames * 2, 0.0f);
    _musicNode = stereo_source(format, state);
    [_engine attachNode:_musicNode];
    [_engine connect:_musicNode to:_engine.mainMixerNode format:format];
}

- (void)handleInterruption:(NSNotification*)notification {
    const NSUInteger type = [notification.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
    if (type == AVAudioSessionInterruptionTypeBegan) {
        [_engine pause];
        return;
    }
    NSError* error = nil;
    [AVAudioSession.sharedInstance setActive:YES error:&error];
    [_engine startAndReturnError:&error];
}

- (void)setWorld:(std::shared_ptr<const gp::World>)world
          actors:(std::shared_ptr<const gp::ActorScene>)actors
          ground:(std::shared_ptr<const gp::StaticLight>)ground
      simulation:(std::shared_ptr<const gp::NpcSimulation>)simulation {
    if (!_running) return;
    [self clearWorld];
    _menuMusic = NO;
    _world = std::move(world);
    _actorScene = std::move(actors);
    _ground = std::move(ground);
    _simulation = std::move(simulation);
    _actorSounds.reset();
    _actorSounds.set_hero(_simulation ? _simulation->hero_actor() : SIZE_MAX);
    if (_world) _sound.set_sources(gp::collect_sound_sources(_world->vobs));
    if (_world && (_themes || _tracks.active())) {
        _music.set_zones(gp::collect_music_zones(_world->vobs));
        _music.set_enabled(true);
    }
    std::shared_ptr<const gp::StaticLight> ground_light = _ground;
    _sound.set_ground_material([ground_light](const gp::Vec3& point) {
        if (!ground_light) return gp::MaterialGroup::Undefined;
        return ground_light->material_at(gp::Vec3{point.x, point.y + 30.0f, point.z}, 200.0f);
    });
    _sound.set_obstruction_test([ground_light](const gp::Vec3& from, const gp::Vec3& to) {
        return ground_light && ground_light->segment_hits(from, to);
    });
    std::vector<std::string> sectors = _world ? _world->sectors : std::vector<std::string>();
    _sound.set_sector_lookup([ground_light, sectors = std::move(sectors)](const gp::Vec3& point) -> int32_t {
        if (!ground_light) return -2;
        const std::string* material = ground_light->ground_material(gp::Vec3{point.x, point.y + 50.0f, point.z}, 50000.0f);
        if (!material) return -2;
        const std::string& name = *material;
        if (name.size() <= 3 || name[0] != 'S' || name[1] != ':') return -1;
        int32_t found = -1;
        size_t length = 0;
        for (size_t i = 0; i < sectors.size(); ++i) {
            const std::string& sector = sectors[i];
            if (sector.size() <= length || name.size() <= sector.size() + 2) continue;
            if (name.compare(2, sector.size(), sector) != 0 || name[2 + sector.size()] != '_') continue;
            found = int32_t(i);
            length = sector.size();
        }
        return found;
    });
}

- (void)stopWorld {
    [self clearWorld];
    _tracks.stop();
    _vfs.reset();
}

- (void)stopWorldOf:(const gp::NpcSimulation*)simulation dialogue:(const gp::UiDialogueSession*)session {
    if (!_simulation || _simulation.get() == simulation) {
        [self stopWorld];
        return;
    }
    if (session && _dialogue == session) [self detachDialogue];
}

- (void)clearWorld {
    [self detachDialogue];
    if (!_running) return;
    _sound.stop_all();
    _sound.update(1.0f, 12.0f);
    [self applyCommands];
    _sound.set_sources({});
    _sound.set_ground_material(nullptr);
    _sound.set_obstruction_test(nullptr);
    _sound.set_sector_lookup(nullptr);
    _music.set_enabled(false);
    _music.set_zones({});
    _music.set_zone_hook(nullptr);
    _music.clear_request();
    _musicLoading = NO;
    _actorSounds.reset();
    _mixer.stop_all();
    _waiting.clear();
    _pendingFile.clear();
    _world.reset();
    _actorScene.reset();
    _ground.reset();
    _simulation.reset();
}

- (void)updateWithListener:(simd_float3)position forward:(simd_float3)forward up:(simd_float3)up delta:(float)seconds {
    if (!_running) return;
    _listenerPosition = position;
    _listenerForward = forward;
    _listenerUp = up;
    _lastWorldUpdate = CACurrentMediaTime();
    [self startIdleTicker];
    [self advance:seconds world:YES];
}

- (void)startIdleTicker {
    if (_idleTicker) return;
    _idleTicker = [CADisplayLink displayLinkWithTarget:self selector:@selector(idleTick:)];
    _idleTicker.preferredFramesPerSecond = 30;
    [_idleTicker addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)idleTick:(CADisplayLink*)link {
    const CFTimeInterval now = link.timestamp;
    const float dt = _lastIdleTick > 0 ? float(std::min(now - _lastIdleTick, 0.1)) : 0;
    _lastIdleTick = now;
    if (!_running || dt <= 0 || CACurrentMediaTime() - _lastWorldUpdate < 0.1) return;
    [self advance:dt world:NO];
}

- (void)advance:(float)seconds world:(BOOL)world {
    const simd_float3 position = _listenerPosition;
    _sound.set_listener(from_simd(position), from_simd(_listenerForward), from_simd(_listenerUp));
    if (world && _actorScene) {
        _actorSounds.update(*_actorScene, seconds, _sound);
        for (const std::string& name : _actorSounds.take_hero_sounds()) [GameHaptics.shared heroSound:@(name.c_str())];
    }
    if (world) _sound.update_rain(_rainWeight, _rainDamped, _rainSnow, seconds);
    const float minutes = _simulation ? _simulation->minutes_of_day() : 720.0f;
    _sound.update(seconds, minutes / 60.0f);
    [self applyCommands];
    [self updateSpeech:seconds];
    if (_simulation) _music.set_hours(minutes / 60.0f);
    _music.set_listener(from_simd(position));
    _music.update(seconds);
    [self loadPendingMusic];
}

- (void)loadPendingMusic {
    if (_musicLoading || !_musicDirectory) return;
    gp::MusicTheme theme;
    if (!_music.take_pending(theme)) return;
    _musicLoading = YES;
    std::shared_ptr<const gp::MusicDirectory> directory = _musicDirectory;
    gp::MusicPlayer* player = &_music;
    const uint32_t rate = _music.sample_rate();
    dispatch_async(_musicLoader, ^{
        auto performance = std::make_unique<gp::MusicPerformance>();
        std::string error;
        const bool ok = performance->load(*directory, player->cache(), theme, rate, &error);
        if (!ok) NSLog(@"GothicPort: music %s: %s", theme.name.c_str(), error.c_str());
        __block std::unique_ptr<gp::MusicPerformance> loaded = ok ? std::move(performance) : nullptr;
        dispatch_async(dispatch_get_main_queue(), ^{
            player->submit(std::move(loaded));
            self->_musicLoading = NO;
        });
    });
}

- (void)setGameTime:(float)hours {
    _music.set_hours(hours);
}

- (void)setMusicSituation:(gp::MusicSituation)situation {
    _music.set_situation(situation);
}

- (void)playMusicTheme:(nullable NSString*)theme {
    if (theme.length == 0) {
        _music.clear_request();
        return;
    }
    _music.request(theme.UTF8String);
}

- (void)playMenuTheme:(NSString*)theme {
    if (!_running || theme.length == 0) return;
    if (!_gameStartPlayed) {
        _gameStartPlayed = YES;
        _sound.play_interface("GAMESTART");
    }
    if (!_world && _themes) {
        _menuMusic = YES;
        _music.set_zones({});
        _music.set_enabled(true);
    }
    _music.request(theme.UTF8String);
    [self startIdleTicker];
}

- (void)setMusicVolume:(float)volume {
    const float gain = [self musicEnabledSetting] ? volume : 0.0f;
    _music.set_volume(gain);
    _tracks.set_volume(gain);
    [NSUserDefaults.standardUserDefaults setFloat:volume forKey:@"music_volume"];
}

- (void)beginVideo {
    if (!_running) return;
    _sound.stop_all();
    _music.set_autochange(false);
    _music.set_enabled(false);
    _tracks.set_paused(true);
}

- (void)endVideo {
    if (!_running) return;
    _tracks.set_paused(false);
    const bool music = (_world && (_themes || _tracks.active())) || (!_world && _menuMusic && _themes);
    _music.set_autochange(music);
    _music.set_enabled(music);
}

- (void)readReverbOption {
    NSString* value = game_option(_gameDirectory, "SOUND", "soundUseReverb");
    _reverbEnabled = !value || value.intValue != 0;
}

- (void)setMenuOpen:(BOOL)open {
    if (open) {
#if !TARGET_OS_MACCATALYST
        if (_reverbEnabled) _reverbSuspended = YES;
#endif
    } else {
        _reverbSuspended = NO;
        [self readReverbOption];
    }
    [self setCameraLocationHint:_locationHint];
}

- (void)setCameraLocationHint:(NSInteger)hint {
    _locationHint = hint;
    _sound.set_camera_location(int(hint));
    const int preset = hint != 0 && _reverbEnabled && !_reverbSuspended ? kIndoorReverbPreset : 0;
    if (preset != _sound.reverb_preset_index()) {
        gp::ReverbPreset params;
        _mixer.set_reverb(gp::reverb_preset(preset, params) ? &params : nullptr);
    }
    _sound.set_reverb_preset(preset, preset != 0 ? kIndoorReverbLevel : 0.0f);
}

- (void)setRainWeight:(float)weight snow:(BOOL)snow damped:(BOOL)damped {
    _rainWeight = weight;
    _rainSnow = snow;
    _rainDamped = damped;
}

- (void)playHitAt:(simd_float3)position
         velocity:(simd_float3)velocity
           medium:(gp::SoundMedium)medium
         material:(int)material
      otherMedium:(gp::SoundMedium)otherMedium
    otherMaterial:(int)otherMaterial
          contact:(gp::HitContact)contact
    otherVelocity:(simd_float3)otherVelocity {
    if (!_running) return;
    _sound.play_hit(from_simd(position), from_simd(velocity), medium, material, otherMedium, otherMaterial, contact,
                    from_simd(otherVelocity));
}

- (void)playAttackAt:(simd_float3)position
            attacker:(gp::SoundMedium)attacker
    attackerMaterial:(int)attackerMaterial
              target:(gp::SoundMedium)target
      targetMaterial:(int)targetMaterial {
    if (!_running) return;
    _sound.play_attack(from_simd(position), attacker, attackerMaterial, target, targetMaterial);
}

- (BOOL)takeWeatherType:(NSInteger*)type {
    gp::MusicWeather weather = gp::MusicWeather::Unset;
    if (!_music.take_weather(weather)) return NO;
    if (type) *type = NSInteger(weather);
    return YES;
}

- (gp::MusicWeather)weatherType {
    return _music.weather();
}

- (NSString*)musicTheme {
    return @(_music.playing().c_str());
}

- (void)playSound:(NSString*)name at:(simd_float3)position {
    if (!_running || name.length == 0) return;
    _sound.play(name.UTF8String, from_simd(position));
}

- (uint32_t)startSound:(NSString*)name at:(simd_float3)position {
    if (!_running || name.length == 0) return 0;
    return _sound.play(name.UTF8String, from_simd(position));
}

- (void)stopSound:(uint32_t)voice {
    if (_running && voice != 0) _sound.stop(voice);
}

- (void)triggerSoundVob:(int32_t)vob on:(BOOL)on {
    if (_running) _sound.trigger_vob(vob, on);
    _music.set_zone_enabled(vob, on);
}

- (void)playInterfaceSound:(NSString*)name {
    if (!_running || name.length == 0) return;
    _sound.play_interface(name.UTF8String);
}

- (void)attachDialogue:(gp::UiDialogueSession*)session {
    _dialogue = session;
    if (!session) return;
    GameAudio* audio = self;
    _barks = &session->dialogue();
    _barks->set_bark_sink([audio](const gp::DialogueEvent& line) { [audio speakLine:line]; });
    session->set_speech(
        [audio](const std::string& file) { [audio startSpeech:file.empty() ? nil : @(file.c_str())]; },
        [audio](const std::string& file, size_t length) {
            return [audio subtitleSecondsForSpeech:file.empty() ? @"" : @(file.c_str()) textLength:length];
        });
    session->set_pacing(true);
}

- (void)detachDialogue {
    if (_dialogue) {
        _dialogue->set_pacing(false);
        _dialogue->set_speech({}, {});
    }
    if (_barks) _barks->set_bark_sink({});
    _dialogue = nullptr;
    _barks = nullptr;
    _spoken = nil;
    [self stopSpeech:_barkVoice];
    _barkVoice = 0;
    [self startSpeech:nil];
}

- (void)speakLine:(const gp::DialogueEvent&)line {
    _spoken = line.text.empty() ? nil : @(line.text.c_str());
    [self stopSpeech:_barkVoice];
    _barkVoice = 0;
    if (self.barkHandler && _spoken.length > 0) {
        NSString* file = line.sound.empty() ? @"" : @(line.sound.c_str());
        self.barkHandler(line.npc, line.other, _spoken, [self subtitleSecondsForSpeech:file textLength:line.text.size()]);
    }
    if (line.sound.empty()) return;
    _barkVoice = [self playSpeech:@(line.sound.c_str()) at:to_simd(_sound.listener())];
}

- (NSString*)speakReaction:(NSString*)function {
    if (!_barks || function.length == 0) return nil;
    _spoken = nil;
    if (!_barks->say(_barks->hero(), function.UTF8String)) return nil;
    return _spoken;
}

- (NSString*)lastSpokenText {
    return _spoken;
}

- (void)startSpeech:(NSString*)file {
    [self stopSpeech:_speechVoice];
    _speechVoice = 0;
    if (file.length == 0 || [self durationOfSpeech:file] <= 0) return;
    _speechVoice = [self playSpeech:file at:to_simd(_sound.listener())];
}

- (void)updateSpeech:(float)seconds {
    if (!_dialogue) return;
    bool changed = false;
    if (_speechVoice != 0 && ![self isSpeechPlaying:_speechVoice]) {
        _speechVoice = 0;
        changed = _dialogue->speech_finished();
    }
    changed = _dialogue->tick(seconds, _speechVoice != 0) || changed;
    if (changed && _speechLineChanged) _speechLineChanged();
}

- (float)durationOfSpeech:(NSString*)file {
    if (file.length == 0) return 0;
    NSString* key = file.uppercaseString;
    if (NSNumber* cached = _durations[key]) return cached.floatValue;
    float seconds = 0;
    if (_vfs) {
        std::string name = key.UTF8String;
        if (name.size() < 4 || name.compare(name.size() - 4, 4, ".WAV") != 0) name += ".WAV";
        const auto data = _vfs->read(name);
        if (!data.empty()) gp::wav_duration(data, seconds, nullptr);
    }
    _durations[key] = @(seconds);
    return seconds;
}

- (float)subtitleSecondsForSpeech:(NSString*)file textLength:(NSUInteger)length {
    return gp::subtitle_seconds([self durationOfSpeech:file], size_t(length));
}

- (uint32_t)playSpeech:(NSString*)file at:(simd_float3)position {
    if (!_running || file.length == 0) return 0;
    const float seconds = [self durationOfSpeech:file];
    return _sound.play_speech(file.UTF8String, from_simd(position), seconds > 0 ? seconds + kSpeechStartSlack : 0);
}

- (BOOL)isSpeechPlaying:(uint32_t)voice {
    return voice != 0 && _sound.playing(voice);
}

- (void)stopSpeech:(uint32_t)voice {
    if (voice != 0) _sound.stop(voice);
}

- (void)applyCommands {
    for (const gp::SoundCommand& command : _sound.commands()) {
        const uint32_t voice = command.voice;
        const float pan = command.positional ? command.pan : 0.0f;
        if (command.kind == gp::SoundCommandKind::Stop) {
            [self cancelPending:voice];
            _mixer.stop(voice, command.immediate);
        } else if (command.kind == gp::SoundCommandKind::Start) {
            [self startVoice:command];
        } else if (![self updatePending:voice gain:command.gain pan:pan send:command.reverb]) {
            _mixer.set(voice, command.gain, pan, command.reverb);
        }
    }
    _finished.clear();
    _mixer.collect_finished(_finished);
    for (uint32_t voice : _finished) _sound.finished(voice);
}

- (void)startVoice:(const gp::SoundCommand&)command {
    const VoiceRequest request = request_of(command);
    const std::string& file = command.file;
    const auto cached = _clipCache.find(file);
    if (cached != _clipCache.end()) {
        cached->second.used = ++_clipClock;
        [self play:cached->second.clip request:request];
        return;
    }
    if (_missing.count(file) != 0) {
        _sound.finished(request.voice);
        return;
    }
    const auto waiting = _waiting.find(file);
    if (waiting != _waiting.end()) {
        waiting->second.push_back(request);
        _pendingFile[request.voice] = file;
        return;
    }
    [self loadClip:file request:request];
}

- (void)play:(const std::shared_ptr<const gp::PcmClip>&)clip request:(const VoiceRequest&)request {
    const float pan = request.positional ? request.pan : 0.0f;
    if (!_mixer.start(request.voice, clip, request.loop, request.gain, pan, request.pitch, request.send)) {
        _sound.finished(request.voice);
    }
}

- (BOOL)updatePending:(uint32_t)voice gain:(float)gain pan:(float)pan send:(float)send {
    const auto pending = _pendingFile.find(voice);
    if (pending == _pendingFile.end()) return NO;
    const auto waiting = _waiting.find(pending->second);
    if (waiting == _waiting.end()) return NO;
    for (VoiceRequest& request : waiting->second) {
        if (request.voice != voice) continue;
        request.gain = gain;
        request.pan = pan;
        request.send = send;
    }
    return YES;
}

- (void)cancelPending:(uint32_t)voice {
    const auto pending = _pendingFile.find(voice);
    if (pending == _pendingFile.end()) return;
    const auto waiting = _waiting.find(pending->second);
    if (waiting != _waiting.end()) {
        auto& requests = waiting->second;
        requests.erase(std::remove_if(requests.begin(), requests.end(),
                                      [voice](const VoiceRequest& request) { return request.voice == voice; }),
                       requests.end());
    }
    _pendingFile.erase(pending);
}

- (BOOL)makeRoom:(size_t)bytes {
    while (_clipBytes + _reservedBytes + bytes > kClipBudgetBytes) {
        auto victim = _clipCache.end();
        for (auto it = _clipCache.begin(); it != _clipCache.end(); ++it) {
            if (it->second.clip.use_count() > 1) continue;
            if (victim == _clipCache.end() || it->second.used < victim->second.used) victim = it;
        }
        if (victim == _clipCache.end()) return NO;
        _clipBytes -= std::min(_clipBytes, victim->second.clip->bytes());
        _clipCache.erase(victim);
    }
    return YES;
}

- (void)loadClip:(const std::string&)file request:(const VoiceRequest&)request {
    const auto data = _vfs ? _vfs->read(file) : std::span<const std::byte>{};
    gp::WaveFormat format;
    size_t frames = 0;
    if (data.empty() || !gp::wav_info(data, format, frames)) {
        _missing.insert(file);
        _sound.finished(request.voice);
        return;
    }
    const size_t bytes = frames * format.channels * sizeof(int16_t);
    if (bytes > kMaxClipBytes) {
        NSLog(@"GothicPort: %s is %.1f MB decoded, over the %.0f MB clip limit", file.c_str(),
              double(bytes) / 1048576.0, double(kMaxClipBytes) / 1048576.0);
        _missing.insert(file);
        _sound.finished(request.voice);
        return;
    }
    if (![self makeRoom:bytes]) {
        _sound.finished(request.voice);
        return;
    }
    _reservedBytes += bytes;
    _waiting[file].push_back(request);
    _pendingFile[request.voice] = file;
    std::shared_ptr<const gp::Vfs> vfs = _vfs;
    const std::string name = file;
    __weak GameAudio* weakSelf = self;
    dispatch_async(_loader, ^{
        std::shared_ptr<gp::PcmClip> clip(new (std::nothrow) gp::PcmClip);
        gp::ClipLoad result = gp::ClipLoad::OutOfMemory;
        if (clip) result = gp::load_pcm_clip(vfs->read(name), bytes, *clip);
        dispatch_async(dispatch_get_main_queue(), ^{
            [weakSelf finishLoad:name clip:clip result:result reserved:bytes];
        });
    });
}

- (void)finishLoad:(const std::string&)file
              clip:(const std::shared_ptr<gp::PcmClip>&)clip
            result:(gp::ClipLoad)result
          reserved:(size_t)reserved {
    _reservedBytes -= std::min(_reservedBytes, reserved);
    std::vector<VoiceRequest> requests;
    const auto waiting = _waiting.find(file);
    if (waiting != _waiting.end()) {
        requests = std::move(waiting->second);
        _waiting.erase(waiting);
    }
    for (const VoiceRequest& request : requests) _pendingFile.erase(request.voice);
    if (result != gp::ClipLoad::Loaded || !clip) {
        if (result == gp::ClipLoad::Invalid || result == gp::ClipLoad::TooLarge) _missing.insert(file);
        if (result == gp::ClipLoad::OutOfMemory) NSLog(@"GothicPort: no memory for %s, skipped", file.c_str());
        for (const VoiceRequest& request : requests) _sound.finished(request.voice);
        return;
    }
    std::shared_ptr<const gp::PcmClip> shared = clip;
    const auto existing = _clipCache.find(file);
    if (existing != _clipCache.end()) _clipBytes -= std::min(_clipBytes, existing->second.clip->bytes());
    _clipCache[file] = ClipEntry{shared, ++_clipClock};
    _clipBytes += shared->bytes();
    for (const VoiceRequest& request : requests) [self play:shared request:request];
}

- (NSString*)statusLine {
    if (!_running) return @"audio off";
    const gp::SoundStats stats = _sound.stats();
    NSString* line = [NSString stringWithFormat:@"audio %zu/%zu voices, %zu audible of %zu, %zu clips %.1f MB",
                                                _mixer.voices(), stats.voices, stats.audible, stats.sources,
                                                _clipCache.size(),
                                                double(_clipBytes + _reservedBytes) / 1048576.0];
    if (_tracks.active()) {
        const gp::TrackMusicStats tracks = _tracks.stats();
        line = [NSString stringWithFormat:@"%@ | music %s %s, %zu voices, gain %.2f, %zu underruns%s", line,
                                          _tracks.last_theme().empty() ? "-" : _tracks.last_theme().c_str(),
                                          tracks.file.empty() ? "-" : tracks.file.c_str(), tracks.voices,
                                          double(tracks.gain), tracks.underruns,
                                          _tracks.overriding() ? " override" : ""];
    }
    if (!_themes) return line;
    const gp::MusicStats music = _music.stats();
    return [NSString stringWithFormat:@"%@ | music %s %.0f/%.0f s, %zu voices, %zu banks %.0f MB%s", line,
                                      _music.playing().empty() ? "-" : _music.playing().c_str(),
                                      double(music.position), double(music.length), music.voices, music.collections,
                                      double(_music.cache().bytes()) / 1048576.0, _musicLoading ? " loading" : ""];
}

@end
