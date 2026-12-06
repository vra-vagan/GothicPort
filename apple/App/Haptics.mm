#import "Haptics.h"
#import "GameOptions.h"
#import <QuartzCore/QuartzCore.h>

#if !TARGET_OS_MACCATALYST
#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#endif

#include <algorithm>
#include <cmath>
#include <random>
#include <utility>
#include <vector>

namespace {

constexpr int kNoisePairs = 50;
constexpr float kNoiseScale = 20.0f;

struct Rumble {
    bool noise = false;
    double start = 0;
    double duration = 0;
    int step = -1;
    std::vector<std::pair<float, float>> pairs;
};

struct SoundRumble {
    const char* name;
    int base;
    int spread;
    float left;
    float right;
};

constexpr SoundRumble kHeroSounds[] = {
    {"CHEST_TRY", 500, 1, 75 / 255.0f, 100 / 255.0f},
    {"CHEST_UNLOCK", 500, 200, 125 / 255.0f, 75 / 255.0f},
    {"HAMMER", 600, 100, 105 / 255.0f, 205 / 255.0f},
    {"M_FALL_SMALL", 300, 200, 105 / 255.0f, 205 / 255.0f},
    {"LEVELUP.WAV", 500, 500, 235 / 255.0f, 205 / 255.0f},
    {"%LEVELUP.WAV", 500, 500, 235 / 255.0f, 205 / 255.0f},
    {"MFX_EARTHQUAKE", 6000, 1, 50 / 255.0f, 250 / 255.0f},
    {"MFX_BARRIERE_WARNING", 1000, 1, 150 / 255.0f, 250 / 255.0f},
};

float fade(float t) {
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

}

@implementation GameHaptics {
    std::vector<Rumble> _queue;
    std::mt19937 _random;
    std::vector<float> _gradients;
    float _noiseOffset;
    float _sent[2];
    int _lastHitpoints;
    BOOL _haveHitpoints;
#if !TARGET_OS_MACCATALYST
    GCController* _controller;
    CHHapticEngine* _engines[2];
    id<CHHapticPatternPlayer> _players[2];
#endif
}

+ (GameHaptics*)shared {
    static GameHaptics* instance;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        instance = [[GameHaptics alloc] init];
    });
    return instance;
}

- (instancetype)init {
    self = [super init];
    if (self) {
        _random.seed(uint32_t(CACurrentMediaTime() * 1000.0));
        _gradients.resize(256);
        std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
        for (float& g : _gradients) g = unit(_random);
        _sent[0] = _sent[1] = -1.0f;
#if !TARGET_OS_MACCATALYST
        [NSNotificationCenter.defaultCenter addObserver:self
                                               selector:@selector(controllersChanged:)
                                                   name:GCControllerDidConnectNotification
                                                 object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self
                                               selector:@selector(controllersChanged:)
                                                   name:GCControllerDidDisconnectNotification
                                                 object:nil];
        [self attachController];
#endif
    }
    return self;
}

- (int)randomBelow:(int)limit {
    if (limit <= 0) return 0;
    return int(_random() % uint32_t(limit));
}

- (float)perlin:(float)x {
    const int i = int(std::floor(x));
    const float f = x - float(i);
    const float a = _gradients[size_t(i & 255)] * f;
    const float b = _gradients[size_t((i + 1) & 255)] * (f - 1.0f);
    return a + (b - a) * fade(f);
}

- (BOOL)available {
#if TARGET_OS_MACCATALYST
    return NO;
#else
    return _players[0] != nil || _players[1] != nil;
#endif
}

- (void)push:(float)left right:(float)right milliseconds:(double)duration {
    if (![self available]) return;
    Rumble rumble;
    rumble.start = CACurrentMediaTime() * 1000.0;
    rumble.duration = duration;
    rumble.pairs.emplace_back(left, right);
    _queue.push_back(std::move(rumble));
}

- (void)pushNoise:(double)duration {
    if (![self available]) return;
    Rumble rumble;
    rumble.noise = true;
    rumble.start = CACurrentMediaTime() * 1000.0;
    rumble.duration = duration;
    _noiseOffset += 97.0f;
    for (int k = 0; k < kNoisePairs; ++k) {
        const float x = _noiseOffset + float(k);
        const float n = ([self perlin:x * 0.0155f] + [self perlin:x * 0.2285f]) * 1.1f;
        rumble.pairs.emplace_back(0.0f, (n * 0.5f + 0.5f) * kNoiseScale);
    }
    _queue.push_back(std::move(rumble));
}

- (void)heroHitpoints:(int)hitpoints maximum:(int)maximum {
    if (maximum <= 0) {
        _haveHitpoints = NO;
        return;
    }
    if (_haveHitpoints && hitpoints < _lastHitpoints) {
        const float damage = float(_lastHitpoints - hitpoints);
        const unsigned percent = unsigned(damage / float(maximum) * 100.0f);
        const unsigned extra = percent > 2 ? unsigned([self randomBelow:int(percent / 3)]) : 0;
        const float left = float([self randomBelow:10]) / 255.0f + 20.0f / 255.0f;
        const float right = float([self randomBelow:15]) / 255.0f + 30.0f / 255.0f;
        [self push:left right:right milliseconds:double(extra * percent + 500)];
    }
    _lastHitpoints = hitpoints;
    _haveHitpoints = YES;
}

- (void)heroCast {
    const double duration = double([self randomBelow:300] + 500);
    const float left = float([self randomBelow:10]) / 255.0f + 20.0f / 255.0f;
    const float right = float([self randomBelow:15]) / 255.0f + 30.0f / 255.0f;
    [self push:left right:right milliseconds:duration];
}

- (void)heroShot {
    [self push:20.0f / 255.0f right:0.0f milliseconds:500.0];
}

- (void)barrierThunder {
    [self pushNoise:double([self randomBelow:500] + 1500)];
}

- (void)heroSound:(NSString*)name {
    NSString* upper = name.uppercaseString;
    for (const SoundRumble& sound : kHeroSounds) {
        if (![upper isEqualToString:@(sound.name)]) continue;
        [self push:sound.left right:sound.right milliseconds:double(sound.base + [self randomBelow:sound.spread])];
        return;
    }
}

- (void)setSuspended:(BOOL)suspended {
    _suspended = suspended;
    if (suspended) {
        _queue.clear();
        [self send:0.0f right:0.0f];
    }
}

- (BOOL)enabled {
    NSString* value = game_option(nil, "GAME", "gamepadVibration");
    return value && value.intValue != 0;
}

- (void)update {
    if (![self available]) {
        _queue.clear();
        return;
    }
    if (_suspended || ![self enabled]) {
        _queue.clear();
        [self send:0.0f right:0.0f];
        return;
    }
    const double now = CACurrentMediaTime() * 1000.0;
    float left = 0;
    float right = 0;
    for (size_t i = 0; i < _queue.size();) {
        Rumble& rumble = _queue[i];
        const double elapsed = now - rumble.start;
        if (elapsed >= rumble.duration || rumble.pairs.empty()) {
            _queue.erase(_queue.begin() + long(i));
            continue;
        }
        if (!rumble.noise) {
            left += rumble.pairs[0].first;
            right += rumble.pairs[0].second;
        } else {
            const double slice = rumble.duration / double(rumble.pairs.size());
            const int step = std::min(int(rumble.pairs.size()) - 1, int(elapsed / slice));
            if (step != rumble.step) {
                rumble.step = step;
                left += rumble.pairs[size_t(step)].first;
                right += rumble.pairs[size_t(step)].second;
            }
        }
        ++i;
    }
    [self send:left right:right];
}

- (void)send:(float)left right:(float)right {
#if !TARGET_OS_MACCATALYST
    const float values[2] = {std::clamp(left, 0.0f, 1.0f), std::clamp(right, 0.0f, 1.0f)};
    for (int side = 0; side < 2; ++side) {
        if (!_players[side] || values[side] == _sent[side]) continue;
        _sent[side] = values[side];
        CHHapticDynamicParameter* parameter =
            [[CHHapticDynamicParameter alloc] initWithParameterID:CHHapticDynamicParameterIDHapticIntensityControl
                                                            value:values[side]
                                                     relativeTime:0];
        [_players[side] sendParameters:@[ parameter ] atTime:CHHapticTimeImmediate error:nil];
    }
#else
    (void)left;
    (void)right;
#endif
}

#if !TARGET_OS_MACCATALYST
- (void)controllersChanged:(NSNotification*)notification {
    dispatch_async(dispatch_get_main_queue(), ^{
        [self attachController];
    });
}

- (void)detachController {
    for (int side = 0; side < 2; ++side) {
        [_players[side] stopAtTime:CHHapticTimeImmediate error:nil];
        [_engines[side] stopWithCompletionHandler:nil];
        _players[side] = nil;
        _engines[side] = nil;
        _sent[side] = -1.0f;
    }
    _controller = nil;
    _queue.clear();
}

- (void)attachController {
    GCController* found = nil;
    for (GCController* controller in GCController.controllers) {
        if (controller.haptics) {
            found = controller;
            break;
        }
    }
    if (found == _controller && found) return;
    [self detachController];
    if (!found) return;
    _controller = found;
    const GCHapticsLocality localities[2] = {GCHapticsLocalityLeftHandle, GCHapticsLocalityRightHandle};
    for (int side = 0; side < 2; ++side) {
        CHHapticEngine* engine = [found.haptics createEngineWithLocality:localities[side]];
        if (!engine) continue;
        engine.playsHapticsOnly = YES;
        if (![engine startAndReturnError:nil]) continue;
        CHHapticEventParameter* intensity =
            [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:1.0f];
        CHHapticEvent* event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                                             parameters:@[ intensity ]
                                                           relativeTime:0
                                                               duration:GCHapticDurationInfinite];
        CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:nil];
        if (!pattern) continue;
        id<CHHapticPatternPlayer> player = [engine createPlayerWithPattern:pattern error:nil];
        if (!player || ![player startAtTime:CHHapticTimeImmediate error:nil]) continue;
        _engines[side] = engine;
        _players[side] = player;
        _sent[side] = -1.0f;
    }
    [self send:0.0f right:0.0f];
}
#endif

@end
