#import "Controls.h"
#import "IconPack.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr CGFloat kStickRing = 70;
constexpr CGFloat kStickKnob = 26;
constexpr CGFloat kActionShare = 0.17;
constexpr CGFloat kJumpShare = 0.11;
constexpr CGFloat kWeaponShare = 0.079;
constexpr CGFloat kMenuShare = 0.062;
constexpr CGFloat kMenuGlyphShare = 0.0465;
constexpr CGFloat kMenuButtonShare = 0.1023;
constexpr CGFloat kMenuStepShare = 0.1014;
constexpr CGFloat kMenuEdgeShare = 0.0465;
constexpr CGFloat kMenuRowShare = 0.06;
constexpr CGFloat kHudSpriteScale = 3;
constexpr CGFloat kQuickShare = 0.075;
constexpr CGFloat kPadShare = 0.088;
constexpr CGFloat kPadReach = 0.175;
constexpr CGFloat kQuickGap = 8;
constexpr CGFloat kTargetIdleAlpha = 0x66 / 255.0;
constexpr CGFloat kHudFadeRate = 10.0;
constexpr CGFloat kWeaponRingScale = 358.0 / 230.0;
constexpr CGFloat kActionIconPart = 639.0 / 691.0;
constexpr CGFloat kJumpIconPart = 434.0 / 486.0;
constexpr CGFloat kDiscIconPart = 230.0 / 358.0;

void stroke_glyph(CGContextRef ctx, ControlButton button, CGFloat size) {
    const CGFloat c = size * 0.5;
    const CGFloat k = size * 0.22;
    switch (button) {
        case ControlButtonAction:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.45, c - k * 0.45, k * 0.9, k * 0.9));
            CGContextStrokePath(ctx);
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k, c - k, k * 2, k * 2));
            break;
        case ControlButtonJump:
            CGContextMoveToPoint(ctx, c, c + k);
            CGContextAddLineToPoint(ctx, c, c - k);
            CGContextMoveToPoint(ctx, c - k * 0.7, c - k * 0.3);
            CGContextAddLineToPoint(ctx, c, c - k);
            CGContextAddLineToPoint(ctx, c + k * 0.7, c - k * 0.3);
            break;
        case ControlButtonSneak:
            CGContextMoveToPoint(ctx, c - k, c - k * 0.5);
            CGContextAddLineToPoint(ctx, c, c + k * 0.4);
            CGContextAddLineToPoint(ctx, c + k, c - k * 0.5);
            break;
        case ControlButtonWeaponMelee:
            CGContextMoveToPoint(ctx, c - k * 0.8, c + k * 0.8);
            CGContextAddLineToPoint(ctx, c + k * 0.8, c - k * 0.8);
            CGContextMoveToPoint(ctx, c - k * 0.1, c + k * 0.1);
            CGContextAddLineToPoint(ctx, c - k * 0.8, c - k * 0.2);
            break;
        case ControlButtonTarget:
            CGContextMoveToPoint(ctx, c - k, c - k * 0.7);
            CGContextAddLineToPoint(ctx, c - k * 0.45, c);
            CGContextAddLineToPoint(ctx, c - k, c + k * 0.7);
            CGContextMoveToPoint(ctx, c + k, c - k * 0.7);
            CGContextAddLineToPoint(ctx, c + k * 0.45, c);
            CGContextAddLineToPoint(ctx, c + k, c + k * 0.7);
            break;
        case ControlButtonWeaponRanged:
            CGContextAddArc(ctx, c + k * 0.4, c, k, M_PI * 0.6, M_PI * 1.4, 0);
            CGContextMoveToPoint(ctx, c + k * 0.4 + k * std::cos(M_PI * 0.6), c + k * std::sin(M_PI * 0.6));
            CGContextAddLineToPoint(ctx, c + k * 0.4 + k * std::cos(M_PI * 1.4), c + k * std::sin(M_PI * 1.4));
            break;
        case ControlButtonStatus:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.4, c - k, k * 0.8, k * 0.8));
            CGContextStrokePath(ctx);
            CGContextMoveToPoint(ctx, c - k * 0.8, c + k);
            CGContextAddCurveToPoint(ctx, c - k * 0.8, c - k * 0.2, c + k * 0.8, c - k * 0.2, c + k * 0.8, c + k);
            break;
        case ControlButtonLog:
            CGContextMoveToPoint(ctx, c - k * 0.9, c - k * 0.8);
            CGContextAddLineToPoint(ctx, c - k * 0.9, c + k * 0.8);
            CGContextAddLineToPoint(ctx, c + k * 0.9, c + k * 0.8);
            CGContextAddLineToPoint(ctx, c + k * 0.9, c - k * 0.8);
            CGContextAddLineToPoint(ctx, c - k * 0.9, c - k * 0.8);
            CGContextMoveToPoint(ctx, c, c - k * 0.8);
            CGContextAddLineToPoint(ctx, c, c + k * 0.8);
            break;
        case ControlButtonMap:
            CGContextMoveToPoint(ctx, c - k, c - k * 0.7);
            CGContextAddLineToPoint(ctx, c - k * 0.35, c - k);
            CGContextAddLineToPoint(ctx, c + k * 0.35, c - k * 0.7);
            CGContextAddLineToPoint(ctx, c + k, c - k);
            CGContextAddLineToPoint(ctx, c + k, c + k * 0.7);
            CGContextAddLineToPoint(ctx, c + k * 0.35, c + k);
            CGContextAddLineToPoint(ctx, c - k * 0.35, c + k * 0.7);
            CGContextAddLineToPoint(ctx, c - k, c + k);
            CGContextClosePath(ctx);
            break;
        case ControlButtonInventory:
            CGContextMoveToPoint(ctx, c - k * 0.9, c - k * 0.4);
            CGContextAddLineToPoint(ctx, c - k * 0.7, c + k * 0.9);
            CGContextAddLineToPoint(ctx, c + k * 0.7, c + k * 0.9);
            CGContextAddLineToPoint(ctx, c + k * 0.9, c - k * 0.4);
            CGContextAddLineToPoint(ctx, c - k * 0.9, c - k * 0.4);
            CGContextMoveToPoint(ctx, c - k * 0.35, c - k * 0.4);
            CGContextAddArc(ctx, c, c - k * 0.4, k * 0.35, M_PI, 0, 1);
            break;
        default:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.5, c - k * 0.5, k, k));
            break;
    }
}

void stroke_role(CGContextRef ctx, ControlJumpRole role, CGFloat size) {
    const CGFloat c = size * 0.5;
    const CGFloat k = size * 0.22;
    const CGFloat wave = role == ControlJumpRoleDive ? c - k * 0.9 : c + k * 0.9;
    CGContextMoveToPoint(ctx, c - k, wave);
    CGContextAddCurveToPoint(ctx, c - k * 0.5, wave - k * 0.3, c - k * 0.5, wave + k * 0.3, c, wave);
    CGContextAddCurveToPoint(ctx, c + k * 0.5, wave - k * 0.3, c + k * 0.5, wave + k * 0.3, c + k, wave);
    const CGFloat from = role == ControlJumpRoleDive ? c - k * 0.4 : c + k * 0.4;
    const CGFloat to = role == ControlJumpRoleDive ? c + k : c - k;
    const CGFloat back = role == ControlJumpRoleDive ? -k * 0.5 : k * 0.5;
    CGContextMoveToPoint(ctx, c, from);
    CGContextAddLineToPoint(ctx, c, to);
    CGContextMoveToPoint(ctx, c - k * 0.5, to + back);
    CGContextAddLineToPoint(ctx, c, to);
    CGContextAddLineToPoint(ctx, c + k * 0.5, to + back);
}

NSString* role_icon_name(ControlJumpRole role) {
    switch (role) {
        case ControlJumpRoleDive: return @"dive";
        case ControlJumpRoleSurface: return @"surface";
        default: return @"jump";
    }
}

NSString* icon_name(ControlButton button, ControlPad pad) {
    switch (button) {
        case ControlButtonAction: return @"action";
        case ControlButtonJump: return @"jump";
        case ControlButtonSneak: return @"sneak";
        case ControlButtonWeaponMelee: return @"sword";
        case ControlButtonWeaponRanged: return @"bow";
        case ControlButtonTarget: return @"focus";
        case ControlButtonInterrupt: return @"break-magic";
        case ControlButtonMap: return @"hud-map";
        case ControlButtonWeapon: return @"weapon-ring";
        case ControlButtonInventory: return @"hud-inventory";
        case ControlButtonLog: return @"hud-journal";
        case ControlButtonStatus: return @"hud-status";
        case ControlButtonMenu: return @"hud-menu";
        case ControlButtonPadForward:
            return pad == ControlPadFight ? @"fight-forward" : pad == ControlPadRanged ? @"shoot" : nil;
        case ControlButtonPadBack:
            return pad == ControlPadFight ? @"fight-block" : pad == ControlPadRanged ? nil : @"lockpick-stop";
        case ControlButtonPadLeft:
            return pad == ControlPadFight ? @"fight-left" : pad == ControlPadRanged ? @"target-left" : @"lockpick-left";
        case ControlButtonPadRight:
            return pad == ControlPadFight ? @"fight-right" : pad == ControlPadRanged ? @"target-right" : @"lockpick-right";
        default: return nil;
    }
}

UIImage* icon_image(NSString* name, CGFloat size) {
    UIImage* source = gp_pack_icon(name);
    if (!source) return nil;
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        (void)context;
        [source drawInRect:CGRectMake(0, 0, size, size)];
    }];
}

NSString* back_name(ControlButton button) {
    switch (button) {
        case ControlButtonAction: return @"hud-back-action";
        case ControlButtonJump: return @"hud-back-jump";
        case ControlButtonSneak: return @"hud-back-sneak";
        case ControlButtonWeapon:
        case ControlButtonInterrupt: return @"hud-back-weapon";
        case ControlButtonWeaponMelee:
        case ControlButtonWeaponRanged: return @"hud-back-slot";
        default: return nil;
    }
}

CGFloat icon_part(ControlButton button, ControlJumpRole role) {
    switch (button) {
        case ControlButtonAction: return kActionIconPart;
        case ControlButtonJump: return role == ControlJumpRoleJump ? kJumpIconPart : 1.0;
        case ControlButtonWeapon:
        case ControlButtonInterrupt:
        case ControlButtonWeaponMelee:
        case ControlButtonWeaponRanged: return kDiscIconPart;
        default: return 1.0;
    }
}

UIImage* backed_image(ControlButton button, UIImage* content, CGFloat size, ControlJumpRole role) {
    UIImage* back = gp_pack_icon(back_name(button));
    if (!back || !content) return nil;
    const CGFloat part = size * icon_part(button, role);
    const CGSize source = content.size;
    const CGFloat fit = source.width > 0 && source.height > 0 ? std::min(part / source.width, part / source.height) : 0;
    const CGSize drawn = CGSizeMake(source.width * fit, source.height * fit);
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        (void)context;
        [back drawInRect:CGRectMake(0, 0, size, size)];
        [content drawInRect:CGRectMake((size - drawn.width) * 0.5, (size - drawn.height) * 0.5, drawn.width, drawn.height)];
    }];
}

UIImage* control_image(ControlButton button, NSString* name, CGFloat size,
                       ControlJumpRole role = ControlJumpRoleJump) {
    UIImage* backed = back_name(button) ? backed_image(button, gp_pack_icon(name), size, role) : nil;
    return backed ?: icon_image(name, size);
}

UIImage* hud_sprite(NSString* name) {
    static NSMutableDictionary<NSString*, id>* cache = [NSMutableDictionary dictionary];
    if (name.length == 0) return nil;
    if (id cached = cache[name]) return cached == NSNull.null ? nil : cached;
    UIImage* sprite = nil;
    if (NSString* file = gp_ui_art_file(name)) {
        UIImage* image = [UIImage imageWithContentsOfFile:file];
        if (image.CGImage) {
            sprite = [UIImage imageWithCGImage:image.CGImage scale:kHudSpriteScale orientation:UIImageOrientationUp];
        }
    }
    cache[name] = sprite ?: NSNull.null;
    return sprite;
}

UIImage* disc_image(UIImage* content, CGFloat size) {
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        CGContextRef ctx = context.CGContext;
        const CGFloat c = size * 0.5;
        const CGFloat r = size * 0.5 - 1.5;
        CGContextSetLineWidth(ctx, 1.5);
        CGContextSetStrokeColorWithColor(ctx, [UIColor colorWithWhite:1 alpha:0.55].CGColor);
        CGContextSetFillColorWithColor(ctx, [UIColor colorWithWhite:0.06 alpha:0.5].CGColor);
        CGContextAddEllipseInRect(ctx, CGRectMake(c - r, c - r, r * 2, r * 2));
        CGContextDrawPath(ctx, kCGPathFillStroke);
        const CGFloat inset = size * 0.16;
        [content drawInRect:CGRectMake(inset, inset, size - inset * 2, size - inset * 2)];
    }];
}

UIImage* ring_image(CGFloat size) {
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        CGContextRef ctx = context.CGContext;
        const CGFloat r = size * 0.5 - 2;
        CGContextSetLineWidth(ctx, 2.5);
        CGContextSetStrokeColorWithColor(ctx, [UIColor colorWithRed:0.83 green:0.71 blue:0.58 alpha:0.8].CGColor);
        CGContextAddEllipseInRect(ctx, CGRectMake(size * 0.5 - r, size * 0.5 - r, r * 2, r * 2));
        CGContextStrokePath(ctx);
    }];
}

UIImage* glyph_image(ControlButton button, CGFloat size, ControlJumpRole role = ControlJumpRoleJump) {
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        CGContextRef ctx = context.CGContext;
        const CGFloat c = size * 0.5;
        const CGFloat r = size * 0.5 - 2;
        CGContextSetLineWidth(ctx, 2);
        CGContextSetStrokeColorWithColor(ctx, [UIColor colorWithWhite:1 alpha:0.75].CGColor);
        CGContextSetFillColorWithColor(ctx, [UIColor colorWithWhite:0.08 alpha:0.45].CGColor);
        CGContextAddEllipseInRect(ctx, CGRectMake(c - r, c - r, r * 2, r * 2));
        CGContextDrawPath(ctx, kCGPathFillStroke);
        CGContextSetLineWidth(ctx, size * 0.07);
        CGContextSetLineCap(ctx, kCGLineCapRound);
        CGContextSetLineJoin(ctx, kCGLineJoinRound);
        if (button == ControlButtonJump && role != ControlJumpRoleJump) {
            stroke_role(ctx, role, size);
        } else {
            stroke_glyph(ctx, button, size);
        }
        CGContextStrokePath(ctx);
    }];
}

}

@implementation ControlsView {
    CAShapeLayer* _ring;
    CAShapeLayer* _knob;
    NSMutableDictionary<NSNumber*, UIButton*>* _buttons;
    BOOL _focusActive;
    BOOL _sneakActive;
    BOOL _targetLocked;
    NSInteger _weaponSlot;
    BOOL _mapAvailable;
    ControlPad _pad;
    BOOL _sneakAvailable;
    BOOL _padAvailable;
    BOOL _padPinned;
    BOOL _rangedAvailable;
    BOOL _interruptAvailable;
    BOOL _monster;
    BOOL _meleeArmed;
    UIImage* _meleeIcon;
    UIImage* _rangedIcon;
    NSString* _actionIcon;
    CADisplayLink* _fadeLink;
    NSMutableDictionary<NSNumber*, NSNumber*>* _fadeTargets;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    self.backgroundColor = UIColor.clearColor;
    self.userInteractionEnabled = YES;
    _ring = [CAShapeLayer layer];
    _ring.fillColor = [UIColor colorWithWhite:1 alpha:0.06].CGColor;
    _ring.strokeColor = [UIColor colorWithWhite:1 alpha:0.35].CGColor;
    _ring.lineWidth = 2;
    _ring.hidden = YES;
    [self.layer addSublayer:_ring];
    _knob = [CAShapeLayer layer];
    _knob.fillColor = [UIColor colorWithWhite:1 alpha:0.22].CGColor;
    _knob.strokeColor = [UIColor colorWithWhite:1 alpha:0.5].CGColor;
    _knob.lineWidth = 2;
    _knob.hidden = YES;
    [self.layer addSublayer:_knob];
    _buttons = [NSMutableDictionary dictionary];
    for (NSNumber* key in @[ @(ControlButtonAction), @(ControlButtonJump), @(ControlButtonSneak),
                             @(ControlButtonWeaponMelee), @(ControlButtonWeaponRanged), @(ControlButtonTarget),
                             @(ControlButtonLog), @(ControlButtonInventory), @(ControlButtonMenu), @(ControlButtonQuick1),
                             @(ControlButtonQuick2), @(ControlButtonQuick3), @(ControlButtonQuick4),
                             @(ControlButtonQuick5), @(ControlButtonPadForward), @(ControlButtonPadBack),
                             @(ControlButtonPadLeft), @(ControlButtonPadRight), @(ControlButtonInterrupt),
                             @(ControlButtonWeapon), @(ControlButtonMap) ]) {
        const ControlButton button = static_cast<ControlButton>(key.integerValue);
        const CGFloat size = [self sizeOf:button];
        UIButton* view = [UIButton buttonWithType:UIButtonTypeCustom];
        UIImage* icon = control_image(button, icon_name(button, _pad), size);
        [view setImage:icon ?: glyph_image(button, size) forState:UIControlStateNormal];
        view.hidden = [self isPad:button] || button == ControlButtonSneak || button == ControlButtonWeaponRanged ||
                      button == ControlButtonInterrupt || button == ControlButtonMap;
        if (button == ControlButtonWeapon) [view setImage:icon ?: ring_image(size) forState:UIControlStateNormal];
        view.frame = CGRectMake(0, 0, size, size);
        view.tag = button;
        view.alpha = button == ControlButtonAction ? kTargetIdleAlpha : 0.85f;
        [view addTarget:self action:@selector(buttonDown:) forControlEvents:UIControlEventTouchDown];
        [view addTarget:self
                      action:@selector(buttonUp:)
            forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
        [self addSubview:view];
        _buttons[key] = view;
    }
    return self;
}

- (BOOL)isPad:(ControlButton)button {
    return button == ControlButtonPadForward || button == ControlButtonPadBack || button == ControlButtonPadLeft ||
           button == ControlButtonPadRight;
}

- (CGFloat)sizeOf:(ControlButton)button {
    const CGFloat height = std::max(self.bounds.size.height, CGFloat(320));
    switch (button) {
        case ControlButtonAction: return std::round(height * kActionShare / kActionIconPart);
        case ControlButtonJump: return std::round(height * kJumpShare / kJumpIconPart);
        case ControlButtonPadForward:
        case ControlButtonPadBack:
        case ControlButtonPadLeft:
        case ControlButtonPadRight: return std::round(height * kPadShare);
        case ControlButtonSneak:
        case ControlButtonInterrupt:
        case ControlButtonWeaponMelee:
        case ControlButtonWeaponRanged:
        case ControlButtonWeapon: return std::round(height * kWeaponShare * kWeaponRingScale);
        case ControlButtonStatus:
        case ControlButtonLog:
        case ControlButtonMap:
        case ControlButtonMenu:
        case ControlButtonInventory: return std::round(height * kMenuShare);
        case ControlButtonQuick1:
        case ControlButtonQuick2:
        case ControlButtonQuick3:
        case ControlButtonQuick4:
        case ControlButtonQuick5: return std::round(height * kQuickShare);
        default: return std::round(height * kWeaponShare);
    }
}

- (void)fade:(ControlButton)button to:(CGFloat)alpha {
    UIButton* view = _buttons[@(button)];
    if (!view) return;
    if (std::fabs(view.alpha - alpha) < 1.0 / 255.0) {
        view.alpha = alpha;
        [_fadeTargets removeObjectForKey:@(button)];
        return;
    }
    if (!_fadeTargets) _fadeTargets = [NSMutableDictionary dictionary];
    _fadeTargets[@(button)] = @(alpha);
    if (_fadeLink) return;
    _fadeLink = [CADisplayLink displayLinkWithTarget:self selector:@selector(fadeTick:)];
    [_fadeLink addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)fadeTick:(CADisplayLink*)link {
    const CGFloat step = std::min<CGFloat>(1.0, kHudFadeRate * std::max<CFTimeInterval>(link.duration, 0.0));
    for (NSNumber* key in _fadeTargets.allKeys) {
        UIButton* view = _buttons[key];
        const CGFloat target = _fadeTargets[key].doubleValue;
        if (!view) {
            [_fadeTargets removeObjectForKey:key];
            continue;
        }
        const CGFloat alpha = view.alpha + (target - view.alpha) * step;
        if (std::fabs(target - alpha) < 1.0 / 255.0) {
            view.alpha = target;
            [_fadeTargets removeObjectForKey:key];
        } else {
            view.alpha = alpha;
        }
    }
    if (_fadeTargets.count > 0) return;
    [_fadeLink invalidate];
    _fadeLink = nil;
}

- (void)stopFade:(ControlButton)button {
    [_fadeTargets removeObjectForKey:@(button)];
}

- (void)buttonDown:(UIButton*)sender {
    [self stopFade:static_cast<ControlButton>(sender.tag)];
    sender.alpha = 1.0f;
    const ControlButton button = static_cast<ControlButton>(sender.tag);
    if (button == ControlButtonAction && _padPinned) {
        [self.delegate controlPressed:button];
        return;
    }
    if (button == ControlButtonAction) {
        [self.delegate controlPressed:button];
        [self showPad];
        return;
    }
    [self.delegate controlPressed:button];
}

- (void)buttonUp:(UIButton*)sender {
    const ControlButton button = static_cast<ControlButton>(sender.tag);
    if (button == ControlButtonAction) {
        [self fade:ControlButtonAction to:_focusActive ? 1.0 : kTargetIdleAlpha];
    } else if (button != ControlButtonTarget) {
        sender.alpha = button == ControlButtonSneak && _sneakActive ? 1.0f : 0.85f;
    }
    if (button == ControlButtonAction && _padPinned) {
        [self.delegate controlReleased:button];
        return;
    }
    if (button == ControlButtonAction) [self hidePad];
    [self.delegate controlReleased:button];
}

- (void)showPad {
    if (_padVisible || !_padAvailable || _monster) return;
    _padVisible = YES;
    [self hideStick];
    for (NSNumber* key in _buttons) {
        const ControlButton button = static_cast<ControlButton>(key.integerValue);
        if ([self isPad:button]) _buttons[key].hidden = icon_name(button, _pad) == nil;
    }
}

- (void)hidePad {
    if (!_padVisible) return;
    _padVisible = NO;
    for (NSNumber* key in _buttons) {
        if ([self isPad:static_cast<ControlButton>(key.integerValue)]) _buttons[key].hidden = YES;
    }
}

- (void)setActionPad:(ControlPad)pad {
    if (_pad == pad) return;
    _pad = pad;
    for (NSNumber* key in _buttons) {
        const ControlButton button = static_cast<ControlButton>(key.integerValue);
        if (![self isPad:button]) continue;
        const CGFloat size = [self sizeOf:button];
        NSString* name = icon_name(button, _pad);
        [_buttons[key] setImage:icon_image(name, size) forState:UIControlStateNormal];
        if (_padVisible) _buttons[key].hidden = name == nil;
    }
}

- (void)setMeleeArmed:(BOOL)armed {
    if (_meleeArmed == armed) return;
    _meleeArmed = armed;
    if (!armed) _meleeIcon = nil;
    [self refreshWeaponButton:ControlButtonWeaponMelee];
}

- (void)setMeleeIcon:(UIImage*)icon {
    if (_meleeIcon == icon) return;
    _meleeIcon = icon;
    [self refreshWeaponButton:ControlButtonWeaponMelee];
}

- (void)setRangedIcon:(UIImage*)icon {
    if (_rangedIcon == icon) return;
    _rangedIcon = icon;
    [self refreshWeaponButton:ControlButtonWeaponRanged];
}

- (void)refreshWeaponButton:(ControlButton)button {
    UIButton* view = _buttons[@(button)];
    const CGFloat size = [self sizeOf:button];
    UIImage* item = button == ControlButtonWeaponMelee ? (_meleeArmed ? _meleeIcon : nil) : _rangedIcon;
    UIImage* icon = item ? (backed_image(button, item, size, ControlJumpRoleJump) ?: disc_image(item, size)) : nil;
    if (!icon && button == ControlButtonWeaponMelee) icon = control_image(button, _meleeArmed ? @"sword" : @"fist", size);
    if (!icon && button == ControlButtonWeaponRanged) icon = control_image(button, @"bow", size);
    [view setImage:icon ?: glyph_image(button, size) forState:UIControlStateNormal];
}

- (void)setRangedAvailable:(BOOL)available {
    if (_rangedAvailable == available) return;
    _rangedAvailable = available;
    [self refreshWeaponVisibility];
}

- (void)setInterruptAvailable:(BOOL)available {
    if (_interruptAvailable == available) return;
    _interruptAvailable = available;
    _buttons[@(ControlButtonInterrupt)].hidden = !available;
}

- (void)setMonster:(BOOL)monster {
    if (_monster == monster) return;
    _monster = monster;
    if (monster) [self hidePad];
    [self refreshWeaponVisibility];
    _buttons[@(ControlButtonInventory)].hidden = monster;
    _buttons[@(ControlButtonLog)].hidden = monster;
    _buttons[@(ControlButtonMap)].hidden = !_mapAvailable || monster;
    [self setNeedsLayout];
}

- (void)setPadAvailable:(BOOL)available {
    if (_padAvailable == available) return;
    _padAvailable = available;
    if (!available && !_padPinned) [self hidePad];
}

- (void)setPadPinned:(BOOL)pinned {
    if (_padPinned == pinned) return;
    _padPinned = pinned;
    if (pinned) {
        _padVisible = NO;
        const BOOL available = _padAvailable;
        _padAvailable = YES;
        [self showPad];
        _padAvailable = available;
    } else {
        [self hidePad];
    }
}

- (void)setSneakAvailable:(BOOL)available {
    if (_sneakAvailable == available) return;
    _sneakAvailable = available;
    [self refreshWeaponVisibility];
}

- (void)refreshWeaponVisibility {
    const BOOL away = _monster || _jumpRole != ControlJumpRoleJump;
    _buttons[@(ControlButtonSneak)].hidden = !_sneakAvailable || away;
    const BOOL ringed = !_monster && !away;
    _buttons[@(ControlButtonWeaponMelee)].hidden = away || (ringed && _weaponSlot == 0);
    _buttons[@(ControlButtonWeaponRanged)].hidden = !_rangedAvailable || away || (ringed && _weaponSlot == 1);
    _buttons[@(ControlButtonWeapon)].hidden = !_monster && (_weaponSlot < 0 || away);
}

- (void)setSneakActive:(BOOL)active {
    _sneakActive = active;
    _buttons[@(ControlButtonSneak)].alpha = active ? 1.0f : 0.85f;
}

- (void)setWeaponSlot:(NSInteger)slot {
    if (_weaponSlot == slot) return;
    _weaponSlot = slot;
    [self setNeedsLayout];
}

- (void)setMapAvailable:(BOOL)available {
    if (_mapAvailable == available) return;
    _mapAvailable = available;
    _buttons[@(ControlButtonMap)].hidden = !available || _monster;
}

- (void)setJumpRole:(ControlJumpRole)role {
    if (_jumpRole == role) return;
    _jumpRole = role;
    [self refreshWeaponVisibility];
    UIButton* view = _buttons[@(ControlButtonJump)];
    const CGFloat size = [self sizeOf:ControlButtonJump];
    UIImage* icon = control_image(ControlButtonJump, role_icon_name(role), size, role);
    [view setImage:icon ?: glyph_image(ControlButtonJump, size, role) forState:UIControlStateNormal];
}

- (void)setActionIcon:(NSString*)name {
    if ([_actionIcon isEqualToString:name] || (!_actionIcon && !name)) return;
    _actionIcon = [name copy];
    UIButton* action = _buttons[@(ControlButtonAction)];
    const CGFloat size = [self sizeOf:ControlButtonAction];
    UIImage* icon = control_image(ControlButtonAction, name.length ? name : @"action", size);
    [action setImage:icon ?: glyph_image(ControlButtonAction, size) forState:UIControlStateNormal];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat width = CGRectGetWidth(safe);
    const CGFloat height = CGRectGetHeight(safe);
    auto place = [&](ControlButton button, CGFloat x, CGFloat y) {
        UIButton* view = _buttons[@(button)];
        const CGFloat size = [self sizeOf:button];
        if (std::fabs(view.bounds.size.width - size) > 0.5) {
            NSString* name = icon_name(button, _pad);
            if (button == ControlButtonAction && _actionIcon.length) name = _actionIcon;
            if (button == ControlButtonWeaponMelee && !_meleeArmed) name = @"fist";
            if (button == ControlButtonJump) name = role_icon_name(_jumpRole);
            UIImage* icon = control_image(button, name, size, button == ControlButtonJump ? _jumpRole : ControlJumpRoleJump);
            if (!icon && button == ControlButtonWeapon) icon = ring_image(size);
            [view setImage:icon ?: glyph_image(button, size, button == ControlButtonJump ? _jumpRole : ControlJumpRoleJump)
                  forState:UIControlStateNormal];
        }
        view.bounds = CGRectMake(0, 0, size, size);
        view.center = CGPointMake(CGRectGetMinX(safe) + width * x, CGRectGetMinY(safe) + height * y);
    };

    auto placeScreen = [&](ControlButton button, CGFloat x, CGFloat y) {
        const CGSize before = _buttons[@(button)].bounds.size;
        place(button, 0, 0);
        _buttons[@(button)].center = CGPointMake(CGRectGetWidth(self.bounds) * x, CGRectGetHeight(self.bounds) * y);
        const bool weapon = button == ControlButtonWeaponMelee || button == ControlButtonWeaponRanged;
        if (weapon && !CGSizeEqualToSize(before, _buttons[@(button)].bounds.size)) [self refreshWeaponButton:button];
    };
    placeScreen(ControlButtonAction, 0.819, 0.723);
    placeScreen(ControlButtonJump, 0.891, 0.610);
    placeScreen(ControlButtonWeaponMelee, 0.755, 0.627);
    placeScreen(ControlButtonWeaponRanged, 0.809, 0.561);
    placeScreen(ControlButtonInterrupt, 0.725, 0.769);
    if (_weaponSlot == 2 && !_monster) {
        placeScreen(ControlButtonWeapon, 0.725, 0.769);
    } else if (_weaponSlot == 1 && !_monster) {
        placeScreen(ControlButtonWeapon, 0.809, 0.561);
    } else {
        placeScreen(ControlButtonWeapon, 0.755, 0.627);
    }
    [self refreshWeaponVisibility];
    place(ControlButtonTarget, 0.93, 0.29);
    _buttons[@(ControlButtonInterrupt)].hidden = !_interruptAvailable;
    placeScreen(ControlButtonSneak, 0.093, 0.896);

    const NSArray<NSNumber*>* menu =
        @[ @(ControlButtonMap), @(ControlButtonLog), @(ControlButtonInventory), @(ControlButtonMenu) ];
    const CGFloat glyph = std::round(height * kMenuGlyphShare);
    const CGFloat menuButton = std::round(height * kMenuButtonShare);
    const CGFloat menuStep = height * kMenuStepShare;
    const CGFloat lastCenter = CGRectGetMaxX(safe) - height * kMenuEdgeShare;
    const CGFloat menuCenterY = CGRectGetMinY(safe) + height * kMenuRowShare;
    for (NSUInteger i = 0; i < menu.count; ++i) {
        UIButton* view = _buttons[menu[i]];
        const ControlButton button = static_cast<ControlButton>(menu[i].integerValue);
        UIImage* sprite = hud_sprite(icon_name(button, _pad));
        if (sprite) {
            if (view.currentImage != sprite) [view setImage:sprite forState:UIControlStateNormal];
        } else if (!view.currentImage || std::fabs(view.currentImage.size.width - glyph) > 0.5) {
            UIImage* icon = icon_image(icon_name(button, _pad), glyph);
            [view setImage:icon ?: glyph_image(button, glyph) forState:UIControlStateNormal];
        }
        view.bounds = CGRectMake(0, 0, menuButton, menuButton);
        view.center = CGPointMake(lastCenter - (menu.count - 1 - i) * menuStep, menuCenterY);
    }
    _buttons[@(ControlButtonMap)].hidden = !_mapAvailable || _monster;
    _buttons[@(ControlButtonInventory)].hidden = _monster;
    _buttons[@(ControlButtonLog)].hidden = _monster;

    const NSArray<NSNumber*>* quick = @[ @(ControlButtonQuick1), @(ControlButtonQuick2), @(ControlButtonQuick3),
                                         @(ControlButtonQuick4), @(ControlButtonQuick5) ];
    const CGFloat quickStep = ([self sizeOf:ControlButtonQuick1] + kQuickGap) / std::max(width, CGFloat(1));
    const CGFloat first = 0.5 - quickStep * (quick.count - 1) * 0.5;
    for (NSUInteger i = 0; i < quick.count; ++i) {
        place(static_cast<ControlButton>(quick[i].integerValue), first + i * quickStep, 0.93);
        _buttons[quick[i]].hidden = YES;
    }

    for (NSNumber* key in _buttons) {
        const ControlButton button = static_cast<ControlButton>(key.integerValue);
        if (![self isPad:button]) continue;
        const CGFloat size = [self sizeOf:button];
        _buttons[key].bounds = CGRectMake(0, 0, size, size);
    }
    const CGFloat reach = height * kPadReach;
    const CGPoint center = CGPointMake(CGRectGetMinX(safe) + width * 0.19, CGRectGetMinY(safe) + height * 0.60);
    _buttons[@(ControlButtonPadForward)].center = CGPointMake(center.x, center.y - reach);
    _buttons[@(ControlButtonPadBack)].center = CGPointMake(center.x, center.y + reach);
    _buttons[@(ControlButtonPadLeft)].center = CGPointMake(center.x - reach, center.y);
    _buttons[@(ControlButtonPadRight)].center = CGPointMake(center.x + reach, center.y);
}

- (void)setFocusActive:(BOOL)active {
    _focusActive = active;
    [self setActionEnabled:_focusActive];
}

- (void)setTargetLocked:(BOOL)locked hasTarget:(BOOL)hasTarget {
    UIButton* view = _buttons[@(ControlButtonTarget)];
    if (_targetLocked != locked) {
        _targetLocked = locked;
        const CGFloat size = [self sizeOf:ControlButtonTarget];
        UIImage* icon = locked ? icon_image(@"focus-active", size) : nil;
        if (!icon) icon = icon_image(@"focus", size);
        [view setImage:icon ?: glyph_image(ControlButtonTarget, size) forState:UIControlStateNormal];
    }
    if (locked) {
        [self stopFade:ControlButtonTarget];
        view.alpha = 1.0f;
    } else {
        [self fade:ControlButtonTarget to:hasTarget ? 1.0 : kTargetIdleAlpha];
    }
}

- (void)setActionEnabled:(BOOL)enabled {
    [self fade:ControlButtonAction to:enabled ? 1.0 : kTargetIdleAlpha];
}

- (void)showStickAt:(CGPoint)origin knob:(CGPoint)knob {
    _ring.path = CGPathCreateWithEllipseInRect(
        CGRectMake(origin.x - kStickRing, origin.y - kStickRing, kStickRing * 2, kStickRing * 2), nullptr);
    _knob.path = CGPathCreateWithEllipseInRect(
        CGRectMake(knob.x - kStickKnob, knob.y - kStickKnob, kStickKnob * 2, kStickKnob * 2), nullptr);
    _ring.hidden = NO;
    _knob.hidden = NO;
}

- (void)hideStick {
    _ring.hidden = YES;
    _knob.hidden = YES;
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    UIView* view = [super hitTest:point withEvent:event];
    return view == self ? nil : view;
}

@end
