#pragma once

#import <Foundation/Foundation.h>
#import <simd/simd.h>

#include "gp/actor.h"
#include "gp/audio.h"
#include "gp/light.h"
#include "gp/music.h"
#include "gp/npc_ai.h"
#include "gp/track_music.h"
#include "gp/ui_dialogue.h"
#include "gp/vfs.h"
#include "gp/world.h"

#include <memory>

NS_ASSUME_NONNULL_BEGIN

@interface GameAudio : NSObject

@property(class, nonatomic, readonly) GameAudio* shared;
@property(nonatomic, readonly) BOOL running;
@property(nonatomic, readonly) gp::MusicWeather weatherType;

- (void)startWithVfs:(std::shared_ptr<const gp::Vfs>)vfs gameDirectory:(NSString*)directory;
- (void)setWorld:(std::shared_ptr<const gp::World>)world
          actors:(std::shared_ptr<const gp::ActorScene>)actors
          ground:(std::shared_ptr<const gp::StaticLight>)ground
      simulation:(std::shared_ptr<const gp::NpcSimulation>)simulation;
- (void)updateWithListener:(simd_float3)position forward:(simd_float3)forward up:(simd_float3)up delta:(float)seconds;
- (void)playSound:(NSString*)name at:(simd_float3)position;
- (uint32_t)startSound:(NSString*)name at:(simd_float3)position;
- (void)stopSound:(uint32_t)voice;
- (void)triggerSoundVob:(int32_t)vob on:(BOOL)on;
- (void)playInterfaceSound:(NSString*)name;
- (void)setRainWeight:(float)weight snow:(BOOL)snow damped:(BOOL)damped;
- (void)setCameraLocationHint:(NSInteger)hint;
- (void)setMenuOpen:(BOOL)open;
- (void)beginVideo;
- (void)endVideo;
- (BOOL)takeWeatherType:(NSInteger*)type;
- (void)playHitAt:(simd_float3)position
         velocity:(simd_float3)velocity
           medium:(gp::SoundMedium)medium
         material:(int)material
      otherMedium:(gp::SoundMedium)otherMedium
    otherMaterial:(int)otherMaterial
          contact:(gp::HitContact)contact
    otherVelocity:(simd_float3)otherVelocity;
- (void)playAttackAt:(simd_float3)position
            attacker:(gp::SoundMedium)attacker
    attackerMaterial:(int)attackerMaterial
              target:(gp::SoundMedium)target
      targetMaterial:(int)targetMaterial;

@property(nonatomic, copy, nullable) void (^speechLineChanged)(void);
@property(nonatomic, copy, nullable) void (^barkHandler)(int32_t speaker, int32_t listener, NSString* text, float seconds);

- (void)attachDialogue:(gp::UiDialogueSession*)session;
- (void)detachDialogue;
- (nullable NSString*)speakReaction:(NSString*)function;
- (nullable NSString*)lastSpokenText;

- (float)durationOfSpeech:(NSString*)file;
- (float)subtitleSecondsForSpeech:(NSString*)file textLength:(NSUInteger)length;
- (uint32_t)playSpeech:(NSString*)file at:(simd_float3)position;
- (BOOL)isSpeechPlaying:(uint32_t)voice;
- (void)stopSpeech:(uint32_t)voice;

- (void)setGameTime:(float)hours;
- (void)setMusicSituation:(gp::MusicSituation)situation;
- (void)playMusicTheme:(nullable NSString*)theme;
- (void)playMenuTheme:(NSString*)theme;
- (void)setMusicVolume:(float)volume;
- (void)refreshMusicEnabled;
- (void)setMusicTracks:(std::shared_ptr<const gp::MusicTrackTable>)table;
- (void)setMusicZoneHook:(std::function<void(const std::string&)>)hook;
- (void)overrideMusicTrack:(const gp::MusicTrack&)track;
- (void)disableMusicOverride;
- (NSString*)musicTheme;

- (void)stopWorld;
- (void)stopWorldOf:(const gp::NpcSimulation* _Nullable)simulation dialogue:(const gp::UiDialogueSession* _Nullable)session;
- (NSString*)statusLine;

@end

NS_ASSUME_NONNULL_END
