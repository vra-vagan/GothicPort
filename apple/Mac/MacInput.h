#import <UIKit/UIKit.h>

#import "Controls.h"

@class WorldRenderer;
@class GameUiView;

@protocol MacInputHost <ControlsDelegate>
@property(nonatomic, readonly, nullable) WorldRenderer* macRenderer;
@property(nonatomic, readonly, nullable) GameUiView* macGameUi;
@property(nonatomic, readonly, nullable) NSString* macGameDirectory;
- (BOOL)macLockpickPressed:(ControlButton)button;
- (void)macSpellKey:(NSInteger)key;
- (void)macPointerLockChanged;
- (void)macPlayerHotkey:(nonnull NSString*)function;
- (void)macScriptKey:(uint16_t)code down:(BOOL)down;
- (BOOL)macScriptDialogueKey:(uint16_t)code;
@end

@interface MacInput : NSObject
@property(nonatomic, readonly) BOOL wantsPointerLock;
- (nonnull instancetype)initWithHost:(nonnull id<MacInputHost>)host view:(nonnull UIView*)view;
- (void)stop;
- (void)reloadOptions;
@end
