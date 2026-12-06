#import <UIKit/UIKit.h>

#include "gp/menu_def.h"
#include "gp/document.h"
#include "gp/progression.h"
#include "gp/script_screen.h"

#include <string>
#include "gp/ui_dialogue.h"
#include "gp/ui_state.h"

typedef NS_ENUM(NSInteger, GameUiMenuAction) {
    GameUiMenuActionResume,
    GameUiMenuActionNewGame,
    GameUiMenuActionLoadGame,
    GameUiMenuActionSaveGame,
    GameUiMenuActionSettings,
    GameUiMenuActionQuit,
    GameUiMenuActionQuickSave,
    GameUiMenuActionQuickLoad,
};

typedef NS_ENUM(NSInteger, GameUiItemAction) {
    GameUiItemActionEquip,
    GameUiItemActionUnequip,
    GameUiItemActionUse,
    GameUiItemActionDrop,
};

@interface GameUiSaveInfo : NSObject
@property(nonatomic, copy) NSString* title;
@property(nonatomic, copy) NSString* world;
@property(nonatomic, copy) NSString* saved;
@property(nonatomic, copy) NSString* gameTime;
@property(nonatomic, copy) NSString* playTime;
@property(nonatomic) UIImage* thumbnail;
@end

@protocol GameUiSource <NSObject>
@optional
- (BOOL)fillUiState:(gp::UiState&)state;
- (BOOL)fillUiHud:(gp::UiHud&)hud;
- (gp::UiDialogueSession*)uiDialogue;
- (gp::MenuScript*)uiMenus;
- (void)uiApplyMenuTexts:(gp::MenuScript*)menus;
- (void)uiLeaveGame;
- (BOOL)uiCanItemAction:(GameUiItemAction)action item:(int32_t)item;
- (BOOL)uiItemAction:(GameUiItemAction)action item:(int32_t)item;
- (BOOL)uiContainerOpen;
- (BOOL)fillUiContainer:(gp::UiInventory&)contents hero:(gp::UiInventory&)hero name:(std::string&)name;
- (int32_t)uiContainerMove:(int32_t)item count:(int32_t)count toHero:(BOOL)toHero;
- (int32_t)uiContainerTakeAll;
- (void)uiContainerLeave;
- (const std::vector<gp::ScreenMessage>*)uiScreenMessages;
- (const std::vector<gp::StackedPrint>*)uiStackedPrints;
- (gp::ScriptScreen*)uiScriptScreen;
- (void)uiScriptKey:(int32_t)code down:(BOOL)down;
- (void)uiScriptDialogueSelected:(NSInteger)selected;
- (BOOL)uiScriptDialogueKey:(int32_t)code;
- (void)uiScriptDialogueType:(NSString*)text;
- (std::string)uiScriptDialogueText:(size_t)index raw:(const std::string&)raw;
- (std::vector<std::string>)uiTakePrintLines;
- (double)uiPrintScrollSeconds;
- (BOOL)uiStealOpen;
- (BOOL)fillUiSteal:(gp::UiInventory&)victim hero:(gp::UiInventory&)hero name:(std::string&)name;
- (BOOL)uiStealTake:(int32_t)item;
- (void)uiStealClose;
- (void)uiDrawWeapon;
- (const gp::Document*)uiDocument;
- (void)uiCloseDocument;
- (uint64_t)uiInventoryRevision;
- (GameUiSaveInfo*)uiSaveInfo:(NSInteger)slot;
- (void)uiLoadSlot:(NSInteger)slot;
- (void)uiDeleteSlot:(NSInteger)slot;
- (BOOL)uiSaveSlot:(NSInteger)slot;
- (BOOL)uiSaveSlot:(NSInteger)slot title:(nullable NSString*)title;
- (BOOL)uiSaveAllowed;
- (BOOL)uiGothic1;
- (void)uiSpellKey:(NSInteger)key;
- (std::vector<gp::UiMap>)uiOwnedMaps;
- (BOOL)uiHeroX:(float*)x z:(float*)z yaw:(float*)yaw world:(std::string&)world;
- (BOOL)uiEquipSpell:(int32_t)item slot:(NSInteger)slot;
@end

@interface GameUiView : UIView

+ (instancetype)installInView:(UIView*)host gameDirectory:(NSString*)gameDirectory pause:(void (^)(BOOL))pause;

@property(nonatomic, weak) id<GameUiSource> source;
@property(nonatomic, readonly) BOOL screenOpen;
@property(nonatomic, readonly) BOOL dialogueOpen;
@property(nonatomic, readonly) BOOL pausesWorld;
@property(nonatomic, readonly) BOOL inventoryOpen;
@property(nonatomic, readonly) BOOL deathOpen;
@property(nonatomic) BOOL stripsHidden;
@property(nonatomic, copy) void (^screenChanged)(BOOL open);
@property(nonatomic, copy) void (^menuAction)(GameUiMenuAction action);
@property(nonatomic, copy) void (^menuMusic)(NSString* theme, std::shared_ptr<gp::Vfs> vfs);
@property(nonatomic, copy) void (^settingChanged)(NSString* key, float value);

- (void)setState:(const gp::UiState&)state;
- (void)setHud:(const gp::UiHud&)hud;
- (void)setPortrait:(UIImage*)portrait;
- (void)refresh;
- (void)refreshStackedPrints;
- (void)refreshScriptViews;
- (std::vector<int32_t>)quickSlots;
- (void)setQuickSlots:(const std::vector<int32_t>&)slots;

- (void)openStatus;
- (void)openJournal;
- (void)openInventory;
- (void)openMenu;
- (void)openMap;
- (void)openStartMenu;
- (void)openMainMenu;
- (void)openDeath;
- (nullable UIImage*)iconForUiItem:(const gp::UiItem&)item;
- (void)openDialogue;
- (void)showBarkFrom:(NSString* _Nullable)speaker text:(NSString* _Nonnull)text seconds:(float)seconds;
- (void)closeScreen;
- (void)showMenuInformation:(const std::string&)text;
- (void)closeInventoryScreens;
#if TARGET_OS_MACCATALYST
extern NSString* const GameUiMacOptionsChanged;
typedef NS_ENUM(NSInteger, GameUiMacKey) {
    GameUiMacKeyUp,
    GameUiMacKeyDown,
    GameUiMacKeyLeft,
    GameUiMacKeyRight,
    GameUiMacKeyConfirm,
    GameUiMacKeyConfirmStack,
    GameUiMacKeyBack,
    GameUiMacKeyInventory,
    GameUiMacKeyToggle,
};
- (void)macDialogueStep:(NSInteger)step;
- (void)macDialogueConfirm;
- (BOOL)macDialogueCancel;
- (void)macDialogueSelect:(NSInteger)index;
- (BOOL)macScreenKey:(GameUiMacKey)key;
- (BOOL)macSpellDigit:(NSInteger)slot;
- (BOOL)macMenuCode:(uint16_t)code;
- (BOOL)macMenuText:(nonnull NSString*)text;
@property(nonatomic, readonly) BOOL menuOpen;
#endif
@property(nonatomic, readonly) BOOL chapterOpen;
- (void)closeChapter;
- (void)showChapter:(NSString*)title
           subtitle:(NSString*)subtitle
            texture:(NSString*)texture
          titleFont:(NSString*)titleFont
       subtitleFont:(NSString*)subtitleFont
            seconds:(NSTimeInterval)seconds
         completion:(nullable void (^)(void))completion;

@end

@interface GameUiLoadingView : UIView

+ (instancetype)installInView:(UIView*)host
                 gameDirectory:(NSString*)gameDirectory
                         world:(NSString*)world
                      fallback:(UIImage*)fallback;
+ (instancetype)installSavingInView:(UIView*)host gameDirectory:(NSString*)gameDirectory world:(NSString*)world;

@property(nonatomic) float progress;

- (void)setStage:(NSString*)stage of:(NSInteger)done total:(NSInteger)total;
- (void)dismissAfter:(NSTimeInterval)delay;
- (void)dismissAfter:(NSTimeInterval)delay completion:(nullable void (^)(void))completion;

@end
