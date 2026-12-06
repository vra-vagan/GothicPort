#import "MacInput.h"

#import <CoreGraphics/CoreGraphics.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>

#import "Audio.h"
#import "GameOptions.h"
#import "GameUi.h"
#import "GameVideo.h"
#import "WorldRenderer.h"

#include "gp/sky.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

enum class PcKey : int {
    End,
    Heal,
    Potion,
    LockTarget,
    Parade,
    ActionRight,
    ActionLeft,
    Up,
    Down,
    Left,
    Right,
    StrafeLeft,
    StrafeRight,
    Action,
    Slow,
    SMove,
    Weapon,
    Sneak,
    Look,
    LookFP,
    Inventory,
    ShowStatus,
    ShowLog,
    ShowMap,
    Count,
};

struct Binding {
    const char* name;
    const char* fallback;
};

constexpr std::array<Binding, size_t(PcKey::Count)> kBindings = {{
    {"keyEnd", "0100"},
    {"keyHeal", "2300"},
    {"keyPotion", "1900"},
    {"keyLockTarget", "4f00"},
    {"keyParade", "cf000d02"},
    {"keyActionRight", "d100"},
    {"keyActionLeft", "d300"},
    {"keyUp", "c8001100"},
    {"keyDown", "d0001f00"},
    {"keyLeft", "cb001000"},
    {"keyRight", "cd001200"},
    {"keyStrafeLeft", "d3001e00"},
    {"keyStrafeRight", "d1002000"},
    {"keyAction", "1d000c02"},
    {"keySlow", "2a003600"},
    {"keySMove", "38009d00"},
    {"keyWeapon", "39000e02"},
    {"keySneak", "2d00"},
    {"keyLook", "13005200"},
    {"keyLookFP", "21005300"},
    {"keyInventory", "0f000e00"},
    {"keyShowStatus", "30002e00"},
    {"keyShowLog", "31002600"},
    {"keyShowMap", "3200"},
}};

constexpr uint16_t kMouseLeft = 0x020c;
constexpr uint16_t kMouseRight = 0x020d;
constexpr uint16_t kMouseMiddle = 0x020e;
constexpr uint16_t kWheelUp = 0x020a;
constexpr uint16_t kWheelDown = 0x020b;
constexpr uint16_t kDikEnter = 0x1c;
constexpr uint16_t kDikPadEnter = 0x9c;
constexpr uint16_t kDikEscape = 0x01;
constexpr uint16_t kDikSpace = 0x39;
constexpr uint16_t kDikDigit1 = 0x02;
constexpr uint16_t kDikDigit0 = 0x0b;
constexpr uint16_t kDikDigit3 = 0x04;
constexpr uint16_t kDikDigit4 = 0x05;
constexpr uint16_t kDikF1 = 0x3b;
constexpr uint16_t kDikF4 = 0x3e;
constexpr float kWalkStick = 0.5f;
constexpr float kMouseLookScale = 1.0f;
constexpr float kMouseTurnClamp = 100.0f;
constexpr float kMouseTurnUnit = 0.01f * 10.0f;
constexpr float kPlayerTurnSpeed = 100.0f;
constexpr float kReferenceFrameRate = 60.0f;
constexpr float kSightMin = 0.2f;
constexpr float kSightMax = 3.0f;
constexpr int kSightValueMax = 14;
constexpr std::array<const char*, 4> kSightKeys = {"SHORTKEY1FARPLANEDIST", "SHORTKEY2FARPLANEDIST", "SHORTKEY3FARPLANEDIST",
                                                   "SHORTKEY4FARPLANEDIST"};
constexpr std::array<const char*, 4> kSightDefaults = {"0.8", "1.2", "2.0", "3.0"};
constexpr double kMouseLookHold = 0.12;

uint16_t dik_from_hid(UIKeyboardHIDUsage usage) {
    static const std::unordered_map<int, uint16_t> table = {
        {0x29, 0x01}, {0x1e, 0x02}, {0x1f, 0x03}, {0x20, 0x04}, {0x21, 0x05}, {0x22, 0x06}, {0x23, 0x07}, {0x24, 0x08},
        {0x25, 0x09}, {0x26, 0x0a}, {0x27, 0x0b}, {0x2d, 0x0c}, {0x2e, 0x0d}, {0x2a, 0x0e}, {0x2b, 0x0f}, {0x14, 0x10},
        {0x1a, 0x11}, {0x08, 0x12}, {0x15, 0x13}, {0x17, 0x14}, {0x1c, 0x15}, {0x18, 0x16}, {0x0c, 0x17}, {0x12, 0x18},
        {0x13, 0x19}, {0x2f, 0x1a}, {0x30, 0x1b}, {0x28, 0x1c}, {0xe0, 0x1d}, {0x04, 0x1e}, {0x16, 0x1f}, {0x07, 0x20},
        {0x09, 0x21}, {0x0a, 0x22}, {0x0b, 0x23}, {0x0d, 0x24}, {0x0e, 0x25}, {0x0f, 0x26}, {0x33, 0x27}, {0x34, 0x28},
        {0x35, 0x29}, {0xe1, 0x2a}, {0x31, 0x2b}, {0x1d, 0x2c}, {0x1b, 0x2d}, {0x06, 0x2e}, {0x19, 0x2f}, {0x05, 0x30},
        {0x11, 0x31}, {0x10, 0x32}, {0x36, 0x33}, {0x37, 0x34}, {0x38, 0x35}, {0xe5, 0x36}, {0x55, 0x37}, {0xe2, 0x38},
        {0x2c, 0x39}, {0x39, 0x3a}, {0x3a, 0x3b}, {0x3b, 0x3c}, {0x3c, 0x3d}, {0x3d, 0x3e}, {0x3e, 0x3f}, {0x3f, 0x40},
        {0x40, 0x41}, {0x41, 0x42}, {0x42, 0x43}, {0x43, 0x44}, {0x5f, 0x47}, {0x60, 0x48}, {0x61, 0x49}, {0x56, 0x4a},
        {0x5c, 0x4b}, {0x5d, 0x4c}, {0x5e, 0x4d}, {0x57, 0x4e}, {0x59, 0x4f}, {0x5a, 0x50}, {0x5b, 0x51}, {0x62, 0x52},
        {0x63, 0x53}, {0x44, 0x57}, {0x45, 0x58}, {0x58, 0x9c}, {0xe4, 0x9d}, {0x54, 0xb5}, {0xe6, 0xb8}, {0x4a, 0xc7},
        {0x52, 0xc8}, {0x4b, 0xc9}, {0x50, 0xcb}, {0x4f, 0xcd}, {0x4d, 0xcf}, {0x51, 0xd0}, {0x4e, 0xd1}, {0x49, 0xd2},
        {0x4c, 0xd3}, {0xe7, 0xdc},
    };
    const auto it = table.find(int(usage));
    return it == table.end() ? 0 : it->second;
}

std::vector<uint16_t> parse_codes(const std::string& text) {
    std::vector<uint16_t> codes;
    for (size_t i = 0; i + 4 <= text.size(); i += 4) {
        const unsigned long low = std::strtoul(text.substr(i, 2).c_str(), nullptr, 16);
        const unsigned long high = std::strtoul(text.substr(i + 2, 2).c_str(), nullptr, 16);
        const uint16_t code = uint16_t(low | (high << 8));
        if (code != 0) codes.push_back(code);
    }
    return codes;
}

}

@interface MacKeyView : UIView
@property(nonatomic, copy) BOOL (^keyHandler)(UIKeyboardHIDUsage usage, BOOL down);
@property(nonatomic, copy) BOOL (^textHandler)(NSString* text);
@end

@implementation MacKeyView

- (BOOL)canBecomeFirstResponder {
    return YES;
}

- (BOOL)forward:(NSSet<UIPress*>*)presses down:(BOOL)down {
    BOOL handled = NO;
    for (UIPress* press in presses) {
        UIKey* key = press.key;
        if (!key || (key.modifierFlags & UIKeyModifierCommand)) continue;
        if (down && self.textHandler && key.characters.length > 0 && self.textHandler(key.characters)) {
            handled = YES;
            continue;
        }
        if (self.keyHandler && self.keyHandler(key.keyCode, down)) handled = YES;
    }
    return handled;
}

- (void)pressesBegan:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
    if (![self forward:presses down:YES]) [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
    if (![self forward:presses down:NO]) [super pressesEnded:presses withEvent:event];
}

- (void)pressesCancelled:(NSSet<UIPress*>*)presses withEvent:(UIPressesEvent*)event {
    if (![self forward:presses down:NO]) [super pressesCancelled:presses withEvent:event];
}

@end

@interface MacInputTicker : NSObject
@property(nonatomic, weak) MacInput* input;
@end

@interface MacInput ()
- (void)tick:(CADisplayLink*)link;
@end

@implementation MacInputTicker

- (void)tick:(CADisplayLink*)link {
    MacInput* input = self.input;
    if (!input) {
        [link invalidate];
        return;
    }
    [input tick:link];
}

@end

@interface MacInput () <UIGestureRecognizerDelegate>
@end

@implementation MacInput {
    __weak id<MacInputHost> _host;
    MacKeyView* _keyView;
    CADisplayLink* _link;
    std::unordered_map<uint16_t, std::vector<PcKey>> _codes;
    std::array<int, size_t(PcKey::Count)> _held;
    std::unordered_map<int, ControlButton> _padHeld;
    BOOL _gothic1Controls;
    BOOL _mouseEnabled;
    BOOL _invertLook;
    BOOL _enhanced;
    BOOL _potionKeys;
    BOOL _sightApplied;
    float _sensitivity;
    float _rotationScale;
    BOOL _stance;
    BOOL _actionSent;
    BOOL _moving;
    BOOL _lockWanted;
    double _lastMouse;
    NSMutableArray* _observers;
    __weak UIView* _view;
    UIHoverGestureRecognizer* _hover;
    BOOL _pointerInside;
    BOOL _captured;
    BOOL _menuWasOpen;
    std::array<BOOL, 3> _swallowed;
}

- (instancetype)initWithHost:(id<MacInputHost>)host view:(UIView*)view {
    self = [super init];
    if (!self) return nil;
    _host = host;
    _held.fill(0);
    _swallowed.fill(NO);
    _observers = [NSMutableArray array];
    [self loadBindings];
    _keyView = [[MacKeyView alloc] initWithFrame:CGRectZero];
    _keyView.userInteractionEnabled = NO;
    __weak MacInput* weakSelf = self;
    _keyView.keyHandler = ^BOOL(UIKeyboardHIDUsage usage, BOOL down) {
        MacInput* strongSelf = weakSelf;
        return strongSelf ? [strongSelf code:dik_from_hid(usage) down:down] : NO;
    };
    _keyView.textHandler = ^BOOL(NSString* text) {
        MacInput* strongSelf = weakSelf;
        return strongSelf ? [[strongSelf->_host macGameUi] macMenuText:text] : NO;
    };
    [view addSubview:_keyView];
    [_keyView becomeFirstResponder];
    _view = view;
    _hover = [[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(hovered:)];
    _hover.cancelsTouchesInView = NO;
    _hover.delegate = self;
    [view addGestureRecognizer:_hover];
    MacInputTicker* ticker = [[MacInputTicker alloc] init];
    ticker.input = self;
    _link = [CADisplayLink displayLinkWithTarget:ticker selector:@selector(tick:)];
    [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    for (GCMouse* mouse in GCMouse.mice) [self attachMouse:mouse];
    id observer = [NSNotificationCenter.defaultCenter addObserverForName:GCMouseDidConnectNotification
                                                                  object:nil
                                                                   queue:NSOperationQueue.mainQueue
                                                              usingBlock:^(NSNotification* note) {
                                                                  [weakSelf attachMouse:note.object];
                                                              }];
    [_observers addObject:observer];
    observer = [NSNotificationCenter.defaultCenter addObserverForName:GameUiMacOptionsChanged
                                                               object:nil
                                                                queue:NSOperationQueue.mainQueue
                                                           usingBlock:^(NSNotification* note) {
                                                               [weakSelf optionsChanged];
                                                           }];
    [_observers addObject:observer];
    return self;
}

- (void)dealloc {
    [self stop];
}

- (void)stop {
    [self capture:NO];
    [_link invalidate];
    _link = nil;
    for (id observer in _observers) [NSNotificationCenter.defaultCenter removeObserver:observer];
    [_observers removeAllObjects];
    for (GCMouse* mouse in GCMouse.mice) {
        mouse.mouseInput.mouseMovedHandler = nil;
        mouse.mouseInput.leftButton.pressedChangedHandler = nil;
        mouse.mouseInput.rightButton.pressedChangedHandler = nil;
        mouse.mouseInput.middleButton.pressedChangedHandler = nil;
        mouse.mouseInput.scroll.valueChangedHandler = nil;
    }
    [_keyView removeFromSuperview];
    [_hover.view removeGestureRecognizer:_hover];
    _hover = nil;
}

- (std::string)option:(const char*)section key:(const char*)key fallback:(const char*)fallback {
    NSString* directory = [_host macGameDirectory];
    NSString* stored = game_option(directory, section, key);
    if (stored.length) return stored.UTF8String;
    std::string value;
    if (directory && gp::gothic_ini_value(directory.UTF8String, section, key, value) && !value.empty()) return value;
    return fallback;
}

- (void)reloadOptions {
    [self loadBindings];
}

- (void)loadBindings {
    _codes.clear();
    for (size_t i = 0; i < kBindings.size(); ++i) {
        std::string value = [self option:"KEYS" key:kBindings[i].name fallback:""];
        if (value.empty()) value = [self option:"KEYSDEFAULT0" key:kBindings[i].name fallback:kBindings[i].fallback];
        for (uint16_t code : parse_codes(value)) _codes[code].push_back(PcKey(i));
    }
    _gothic1Controls = std::atoi([self option:"GAME" key:"useGothic1Controls" fallback:"1"].c_str()) != 0;
    _mouseEnabled = std::atoi([self option:"GAME" key:"enableMouse" fallback:"1"].c_str()) != 0;
    _invertLook = std::atoi([self option:"GAME" key:"camLookaroundInverse" fallback:"0"].c_str()) != 0;
    _sensitivity = float(std::atof([self option:"GAME" key:"mouseSensitivity" fallback:"0.5"].c_str()));
    _rotationScale = float(std::atof([self option:"ENGINE" key:"zMouseRotationScale" fallback:"2.0"].c_str()));
    _potionKeys = std::atoi([self option:"GAME" key:"usePotionKeys" fallback:"0"].c_str()) != 0;
    _enhanced = [NSUserDefaults.standardUserDefaults boolForKey:@"enhanced_controls"];
}

- (void)attachMouse:(GCMouse*)mouse {
    GCMouseInput* input = mouse.mouseInput;
    if (!input) return;
    __weak MacInput* weakSelf = self;
    input.mouseMovedHandler = ^(GCMouseInput* source, float deltaX, float deltaY) {
        [weakSelf mouseMovedX:deltaX y:deltaY];
    };
    input.leftButton.pressedChangedHandler = ^(GCControllerButtonInput* button, float value, BOOL pressed) {
        [weakSelf mouseButton:kMouseLeft down:pressed];
    };
    input.rightButton.pressedChangedHandler = ^(GCControllerButtonInput* button, float value, BOOL pressed) {
        [weakSelf mouseButton:kMouseRight down:pressed];
    };
    input.middleButton.pressedChangedHandler = ^(GCControllerButtonInput* button, float value, BOOL pressed) {
        [weakSelf mouseButton:kMouseMiddle down:pressed];
    };
    input.scroll.valueChangedHandler = ^(GCControllerDirectionPad* pad, float x, float y) {
        [weakSelf wheel:y];
    };
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer*)gestureRecognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer*)otherGestureRecognizer {
    return YES;
}

- (void)hovered:(UIHoverGestureRecognizer*)hover {
    const UIGestureRecognizerState state = hover.state;
    _pointerInside = state == UIGestureRecognizerStateBegan || state == UIGestureRecognizerStateChanged;
}

- (BOOL)mouseOverGame {
    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive) return NO;
    UIView* view = _view;
    if (!view.window.isKeyWindow) return NO;
    return _pointerInside;
}

- (BOOL)playing {
    WorldRenderer* renderer = [_host macRenderer];
    GameUiView* ui = [_host macGameUi];
    if (!renderer || !renderer.heroMode) return NO;
    return !ui.screenOpen && !ui.dialogueOpen;
}

- (BOOL)held:(PcKey)key {
    return _held[size_t(key)] > 0;
}

- (BOOL)windowActive {
    if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive) return NO;
    UIView* view = _view;
    return view.window.isKeyWindow;
}

- (void)capture:(BOOL)on {
    if (on == _captured) return;
    _captured = on;
    CGAssociateMouseAndMouseCursorPosition(on ? 0 : 1);
    if (on) {
        CGDisplayHideCursor(kCGDirectMainDisplay);
    } else {
        CGDisplayShowCursor(kCGDirectMainDisplay);
    }
    [_host macGameUi].userInteractionEnabled = !on;
    [_host macPointerLockChanged];
}

- (void)updateCapture {
    const BOOL menu = [_host macGameUi].menuOpen;
    const BOOL active = [self windowActive];
    if (_captured && (menu || !active)) [self capture:NO];
    if (!_captured && _menuWasOpen && !menu && active) [self capture:YES];
    _menuWasOpen = menu;
}

- (void)mouseMovedX:(float)x y:(float)y {
    if (!_mouseEnabled || ![self playing] || !_captured || ![self mouseOverGame]) return;
    const float scale = kMouseLookScale * _sensitivity / 0.5f;
    const float vertical = _invertLook ? y : -y;
    WorldRenderer* renderer = [_host macRenderer];
    if (_enhanced) {
        [renderer addLookDelta:simd_make_float2(x * scale, vertical * scale)];
    } else {
        const float units = std::clamp(x * scale * _rotationScale, -kMouseTurnClamp, kMouseTurnClamp) * kMouseTurnUnit;
        renderer.mouseTurn += units * kPlayerTurnSpeed / kReferenceFrameRate;
        [renderer addLookDelta:simd_make_float2(0, vertical * scale)];
    }
    _lastMouse = CACurrentMediaTime();
}

- (void)mouseButton:(uint16_t)code down:(BOOL)down {
    if (down && ![self mouseOverGame]) return;
    GameUiView* ui = [_host macGameUi];
    const size_t button = size_t(code - kMouseLeft);
    if (!down && button < _swallowed.size() && _swallowed[button]) {
        _swallowed[button] = NO;
        return;
    }
    if (down && !_captured && !ui.menuOpen) {
        [self capture:YES];
        if (button < _swallowed.size()) _swallowed[button] = YES;
        return;
    }
    if (down && code == kMouseRight && ui.screenOpen) {
        [ui macScreenKey:GameUiMacKeyInventory];
        return;
    }
    if (down && GameVideo.shared.playing) return;
    if (down && ui.chapterOpen) {
        if (code == kMouseLeft) [ui closeChapter];
        return;
    }
    if (down && code == kMouseRight && [self talking] && [ui macDialogueCancel]) return;
    if (!_mouseEnabled || !_captured) {
        if (!down) [self code:code down:NO];
        return;
    }
    [self code:code down:down];
}

- (BOOL)code:(uint16_t)code is:(PcKey)key {
    const auto it = _codes.find(code);
    if (it == _codes.end()) return NO;
    for (PcKey bound : it->second) {
        if (bound == key) return YES;
    }
    return NO;
}

- (BOOL)talking {
    WorldRenderer* renderer = [_host macRenderer];
    return renderer.heroMode && [_host macGameUi].dialogueOpen && ![_host macGameUi].screenOpen;
}

- (void)wheel:(float)y {
    if (y == 0.0f || ![self mouseOverGame]) return;
    GameUiView* ui = [_host macGameUi];
    if (ui.screenOpen) {
        [ui macScreenKey:y > 0 ? GameUiMacKeyUp : GameUiMacKeyDown];
        return;
    }
    if (![self talking]) return;
    [[_host macGameUi] macDialogueStep:y > 0 ? -1 : 1];
}

- (BOOL)dialogueCode:(uint16_t)code {
    GameUiView* ui = [_host macGameUi];
    if (code == kDikEnter || code == kDikPadEnter) {
        [ui macDialogueConfirm];
        return YES;
    }
    const auto it = _codes.find(code);
    if (it != _codes.end()) {
        BOOL bound = NO;
        for (PcKey key : it->second) {
            if (key == PcKey::Up) [ui macDialogueStep:-1];
            if (key == PcKey::Down) [ui macDialogueStep:1];
            if (key == PcKey::Action) [ui macDialogueConfirm];
            if (key == PcKey::Up || key == PcKey::Down || key == PcKey::Action || key == PcKey::Inventory ||
                key == PcKey::Weapon) {
                bound = YES;
            }
        }
        if (bound) return YES;
    }
    if (code >= kDikDigit1 && code <= kDikDigit0) {
        [ui macDialogueSelect:code == kDikDigit0 ? 0 : NSInteger(code - kDikDigit1 + 1)];
        return YES;
    }
    return code < 0x200;
}

- (BOOL)screenCode:(uint16_t)code {
    GameUiView* ui = [_host macGameUi];
    if (code == kDikEnter || code == kDikPadEnter) return [ui macScreenKey:GameUiMacKeyConfirm];
    const auto it = _codes.find(code);
    if (it == _codes.end()) return NO;
    BOOL handled = NO;
    for (PcKey key : it->second) {
        switch (key) {
            case PcKey::Up: handled = [ui macScreenKey:GameUiMacKeyUp] || handled; break;
            case PcKey::Down: handled = [ui macScreenKey:GameUiMacKeyDown] || handled; break;
            case PcKey::Left: handled = [ui macScreenKey:GameUiMacKeyLeft] || handled; break;
            case PcKey::Right: handled = [ui macScreenKey:GameUiMacKeyRight] || handled; break;
            case PcKey::Action:
                handled = [ui macScreenKey:[self held:PcKey::SMove] ? GameUiMacKeyConfirmStack : GameUiMacKeyConfirm] ||
                          handled;
                break;
            case PcKey::Inventory: handled = [ui macScreenKey:GameUiMacKeyInventory] || handled; break;
            default: break;
        }
    }
    return handled;
}

- (void)optionsChanged {
    [self releaseAll];
    [self loadBindings];
    _sightApplied = NO;
    NSString* model = game_option([_host macGameDirectory], "PERFORMANCE", "modelDetail");
    if (model.length) [[_host macRenderer] setModelDetail:model.floatValue];
    [GameAudio.shared refreshMusicEnabled];
}

- (BOOL)code:(uint16_t)code down:(BOOL)down {
    if (code == 0) return NO;
    [_host macScriptKey:code down:down];
    if (down && GameVideo.shared.playing) {
        if (code == kDikEscape) [GameVideo.shared skip];
        if (code == kDikSpace) [GameVideo.shared togglePause];
        return YES;
    }
    if (down && [[_host macGameUi] macMenuCode:code]) return YES;
    if (down && [_host macGameUi].chapterOpen) {
        if (code == kDikEscape || code == kMouseLeft || [self code:code is:PcKey::End]) [[_host macGameUi] closeChapter];
        return YES;
    }
    if (down && [self talking] && code < 0x200 && [_host macScriptDialogueKey:code]) return YES;
    if (down && code == kDikEscape) return [self escape];
    if (down && [self talking]) return [self dialogueCode:code];
    if (down && [_host macGameUi].screenOpen && code >= kDikDigit1 + 3 && code <= kDikDigit0 &&
        [[_host macGameUi] macSpellDigit:NSInteger(code - kDikDigit1 - 3)]) {
        return YES;
    }
    if (down && [_host macGameUi].screenOpen && [self screenCode:code]) return YES;
    if (down && [self playing]) {
        if (code >= kDikDigit1 && code <= kDikDigit0) {
            [self digit:code];
            return YES;
        }
        if (code >= kDikF1 && code <= kDikF4) {
            [self sightPreset:size_t(code - kDikF1)];
            return YES;
        }
    }
    const auto it = _codes.find(code);
    if (it == _codes.end()) return code < 0x200;
    for (PcKey key : it->second) {
        int& count = _held[size_t(key)];
        if (down) {
            ++count;
            if (count == 1) [self pressed:key];
        } else if (count > 0) {
            --count;
            if (count == 0) [self released:key];
        }
    }
    return YES;
}

- (BOOL)escape {
    GameUiView* ui = [_host macGameUi];
    if (ui.screenOpen) {
        [ui macScreenKey:GameUiMacKeyBack];
        return YES;
    }
    if (ui.dialogueOpen) {
        [ui macDialogueCancel];
        return YES;
    }
    if (![_host macRenderer].heroMode) return YES;
    [_host controlPressed:ControlButtonMenu];
    return YES;
}

- (void)digit:(uint16_t)code {
    if (code == kDikDigit1) {
        [_host controlPressed:ControlButtonWeaponMelee];
    } else if (code == kDikDigit1 + 1) {
        [_host controlPressed:ControlButtonWeaponRanged];
    } else if (code == kDikDigit3) {
        WorldRenderer* renderer = [_host macRenderer];
        if (!renderer.heroArmed) renderer.heroDrawMagic = YES;
    } else if (code >= kDikDigit4) {
        [_host macSpellKey:NSInteger(code - kDikDigit4 + 1)];
    }
}

- (void)sightPreset:(size_t)index {
    float value = float(std::atof([self option:"GAME" key:kSightKeys[index] fallback:kSightDefaults[index]].c_str()));
    value = std::clamp(value, kSightMin, kSightMax);
    const int sight = std::clamp(int(std::lround(value * 100.0f)) / 20 - 1, 0, kSightValueMax);
    set_game_option([_host macGameDirectory], "PERFORMANCE", "sightValue", [NSString stringWithFormat:@"%d", sight]);
    [[_host macRenderer] setSightValue:sight];
}

- (void)toggleScreen:(ControlButton)button open:(BOOL)open {
    GameUiView* ui = [_host macGameUi];
    if (ui.screenOpen) {
        if (open) [ui closeScreen];
        return;
    }
    if (![self playing]) return;
    [_host controlPressed:button];
}

- (BOOL)armedForFight {
    WorldRenderer* renderer = [_host macRenderer];
    return renderer.heroArmed && !renderer.heroMagic;
}

- (void)pad:(ControlButton)button key:(PcKey)key {
    if ([_host macLockpickPressed:button]) return;
    _padHeld[int(key)] = button;
    [_host controlPressed:button];
}

- (void)pressed:(PcKey)key {
    GameUiView* ui = [_host macGameUi];
    switch (key) {
        case PcKey::Inventory: [self toggleScreen:ControlButtonInventory open:ui.inventoryOpen]; return;
        case PcKey::ShowStatus: [self toggleScreen:ControlButtonStatus open:YES]; return;
        case PcKey::ShowLog: [self toggleScreen:ControlButtonLog open:YES]; return;
        case PcKey::ShowMap: [self toggleScreen:ControlButtonMap open:YES]; return;
        case PcKey::End: return;
        default: break;
    }
    if (![self playing]) return;
    WorldRenderer* renderer = [_host macRenderer];
    switch (key) {
        case PcKey::Action:
            if (_gothic1Controls && [self armedForFight]) {
                _stance = YES;
                renderer.targetHold = YES;
            } else {
                _actionSent = YES;
                [_host controlPressed:ControlButtonAction];
            }
            return;
        case PcKey::Up:
            if (_stance) [self pad:ControlButtonPadForward key:key];
            else if ([_host macLockpickPressed:ControlButtonPadForward]) _padHeld[int(key)] = ControlButtonPadForward;
            return;
        case PcKey::Down:
            if (_stance) [self pad:ControlButtonPadBack key:key];
            else if ([_host macLockpickPressed:ControlButtonPadBack]) _padHeld[int(key)] = ControlButtonPadBack;
            return;
        case PcKey::Left:
            if (_stance) [self pad:ControlButtonPadLeft key:key];
            else if ([_host macLockpickPressed:ControlButtonPadLeft]) _padHeld[int(key)] = ControlButtonPadLeft;
            return;
        case PcKey::Right:
            if (_stance) [self pad:ControlButtonPadRight key:key];
            else if ([_host macLockpickPressed:ControlButtonPadRight]) _padHeld[int(key)] = ControlButtonPadRight;
            return;
        case PcKey::ActionLeft:
            if (!_gothic1Controls && [self armedForFight]) [self pad:ControlButtonPadLeft key:key];
            return;
        case PcKey::ActionRight:
            if (!_gothic1Controls && [self armedForFight]) [self pad:ControlButtonPadRight key:key];
            return;
        case PcKey::Parade:
            if ([self armedForFight]) [self pad:ControlButtonPadBack key:key];
            return;
        case PcKey::SMove: [_host controlPressed:ControlButtonJump]; return;
        case PcKey::Weapon: [_host controlPressed:ControlButtonWeapon]; return;
        case PcKey::Sneak: [_host controlPressed:ControlButtonSneak]; return;
        case PcKey::LockTarget: [_host controlPressed:ControlButtonTarget]; return;
        case PcKey::Look: renderer.lookKey = YES; return;
        case PcKey::LookFP: [renderer toggleFirstPerson]; return;
        case PcKey::Heal:
            if (_potionKeys) [_host macPlayerHotkey:@"PLAYER_HOTKEY_LAME_HEAL"];
            return;
        case PcKey::Potion:
            if (_potionKeys) [_host macPlayerHotkey:@"PLAYER_HOTKEY_LAME_POTION"];
            return;
        default: return;
    }
}

- (void)released:(PcKey)key {
    const auto pad = _padHeld.find(int(key));
    if (pad != _padHeld.end()) {
        const ControlButton button = pad->second;
        _padHeld.erase(pad);
        [_host controlReleased:button];
        return;
    }
    switch (key) {
        case PcKey::Action:
            if (_stance) {
                _stance = NO;
                [_host macRenderer].targetHold = NO;
            }
            if (_actionSent) {
                _actionSent = NO;
                [_host controlReleased:ControlButtonAction];
            }
            return;
        case PcKey::SMove: [_host controlReleased:ControlButtonJump]; return;
        case PcKey::Weapon: [_host controlReleased:ControlButtonWeapon]; return;
        case PcKey::Look: [_host macRenderer].lookKey = NO; return;
        default: return;
    }
}

- (void)releaseAll {
    for (size_t i = 0; i < _held.size(); ++i) {
        if (_held[i] > 0) {
            _held[i] = 0;
            [self released:PcKey(i)];
        }
    }
}

- (BOOL)wantsPointerLock {
    return _captured;
}

- (void)tick:(CADisplayLink*)link {
    WorldRenderer* renderer = [_host macRenderer];
    if (!renderer) return;
    if (!_keyView.isFirstResponder && _keyView.window) [_keyView becomeFirstResponder];
    [self updateCapture];
    const BOOL playing = [self playing];
    if (playing != _lockWanted) {
        _lockWanted = playing;
        if (!playing) [self releaseAll];
    }
    if (_stance && ![self armedForFight]) {
        _stance = NO;
        renderer.targetHold = NO;
    }
    renderer.lookActive = playing && CACurrentMediaTime() - _lastMouse < kMouseLookHold;
    if (playing && !_sightApplied) {
        _sightApplied = YES;
        NSString* sight = game_option([_host macGameDirectory], "PERFORMANCE", "sightValue");
        if (sight.length) [renderer setSightValue:sight.integerValue];
    }
    if (!playing) {
        if (_moving) {
            renderer.moveInput = simd_make_float2(0, 0);
            renderer.keyTurn = 0;
            _moving = NO;
        }
        return;
    }
    const BOOL looking = renderer.lookKey && renderer.heroStanding;
    if (looking) {
        float x = 0.5f;
        float y = 0.5f;
        if ([self held:PcKey::Left]) x = 0.0f;
        if ([self held:PcKey::Right]) x = 1.0f;
        if ([self held:PcKey::Down]) y = 1.0f;
        if ([self held:PcKey::Up]) y = 0.0f;
        renderer.headLook = simd_make_float2(x, y);
    }
    const BOOL fighting = _stance || looking;
    const float forward = fighting ? 0.0f : float([self held:PcKey::Up]) - float([self held:PcKey::Down]);
    float side = fighting ? 0.0f : float([self held:PcKey::StrafeRight]) - float([self held:PcKey::StrafeLeft]);
    float turn = fighting ? 0.0f : float([self held:PcKey::Right]) - float([self held:PcKey::Left]);
    if (_enhanced) {
        side = std::clamp(side + turn, -1.0f, 1.0f);
        turn = 0.0f;
    }
    simd_float2 stick = simd_make_float2(side, -forward);
    if (simd_length(stick) > 1.0f) stick = simd_normalize(stick);
    if ([self held:PcKey::Slow]) stick *= kWalkStick;
    renderer.moveInput = stick;
    renderer.keyTurn = turn;
    _moving = simd_length(stick) > 0.0f || turn != 0.0f;
}

@end
