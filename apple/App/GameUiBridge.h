#import <Foundation/Foundation.h>

#import "GameUi.h"

#include "gp/interaction.h"
#include "gp/journal.h"
#include "gp/mob.h"
#include "gp/npc_ai.h"
#include "gp/progression.h"
#include "gp/steal.h"

#include <memory>

@interface GameUiBridge : NSObject <GameUiSource>

- (instancetype)initWithGameDirectory:(NSString*)gameDirectory
                                   vm:(gp::DaedalusVm*)vm
                           simulation:(std::shared_ptr<gp::NpcSimulation>)simulation;

@property(nonatomic, copy) void (^leaveGame)(void);
@property(nonatomic, copy) GameUiSaveInfo* (^saveInfo)(NSInteger slot);
@property(nonatomic, copy) void (^loadSlot)(NSInteger slot);
@property(nonatomic, copy) BOOL (^saveSlot)(NSInteger slot);
@property(nonatomic, copy) BOOL (^saveTitledSlot)(NSInteger slot, NSString* title);
@property(nonatomic, copy) BOOL (^saveAllowed)(void);
@property(nonatomic, copy) void (^spellKey)(NSInteger key);
@property(nonatomic, copy) void (^deleteSlot)(NSInteger slot);
@property(nonatomic) float breath;
@property(nonatomic) float breathMax;
@property(nonatomic) BOOL diving;
@property(nonatomic, copy) NSString* focusName;
@property(nonatomic) NSInteger focusAgent;
@property(nonatomic) gp::Progression* progression;
@property(nonatomic) const gp::Journal* journal;
@property(nonatomic) int day;
@property(nonatomic) BOOL gothic1;
@property(nonatomic, copy) BOOL (^heroPose)(float* x, float* z, float* yaw, NSString* __autoreleasing* world);
@property(nonatomic) gp::MobScene* mobs;
@property(nonatomic, copy) BOOL (^dropItem)(int32_t item);
@property(nonatomic, copy) BOOL (^useItem)(int32_t item);
@property(nonatomic, copy) NSInteger (^plunderAgent)(void);
@property(nonatomic, copy) void (^closePlunder)(void);
- (void)attachInteraction:(gp::Interaction*)interaction;
@property(nonatomic, copy) void (^drawWeapon)(void);

- (BOOL)startDialogueWithFocus;
- (gp::Pickpocket*)pickpocket;
- (gp::StealAttempt)openStealOn:(gp::DaedalusInstance*)victim
                           state:(const gp::StealVictimState&)state
                           range:(float)range;
@property(nonatomic, copy) void (^stealEnded)(BOOL caught);
@property(nonatomic, copy, nullable) void (^dialogueChanged)(void);
@property(nonatomic, copy, nullable) void (^frameHandler)(void);
- (void)startTicking;
- (void)stopTicking;
- (gp::UiDialogueSession*)existingDialogue;
@property(nonatomic, copy) void (^dialogueClosed)(gp::DaedalusInstance* partner);
- (BOOL)openTradeWith:(NSString*)instance;

@end
