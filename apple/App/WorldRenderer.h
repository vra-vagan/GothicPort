#pragma once

#import <MetalKit/MetalKit.h>
#import <simd/simd.h>

#include "gp/actor.h"
#include "gp/camera_def.h"
#include "gp/effects.h"
#include "gp/focus.h"
#include "gp/graphics.h"
#include "gp/game_state.h"
#include "gp/interaction.h"
#include "gp/light.h"
#include "gp/npc_ai.h"
#include "gp/scene.h"
#include "gp/triggers.h"
#include "gp/sky.h"
#include "gp/vfs.h"
#include "gp/visual_fx.h"
#include "gp/world.h"

#include <memory>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, HeroFightTap) {
    HeroFightTapForward,
    HeroFightTapLeft,
    HeroFightTapRight,
    HeroFightTapParry,
};

@interface WorldRenderer : NSObject <MTKViewDelegate>

@property(nonatomic) simd_float2 moveInput;
@property(nonatomic) float keyTurn;
@property(nonatomic) float mouseTurn;
@property(nonatomic) BOOL lookKey;
@property(nonatomic) simd_float2 headLook;
@property(nonatomic, readonly) BOOL firstPerson;
@property(nonatomic) BOOL dontSwitchToThirdPerson;
- (void)toggleFirstPerson;
@property(nonatomic) NSInteger weatherType;
@property(nonatomic, readonly) float rainWeight;
@property(nonatomic, readonly) NSInteger cameraLocationHint;
- (nullable gp::VisualFxSystem*)visualFx;
- (gp::SkyRecord)skyRecord;
- (void)restoreSky:(const gp::SkyRecord&)record;
- (void)setRainFXWeight:(float)weight duration:(float)duration;
@property(nonatomic) BOOL heroJump;
@property(nonatomic) BOOL heroJumpHeld;
@property(nonatomic) BOOL heroDive;
@property(nonatomic) BOOL heroSurface;
@property(nonatomic) BOOL heroAttack;
@property(nonatomic) BOOL heroAttackLeft;
@property(nonatomic) BOOL heroAttackRight;
@property(nonatomic) BOOL heroParry;
@property(nonatomic) BOOL heroDrawMelee;
@property(nonatomic) BOOL heroDrawRanged;
@property(nonatomic) BOOL heroDrawMagic;
@property(nonatomic) BOOL heroEndTransform;
- (void)holsterHero;
- (void)setEffect:(NSInteger)effect off:(BOOL)off;
- (BOOL)effectOff:(NSInteger)effect;
- (float)clockMinutes;
- (void)setClockMinutes:(float)minutes;
@property(nonatomic, readonly) NSString* debugState;
- (void)teleportHeroX:(float)x y:(float)y z:(float)z yaw:(float)degrees;
@property(nonatomic, readonly) BOOL heroArmed;
@property(nonatomic, readonly) BOOL heroMagic;
@property(nonatomic, readonly) BOOL heroMonster;
@property(nonatomic, readonly) BOOL heroStanding;
@property(nonatomic, readonly) BOOL heroRunning;
@property(nonatomic, readonly) BOOL heroAttacking;
@property(nonatomic, readonly) NSString* actionIcon;
@property(nonatomic) float heroSpeed;
@property(nonatomic) BOOL prepass;
@property(nonatomic) BOOL lookActive;
@property(nonatomic, readonly) BOOL heroMode;
@property(nonatomic) BOOL enhancedControls;
- (void)applyGraphics:(const gp::GraphicsSettings&)graphics view:(MTKView*)view;
- (BOOL)replaceScene:(std::shared_ptr<const gp::SceneGeometry>)scene view:(MTKView*)view;
@property(nonatomic, readonly) float textureProgress;
@property(nonatomic, copy, nullable) void (^statsHandler)(NSString* stats);
@property(nonatomic, copy, nullable) void (^focusHandler)(NSString* _Nullable name);

- (nullable instancetype)initWithView:(MTKView*)view;
- (void)setWorld:(std::shared_ptr<const gp::World>)world
           scene:(std::shared_ptr<const gp::SceneGeometry>)scene
          actors:(std::shared_ptr<gp::ActorScene>)actors
      simulation:(std::shared_ptr<gp::NpcSimulation>)simulation
         effects:(std::shared_ptr<const gp::EffectScene>)effects
       collision:(std::shared_ptr<const gp::StaticLight>)collision
             vfs:(std::shared_ptr<const gp::Vfs>)vfs
            name:(NSString*)name;
- (void)setLightmapCache:(NSString*)path key:(uint64_t)key;
- (void)setCameraSetup:(const gp::CameraSetup&)setup;
- (void)setCameraModes:(const gp::CameraModes&)modes;
- (void)zoomCamera:(float)scale;
@property(nonatomic) float cameraZoom;
- (void)setFocusSetup:(const gp::FocusSetup&)setup;
- (void)setInteraction:(gp::Interaction* _Nullable)interaction;
- (void)setActorNpcs:(std::vector<size_t>)map;
- (void)setHeroWeapons:(gp::WeaponMode)melee
                ranged:(gp::WeaponMode)ranged
           meleeVisual:(NSString*)meleeVisual
          rangedVisual:(NSString*)rangedVisual;
- (nullable NSString*)performAction;
- (BOOL)dropItem:(int32_t)item unequippedOnly:(BOOL*)unequippedOnly;
- (BOOL)useItem:(int32_t)item;
@property(nonatomic, readonly, nullable) NSString* focusName;
@property(nonatomic, readonly) NSInteger focusAgent;
@property(nonatomic, readonly) NSInteger plunderAgent;
- (void)closePlunder;
- (BOOL)playHeroAnimation:(NSString*)name;
@property(nonatomic, readonly) BOOL gothic1;
@property(nonatomic, readonly) float heroYaw;
@property(nonatomic, readonly) float stealRange;
@property(nonatomic, readonly) BOOL focusActionable;
@property(nonatomic) BOOL targetHold;
@property(nonatomic) BOOL heroSneak;
@property(nonatomic) BOOL heroFlying;
@property(nonatomic) BOOL inventoryOpen;
@property(nonatomic) BOOL worldHeld;
@property(nonatomic, readonly) BOOL heroRanged;
@property(nonatomic, readonly) BOOL heroFists;
@property(nonatomic, readonly) BOOL heroDead;
- (void)cycleTarget:(int)step;
- (void)toggleTargetLock;
@property(nonatomic, readonly) BOOL targetLocked;
- (void)tapFight:(HeroFightTap)tap;
- (void)pressAttack;
- (void)setCombatFocusMelee:(const gp::FocusSetup&)melee ranged:(const gp::FocusSetup&)ranged magic:(const gp::FocusSetup&)magic;
@property(nonatomic, readonly, nullable) gp::DaedalusInstance* focusInstance;
@property(nonatomic, copy, nullable) void (^breathHandler)(float breath, float maximum, BOOL diving);
@property(nonatomic, copy, nullable) void (^waterHandler)(NSInteger role);
- (void)addLookDelta:(simd_float2)delta;
- (void)setSightValue:(NSInteger)sightValue;
- (void)setModelDetail:(float)modelDetail;
- (void)setSkySettings:(const gp::SkySettings&)settings;
- (void)setPictureGamma:(float)gamma contrast:(float)contrast brightness:(float)brightness;

- (void)setTriggers:(std::shared_ptr<gp::WorldTriggers>)triggers;
- (void)triggerEffectVob:(int32_t)vob on:(BOOL)on;
- (void)addTremorAt:(simd_float3)position
      radiusSquared:(float)radiusSquared
       milliseconds:(float)milliseconds
          amplitude:(simd_float3)amplitude;
@property(nonatomic, readonly) BOOL heroFalling;
- (const gp::ActorScene*)actorScene;
- (void)snapshotNextFrame:(void (^)(UIImage* _Nullable image))done;
@end

NS_ASSUME_NONNULL_END
