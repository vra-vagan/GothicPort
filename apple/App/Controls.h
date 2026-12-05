#import <UIKit/UIKit.h>
#import <simd/simd.h>

typedef NS_ENUM(NSInteger, ControlButton) {
    ControlButtonAction,
    ControlButtonJump,
    ControlButtonSneak,
    ControlButtonWeaponMelee,
    ControlButtonWeaponRanged,
    ControlButtonTarget,
    ControlButtonStatus,
    ControlButtonLog,
    ControlButtonInventory,
    ControlButtonMenu,
    ControlButtonQuick1,
    ControlButtonQuick2,
    ControlButtonQuick3,
    ControlButtonQuick4,
    ControlButtonQuick5,
    ControlButtonPadForward,
    ControlButtonPadBack,
    ControlButtonPadLeft,
    ControlButtonPadRight,
    ControlButtonInterrupt,
    ControlButtonWeapon,
    ControlButtonMap,
};

typedef NS_ENUM(NSInteger, ControlJumpRole) {
    ControlJumpRoleJump,
    ControlJumpRoleDive,
    ControlJumpRoleSurface,
};

typedef NS_ENUM(NSInteger, ControlPad) {
    ControlPadFight,
    ControlPadRanged,
    ControlPadLockpick,
};

@protocol ControlsDelegate <NSObject>
- (void)controlPressed:(ControlButton)button;
- (void)controlReleased:(ControlButton)button;
@end

@interface ControlsView : UIView
@property(nonatomic, weak) id<ControlsDelegate> delegate;
@property(nonatomic, readonly) BOOL padVisible;
@property(nonatomic, readonly) ControlJumpRole jumpRole;
- (void)showStickAt:(CGPoint)origin knob:(CGPoint)knob;
- (void)hideStick;
- (void)setFocusActive:(BOOL)active;
- (void)setTargetLocked:(BOOL)locked hasTarget:(BOOL)hasTarget;
- (void)setActionEnabled:(BOOL)enabled;
- (void)setActionPad:(ControlPad)pad;
- (void)setActionIcon:(nullable NSString*)name;
- (void)setSneakAvailable:(BOOL)available;
- (void)setSneakActive:(BOOL)active;
- (void)setPadAvailable:(BOOL)available;
- (void)setPadPinned:(BOOL)pinned;
- (void)setRangedAvailable:(BOOL)available;
- (void)setInterruptAvailable:(BOOL)available;
- (void)setMonster:(BOOL)monster;
- (void)setMeleeArmed:(BOOL)armed;
- (void)setMeleeIcon:(nullable UIImage*)icon;
- (void)setRangedIcon:(nullable UIImage*)icon;
- (void)setJumpRole:(ControlJumpRole)role;
- (void)setWeaponSlot:(NSInteger)slot;
- (void)setMapAvailable:(BOOL)available;
@end
