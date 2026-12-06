#import "GameUi.h"
#if TARGET_OS_MACCATALYST
#import <Metal/Metal.h>

#import "MacResolution.h"
#endif
#import "GameFiles.h"
#import "Audio.h"
#import "GameOptions.h"
#import "GameVideo.h"
#import "IconPack.h"
#import "ItemIcons.h"

#include "gp/font.h"
#include "gp/sky.h"
#include "gp/texture.h"
#include "gp/vfs.h"

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr CGFloat kVirtual = CGFloat(gp::kMenuVirtualSize);
constexpr CGFloat kStackedPrintX = 200;
constexpr CGFloat kMargin = 12;
constexpr CGFloat kBarWidthPart = 0.1495;
constexpr CGFloat kBarHeightPart = 0.0186;
constexpr CGFloat kBarGap = 2.3;
constexpr CGFloat kHudLeftPart = 0.045;
constexpr CGFloat kHudTopPart = 0.022;
constexpr CGFloat kPortraitWidthPart = 0.030;
constexpr CGFloat kPortraitHeightPart = 0.075;
constexpr CGFloat kFocusWidthPart = 0.108;
#if TARGET_OS_MACCATALYST
constexpr CGRect kPcLoadingBar = {{4692, 1000}, {3000, 500}};
constexpr CGRect kPcKmLibLoadingBar = {{2048, 7000}, {4096, 500}};
constexpr CGRect kPcSavingBar = {{2000, 5700}, {4192, 1200}};
constexpr CGSize kPcSavingSize = {320, 200};
constexpr CGFloat kPcBarInset = 1200;
constexpr CGFloat kPcBarInner = 5792;
struct PcPerfPreset {
    int sight;
    float texture;
    float model;
    bool music;
};
constexpr PcPerfPreset kPcPerfPresets[] = {{2, 0.4f, 0.2f, false}, {3, 0.7f, 0.5f, true}, {4, 1.0f, 0.8f, true}};
constexpr CGFloat kPcChapterWidth = 800;
constexpr CGFloat kPcChapterHeight = 600;
constexpr CGFloat kPcPrintWidth = 600;
constexpr int32_t kMacMenuDontScaleDim = 8;
constexpr int32_t kMacMenuAlignCenter = 32;
constexpr int32_t kMacMenuShowInfo = 64;
constexpr int32_t kMacMenuInfoX = 1000;
constexpr int32_t kMacMenuInfoY = 0x1d4c;
constexpr CGFloat kMacMenuBaseWidth = 640;
constexpr CGFloat kMacMenuBaseHeight = 480;
constexpr CGFloat kMacLogMargin = 0.12;
constexpr CGFloat kPcBarWidth = 180;
constexpr CGFloat kPcBarHeight = 20;
constexpr CGFloat kPcBarEdge = 10;
constexpr CGFloat kPcBarBottom = 30;
constexpr CGFloat kPcFocusTop = 10;
constexpr CGFloat kPcFocusScale = 0.75;
constexpr CGFloat kPcInvCell = 70;
constexpr CGFloat kPcInvEdge = 10;
constexpr CGFloat kPcInvBottom = 30;
constexpr CGFloat kPcInvDescWidth = 720;
constexpr CGFloat kPcInvDescLines = 9;
constexpr CGFloat kPcInvAmountX = 0x1c18;
constexpr CGFloat kPcInvAmountY = 0x1ce0;
constexpr CGFloat kPcInvMarkX = 100;
constexpr CGFloat kPcInvMarkY = 0x1004;
constexpr CGFloat kPcInvTextX = 0xfa;
constexpr CGFloat kPcInvValueRight = 0x1f06;
constexpr CGFloat kPcInvModelX = 0x1a0a;
constexpr CGFloat kPcInvDescWidthG1 = 450;
constexpr CGFloat kPcInvModelXG1 = 0x157c;
constexpr CGFloat kPcInvInactive = 64.0 / 255.0;
constexpr NSInteger kPcInvModeContainer = 1;
constexpr NSInteger kPcInvModeSteal = 3;
constexpr NSInteger kPcInvModeBuy = 4;
constexpr NSInteger kPcInvModeSell = 5;
constexpr size_t kPcInvValueRow = 5;
constexpr CGFloat kPcChoiceWidth = 800;
constexpr CGFloat kPcChoiceHeight = 150;
constexpr CGFloat kPcChoiceBorderLeft = 10;
constexpr CGFloat kPcChoiceBorderTop = 10;
constexpr CGFloat kPcChoiceBorderRight = 20;
constexpr CGFloat kPcChoiceBorderBottom = 10;
constexpr CGFloat kPcChoiceGrey = 159.0 / 255.0;
constexpr CGFloat kPcTalkTop = 20;
constexpr CGFloat kPcTalkIndent = 20;
constexpr CGFloat kPcTalkLines = 6;
constexpr CGFloat kPcTalkMaxWidth = 0x1800;
constexpr float kPcSliderSpan = 7991.0f;
constexpr CGFloat kPcMenuDisabledGrey = 0xaf / 255.0;
constexpr CGFloat kPcMenuDisabledAlpha = 0xdc / 255.0;
constexpr int32_t kPcSliderWhole = 0x1f38;
constexpr int32_t kPcSliderOffset = 100;
constexpr CGFloat kPcSliderThumb = 16;
constexpr CGFloat kPcChoiceIndent = 20;
constexpr uint16_t kPcDikEscape = 0x01;
constexpr uint16_t kPcDikBack = 0x0e;
constexpr uint16_t kPcDikTab = 0x0f;
constexpr uint16_t kPcDikEnter = 0x1c;
constexpr uint16_t kPcDikSpace = 0x39;
constexpr uint16_t kPcDikPadEnter = 0x9c;
constexpr uint16_t kPcDikUp = 0xc8;
constexpr uint16_t kPcDikLeft = 0xcb;
constexpr uint16_t kPcDikRight = 0xcd;
constexpr uint16_t kPcDikDown = 0xd0;
constexpr uint16_t kPcDikDelete = 0xd3;
constexpr uint16_t kPcKeyFlagged = 0x8000;
constexpr size_t kPcKeySlots = 2;
constexpr int kPcModeBits = 32;

const char* pc_key_name(uint16_t code) {
    static const std::unordered_map<uint16_t, const char*> names = {
        {0x204, "MOUSE-X"}, {0x205, "MOUSE-Y"}, {0x20a, "WHEEL UP"}, {0x20b, "WHEEL DOWN"}, {0x20c, "MOUSE LEFT"},
        {0x20d, "MOUSE RIGHT"}, {0x20e, "MOUSE MID"}, {0x20f, "MOUSE X1"}, {0x210, "MOUSE X2"}, {0x211, "MOUSE X3"},
        {0x212, "MOUSE X4"}, {0x213, "MOUSE X5"}, {0x01, "ESC"}, {0x3b, "F1"}, {0x3c, "F2"}, {0x3d, "F3"}, {0x3e, "F4"},
        {0x3f, "F5"}, {0x40, "F6"}, {0x41, "F7"}, {0x42, "F8"}, {0x43, "F9"}, {0x44, "F10"}, {0x57, "F11"}, {0x58, "F12"},
        {0x64, "F13"}, {0x65, "F14"}, {0x66, "F15"}, {0xb7, "PRINT"}, {0x46, "SCROLLLOCK"}, {0xc5, "PAUSE"},
        {0xd2, "INSERT"}, {0xc7, "HOME"}, {0xc9, "PAGE UP"}, {0xd3, "DELETE"}, {0xcf, "END"}, {0xd1, "PAGE DOWN"},
        {0xc8, "CURSOR UP"}, {0xcb, "CURSOR LEFT"}, {0xd0, "CURSOR DOWN"}, {0xcd, "CURSOR RIGHT"}, {0x45, "NUMLOCK"},
        {0xb5, "NUM DIV"}, {0x37, "NUM MUL"}, {0x4a, "NUM SUB"}, {0x9c, "NUM ENTER"}, {0x53, "NUM DEL"}, {0x52, "NUM 0"},
        {0x4f, "NUM 1"}, {0x50, "NUM 2"}, {0x51, "NUM 3"}, {0x4b, "NUM 4"}, {0x4c, "NUM 5"}, {0x4d, "NUM 6"},
        {0x47, "NUM 7"}, {0x48, "NUM 8"}, {0x49, "NUM 9"}, {0x0e, "BACKSPACE"}, {0x0f, "TAB"}, {0x1c, "ENTER"},
        {0x3a, "CAPS LOCK"}, {0x2a, "LEFT SHIFT"}, {0x36, "RIGHT SHIFT"}, {0x1d, "LEFT CTRL"}, {0xdb, "LEFT OS KEY"},
        {0x38, "LEFT ALT"}, {0x39, "SPACE"}, {0xb8, "RIGHT ALT"}, {0xdc, "RIGHT OS KEY"}, {0x15d, "CONTEXT"},
        {0x9d, "RIGHT CTRL"}, {0x29, "GRAVE ACCENT"}, {0x02, "1"}, {0x03, "2"}, {0x04, "3"}, {0x05, "4"}, {0x06, "5"},
        {0x07, "6"}, {0x08, "7"}, {0x09, "8"}, {0x0a, "9"}, {0x0b, "0"}, {0x0c, "MINUS"}, {0x0d, "EQUALS"}, {0x10, "Q"},
        {0x11, "W"}, {0x12, "E"}, {0x13, "R"}, {0x14, "T"}, {0x15, "Y"}, {0x16, "U"}, {0x17, "I"}, {0x18, "O"},
        {0x19, "P"}, {0x1a, "LEFT BRACKET"}, {0x1b, "RIGHT BRACKET"}, {0x1e, "A"}, {0x1f, "S"}, {0x20, "D"}, {0x21, "F"},
        {0x22, "G"}, {0x23, "H"}, {0x24, "J"}, {0x25, "K"}, {0x26, "L"}, {0x27, "SEMICOLON"}, {0x28, "APOSTROPHE"},
        {0x2b, "BACKSLASH"}, {0x56, "PIPE"}, {0x2c, "Z"}, {0x2d, "X"}, {0x2e, "C"}, {0x2f, "V"}, {0x30, "B"}, {0x31, "N"},
        {0x32, "M"}, {0x33, "COMMA"}, {0x34, "PERIOD"}, {0x35, "MINUS"},
    };
    const auto it = names.find(code);
    return it == names.end() ? "" : it->second;
}

NSString* pc_font_text(NSString* text) {
    if (!text || [text canBeConvertedToEncoding:NSWindowsCP1252StringEncoding]) return text;
    NSData* bytes = [text dataUsingEncoding:NSWindowsCP1251StringEncoding allowLossyConversion:YES];
    if (!bytes) return text;
    return [[NSString alloc] initWithData:bytes encoding:NSWindowsCP1252StringEncoding]
               ?: [[NSString alloc] initWithData:bytes encoding:NSISOLatin1StringEncoding]
               ?: text;
}

std::vector<uint16_t> pc_parse_keys(const std::string& text) {
    std::vector<uint16_t> codes;
    for (size_t i = 0; i + 4 <= text.size() && codes.size() < kPcKeySlots; i += 4) {
        const unsigned long low = std::strtoul(text.substr(i, 2).c_str(), nullptr, 16);
        const unsigned long high = std::strtoul(text.substr(i + 2, 2).c_str(), nullptr, 16);
        const uint16_t code = uint16_t(low | (high << 8));
        if (code != 0) codes.push_back(code);
    }
    return codes;
}

std::string pc_format_keys(const std::vector<uint16_t>& codes) {
    std::string text;
    char part[8];
    for (uint16_t code : codes) {
        std::snprintf(part, sizeof(part), "%02x%02x", code & 0xff, (code >> 8) & 0xff);
        text += part;
    }
    return text;
}

struct PcVideoMode {
    int width;
    int height;
};

constexpr PcVideoMode kPcVideoModes[] = {
    {800, 600},   {1024, 768},  {1152, 864},  {1280, 720},  {1280, 768},  {1280, 800},  {1280, 960},
    {1280, 1024}, {1360, 768},  {1366, 768},  {1440, 900},  {1600, 900},  {1600, 1200}, {1680, 1050},
    {1920, 1080}, {1920, 1200}, {2560, 1440}, {2560, 1600}, {3840, 2160},
};
constexpr int kPcModeMinWidth = 800;
constexpr int kPcModeMinHeight = 600;
constexpr int kPcModeMaxWidth = 1600;
constexpr int kPcModeMaxHeight = 1200;
constexpr float kPcModeMinAspect = 1.2f;
constexpr float kPcModeMaxAspect = 1.6f;
#endif
constexpr CGFloat kButton = 44;
constexpr CGFloat kCloseSize = 27;
constexpr CGFloat kCloseTop = 7;
constexpr CGFloat kCloseRight = 4;
constexpr CGFloat kCloseIconPart = 0.7;
constexpr CGFloat kCloseGlyph = 20;
constexpr CGFloat kLineSpacing = 1.15;
constexpr CGFloat kSlotSize = 55;
constexpr CGFloat kSlotGap = 4;
constexpr CGFloat kRailWidth = 45;
constexpr CGFloat kRailPitch = 39;
constexpr CGFloat kRailShift = 5;
constexpr CGFloat kQuickSlot = 46;
constexpr CGFloat kItemPanelLeft = 0.196;
constexpr CGFloat kItemPanelRight = 0.660;
constexpr CGFloat kItemPanelTop = 0.105;
constexpr CGFloat kItemPanelBottom = 0.637;
constexpr CGFloat kItemPanelShade = 0.5;
constexpr CGFloat kItemTitleTop = 10;
constexpr CGFloat kItemRowLeft = 9;
constexpr CGFloat kItemRowRight = 19;
constexpr CGFloat kItemRowGap = 8;
constexpr CGFloat kItemRowPart = 1.05;
constexpr CGFloat kItemDividerPart = 0.762;
constexpr CGFloat kItemButtonInset = 5;
constexpr CGFloat kItemButtonHeight = 33;
constexpr CGFloat kItemButtonCap = 12;
constexpr CGFloat kItemSquareRight = 13;
constexpr CGFloat kItemSquareIconPart = 0.72;
constexpr CGFloat kItemModelX = 0.84;
constexpr CGFloat kItemModelY = 0.38;
constexpr CGFloat kItemModelWidth = 0.32;
constexpr CGFloat kItemModelHeight = 0.56;
constexpr CGFloat kAmountWidthPart = 0.382;
constexpr CGFloat kAmountHeightPart = 0.446;
constexpr CGFloat kAmountTitleTop = 15;
constexpr CGFloat kAmountClose = 18;
constexpr CGFloat kAmountCloseRight = 17;
constexpr CGFloat kAmountCloseTop = 14;
constexpr CGFloat kAmountNameTop = 66;
constexpr CGFloat kAmountBarCentre = 97;
constexpr CGFloat kAmountBarLeft = 53;
constexpr CGFloat kAmountBarRight = 52;
constexpr CGFloat kAmountArrowLeft = 21;
constexpr CGFloat kAmountArrowRight = 19;
constexpr CGFloat kAmountBarCap = 15;
constexpr CGFloat kAmountKnob = 32;
constexpr CGFloat kAmountKnobStart = 20;
constexpr CGFloat kAmountKnobEnd = 22;
constexpr CGFloat kAmountLimitsTop = 113;
constexpr CGFloat kAmountLimitsPart = 0.75;
constexpr CGFloat kAmountButtonTop = 146;
constexpr CGFloat kAmountButtonWidth = 127;
constexpr CGFloat kGameFontShare = 0.027;
constexpr CGFloat kBarkCentreY = 5607;
constexpr CGFloat kBarkMinWidth = 1000;
constexpr CGFloat kBarkMaxWidth = 3274;
constexpr CGFloat kBarkFrame = 806;
constexpr CGFloat kBarkFrameTall = 430;
constexpr CGFloat kBarkIndent = 230;
constexpr CGFloat kBarkTextGap = 56;
constexpr NSInteger kBarkMaxLines = 6;
constexpr CGFloat kMapHeightPart = 0.9;
constexpr CGFloat kSettingsTop = 0.16;
constexpr CGFloat kSettingsRow = 0.085;
constexpr NSInteger kSettingsSliderSteps = 1000;
constexpr CGFloat kStripArrowWidth = 58;
constexpr CGFloat kStripArrowHeight = 277;
constexpr CGFloat kStripArrowTouch = 30;
constexpr CGFloat kMapArrowWidth = 230;
constexpr CGFloat kMapArrowHeight = 486;
constexpr CGFloat kMapCloseSize = 230;
constexpr CGFloat kMapCloseInset = 307;
constexpr CGFloat kMapMarker = 150;
constexpr NSInteger kPrintLines = 6;
#if !TARGET_OS_MACCATALYST
constexpr CGFloat kPrintWidthPart = 0.75;
constexpr CGFloat kChapterAspect = 800.0 / 600.0;
constexpr CGFloat kChapterLines = 600.0;
#endif
constexpr CGFloat kChapterBand = 600;
constexpr CGFloat kChapterTitleTop = 700;
constexpr CGFloat kChapterSubtitleTop = 7100;
constexpr CGFloat kDocumentHeightPart = 0.93;
constexpr CGFloat kDocumentTopPart = 0.047;
constexpr CGFloat kDocumentAspect = 1.3;
constexpr CGFloat kDocumentWidthPart = 0.96;
constexpr CGFloat kDocumentCloseTop = 0.905;
constexpr CGFloat kDocumentClosePart = 1.25;
constexpr int32_t kDocumentVirtual = 8192;
constexpr CGFloat kHotbarSlot = 43;
constexpr CGFloat kHotbarFirstPart = 0.618;
constexpr CGFloat kHotbarSecondPart = 0.677;
constexpr CGFloat kHotbarCentrePart = 0.897;
constexpr CGFloat kHotbarCountPart = 0.935;
constexpr CGFloat kHotbarDotsPart = 0.964;
constexpr CGFloat kHotbarDot = 3;
constexpr CGFloat kHotbarDotGap = 8.7;
constexpr CGFloat kHotbarCountScale = 0.8;
constexpr NSInteger kHotbarPerPage = 2;
constexpr CGFloat kHotbarAlpha = 0.8;
constexpr NSInteger kSpellbarPerPage = 3;
constexpr size_t kMacSpellKeys = 7;
constexpr CGFloat kOptionTravelStart = 33.0 / 512.0;
constexpr CGFloat kOptionTravelEnd = 479.0 / 512.0;
constexpr CGFloat kOptionFillHeight = 34.0 / 72.0;
constexpr CGFloat kOptionFillCentre = 40.5 / 72.0;
constexpr int32_t kOptionTitleX = 654;
constexpr int32_t kOptionTitleY = 1157;
constexpr int32_t kOptionTitleWidth = 6885;
constexpr int32_t kOptionPageX = 2053;
constexpr int32_t kOptionPageY = 2821;
constexpr int32_t kOptionPageWidth = 4086;
constexpr int32_t kOptionRowY = 2078;
constexpr int32_t kOptionRowPitch = 743;
constexpr int32_t kOptionLabelX = 817;
constexpr int32_t kOptionLabelWidth = 3861;
constexpr int32_t kOptionControlInset = 20;
constexpr int32_t kOptionControlHeight = 514;
constexpr int32_t kOptionChoiceX = 5097;
constexpr int32_t kOptionChoiceWidth = 1859;
constexpr int32_t kOptionArrowGap = 30;
constexpr int32_t kOptionSliderX = 4719;
constexpr int32_t kOptionSliderWidth = 2615;
constexpr int32_t kOptionResetY = 6536;
constexpr int32_t kOptionResetWidth = 8100;

enum class OptionKind { Plain, Link, Item, Distance };

constexpr const char* kGraphicsPage = "GP_GRAPHICS";
constexpr float kViewDistanceDefault = 1.5f;
constexpr float kViewDistanceMin = 1.0f;
constexpr float kViewDistanceMax = 4.0f;
constexpr CGFloat kOptionDisabledAlpha = 0.35;

struct MobileOption {
    const char* section;
    const char* key;
    const char* defaults;
    bool slider;
    bool from_game;
    const char* label;
    const char* choices;
    float fallback;
    OptionKind kind = OptionKind::Plain;
};

struct MobilePage {
    const char* menu;
    const char* title;
    const char* entry;
    std::vector<MobileOption> rows;
    bool reset;
    bool own_text = false;
};

const std::vector<MobilePage>& mobile_pages() {
    static const std::vector<MobilePage> pages = {
        {"MENU_OPT_GAME", "GAME SETTINGS", "Game",
         {{"GAME", "subTitles", nullptr, false, true, "Subtitles", "no|yes", 0},
          {"GAME", "animatedWindows", nullptr, false, true, "Animated Windows", "no|yes", 1},
          {"GAME", "bloodDetail", nullptr, false, true, "Gore", "none|little|more|much", 2}},
         false},
        {"MENU_OPT_VIDEO", "VIDEO SETTINGS", "Video",
         {{"VIDEO", "zVidBrightness", nullptr, true, true, "Brightness", nullptr, 0.5f},
          {"VIDEO", "zVidContrast", nullptr, true, true, "Contrast", nullptr, 0.5f},
          {"VIDEO", "zVidGamma", nullptr, true, true, "Gamma", nullptr, 0.5f},
          {"VIDEO", "perfQualityIndex", "enhanced_graphics", false, false, "Graphics Mode", "Original|Enhanced", 0,
           OptionKind::Link},
          {"VIDEO", "perfFPSLimit", "frame_rate", false, false, "FPS Limit", "60|30", 0}},
         true},
        {"MENU_OPT_AUDIO", "SOUND SETTINGS", "Sound",
         {{"SOUND", "soundVolume", "sound_volume", true, true, "Effects&Language", nullptr, 1},
          {"SOUND", "musicVolume", "music_volume", true, true, "Music Volume", nullptr, 1},
          {"SOUND", "musicEnabled", nullptr, false, true, "Music", "off|on", 1},
          {"SOUND", "soundUseReverb", nullptr, false, true, "Reverb Effects", "off|on", 1}},
         false},
        {"MENU_OPT_CONTROLS", "CONTROLS SETTINGS", "Controls",
         {{"GAME", "camLookaroundInverse", nullptr, false, true, "Invert View", "no|yes", 0},
          {"GAME", "leftStickSensitivity", nullptr, true, false, "Control", nullptr, 0.5f},
          {"GAME", "rightStickHorSensitivity", nullptr, true, false, "Camera (Hor.)", nullptr, 0.5f},
          {"GAME", "rightStickVerSensitivity", nullptr, true, false, "Camera (Vert.)", nullptr, 0.5f},
          {"GAME", "gamepadVibration", nullptr, false, false, "Vibration", "no|yes", 0},
          {"GAME", "controlMode", "enhanced_controls", false, false, "Control Mode", "control.mode.choices", 0}},
         true, true},
    };
    return pages;
}

std::vector<MobileOption> graphics_page_rows(bool gothic1) {
    std::vector<MobileOption> rows = {
        {"VIDEO", "perfQualityIndex", "enhanced_graphics", false, false, "Graphics Mode", "Original|Enhanced", 0},
        {"VIDEO", "viewDistance", "view_distance", true, false, "View Distance", nullptr,
         (kViewDistanceDefault - kViewDistanceMin) / (kViewDistanceMax - kViewDistanceMin), OptionKind::Distance}};
    for (const gp::GraphicsItem& item : gp::graphics_items()) {
        if (item.gothic1_only && !gothic1) continue;
        rows.push_back({"GRAPHICS", item.key, nullptr, false, false, item.label, "no|yes", 1, OptionKind::Item});
    }
    return rows;
}

NSArray<NSString*>* graphics_off_tokens() {
    NSString* list = [NSUserDefaults.standardUserDefaults stringForKey:kGraphicsOffKey] ?: @"";
    NSMutableArray<NSString*>* tokens = [NSMutableArray array];
    for (NSString* token in [list componentsSeparatedByString:@","]) {
        if (token.length > 0) [tokens addObject:token];
    }
    return tokens;
}

const MobilePage* mobile_page(const std::string& menu) {
    for (const MobilePage& page : mobile_pages()) {
        if (menu == page.menu) return &page;
    }
    return nullptr;
}
constexpr CGFloat kSpellbarOffset = 2.65;
constexpr CGFloat kRailTopPart = 0.1465;
constexpr CGFloat kRailTilePitch = 39.3;
constexpr CGFloat kRailGap = 1;
constexpr CGFloat kSlotShade = 0.72;
constexpr CGFloat kItemButtonPad = 20;
constexpr CGFloat kItemButtonMin = 75;
constexpr CGFloat kItemButtonGap = 8;
constexpr CGFloat kInfoTopTradePart = 0.589;
constexpr CGFloat kInfoTopChestPart = 0.452;
constexpr CGFloat kInfoBottomChestPart = 0.778;
constexpr CGFloat kInfoTitleTop = 14;
constexpr CGFloat kInfoRowLeft = 8;
constexpr CGFloat kInfoRowRight = 10;
constexpr CGFloat kInfoRowBottom = 9;
constexpr CGFloat kInfoModelX = 0.75;
constexpr CGFloat kInfoModelY = 0.52;
constexpr CGFloat kInfoModelWidth = 0.3;
constexpr CGFloat kInfoModelHeight = 0.6;
constexpr CGFloat kDealTopPart = 0.471;
constexpr CGFloat kDealWidth = 168;
constexpr CGFloat kHintTopPart = 0.481;
constexpr CGFloat kChestGridBottomPart = 0.816;
constexpr CGFloat kTakeAllTopPart = 0.833;
constexpr CGFloat kWeaponFirstPart = 0.591;
constexpr CGFloat kWeaponSecondPart = 0.641;
constexpr CGFloat kWeaponCentrePart = 0.854;
constexpr CGFloat kWeaponCaptionPart = 0.912;
constexpr CGFloat kWeaponDisc = 38;
constexpr CGFloat kTitleOverhang = 7;
constexpr CGFloat kRailIconScale = 2.5;
constexpr CGFloat kRailReach = 49.3;
constexpr CGFloat kRailReachActive = 52.7;
constexpr CGFloat kRailTileCap = 10;
constexpr CGFloat kRailActiveGrow = 2;
constexpr CGFloat kCellCap = 8;
constexpr CGFloat kCellCornerCap = 15;
constexpr CGFloat kStartLogoLeft = 0.279;
constexpr CGFloat kStartLogoRight = 0.714;
constexpr CGFloat kStartLogoTop = 0.110;
constexpr CGFloat kStartLogoBottom = 0.390;
constexpr CGFloat kStartEntryFirst = 0.452;
constexpr CGFloat kStartEntryPitch = 0.086;
constexpr CGFloat kStartEntryLine = 34;
constexpr CGFloat kStartVersionCentre = 0.852;
constexpr NSInteger kLoadSlots = 21;
constexpr NSInteger kMenuExtTag = -2;
constexpr CGFloat kLoadListLeft = 0.243;
constexpr CGFloat kLoadListRight = 0.525;
constexpr CGFloat kLoadListTop = 0.1233;
constexpr CGFloat kLoadListBottom = 0.8705;
constexpr CGFloat kLoadRowFirst = 0.271;
constexpr CGFloat kLoadRowPitch = 46;
constexpr CGFloat kLoadTrackX = 0.5395;
constexpr CGFloat kLoadTrackWidth = 2.5;
constexpr CGFloat kLoadThumbWidth = 3;
constexpr CGFloat kLoadDividerTop = 0.1233;
constexpr CGFloat kLoadInfoLeft = 0.556;
constexpr CGFloat kLoadThumbRight = 0.763;
constexpr CGFloat kLoadThumbBottom = 0.373;
constexpr CGFloat kLoadWorldTop = 0.433;
constexpr CGFloat kLoadSavedTop = 0.538;
constexpr CGFloat kLoadTimeTop = 0.646;
constexpr CGFloat kLoadValueGap = 0.038;
constexpr CGFloat kLoadButtonsTop = 0.774;
constexpr CGFloat kLoadDeleteLeft = 0.561;
constexpr CGFloat kLoadButtonLeft = 0.624;
constexpr CGFloat kLoadButtonWidth = 128;
constexpr CGFloat kLoadTitleCap = 16;
constexpr CGFloat kLoadButtonHeight = 40;
constexpr CGFloat kEquipGhostAlpha = 0.45;
constexpr CGFloat kSlotMarkX = 3;
constexpr CGFloat kSlotMarkY = 4.5;
constexpr NSTimeInterval kWindowFx = 0.5;
constexpr NSTimeInterval kDoubleTap = 0.35;
constexpr NSInteger kEquipCategories = 6;
constexpr NSInteger kUseCategoryAbove = 4;
constexpr NSInteger kItemButtonPickSlot = -1;
constexpr NSInteger kItemButtonClearSlot = -2;
constexpr CGFloat kTakeAllWidth = 153;
constexpr CGFloat kZoomFrom = 0.001;
constexpr CGFloat kChoiceLeftPart = 0.1885;
constexpr CGFloat kChoiceRightPart = 0.811;
constexpr CGFloat kChoiceTopPart = 0.6025;
constexpr CGFloat kChoiceBottomLimitPart = 0.971;
constexpr CGFloat kChoiceInset = 25;
constexpr CGFloat kChoicePad = 15;
constexpr CGFloat kChoiceRow = 38;
constexpr CGFloat kChoiceClipTop = 4;
constexpr CGFloat kChoiceClipBottom = 10;
constexpr CGFloat kChoiceBarZone = 48;
constexpr CGFloat kChoiceBarRight = 23;
constexpr CGFloat kChoiceFocusLeft = 12;
constexpr CGFloat kChoiceFocusRight = 35;
constexpr CGFloat kDialogueLine = 18;
constexpr CGFloat kDialogueBoxCap = 6;
constexpr CGFloat kDialogueFocusCap = 20;
constexpr CGFloat kDialogueFocusCapY = 8;
constexpr CGFloat kScrollThumbCap = 8;
constexpr CGFloat kScrollArrowTop = 10;
constexpr CGFloat kScrollArrowBottom = 11;
constexpr CGFloat kScrollGap = 5;
constexpr CGFloat kScrollThumbMin = 24;
constexpr CGFloat kScrollArrowReach = 10;
constexpr CGFloat kSkipRightPart = 0.937;
constexpr CGFloat kSkipCenterPart = 0.871;
constexpr CGFloat kSkipArrowGap = 12;
constexpr CGFloat kSkipTextPart = 1.1;
constexpr CGFloat kLineTop = 15;
constexpr CGFloat kLineWidthPart = 0.5;
constexpr CGFloat kLineBackPart = 0.167;
constexpr CGFloat kLineBackBelow = 11;
constexpr CGFloat kOfferSlot = 48;
constexpr NSInteger kOfferRows = 3;
constexpr CGFloat kDealGrow = 8;
constexpr CGFloat kDealIconPart = 0.78;
constexpr NSInteger kTradeSideStride = 100000;
constexpr NSInteger kTradeMerchant = 0;
constexpr NSInteger kTradeMerchantOffer = 1;
constexpr NSInteger kTradePlayerOffer = 2;
constexpr NSInteger kTradePlayer = 3;
constexpr CGFloat kChevron = 22;
constexpr CGFloat kQuickGap = 6;
constexpr size_t kQuickSlots = 4;
constexpr CGFloat kPanelAspect = 571.0 / 404.0;
constexpr int32_t kRowPitch = 286;
constexpr int32_t kStatusDividerX = 3115;
constexpr int32_t kStatusDividerAbove = 305;
constexpr int32_t kJournalDividerX = 2701;
constexpr int32_t kJournalInfoDividerY = 5923;
constexpr int32_t kJournalFirstCellTop = 520;
constexpr int32_t kDividerTop = 584;
constexpr int32_t kDividerBottom = 7576;
constexpr int32_t kDividerLeft = 382;
constexpr CGFloat kDividerPixels = 1250;
constexpr int32_t kJournalTabTop = 914;
constexpr int32_t kJournalTabHeight = 1257;
constexpr int32_t kJournalTabX = 393;
constexpr int32_t kJournalTabWidth = 2472;
constexpr int32_t kJournalInfoLabelX = 965;
constexpr int32_t kJournalInfoValueX = 1853;
constexpr int32_t kJournalInfoWidth = 1165;
constexpr int32_t kJournalInfoY = 6278;
constexpr int32_t kJournalInfoPitch = 357;
constexpr int32_t kJournalListX = 2947;
constexpr int32_t kJournalListWidth = 4229;
constexpr int32_t kJournalListHeight = 6100;
constexpr int32_t kMenuLogoX = 654;
constexpr int32_t kMenuLogoY = 914;
constexpr int32_t kMenuLogoWidth = 6885;
constexpr int32_t kMenuLogoHeight = 2650;
constexpr int32_t kMenuEntryX = 2053;
constexpr int32_t kMenuQuickX = 654;
constexpr int32_t kMenuQuickY = 6535;
constexpr int32_t kMenuQuickWidth = 3095;
constexpr int32_t kMenuQuickHeight = 743;
constexpr int32_t kMenuEntryY = 3564;
constexpr int32_t kMenuEntryWidth = 4086;
constexpr int32_t kMenuEntryHeight = 743;
constexpr int32_t kMenuEntryBottom = kDividerBottom;

static BOOL game_has_kmlib(NSString* gameDirectory) {
    if (gameDirectory.length == 0) return NO;
    NSFileManager* files = NSFileManager.defaultManager;
    for (NSString* folder in [files contentsOfDirectoryAtPath:gameDirectory error:nil]) {
        if ([folder caseInsensitiveCompare:@"system"] != NSOrderedSame) continue;
        NSString* system = [gameDirectory stringByAppendingPathComponent:folder];
        for (NSString* file in [files contentsOfDirectoryAtPath:system error:nil]) {
            if ([file caseInsensitiveCompare:@"KmLib.dll"] == NSOrderedSame) return YES;
        }
    }
    return NO;
}

#if !TARGET_OS_MACCATALYST
constexpr CGFloat kSavingBox = 1.0 - 2.0 * 1638.0 / 8192.0;
constexpr CGFloat kSavingAspect = 1024.0 / 768.0;
constexpr CGRect kSavingBar = {{1485.0 / 8192.0, 6000.0 / 8192.0}, {5222.0 / 8192.0, 600.0 / 8192.0}};
constexpr CGFloat kLoadingAspect = 2048.0 / 1152.0;
constexpr CGFloat kLoadingLogoLeft = 0.03;
constexpr CGFloat kLoadingLogoTop = 0.06;
constexpr CGFloat kLoadingLogoWidth = 0.3;
constexpr CGSize kLoadingBoxPhone = {1.0 - 2.0 * 512.0 / 8192.0, 1.0 - 2.0 * 111.0 / 8192.0};
constexpr CGSize kLoadingBoxPad = {1.0 - 2.0 * 78.0 / 8192.0, 1.0 - 2.0 * 292.0 / 8192.0};
constexpr CGRect kLoadingBar = {{2000.0 / 8192.0, 6100.0 / 8192.0}, {4192.0 / 8192.0, 500.0 / 8192.0}};
constexpr CGRect kKmLibLoadingBar = {{2048.0 / 8192.0, 7000.0 / 8192.0}, {4096.0 / 8192.0, 500.0 / 8192.0}};
#endif

UIColor* ui_gold() { return [UIColor colorWithRed:0.80 green:0.64 blue:0.39 alpha:1]; }
UIColor* ui_parchment() { return [UIColor colorWithRed:0.83 green:0.71 blue:0.58 alpha:1]; }
UIColor* ui_bright() { return [UIColor colorWithWhite:0.93 alpha:1]; }
UIColor* ui_hero_line() { return [UIColor colorWithRed:0.84 green:0.78 blue:0.66 alpha:1]; }
UIColor* ui_npc_line() { return [UIColor colorWithRed:0.82 green:0.64 blue:0.21 alpha:1]; }
UIColor* ui_speaker() { return [UIColor colorWithRed:0.80 green:0.77 blue:0.70 alpha:1]; }
NSString* offer_text(int value) {
    return value > 0 ? [NSString stringWithFormat:@"%d", value] : @"- 0 -";
}

UIColor* ui_white() { return [UIColor colorWithWhite:0.90 alpha:1]; }
UIColor* ui_red() { return [UIColor colorWithRed:0.84 green:0.36 blue:0.37 alpha:1]; }
UIColor* ui_ink() { return [UIColor colorWithRed:0.10 green:0.09 blue:0.08 alpha:1]; }
UIColor* ui_quiet() { return [UIColor colorWithRed:0.43 green:0.40 blue:0.37 alpha:1]; }
UIColor* ui_dim() { return [UIColor colorWithRed:0.55 green:0.51 blue:0.43 alpha:1]; }

NSString* ui_string(const std::string& text) {
    NSString* value = @(gp::decode_text(text).c_str());
    return value ?: @"";
}

UIImage* image_from_rgba(const gp::Image& image) {
    if (image.width == 0 || image.height == 0 || image.rgba.empty()) return nil;
    NSData* data = [NSData dataWithBytes:image.rgba.data() length:image.rgba.size()];
    CGDataProviderRef provider = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef cg = CGImageCreate(image.width, image.height, 8, 32, image.width * 4, space,
                                  static_cast<CGBitmapInfo>(kCGImageAlphaLast), provider, nullptr, false,
                                  kCGRenderingIntentDefault);
    UIImage* out = cg ? [UIImage imageWithCGImage:cg scale:1 orientation:UIImageOrientationUp] : nil;
    if (cg) CGImageRelease(cg);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(provider);
    return out;
}

UIImage* ui_asset(NSString* name, CGFloat scale) {
    NSString* path = gp_ui_art_file(name);
    UIImage* image = path ? [UIImage imageWithContentsOfFile:path] : nil;
    if (!image || scale <= 1) return image;
    return [UIImage imageWithCGImage:image.CGImage scale:scale orientation:UIImageOrientationUp];
}

UIImage* pack_icon(NSString* name) { return gp_pack_icon(name); }

UIImage* pack_icon_any(NSArray<NSString*>* names) {
    for (NSString* name in names) {
        if (UIImage* image = pack_icon(name)) return image;
    }
    return nil;
}

NSArray<NSString*>* category_icon_names(gp::UiItemCategory category) {
    switch (category) {
        case gp::UiItemCategory::Weapons: return @[ @"cat-weapons" ];
        case gp::UiItemCategory::Armor: return @[ @"cat-armor" ];
        case gp::UiItemCategory::Runes: return @[ @"cat-runes" ];
        case gp::UiItemCategory::Magic: return @[ @"cat-amulets" ];
        case gp::UiItemCategory::Food: return @[ @"cat-food" ];
        case gp::UiItemCategory::Potions: return @[ @"cat-potions" ];
        case gp::UiItemCategory::Documents: return @[ @"cat-documents" ];
        case gp::UiItemCategory::Misc: return @[ @"cat-keys" ];
        default: return @[];
    }
}

NSArray<NSString*>* equip_icon_names(size_t slot) {
    switch (slot) {
        case 0: return @[ @"slot-melee" ];
        case 1: return @[ @"slot-ranged" ];
        case 2: return @[ @"slot-armor", @"cat-armor" ];
        case 3: return @[ @"slot-amulet", @"cat-amulets" ];
        case 4: return @[ @"slot-ring1" ];
        case 5: return @[ @"slot-ring2" ];
        default: return @[];
    }
}

UIImage* decode_texture(const gp::Vfs& vfs, const std::string& name) {
    const auto data = vfs.read(gp::compiled_texture_name(name));
    if (data.empty()) return nil;
    gp::Image image;
    if (!gp::decode_ztex(data, image)) return nil;
    return image_from_rgba(image);
}

bool decode_image(const gp::Vfs& vfs, const std::string& name, gp::Image& out) {
    const auto data = vfs.read(gp::compiled_texture_name(name));
    return !data.empty() && gp::decode_ztex(data, out);
}

CGRect alpha_bounds(const gp::Image& image) {
    uint32_t left = image.width, right = 0, top = image.height, bottom = 0;
    for (uint32_t y = 0; y < image.height; ++y) {
        for (uint32_t x = 0; x < image.width; ++x) {
            if (image.rgba[(size_t(y) * image.width + x) * 4 + 3] == 0) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (right < left || bottom < top) return CGRectMake(0, 0, image.width, image.height);
    return CGRectMake(left, top, right - left + 1, bottom - top + 1);
}

CGRect clear_window(UIImage* image) {
    CGImageRef source = image.CGImage;
    if (!source) return CGRectMake(0, 0, 1, 1);
    const size_t width = CGImageGetWidth(source);
    const size_t height = CGImageGetHeight(source);
    if (width == 0 || height == 0) return CGRectMake(0, 0, 1, 1);
    std::vector<uint8_t> pixels(width * height * 4);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(pixels.data(), width, height, 8, width * 4, space,
                                                 kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if (!context) return CGRectMake(0, 0, 1, 1);
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), source);
    CGContextRelease(context);
    auto run = [&](bool horizontal) {
        const size_t count = horizontal ? width : height;
        const size_t fixed = horizontal ? height / 2 : width / 2;
        size_t best_start = 0, best_end = 0, start = 0;
        bool open = false;
        for (size_t i = 0; i < count; ++i) {
            const size_t x = horizontal ? i : fixed;
            const size_t y = horizontal ? fixed : i;
            const bool clear = pixels[(y * width + x) * 4 + 3] < 128;
            if (clear && !open) {
                start = i;
                open = true;
            }
            if (!clear) open = false;
            if (open && i + 1 - start > best_end - best_start) {
                best_start = start;
                best_end = i + 1;
            }
        }
        return std::make_pair(best_start, best_end);
    };
    const auto [left, right] = run(true);
    const auto [top, bottom] = run(false);
    if (right - left < width / 4 || bottom - top < height / 4) return CGRectMake(0, 0, 1, 1);
    return CGRectMake(CGFloat(left) / width, CGFloat(top) / height, CGFloat(right - left) / width,
                      CGFloat(bottom - top) / height);
}

CGRect frame_window(const gp::Image& image) {
    if (image.width == 0 || image.height == 0) return CGRectMake(0, 0, 1, 1);
    auto hollow = [&](bool horizontal) {
        const uint32_t count = horizontal ? image.width : image.height;
        const uint32_t fixed = horizontal ? image.height / 2 : image.width / 2;
        int best_start = 0, best_end = -1, start = -1;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t x = horizontal ? i : fixed;
            const uint32_t y = horizontal ? fixed : i;
            const size_t at = (size_t(y) * image.width + x) * 4;
            const int lum = (int(image.rgba[at]) + image.rgba[at + 1] + image.rgba[at + 2]) / 3;
            if (image.rgba[at + 3] > 0 && lum < 40) {
                if (start < 0) start = int(i);
                if (best_end - best_start < int(i) - start) {
                    best_start = start;
                    best_end = int(i);
                }
            } else {
                start = -1;
            }
        }
        return std::make_pair(best_start, best_end);
    };
    const CGRect bounds = alpha_bounds(image);
    auto [left, right] = hollow(true);
    auto [top, bottom] = hollow(false);
    if (right - left < int(image.width) / 10) {
        left = int(CGRectGetMinX(bounds)) + int(CGRectGetWidth(bounds)) / 10;
        right = int(CGRectGetMaxX(bounds)) - int(CGRectGetWidth(bounds)) / 10;
    }
    if (bottom - top < int(image.height) / 10) {
        top = int(CGRectGetMinY(bounds)) + int(CGRectGetHeight(bounds)) / 10;
        bottom = int(CGRectGetMaxY(bounds)) - int(CGRectGetHeight(bounds)) / 10;
    }
    const int side = std::min(left, int(image.width) - 1 - right);
    left = side;
    right = int(image.width) - 1 - side;
    return CGRectMake(CGFloat(left) / image.width, CGFloat(top) / image.height,
                      CGFloat(right - left + 1) / image.width, CGFloat(bottom - top + 1) / image.height);
}

UIImage* crop_opaque(const gp::Image& image) {
    const CGRect bounds = alpha_bounds(image);
    UIImage* full = image_from_rgba(image);
    if (!full || !full.CGImage) return full;
    CGImageRef cropped = CGImageCreateWithImageInRect(full.CGImage, bounds);
    UIImage* out = cropped ? [UIImage imageWithCGImage:cropped scale:1 orientation:UIImageOrientationUp] : full;
    if (cropped) CGImageRelease(cropped);
    return out;
}

UIImage* stretchable(UIImage* image, CGFloat cap) {
    if (!image) return nil;
    return [image resizableImageWithCapInsets:UIEdgeInsetsMake(cap, cap, cap, cap)
                                 resizingMode:UIImageResizingModeStretch];
}

UIImage* stretchable_sides(UIImage* image, CGFloat cap) {
    if (!image) return nil;
    return [image resizableImageWithCapInsets:UIEdgeInsetsMake(0, cap, 0, cap)
                                 resizingMode:UIImageResizingModeStretch];
}

UIImage* crop_fraction(UIImage* image, CGRect fraction) {
    if (!image.CGImage) return nil;
    const CGFloat width = CGImageGetWidth(image.CGImage);
    const CGFloat height = CGImageGetHeight(image.CGImage);
    const CGRect rect = CGRectMake(std::round(fraction.origin.x * width), std::round(fraction.origin.y * height),
                                   std::round(fraction.size.width * width), std::round(fraction.size.height * height));
    CGImageRef cropped = CGImageCreateWithImageInRect(image.CGImage, rect);
    UIImage* out = cropped ? [UIImage imageWithCGImage:cropped scale:1 orientation:UIImageOrientationUp] : nil;
    if (cropped) CGImageRelease(cropped);
    return out;
}

typedef NS_ENUM(NSInteger, GameUiGlyph) {
    GameUiGlyphClose,
    GameUiGlyphBack,
    GameUiGlyphDown,
    GameUiGlyphWeapons,
    GameUiGlyphArmor,
    GameUiGlyphRunes,
    GameUiGlyphMagic,
    GameUiGlyphFood,
    GameUiGlyphPotions,
    GameUiGlyphDocuments,
    GameUiGlyphMisc,
    GameUiGlyphPrevious,
    GameUiGlyphNext,
};

GameUiGlyph glyph_of_category(gp::UiItemCategory category) {
    switch (category) {
        case gp::UiItemCategory::Weapons: return GameUiGlyphWeapons;
        case gp::UiItemCategory::Armor: return GameUiGlyphArmor;
        case gp::UiItemCategory::Runes: return GameUiGlyphRunes;
        case gp::UiItemCategory::Magic: return GameUiGlyphMagic;
        case gp::UiItemCategory::Food: return GameUiGlyphFood;
        case gp::UiItemCategory::Potions: return GameUiGlyphPotions;
        case gp::UiItemCategory::Documents: return GameUiGlyphDocuments;
        default: return GameUiGlyphMisc;
    }
}

void stroke_glyph(CGContextRef ctx, GameUiGlyph kind, CGFloat size) {
    const CGFloat c = size * 0.5;
    const CGFloat k = size * 0.26;
    switch (kind) {
        case GameUiGlyphClose:
            CGContextMoveToPoint(ctx, c - k, c - k);
            CGContextAddLineToPoint(ctx, c + k, c + k);
            CGContextMoveToPoint(ctx, c + k, c - k);
            CGContextAddLineToPoint(ctx, c - k, c + k);
            break;
        case GameUiGlyphDown:
            CGContextMoveToPoint(ctx, c - k, c - k * 0.45);
            CGContextAddLineToPoint(ctx, c, c + k * 0.45);
            CGContextAddLineToPoint(ctx, c + k, c - k * 0.45);
            break;
        case GameUiGlyphBack:
            CGContextMoveToPoint(ctx, c + k, c + k * 0.6);
            CGContextAddQuadCurveToPoint(ctx, c + k * 0.6, c - k * 0.7, c - k * 0.7, c - k * 0.7);
            CGContextMoveToPoint(ctx, c - k * 0.1, c - k * 1.0);
            CGContextAddLineToPoint(ctx, c - k, c - k * 0.7);
            CGContextAddLineToPoint(ctx, c - k * 0.1, c - k * 0.35);
            break;
        case GameUiGlyphPrevious:
            CGContextMoveToPoint(ctx, c + k * 0.4, c - k);
            CGContextAddLineToPoint(ctx, c - k * 0.4, c);
            CGContextAddLineToPoint(ctx, c + k * 0.4, c + k);
            break;
        case GameUiGlyphNext:
            CGContextMoveToPoint(ctx, c - k * 0.4, c - k);
            CGContextAddLineToPoint(ctx, c + k * 0.4, c);
            CGContextAddLineToPoint(ctx, c - k * 0.4, c + k);
            break;
        case GameUiGlyphWeapons:
            CGContextMoveToPoint(ctx, c - k * 0.9, c + k * 0.9);
            CGContextAddLineToPoint(ctx, c + k * 0.9, c - k * 0.9);
            CGContextMoveToPoint(ctx, c - k * 0.55, c + k * 0.1);
            CGContextAddLineToPoint(ctx, c - k * 0.1, c + k * 0.55);
            break;
        case GameUiGlyphArmor:
            CGContextMoveToPoint(ctx, c - k * 0.85, c - k * 0.8);
            CGContextAddLineToPoint(ctx, c + k * 0.85, c - k * 0.8);
            CGContextAddLineToPoint(ctx, c + k * 0.85, c + k * 0.1);
            CGContextAddQuadCurveToPoint(ctx, c, c + k, c, c + k);
            CGContextAddQuadCurveToPoint(ctx, c, c + k, c - k * 0.85, c + k * 0.1);
            CGContextClosePath(ctx);
            break;
        case GameUiGlyphRunes:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.85, c - k * 0.85, k * 1.7, k * 1.7));
            CGContextMoveToPoint(ctx, c - k * 0.3, c + k * 0.4);
            CGContextAddLineToPoint(ctx, c, c - k * 0.45);
            CGContextAddLineToPoint(ctx, c + k * 0.3, c + k * 0.4);
            break;
        case GameUiGlyphMagic:
            CGContextMoveToPoint(ctx, c, c - k);
            CGContextAddLineToPoint(ctx, c + k * 0.3, c - k * 0.3);
            CGContextAddLineToPoint(ctx, c + k, c);
            CGContextAddLineToPoint(ctx, c + k * 0.3, c + k * 0.3);
            CGContextAddLineToPoint(ctx, c, c + k);
            CGContextAddLineToPoint(ctx, c - k * 0.3, c + k * 0.3);
            CGContextAddLineToPoint(ctx, c - k, c);
            CGContextAddLineToPoint(ctx, c - k * 0.3, c - k * 0.3);
            CGContextClosePath(ctx);
            break;
        case GameUiGlyphFood:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.75, c - k * 0.55, k * 1.5, k * 1.5));
            CGContextMoveToPoint(ctx, c, c - k * 0.55);
            CGContextAddLineToPoint(ctx, c, c - k);
            break;
        case GameUiGlyphPotions:
            CGContextMoveToPoint(ctx, c - k * 0.35, c - k * 0.9);
            CGContextAddLineToPoint(ctx, c + k * 0.35, c - k * 0.9);
            CGContextMoveToPoint(ctx, c - k * 0.25, c - k * 0.9);
            CGContextAddLineToPoint(ctx, c - k * 0.25, c - k * 0.2);
            CGContextAddLineToPoint(ctx, c - k * 0.8, c + k * 0.6);
            CGContextAddQuadCurveToPoint(ctx, c, c + k, c, c + k);
            CGContextAddQuadCurveToPoint(ctx, c, c + k, c + k * 0.8, c + k * 0.6);
            CGContextAddLineToPoint(ctx, c + k * 0.25, c - k * 0.2);
            CGContextAddLineToPoint(ctx, c + k * 0.25, c - k * 0.9);
            break;
        case GameUiGlyphDocuments:
            CGContextMoveToPoint(ctx, c - k * 0.8, c - k * 0.85);
            CGContextAddLineToPoint(ctx, c + k * 0.8, c - k * 0.85);
            CGContextAddLineToPoint(ctx, c + k * 0.8, c + k * 0.85);
            CGContextAddLineToPoint(ctx, c - k * 0.8, c + k * 0.85);
            CGContextClosePath(ctx);
            CGContextMoveToPoint(ctx, c - k * 0.45, c - k * 0.35);
            CGContextAddLineToPoint(ctx, c + k * 0.45, c - k * 0.35);
            CGContextMoveToPoint(ctx, c - k * 0.45, c + k * 0.15);
            CGContextAddLineToPoint(ctx, c + k * 0.45, c + k * 0.15);
            break;
        case GameUiGlyphMisc:
            CGContextAddEllipseInRect(ctx, CGRectMake(c - k * 0.9, c - k * 0.55, k * 0.9, k * 0.9));
            CGContextMoveToPoint(ctx, c - k * 0.1, c);
            CGContextAddLineToPoint(ctx, c + k * 0.9, c);
            CGContextMoveToPoint(ctx, c + k * 0.5, c);
            CGContextAddLineToPoint(ctx, c + k * 0.5, c + k * 0.4);
            CGContextMoveToPoint(ctx, c + k * 0.85, c);
            CGContextAddLineToPoint(ctx, c + k * 0.85, c + k * 0.4);
            break;
    }
}

UIImage* glyph_image(GameUiGlyph kind, CGFloat size, UIColor* color) {
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        CGContextRef ctx = context.CGContext;
        CGContextSetStrokeColorWithColor(ctx, color.CGColor);
        CGContextSetLineWidth(ctx, std::max<CGFloat>(1.5, size * 0.06));
        CGContextSetLineCap(ctx, kCGLineCapRound);
        CGContextSetLineJoin(ctx, kCGLineJoinRound);
        stroke_glyph(ctx, kind, size);
        CGContextStrokePath(ctx);
    }];
}

UIImage* opaque_part(UIImage* image) {
    CGImageRef source = image.CGImage;
    if (!source) return image;
    const size_t width = CGImageGetWidth(source);
    const size_t height = CGImageGetHeight(source);
    std::vector<uint8_t> alpha(width * height);
    CGContextRef context = CGBitmapContextCreate(alpha.data(), width, height, 8, width, nullptr, kCGImageAlphaOnly);
    if (!context) return image;
    CGContextDrawImage(context, CGRectMake(0, 0, width, height), source);
    CGContextRelease(context);
    size_t left = width, right = 0, top = height, bottom = 0;
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            if (alpha[y * width + x] <= 8) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (left > right || top > bottom) return image;
    CGImageRef cropped = CGImageCreateWithImageInRect(source, CGRectMake(left, top, right - left + 1, bottom - top + 1));
    if (!cropped) return image;
    UIImage* result = [UIImage imageWithCGImage:cropped scale:image.scale orientation:image.imageOrientation];
    CGImageRelease(cropped);
    return result;
}

UIImage* padded_image(UIImage* image, CGFloat side, CGFloat part) {
    const CGFloat fit = side * part / std::max(image.size.width, image.size.height);
    const CGSize size = CGSizeMake(image.size.width * fit, image.size.height * fit);
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(side, side)];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext*) {
        [image drawInRect:CGRectMake((side - size.width) * 0.5, (side - size.height) * 0.5, size.width, size.height)];
    }];
}

CGRect panel_rect(CGRect bounds, CGRect safe) {
    const CGFloat height = std::round(CGRectGetHeight(bounds) - kMargin * 2);
    const CGFloat width = std::round(std::min(CGRectGetWidth(safe), height * kPanelAspect));
    return CGRectMake(std::round(CGRectGetMidX(bounds) - width * 0.5), std::round(CGRectGetMidY(bounds) - height * 0.5),
                      width, height);
}

CGFloat virtual_w(CGRect panel, int32_t value) {
    return CGRectGetWidth(panel) * CGFloat(value) / kVirtual;
}

CGFloat virtual_h(CGRect panel, int32_t value) {
    return CGRectGetHeight(panel) * CGFloat(value) / kVirtual;
}

}

std::shared_ptr<gp::Vfs> shared_vfs(NSString* directory, std::vector<std::string>* errors) {
    static NSString* cached_directory = nil;
    static std::weak_ptr<gp::Vfs> cached;
    static NSObject* lock = [[NSObject alloc] init];
    if (directory.length == 0) return nullptr;
    @synchronized(lock) {
        if ([cached_directory isEqualToString:directory]) {
            if (std::shared_ptr<gp::Vfs> existing = cached.lock()) return existing;
        }
        auto vfs = std::make_shared<gp::Vfs>();
        if (vfs->mount_game(directory.UTF8String, errors) == 0) return nullptr;
        cached_directory = [directory copy];
        cached = vfs;
        return vfs;
    }
}

@interface GameUiFont : NSObject
@property(nonatomic, readonly) uint32_t height;
- (instancetype)initWithFont:(const gp::Font&)font atlas:(UIImage*)atlas;
- (CGFloat)lineHeight:(CGFloat)scale;
- (UIImage*)imageForText:(NSString*)text scale:(CGFloat)scale width:(CGFloat)width align:(gp::TextAlign)align;
- (UIImage*)imageForRow:(NSString*)label
                  extra:(NSString*)extra
                extraAt:(CGFloat)extraX
                  value:(NSString*)value
                  scale:(CGFloat)scale
                  width:(CGFloat)width;
@end

static const int32_t kScriptKeyEscape = 1;
static const int32_t kScriptKeyReturn = 28;
static const int32_t kScriptKeyMouseLeft = 524;

@implementation GameUiFont {
    gp::Font _font;
    UIImage* _atlas;
    UIImage* _glyphs[256];
    NSCache<NSString*, UIImage*>* _cache;
}

- (instancetype)initWithFont:(const gp::Font&)font atlas:(UIImage*)atlas {
    self = [super init];
    if (!self) return nil;
    _font = font;
    _atlas = atlas;
    _cache = [[NSCache alloc] init];
    _cache.countLimit = 768;
    return self;
}

- (uint32_t)height {
    return _font.height;
}

- (CGFloat)lineHeight:(CGFloat)scale {
    return CGFloat(_font.height) * scale * kLineSpacing;
}

- (UIImage*)glyphForCode:(uint8_t)code {
    if (_glyphs[code]) return _glyphs[code];
    if (!_atlas.CGImage || !_font.texture_width) return nil;
    const gp::FontGlyph& glyph = _font.glyph(code);
    const CGRect rect = CGRectMake(std::round(glyph.u0 * CGFloat(_font.texture_width)),
                                   std::round(glyph.v0 * CGFloat(_font.texture_height)), glyph.advance,
                                   std::round(_font.cell_height(code)));
    if (rect.size.width <= 0 || rect.size.height <= 0) return nil;
    CGImageRef cropped = CGImageCreateWithImageInRect(_atlas.CGImage, rect);
    if (!cropped) return nil;
    _glyphs[code] = [UIImage imageWithCGImage:cropped scale:1 orientation:UIImageOrientationUp];
    CGImageRelease(cropped);
    return _glyphs[code];
}

- (UIImage*)drawLayout:(const gp::TextLayout&)layout width:(CGFloat)width {
    CGFloat height = layout.height;
    CGFloat right = layout.width;
    for (const gp::TextGlyph& glyph : layout.glyphs) {
        height = std::max<CGFloat>(height, glyph.y + glyph.height);
        right = std::max<CGFloat>(right, glyph.x + glyph.width);
    }
    const CGSize size = CGSizeMake(std::ceil(width > 0 ? width : right), std::ceil(height));
    if (size.width <= 0 || size.height <= 0) return nil;
    UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat preferredFormat];
    format.opaque = NO;
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
    UIImage* image = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        CGContextSetInterpolationQuality(context.CGContext, kCGInterpolationHigh);
        for (const gp::TextGlyph& glyph : layout.glyphs) {
            UIImage* bitmap = [self glyphForCode:glyph.code];
            if (bitmap) [bitmap drawInRect:CGRectMake(glyph.x, glyph.y, glyph.width, glyph.height)];
        }
    }];
    return [image imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
}

- (UIImage*)imageForText:(NSString*)text scale:(CGFloat)scale width:(CGFloat)width align:(gp::TextAlign)align {
    if (text.length == 0) return nil;
    NSString* key = [NSString stringWithFormat:@"%.3f|%.1f|%ld|%@", scale, width, long(align), text];
    if (UIImage* cached = [_cache objectForKey:key]) return cached;
    gp::TextStyle style;
    style.scale = float(scale);
    style.max_width = float(width);
    style.align = align;
    style.line_spacing = float(kLineSpacing);
    const std::string bytes = gp::encode_text(text.UTF8String ?: "");
    UIImage* image = [self drawLayout:gp::layout_text(_font, bytes, style) width:width];
    if (image) [_cache setObject:image forKey:key];
    return image;
}

- (UIImage*)imageForRow:(NSString*)label
                  extra:(NSString*)extra
                extraAt:(CGFloat)extraX
                  value:(NSString*)value
                  scale:(CGFloat)scale
                  width:(CGFloat)width {
    NSString* key =
        [NSString stringWithFormat:@"row|%.3f|%.1f|%.1f|%@|%@|%@", scale, width, extraX, label, extra, value];
    if (UIImage* cached = [_cache objectForKey:key]) return cached;
    gp::TextStyle style;
    style.scale = float(scale);
    style.line_spacing = float(kLineSpacing);
    gp::TextLayout layout = gp::layout_text(_font, gp::encode_text(label.UTF8String ?: ""), style);
    if (extra.length > 0) {
        gp::TextLayout middle = gp::layout_text(_font, gp::encode_text(extra.UTF8String ?: ""), style);
        for (gp::TextGlyph& glyph : middle.glyphs) glyph.x += float(extraX);
        layout.glyphs.insert(layout.glyphs.end(), middle.glyphs.begin(), middle.glyphs.end());
    }
    if (value.length > 0) {
        style.max_width = float(width);
        style.align = gp::TextAlign::Right;
        const gp::TextLayout right = gp::layout_text(_font, gp::encode_text(value.UTF8String ?: ""), style);
        layout.glyphs.insert(layout.glyphs.end(), right.glyphs.begin(), right.glyphs.end());
    }
    layout.width = float(width);
    UIImage* image = [self drawLayout:layout width:width];
    if (image) [_cache setObject:image forKey:key];
    return image;
}

@end

@interface GameUiAssets : NSObject
@property(nonatomic) GameUiFont* fontLarge;
@property(nonatomic) GameUiFont* fontSmall;
@property(nonatomic) UIImage* barBack;
@property(nonatomic) UIImage* barHealth;
@property(nonatomic) UIImage* barMana;
@property(nonatomic) UIImage* barMisc;
@property(nonatomic) UIImage* panel;
@property(nonatomic) UIImage* buttonSquare;
@property(nonatomic) UIImage* buttonSquarePressed;
@property(nonatomic) UIImage* dividerHorizontal;
@property(nonatomic) UIImage* dividerVertical;
@property(nonatomic) UIImage* dividerPlain;
@property(nonatomic) UIImage* tabCellTop;
@property(nonatomic) UIImage* tabCell;
@property(nonatomic) UIImage* logo;
@property(nonatomic) UIImage* startScreen;
@property(nonatomic) UIEdgeInsets panelInsets;
@property(nonatomic) UIImage* paper;
@property(nonatomic) UIImage* tab;
@property(nonatomic) UIImage* slot;
@property(nonatomic) UIImage* slotEquipped;
@property(nonatomic) UIImage* slotFocus;
@property(nonatomic) UIImage* slotPicked;
@property(nonatomic) BOOL cellsFromPort;
@property(nonatomic) UIImage* slotRail;
@property(nonatomic) UIImage* quickSlot;
@property(nonatomic) UIImage* quickSlotFilled;
@property(nonatomic) UIImage* spellSlot;
@property(nonatomic) UIImage* spellSlotEquipped;
@property(nonatomic) UIImage* titleBar;
@property(nonatomic) UIImage* tradeTitle;
@property(nonatomic) UIImage* deal;
@property(nonatomic) UIImage* dealActive;
@property(nonatomic) UIImage* itemDescription;
@property(nonatomic) UIImage* portrait;
@property(nonatomic) UIImage* portraitFrame;
@property(nonatomic) UIImage* dialogueBox;
@property(nonatomic) UIImage* dialogueLineBack;
@property(nonatomic) UIImage* dialogueFocus;
@property(nonatomic) UIImage* scrollUp;
@property(nonatomic) UIImage* scrollUpPressed;
@property(nonatomic) UIImage* scrollUpDisabled;
@property(nonatomic) UIImage* scrollDown;
@property(nonatomic) UIImage* scrollDownPressed;
@property(nonatomic) UIImage* scrollDownDisabled;
@property(nonatomic) UIImage* scrollThumb;
@property(nonatomic) UIImage* scrollTrack;
@property(nonatomic) UIImage* skipArrow;
@property(nonatomic) UIImage* skipArrowPressed;
@property(nonatomic) UIImage* itemButton;
@property(nonatomic) UIImage* itemButtonPressed;
@property(nonatomic) UIImage* dropIcon;
@property(nonatomic) UIImage* dropIconPressed;
@property(nonatomic) UIImage* quickEmpty;
@property(nonatomic) UIImage* hudQuickBack;
@property(nonatomic) UIImage* optionArrow;
@property(nonatomic) UIImage* optionKnob;
@property(nonatomic) UIImage* optionTrack;
@property(nonatomic) UIImage* optionFill;
@property(nonatomic) UIImage* optionBox;
@property(nonatomic) UIImage* quickGhost;
@property(nonatomic) UIImage* spellGhost;
@property(nonatomic) UIImage* gridMore;
@property(nonatomic) NSArray<UIImage*>* numerals;
@property(nonatomic) UIImage* tradeBack;
@property(nonatomic) UIImage* deleteIcon;
@property(nonatomic) UIImage* loadTitle;
@property(nonatomic) UIImage* deleteIconPressed;
@property(nonatomic) UIImage* railTile;
@property(nonatomic) UIImage* railTileActive;
@property(nonatomic) NSArray<UIImage*>* categoryIcons;
@property(nonatomic) NSArray<UIImage*>* categoryIconsActive;
@property(nonatomic) UIImage* closeCross;
@property(nonatomic) UIImage* amountMinus;
@property(nonatomic) UIImage* amountMinusPressed;
@property(nonatomic) UIImage* amountPlus;
@property(nonatomic) UIImage* amountPlusPressed;
@property(nonatomic) UIImage* amountBar;
@property(nonatomic) UIImage* amountKnob;
@property(nonatomic) UIImage* amountKnobPressed;
@property(nonatomic, readonly) gp::MenuScript* menus;
+ (instancetype)loadFrom:(NSString*)gameDirectory;
- (std::shared_ptr<gp::Vfs>)vfs;
- (UIImage*)textureNamed:(NSString*)name;
- (GameUiFont*)fontNamed:(NSString*)name;
@end

@implementation GameUiAssets {
    NSMutableDictionary<NSString*, GameUiFont*>* _fonts;
    std::shared_ptr<gp::Vfs> _vfs;
    std::unique_ptr<gp::MenuScript> _menus;
}

- (gp::MenuScript*)menus {
    return _menus && _menus->loaded() ? _menus.get() : nullptr;
}

+ (instancetype)loadFrom:(NSString*)gameDirectory {
    std::shared_ptr<gp::Vfs> vfs = shared_vfs(gameDirectory);
    if (!vfs) return nil;
    GameUiAssets* assets = [[GameUiAssets alloc] init];
    assets->_vfs = vfs;
    for (NSString* name in @[ @"FONT_OLD_20_WHITE", @"FONT_OLD_10_WHITE" ]) {
        gp::Font font;
        if (!gp::load_font(*vfs, name.UTF8String, font)) continue;
        GameUiFont* loaded = [[GameUiFont alloc] initWithFont:font atlas:decode_texture(*vfs, font.texture)];
        if (font.height >= 24) {
            assets.fontLarge = loaded;
        } else {
            assets.fontSmall = loaded;
        }
    }
    if (!assets.fontLarge) assets.fontLarge = assets.fontSmall;
    if (!assets.fontSmall) assets.fontSmall = assets.fontLarge;
    assets.barBack = stretchable_sides(ui_asset(@"bar-back", 4) ?: decode_texture(*vfs, "BAR_BACK.TGA"), 12);
    assets.barHealth = decode_texture(*vfs, "BAR_HEALTH.TGA");
    assets.barMana = decode_texture(*vfs, "BAR_MANA.TGA");
    assets.barMisc = decode_texture(*vfs, "BAR_MISC.TGA");
    UIImage* framed = ui_asset(@"panel-menu", 4) ?: ui_asset(@"panel-window", 4);
    assets.panelInsets = UIEdgeInsetsZero;
    assets.panel = framed ?: decode_texture(*vfs, "MENU_INGAME.TGA");
    assets.buttonSquare = ui_asset(@"button-square", 3);
    assets.buttonSquarePressed = ui_asset(@"button-square-pressed", 3);
    assets.dividerHorizontal = ui_asset(@"divider-horizontal", 1);
    assets.dividerVertical = ui_asset(@"divider-vertical", 1);
    assets.dividerPlain = ui_asset(@"divider-plain", 1);
    assets.tabCellTop = ui_asset(@"tab-cell-top", 1);
    assets.tabCell = ui_asset(@"tab-cell-journal", 1);
    assets.logo = decode_texture(*vfs, "MENU_GOTHIC.TGA");
    assets.startScreen = decode_texture(*vfs, "STARTSCREEN.TGA");
    assets.paper = stretchable(ui_asset(@"panel-journal-page", 4) ?: decode_texture(*vfs, "LOG_PAPER.TGA"), 16);
    assets.tab = stretchable(ui_asset(@"tab-cell", 4) ?: decode_texture(*vfs, "MENU_CHOICE_BACK.TGA"), 8);
    UIImage* cell = ui_asset(@"cell", 3);
    assets.cellsFromPort = cell != nil;
    assets.slot = stretchable(cell ?: ui_asset(@"slot", 4) ?: decode_texture(*vfs, "INV_SLOT.TGA"), kCellCap);
    assets.slotEquipped = stretchable(ui_asset(@"cell-equipped", 3) ?: ui_asset(@"slot-equipped", 4)
                                          ?: decode_texture(*vfs, "INV_SLOT_EQUIPPED.TGA"),
                                      kCellCap);
    assets.slotFocus = stretchable(ui_asset(@"cell-selected", 3) ?: ui_asset(@"slot-selected", 4)
                                       ?: decode_texture(*vfs, "INV_SLOT_HIGHLIGHTED.TGA"),
                                   kCellCornerCap);
    assets.slotPicked = stretchable(ui_asset(@"cell-slot-selected", 3), kCellCornerCap) ?: assets.slotFocus;
    assets.slotRail = stretchable(ui_asset(@"slot-focus", 4) ?: decode_texture(*vfs, "INV_SLOT_FOCUS.TGA"), 16)
                          ?: assets.slot;
    assets.titleBar = stretchable(ui_asset(@"title-bar", 4) ?: decode_texture(*vfs, "INV_TITLE.TGA"), 22)
                          ?: assets.tab;
    assets.tradeTitle = stretchable(ui_asset(@"title-bar-trade", 4) ?: decode_texture(*vfs, "INV_TRADE_TITLE.TGA"), 22)
                            ?: assets.titleBar;
    assets.deal = ui_asset(@"deal", 3);
    assets.dealActive = ui_asset(@"deal-active", 3);
    assets.itemDescription =
        stretchable(ui_asset(@"panel-popup", 4) ?: decode_texture(*vfs, "INV_DESC.TGA"), 24) ?: assets.paper;
    assets.quickSlot = ui_asset(@"quick-slot", 3);
    assets.quickSlotFilled = ui_asset(@"quick-slot-filled", 3);
    assets.spellSlot = assets.quickSlot;
    assets.dialogueBox = stretchable(ui_asset(@"dialogue-box", 3), kDialogueBoxCap);
    assets.dialogueLineBack = ui_asset(@"dialogue-line-back", 3);
    assets.dialogueFocus = [ui_asset(@"dialogue-focus", 3)
        resizableImageWithCapInsets:UIEdgeInsetsMake(kDialogueFocusCapY, kDialogueFocusCap, kDialogueFocusCapY, kDialogueFocusCap)
                       resizingMode:UIImageResizingModeStretch];
    assets.scrollUp = ui_asset(@"scroll-up", 3);
    assets.scrollUpPressed = ui_asset(@"scroll-up-pressed", 3);
    assets.scrollUpDisabled = ui_asset(@"scroll-up-disabled", 3);
    assets.scrollDown = ui_asset(@"scroll-down", 3);
    assets.scrollDownPressed = ui_asset(@"scroll-down-pressed", 3);
    assets.scrollDownDisabled = ui_asset(@"scroll-down-disabled", 3);
    UIImage* thumb = ui_asset(@"scroll-thumb", 3);
    assets.scrollThumb = thumb ? [thumb resizableImageWithCapInsets:UIEdgeInsetsMake(kScrollThumbCap, 0, kScrollThumbCap, 0)
                                                       resizingMode:UIImageResizingModeStretch]
                               : nil;
    assets.scrollTrack = [ui_asset(@"scroll-track", 3) resizableImageWithCapInsets:UIEdgeInsetsZero
                                                                       resizingMode:UIImageResizingModeStretch];
    assets.skipArrow = ui_asset(@"skip-arrow", 3);
    assets.skipArrowPressed = ui_asset(@"skip-arrow-pressed", 3);
    assets.itemButton = stretchable(ui_asset(@"item-button", 3), kItemButtonCap);
    assets.itemButtonPressed = stretchable(ui_asset(@"item-button-pressed", 3), kItemButtonCap);
    assets.dropIcon = ui_asset(@"drop", 3);
    assets.dropIconPressed = ui_asset(@"drop-pressed", 3);
    assets.quickEmpty = ui_asset(@"quick-empty", 3);
    assets.hudQuickBack = ui_asset(@"hud-back-quick", 3);
    assets.optionArrow = ui_asset(@"option-arrow", 3);
    assets.optionKnob = ui_asset(@"option-knob", 3);
    assets.optionTrack = ui_asset(@"option-track", 3);
    assets.optionFill = ui_asset(@"option-fill", 3);
    assets.optionBox = ui_asset(@"option-box", 3);
    assets.quickGhost = ui_asset(@"quick-ghost", 3);
    assets.spellGhost = ui_asset(@"spell-ghost", 3);
    assets.gridMore = ui_asset(@"grid-more", 3);
    NSMutableArray<UIImage*>* numerals = [NSMutableArray array];
    for (int i = 1; i <= 6; ++i) {
        UIImage* numeral = ui_asset([NSString stringWithFormat:@"numeral-%d", i], 3);
        if (!numeral) break;
        [numerals addObject:numeral];
    }
    assets.numerals = numerals.count == 6 ? numerals : nil;
    assets.tradeBack = ui_asset(@"trade-back", 3);
    assets.deleteIcon = ui_asset(@"delete", 3);
    assets.loadTitle = stretchable_sides(ui_asset(@"load-title", 3), kLoadTitleCap);
    assets.deleteIconPressed = ui_asset(@"delete-pressed", 3);
    assets.railTile = stretchable(ui_asset(@"rail-tile", 3), kRailTileCap);
    assets.railTileActive = stretchable(ui_asset(@"rail-tile-active", 3), kRailTileCap);
    NSMutableArray<UIImage*>* icons = [NSMutableArray array];
    NSMutableArray<UIImage*>* activeIcons = [NSMutableArray array];
    for (int i = 1; i <= int(gp::UiItemCategory::Count); ++i) {
        UIImage* icon = ui_asset([NSString stringWithFormat:@"category-%d", i], kRailIconScale);
        UIImage* active = ui_asset([NSString stringWithFormat:@"category-%d-active", i], kRailIconScale);
        if (!icon || !active) break;
        [icons addObject:icon];
        [activeIcons addObject:active];
    }
    if (icons.count == NSUInteger(gp::UiItemCategory::Count)) {
        assets.categoryIcons = icons;
        assets.categoryIconsActive = activeIcons;
    }
    assets.closeCross = ui_asset(@"close", 3);
    assets.amountMinus = ui_asset(@"amount-minus", 3);
    assets.amountMinusPressed = ui_asset(@"amount-minus-pressed", 3);
    assets.amountPlus = ui_asset(@"amount-plus", 3);
    assets.amountPlusPressed = ui_asset(@"amount-plus-pressed", 3);
    assets.amountBar = stretchable_sides(ui_asset(@"amount-bar", 3), kAmountBarCap);
    assets.amountKnob = ui_asset(@"amount-knob", 3);
    assets.amountKnobPressed = ui_asset(@"amount-knob-pressed", 3);
    assets.spellSlotEquipped = assets.quickSlotFilled;
    assets.portrait = pack_icon(@"nameless");
    if (!assets.portrait) {
        for (NSString* head in @[ @"HUM_HEAD_V18_C0.TGA", @"HUM_HEAD_V9_C0.TGA" ]) {
            UIImage* face = decode_texture(*vfs, head.UTF8String);
            if (!face) continue;
            assets.portrait = crop_fraction(face, CGRectMake(0.30, 0.0, 0.40, 0.96));
            assets.portraitFrame = assets.slot;
            break;
        }
    }
    assets->_menus = std::make_unique<gp::MenuScript>();
    if (!assets->_menus->load(gameDirectory.UTF8String)) assets->_menus.reset();
    return assets;
}

- (std::shared_ptr<gp::Vfs>)vfs {
    return _vfs;
}

- (GameUiFont*)fontNamed:(NSString*)name {
    if (!_vfs || name.length == 0) return nil;
    NSString* base = name.stringByDeletingPathExtension.uppercaseString;
    if (!_fonts) _fonts = [NSMutableDictionary dictionary];
    if (GameUiFont* cached = _fonts[base]) return cached;
    gp::Font font;
    if (!gp::load_font(*_vfs, base.UTF8String, font)) return nil;
    GameUiFont* loaded = [[GameUiFont alloc] initWithFont:font atlas:decode_texture(*_vfs, font.texture)];
    _fonts[base] = loaded;
    return loaded;
}

- (UIImage*)textureNamed:(NSString*)name {
    if (!_vfs || name.length == 0) return nil;
    return decode_texture(*_vfs, name.UTF8String);
}

@end

@interface GameUiTouchScroll : UIScrollView
@end

@implementation GameUiSaveInfo
@end

@implementation GameUiTouchScroll

- (BOOL)touchesShouldCancelInContentView:(UIView*)view {
    return YES;
}

@end

@interface GameUiLineScroll : UIView <UIScrollViewDelegate>
@property(nonatomic, readonly) UIScrollView* scroll;
- (instancetype)initWithFrame:(CGRect)frame trackX:(CGFloat)trackX;
- (void)setContent:(UIView*)content;
@end

@implementation GameUiLineScroll {
    CGFloat _trackX;
    UIView* _track;
    UIView* _thumb;
}

- (instancetype)initWithFrame:(CGRect)frame trackX:(CGFloat)trackX {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    _trackX = trackX;
    _scroll = [[GameUiTouchScroll alloc] initWithFrame:CGRectMake(0, 0, std::min(trackX, CGRectGetWidth(frame)),
                                                                  CGRectGetHeight(frame))];
    _scroll.delegate = self;
    _scroll.showsHorizontalScrollIndicator = NO;
    _scroll.showsVerticalScrollIndicator = NO;
    _scroll.alwaysBounceVertical = NO;
    [self addSubview:_scroll];
    _track = [[UIView alloc] initWithFrame:CGRectMake(std::round(trackX - kLoadTrackWidth * 0.5), 0, kLoadTrackWidth,
                                                      CGRectGetHeight(frame))];
    _track.backgroundColor = [UIColor colorWithWhite:0.33 alpha:1];
    _track.layer.borderColor = [UIColor colorWithWhite:0.03 alpha:1].CGColor;
    _track.layer.borderWidth = 0.5;
    [self addSubview:_track];
    _thumb = [[UIView alloc] initWithFrame:CGRectZero];
    _thumb.backgroundColor = [UIColor colorWithWhite:0.60 alpha:1];
    [self addSubview:_thumb];
    return self;
}

- (void)setContent:(UIView*)content {
    [_scroll addSubview:content];
    _scroll.contentSize = CGSizeMake(CGRectGetWidth(_scroll.bounds), CGRectGetHeight(content.frame));
    [self layoutThumb];
}

- (void)layoutThumb {
    const CGFloat visible = CGRectGetHeight(_scroll.bounds);
    const CGFloat content = std::max(visible, _scroll.contentSize.height);
    const CGFloat height = std::round(visible * visible / content);
    const CGFloat range = std::max<CGFloat>(1, content - visible);
    const CGFloat offset = std::clamp<CGFloat>(_scroll.contentOffset.y, 0, range);
    _thumb.hidden = content <= visible + 0.5;
    _thumb.frame = CGRectMake(std::round(_trackX - kLoadThumbWidth * 0.5), std::round((visible - height) * offset / range),
                              kLoadThumbWidth, height);
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
    [self layoutThumb];
}

@end

@interface GameUiScrollBox : UIView <UIScrollViewDelegate>
@property(nonatomic, readonly) UIScrollView* scroll;
@property(nonatomic) CGFloat step;
- (instancetype)initWithFrame:(CGRect)frame assets:(GameUiAssets*)assets clip:(UIEdgeInsets)clip barRight:(CGFloat)barRight;
- (void)setContent:(UIView*)content;
@end

@implementation GameUiScrollBox {
    GameUiAssets* _assets;
    CGFloat _barRight;
    UIButton* _up;
    UIButton* _down;
    UIImageView* _track;
    UIImageView* _thumb;
}

- (instancetype)initWithFrame:(CGRect)frame assets:(GameUiAssets*)assets clip:(UIEdgeInsets)clip barRight:(CGFloat)barRight {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    _assets = assets;
    _barRight = barRight;
    _step = kChoiceRow;
    _scroll = [[GameUiTouchScroll alloc] initWithFrame:UIEdgeInsetsInsetRect(self.bounds, clip)];
    _scroll.delegate = self;
    _scroll.showsHorizontalScrollIndicator = NO;
    _scroll.showsVerticalScrollIndicator = assets.scrollThumb == nil;
    _scroll.indicatorStyle = UIScrollViewIndicatorStyleWhite;
    _scroll.alwaysBounceVertical = NO;
    [self addSubview:_scroll];
    return self;
}

- (UIButton*)arrowWith:(UIImage*)normal pressed:(UIImage*)pressed disabled:(UIImage*)disabled action:(SEL)action {
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    [button setImage:normal forState:UIControlStateNormal];
    if (pressed) [button setImage:pressed forState:UIControlStateHighlighted];
    if (disabled) [button setImage:disabled forState:UIControlStateDisabled];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:button];
    return button;
}

- (void)setContent:(UIView*)content {
    [_scroll addSubview:content];
    _scroll.contentSize = CGSizeMake(CGRectGetWidth(_scroll.bounds), CGRectGetHeight(content.frame));
    const BOOL scrolls = _scroll.contentSize.height > CGRectGetHeight(_scroll.bounds) + 0.5;
    _scroll.scrollEnabled = scrolls;
    if (!scrolls || !_assets.scrollThumb || !_assets.scrollUp || !_assets.scrollDown) return;
    _track = [[UIImageView alloc] initWithImage:_assets.scrollTrack];
    [self addSubview:_track];
    _thumb = [[UIImageView alloc] initWithImage:_assets.scrollThumb];
    [self addSubview:_thumb];
    _up = [self arrowWith:_assets.scrollUp
                  pressed:_assets.scrollUpPressed
                 disabled:_assets.scrollUpDisabled
                   action:@selector(scrollUp)];
    _down = [self arrowWith:_assets.scrollDown
                    pressed:_assets.scrollDownPressed
                   disabled:_assets.scrollDownDisabled
                     action:@selector(scrollDown)];
    [self layoutBar];
}

- (CGFloat)maxOffset {
    return std::max<CGFloat>(0, _scroll.contentSize.height - CGRectGetHeight(_scroll.bounds));
}

- (void)scrollBy:(CGFloat)delta {
    const CGFloat offset = std::clamp<CGFloat>(_scroll.contentOffset.y + delta, 0, [self maxOffset]);
    [_scroll setContentOffset:CGPointMake(0, offset) animated:YES];
}

- (void)scrollUp {
    [self scrollBy:-_step];
}

- (void)scrollDown {
    [self scrollBy:_step];
}

- (void)layoutBar {
    if (!_thumb) return;
    const CGFloat center = CGRectGetWidth(self.bounds) - _barRight;
    const CGSize upSize = _assets.scrollUp.size;
    const CGSize downSize = _assets.scrollDown.size;
    const CGRect up = CGRectMake(std::round(center - upSize.width * 0.5), kScrollArrowTop, upSize.width, upSize.height);
    const CGRect down = CGRectMake(std::round(center - downSize.width * 0.5),
                                   CGRectGetHeight(self.bounds) - kScrollArrowBottom - downSize.height, downSize.width,
                                   downSize.height);
    _up.frame = CGRectInset(up, -kScrollArrowReach, -kScrollArrowReach);
    _down.frame = CGRectInset(down, -kScrollArrowReach, -kScrollArrowReach);
    const CGFloat top = CGRectGetMaxY(up) + kScrollGap;
    const CGFloat length = std::max<CGFloat>(0, CGRectGetMinY(down) - kScrollGap - top);
    const CGFloat trackWidth = _assets.scrollTrack.size.width;
    _track.frame = CGRectMake(std::round(center - trackWidth * 0.5), top, trackWidth, length);
    const CGFloat visible = CGRectGetHeight(_scroll.bounds);
    const CGFloat total = std::max<CGFloat>(visible, _scroll.contentSize.height);
    const CGFloat thumbHeight = std::min(length, std::max(kScrollThumbMin, std::round(length * visible / total)));
    const CGFloat range = [self maxOffset];
    const CGFloat part = range > 0 ? std::clamp<CGFloat>(_scroll.contentOffset.y / range, 0, 1) : 0;
    const CGFloat thumbWidth = _assets.scrollThumb.size.width;
    _thumb.frame = CGRectMake(std::round(center - thumbWidth * 0.5), std::round(top + (length - thumbHeight) * part),
                              thumbWidth, thumbHeight);
    _up.enabled = _scroll.contentOffset.y > 0.5;
    _down.enabled = _scroll.contentOffset.y < range - 0.5;
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
    [self layoutBar];
}

@end

@interface GameUiAmountSlider : UIControl
@property(nonatomic) NSInteger minimum;
@property(nonatomic) NSInteger maximum;
@property(nonatomic) NSInteger value;
- (instancetype)initWithFrame:(CGRect)frame bar:(UIImage*)bar knob:(UIImage*)knob pressed:(UIImage*)pressed;
@end

@implementation GameUiAmountSlider {
    UIImageView* _bar;
    UIImageView* _knob;
}

- (instancetype)initWithFrame:(CGRect)frame bar:(UIImage*)bar knob:(UIImage*)knob pressed:(UIImage*)pressed {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    _bar = [[UIImageView alloc] initWithImage:bar];
    _bar.userInteractionEnabled = NO;
    [self addSubview:_bar];
    _knob = [[UIImageView alloc] initWithImage:knob highlightedImage:pressed];
    _knob.contentMode = UIViewContentModeScaleAspectFit;
    _knob.userInteractionEnabled = NO;
    [self addSubview:_knob];
    return self;
}

- (void)setValue:(NSInteger)value {
    _value = std::clamp(value, _minimum, std::max(_minimum, _maximum));
    [self setNeedsLayout];
}

- (CGFloat)travel {
    return std::max<CGFloat>(1, CGRectGetWidth(self.bounds) - kAmountKnobStart - kAmountKnobEnd);
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGFloat height = _bar.image ? _bar.image.size.height : CGRectGetHeight(self.bounds);
    _bar.frame = CGRectMake(0, std::round((CGRectGetHeight(self.bounds) - height) * 0.5), CGRectGetWidth(self.bounds),
                            height);
    const NSInteger span = std::max<NSInteger>(1, _maximum - _minimum);
    const CGFloat centre = kAmountKnobStart + [self travel] * CGFloat(_value - _minimum) / CGFloat(span);
    _knob.frame = CGRectMake(std::round(centre - kAmountKnob * 0.5),
                             std::round((CGRectGetHeight(self.bounds) - kAmountKnob) * 0.5), kAmountKnob, kAmountKnob);
}

- (void)trackTouch:(UITouch*)touch {
    const CGFloat x = [touch locationInView:self].x - kAmountKnobStart;
    const NSInteger span = std::max<NSInteger>(1, _maximum - _minimum);
    const NSInteger value = _minimum + NSInteger(std::lround(std::clamp<CGFloat>(x / [self travel], 0, 1) * span));
    if (value == _value) return;
    self.value = value;
    [self sendActionsForControlEvents:UIControlEventValueChanged];
}

- (BOOL)beginTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    _knob.highlighted = YES;
    [self trackTouch:touch];
    return YES;
}

- (BOOL)continueTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    [self trackTouch:touch];
    return YES;
}

- (void)endTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    _knob.highlighted = NO;
}

- (void)cancelTrackingWithEvent:(UIEvent*)event {
    _knob.highlighted = NO;
}

@end

@interface GameUiOptionSlider : UIControl
@property(nonatomic) float value;
- (instancetype)initWithFrame:(CGRect)frame track:(UIImage*)track fill:(UIImage*)fill knob:(UIImage*)knob;
@end

@implementation GameUiOptionSlider {
    UIImageView* _track;
    UIView* _fillClip;
    UIImageView* _fill;
    UIImageView* _knob;
}

- (instancetype)initWithFrame:(CGRect)frame track:(UIImage*)track fill:(UIImage*)fill knob:(UIImage*)knob {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    _track = [[UIImageView alloc] initWithImage:track];
    _fillClip = [[UIView alloc] initWithFrame:CGRectZero];
    _fillClip.clipsToBounds = YES;
    _fill = [[UIImageView alloc] initWithImage:fill];
    [_fillClip addSubview:_fill];
    _knob = [[UIImageView alloc] initWithImage:knob];
    _knob.contentMode = UIViewContentModeScaleAspectFit;
    for (UIView* view in @[ _track, _fillClip, _knob ]) {
        view.userInteractionEnabled = NO;
        [self addSubview:view];
    }
    if (!track) {
        _track.backgroundColor = [UIColor colorWithWhite:0.05 alpha:0.8];
        _fill.backgroundColor = [UIColor colorWithWhite:0.6 alpha:0.9];
        _knob.backgroundColor = [UIColor colorWithWhite:0.75 alpha:1];
    }
    return self;
}

- (void)setValue:(float)value {
    _value = std::clamp(value, 0.0f, 1.0f);
    [self setNeedsLayout];
}

- (CGFloat)from {
    return CGRectGetWidth(self.bounds) * kOptionTravelStart;
}

- (CGFloat)to {
    return CGRectGetWidth(self.bounds) * kOptionTravelEnd;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    _track.frame = self.bounds;
    const CGFloat fillHeight = std::round(height * kOptionFillHeight);
    const CGFloat fillTop = std::round(height * kOptionFillCentre - fillHeight * 0.5);
    const CGFloat centre = std::round([self from] + ([self to] - [self from]) * _value);
    _fillClip.frame = CGRectMake(0, fillTop, centre, fillHeight);
    _fill.frame = CGRectMake(0, 0, width, fillHeight);
    _knob.frame = CGRectMake(centre - std::round(height * 0.5), 0, height, height);
}

- (void)trackTouch:(UITouch*)touch {
    const CGFloat span = std::max<CGFloat>(1, [self to] - [self from]);
    const float value = float(std::clamp<CGFloat>(([touch locationInView:self].x - [self from]) / span, 0, 1));
    if (value == _value) return;
    self.value = value;
    [self sendActionsForControlEvents:UIControlEventValueChanged];
}

- (BOOL)beginTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    [self trackTouch:touch];
    return YES;
}

- (BOOL)continueTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    [self trackTouch:touch];
    return YES;
}

@end

@interface GameUiChoiceButton : UIButton
@property(nonatomic) UIView* focusView;
@end

@implementation GameUiChoiceButton

- (void)setHighlighted:(BOOL)highlighted {
    [super setHighlighted:highlighted];
    _focusView.hidden = !highlighted;
}

@end

@interface GameUiBar : UIView
@property(nonatomic) float fraction;
- (instancetype)initWithBack:(UIImage*)back fill:(UIImage*)fill;
@end

@implementation GameUiBar {
    UIImageView* _back;
    UIView* _clip;
    UIImageView* _fill;
}

- (instancetype)initWithBack:(UIImage*)back fill:(UIImage*)fill {
    self = [super initWithFrame:CGRectZero];
    if (!self) return nil;
    _fraction = 1;
    _back = [[UIImageView alloc] initWithImage:back];
    [self addSubview:_back];
    _clip = [[UIView alloc] initWithFrame:CGRectZero];
    _clip.clipsToBounds = YES;
    [self addSubview:_clip];
    _fill = [[UIImageView alloc] initWithImage:fill];
    [_clip addSubview:_fill];
    return self;
}

- (void)setFraction:(float)fraction {
    _fraction = std::clamp(fraction, 0.0f, 1.0f);
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    _back.frame = self.bounds;
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGRect inner = CGRectInset(self.bounds, std::round(height * 0.6), std::round(height * 0.18));
    _fill.frame = CGRectMake(0, 0, inner.size.width, inner.size.height);
    _clip.frame = CGRectMake(inner.origin.x, inner.origin.y, inner.size.width * _fraction, inner.size.height);
}

@end

@interface GameUiHotbarScroll : UIScrollView <UIScrollViewDelegate>
@property(nonatomic, copy) void (^scrolled)(void);
@end

@implementation GameUiHotbarScroll

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    self.pagingEnabled = YES;
    self.clipsToBounds = YES;
    self.showsHorizontalScrollIndicator = NO;
    self.showsVerticalScrollIndicator = NO;
    self.alwaysBounceHorizontal = YES;
    self.delaysContentTouches = NO;
    self.scrollsToTop = NO;
    self.delegate = self;
    return self;
}

- (BOOL)touchesShouldCancelInContentView:(UIView*)view {
    return YES;
}

- (void)scrollViewDidScroll:(UIScrollView*)scrollView {
    if (_scrolled) _scrolled();
}

@end

@interface GameUiOverlay : UIView
@property(nonatomic, copy) void (^onTap)(void);
@end

@implementation GameUiOverlay

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    if (self.onTap) self.onTap();
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

@end

@interface GameUiPanel : UIImageView
@end

@implementation GameUiPanel

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
}

@end

typedef NS_ENUM(NSInteger, GameUiScreen) {
    GameUiScreenNone,
    GameUiScreenStatus,
    GameUiScreenJournal,
    GameUiScreenInventory,
    GameUiScreenTrade,
    GameUiScreenContainer,
    GameUiScreenSteal,
    GameUiScreenMenu,
    GameUiScreenStartMenu,
    GameUiScreenDialogue,
    GameUiScreenDocument,
    GameUiScreenLoad,
    GameUiScreenMap,
    GameUiScreenSettings,
};

#if TARGET_OS_MACCATALYST
struct MacInvPick {
    int32_t item = -1;
    NSInteger index = -1;
    int amount = 0;
    bool equipped = false;
    bool spell = false;
};
#endif

#if TARGET_OS_MACCATALYST
NSString* const GameUiMacOptionsChanged = @"GameUiMacOptionsChanged";
#endif

@implementation GameUiView {
#if TARGET_OS_MACCATALYST
    std::vector<MacInvPick> _macPicks[2];
    NSMutableArray<UIButton*>* _macButtons;
    NSInteger _macSelected;
    NSInteger _macLogLevel;
    NSInteger _macSide;
    NSInteger _macOffset[2];
    CGFloat _macResY;
    CGFloat _macPx;
    NSInteger _macChoice;
    gp::MenuScript* _macTextedMenus;
    std::string _macMenuInformation;
    CGFloat _macTalkWidest;
    std::string _macTalkLongest;
    std::vector<std::string> _macMenuStack;
    std::vector<NSInteger> _macMenuSel;
    std::vector<size_t> _macMenuItems;
    NSInteger _macEditItem;
    NSInteger _macEditNext;
    NSString* _macEditText;
    NSInteger _macBindItem;
    NSInteger _macSaveSlot;
    CGSize _macPendingRes;
#endif
    GameUiAssets* _assets;
    CFTimeInterval _lastTradeTap;
    NSInteger _lastTradeTapTag;
    CFTimeInterval _lastLineTap;
    NSString* _gameDirectory;
    BOOL _logosShown;
    void (^_pause)(BOOL);
    gp::UiState _state;
    gp::UiMenu _menu;
    GameUiScreen _screen;
    NSInteger _journalTab;
    NSInteger _journalEntry;
    NSInteger _inventorySelection;
    NSInteger _inventoryCategory;
    NSInteger _tradeSide;
    NSInteger _tradeSelection;
    NSInteger _tradeAmount;
    UIImageView* _amountLabel;
    UIView* _target;
    BOOL _windowFx;
    BOOL _panelFx;
    BOOL _choiceShown;
    UIView* _choiceBox;
    NSMutableArray<UIView*>* _fadeBlocks;
    NSMutableArray<UIView*>* _zoomBlocks;
    gp::UiInventory _containerContents;
    gp::UiInventory _containerHero;
    BOOL _containerClosed;
    BOOL _containerHeld;
    BOOL _amountFresh;
    BOOL _slotPicking;
    BOOL _stealHeld;
    BOOL _dead;
    UIControl* _chapter;
    void (^_chapterDone)(void);
    NSTimer* _chapterTimer;
    BOOL _amountOpen;
    NSInteger _loadSlot;
    NSMutableArray<NSString*>* _printLines;
    NSInteger _mapIndex;
    std::vector<std::string> _settingsStack;
    std::vector<size_t> _settingsItems;
    std::vector<MobileOption> _mobileRows;
    UIScrollView* _graphicsScrollView;
    NSString* _gameLanguage;
    CGFloat _graphicsScroll;
    NSMutableDictionary<NSString*, NSArray<NSString*>*>* _gameOptionText;
    GameUiScreen _settingsReturn;
    NSMutableArray<UIView*>* _stripArrows;
    UIView* _printView;
    UIImageView* _barkView;
    CFTimeInterval _printScrollAt;
    GameUiScreen _loadReturn;
    BOOL _menuExt;
    BOOL _saveMode;
    uint64_t _inventoryRevision;
    BOOL _stateFilled;
    UIView* _messages;
    NSString* _messageKey;
    UIView* _stackedView;
    NSMutableDictionary<NSNumber*, UIImageView*>* _stackedLabels;
    UIView* _scriptLayer;
    NSMutableDictionary<NSNumber*, UIImageView*>* _scriptViews;
    NSMutableDictionary<NSNumber*, NSString*>* _scriptViewKeys;
    NSMutableDictionary<NSString*, UIImageView*>* _scriptTexts;
    NSMutableDictionary<NSString*, NSString*>* _scriptTextKeys;
    int _scriptKeyRelease;
    BOOL _scriptAnswerOpen;
    NSInteger _scriptAnswerRow;
    std::vector<std::string> _shownTopics;
    NSMutableDictionary<NSString*, UIImage*>* _scriptTextures;
    UIView* _hud;
    UIImageView* _portraitFrame;
    UIImageView* _portraitImage;
    UIButton* _portraitButton;
    GameUiBar* _health;
    GameUiBar* _mana;
    GameUiBar* _breath;
    UIView* _focus;
    GameUiBar* _focusBar;
    GameUiOverlay* _overlay;
    GameUiPanel* _panel;
    UIButton* _closeButton;
    UIView* _dialogue;
    UIImageView* _pauseLabel;
    NSTimer* _hudTimer;
    GameUiScreen _pendingScreen;
    GameUiItemIcons* _icons;
    int32_t _quick[kQuickSlots];
    UIView* _hotbar;
    GameUiHotbarScroll* _hotbarScroll;
    NSMutableArray<UIView*>* _hotbarDots;
    NSInteger _hotbarPage;
    CGFloat _hotbarWidth;
    UIView* _spellbar;
    GameUiHotbarScroll* _spellbarScroll;
    BOOL _spellbarFilled;
    CGRect _panelRect;
    CGRect _builtFrame;
}

+ (instancetype)installInView:(UIView*)host gameDirectory:(NSString*)gameDirectory pause:(void (^)(BOOL))pause {
    if (std::getenv("GP_NO_UI")) return nil;
    GameUiView* view = [[GameUiView alloc] initWithFrame:host.bounds];
    view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [view setPause:pause];
    [host addSubview:view];
    [view loadAssetsFrom:gameDirectory];
    return view;
}

- (instancetype)initWithFrame:(CGRect)frame {
    self = [super initWithFrame:frame];
    if (!self) return nil;
    self.backgroundColor = UIColor.clearColor;
    _screen = GameUiScreenNone;
    _pendingScreen = GameUiScreenNone;
    _journalEntry = -1;
    _inventorySelection = -1;
    _inventoryCategory = 0;
    _tradeSide = -1;
    _tradeSelection = -1;
    _tradeAmount = 1;
    for (size_t i = 0; i < kQuickSlots; ++i) _quick[i] = -1;
#if TARGET_OS_MACCATALYST
    _macEditItem = -1;
    _macBindItem = -1;
#endif
    return self;
}

- (void)setPause:(void (^)(BOOL))pause {
    _pause = [pause copy];
}

- (void)loadAssetsFrom:(NSString*)gameDirectory {
    _gameDirectory = [gameDirectory copy];
    __weak GameUiView* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        GameUiAssets* assets = [GameUiAssets loadFrom:gameDirectory];
        dispatch_async(dispatch_get_main_queue(), ^{
            GameUiView* strongSelf = weakSelf;
            if (!strongSelf || !assets) return;
            [strongSelf applyAssets:assets];
        });
    });
}

- (void)applyAssets:(GameUiAssets*)assets {
    _assets = assets;
    _icons = [GameUiItemIcons iconsWithVfs:[assets vfs]];
    __weak GameUiView* weakSelf = self;
    _icons.iconsReady = ^{
        GameUiView* strongSelf = weakSelf;
        if (!strongSelf) return;
        if (strongSelf.screenOpen) {
            [strongSelf rebuildScreen];
        } else {
            [strongSelf refreshHotbar];
        }
    };
    [self buildHud];
    [self setNeedsLayout];
    [self startHudTimer];
    if (_pendingScreen != GameUiScreenNone) [self openScreen:_pendingScreen];
}

- (void)startHudTimer {
    if (_hudTimer) return;
    __weak GameUiView* weakSelf = self;
    _hudTimer = [NSTimer scheduledTimerWithTimeInterval:0.2
                                                repeats:YES
                                                  block:^(NSTimer* timer) {
                                                      GameUiView* strongSelf = weakSelf;
                                                      if (!strongSelf || !strongSelf.window) {
                                                          [timer invalidate];
                                                          return;
                                                      }
                                                      [strongSelf pollContainer];
                                                      [strongSelf pollInventory];
                                                      if (!strongSelf.screenOpen) [strongSelf refreshHud];
                                                  }];
}

- (void)dealloc {
    [_hudTimer invalidate];
}

- (BOOL)screenOpen {
    return _screen != GameUiScreenNone && _screen != GameUiScreenDialogue;
}

- (BOOL)dialogueOpen {
    return _screen == GameUiScreenDialogue;
}

- (BOOL)deathOpen {
    return _dead;
}

- (BOOL)closable {
    return _screen != GameUiScreenDocument;
}

- (void)setState:(const gp::UiState&)state {
    _state = state;
    _stateFilled = YES;
    _inventoryRevision = [self sourceInventoryRevision];
    [self refreshHud];
    if (self.screenOpen) {
        [self rebuildScreen];
    } else {
        [self refreshHotbar];
    }
}

- (void)setHud:(const gp::UiHud&)hud {
    _state.hud = hud;
    [self refreshHud];
}

- (void)setPortrait:(UIImage*)portrait {
    _assets.portrait = portrait;
    _portraitImage.image = portrait;
}

- (void)refresh {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(fillUiState:)]) {
        gp::UiState state;
        if ([source fillUiState:state]) {
            _state = state;
            _stateFilled = YES;
        }
    }
    _inventoryRevision = [self sourceInventoryRevision];
    [self refreshHud];
    if (self.screenOpen) {
        [self rebuildScreen];
    } else {
        [self refreshHotbar];
    }
}

- (uint64_t)sourceInventoryRevision {
    id<GameUiSource> source = self.source;
    return [source respondsToSelector:@selector(uiInventoryRevision)] ? [source uiInventoryRevision] : 0;
}

- (void)pollInventory {
    if (self.screenOpen || !_stateFilled) return;
    if ([self sourceInventoryRevision] != _inventoryRevision) [self refresh];
}

- (void)pullHud {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(fillUiHud:)]) {
        gp::UiHud hud = _state.hud;
        if ([source fillUiHud:hud]) _state.hud = hud;
    }
}

- (void)buildHud {
    [_hud removeFromSuperview];
    [_portraitButton removeFromSuperview];

    _hud = [[UIView alloc] initWithFrame:self.bounds];
    _hud.userInteractionEnabled = NO;
    [self addSubview:_hud];

    _portraitImage = [[UIImageView alloc] initWithImage:_assets.portrait];
    _portraitImage.contentMode = UIViewContentModeScaleAspectFit;
    _portraitImage.clipsToBounds = YES;
    [_hud addSubview:_portraitImage];
    _portraitFrame = [[UIImageView alloc] initWithImage:_assets.portraitFrame];
    [_hud addSubview:_portraitFrame];

    _health = [[GameUiBar alloc] initWithBack:_assets.barBack fill:_assets.barHealth];
    _mana = [[GameUiBar alloc] initWithBack:_assets.barBack fill:_assets.barMana];
    _breath = [[GameUiBar alloc] initWithBack:_assets.barBack fill:_assets.barMisc];
    for (GameUiBar* bar in @[ _health, _mana, _breath ]) [_hud addSubview:bar];

    _focus = [[UIView alloc] initWithFrame:CGRectZero];
    _focusBar = [[GameUiBar alloc] initWithBack:_assets.barBack fill:_assets.barHealth];
    [_focus addSubview:_focusBar];
    [_hud addSubview:_focus];

    _portraitButton = [UIButton buttonWithType:UIButtonTypeCustom];
    [_portraitButton addTarget:self action:@selector(openStatus) forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:_portraitButton];
    [self refreshHud];
    _hotbarWidth = 0;
    [self refreshHotbar];
}

- (std::vector<int32_t>)quickSlots {
    return std::vector<int32_t>(_quick, _quick + kQuickSlots);
}

- (void)setQuickSlots:(const std::vector<int32_t>&)slots {
    for (size_t i = 0; i < kQuickSlots; ++i) _quick[i] = i < slots.size() ? slots[i] : -1;
    [self refresh];
}

- (void)refreshHotbar {
    if (!_assets) return;
    if (!_hotbar) {
        _hotbar = [[UIView alloc] initWithFrame:CGRectZero];
        _hotbarScroll = [[GameUiHotbarScroll alloc] initWithFrame:CGRectZero];
        __weak GameUiView* weakSelf = self;
        _hotbarScroll.scrolled = ^{
            GameUiView* strongSelf = weakSelf;
            if (strongSelf) [strongSelf hotbarScrolled];
        };
        [_hotbar addSubview:_hotbarScroll];
        _hotbarDots = [NSMutableArray array];
    }
    if (_hotbar.superview != self) [self addSubview:_hotbar];
    for (UIView* view in [_hotbar.subviews copy]) {
        if (view != _hotbarScroll) [view removeFromSuperview];
    }
    for (UIView* view in [_hotbarScroll.subviews copy]) [view removeFromSuperview];
    [_hotbarDots removeAllObjects];
    if (_stateFilled) {
        for (size_t i = 0; i < kQuickSlots; ++i) {
            if (_quick[i] >= 0 && ![self itemWithId:_quick[i]]) _quick[i] = -1;
        }
    }
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    _hotbarWidth = width;
    const CGFloat first = std::round(width * kHotbarFirstPart);
    const CGFloat pitch = std::round(width * kHotbarSecondPart) - first;
    const CGFloat pageWidth = pitch * kHotbarPerPage;
    const CGFloat centreY = std::round(height * kHotbarCentrePart);
    const CGFloat top = centreY - kHotbarSlot * 0.5;
    const CGFloat dotsY = std::round(height * kHotbarDotsPart - top);
    const CGRect frame = CGRectMake(std::round(first - pitch * 0.5), top, pageWidth,
                                    std::round(height * kHotbarDotsPart) + kButton * 0.25 - top);
    _hotbar.frame = frame;
    _hotbar.alpha = kHotbarAlpha;
    const NSInteger pages = NSInteger(kQuickSlots) / kHotbarPerPage;
    _hotbarPage = std::clamp<NSInteger>(_hotbarPage, 0, pages - 1);
    const CGFloat scrollHeight = std::max(kHotbarSlot, dotsY - kHotbarDot);
    const CGRect scrollFrame = CGRectMake(0, 0, pageWidth, scrollHeight);
    if (!CGRectEqualToRect(_hotbarScroll.frame, scrollFrame)) {
        _hotbarScroll.frame = scrollFrame;
        _hotbarScroll.contentSize = CGSizeMake(pageWidth * pages, scrollHeight);
        _hotbarScroll.contentOffset = CGPointMake(pageWidth * _hotbarPage, 0);
    }
    const CGFloat countScale = [self dialogueScale] * kHotbarCountScale;
    for (NSInteger slot = 0; slot < NSInteger(kQuickSlots); ++slot) {
        const CGFloat centre = pitch * (CGFloat(slot) + 0.5);
        const gp::UiItem* item = [self itemWithId:_quick[size_t(slot)]];
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(std::round(centre - kHotbarSlot * 0.5), 0, kHotbarSlot, kHotbarSlot);
        if (UIImage* back = _assets.hudQuickBack ?: _assets.quickEmpty) {
            [button setBackgroundImage:back forState:UIControlStateNormal];
        } else {
            button.layer.cornerRadius = kHotbarSlot * 0.5;
            button.backgroundColor = [UIColor colorWithWhite:0.04 alpha:0.75];
        }
        UIImage* picture = item ? [_icons iconForItem:*item] : _assets.quickGhost;
        if (picture) {
            UIImageView* view = [[UIImageView alloc] initWithImage:picture];
            view.contentMode = item ? UIViewContentModeScaleAspectFit : UIViewContentModeCenter;
            view.frame = item ? CGRectInset(button.bounds, 5, 5) : button.bounds;
            view.userInteractionEnabled = NO;
            [button addSubview:view];
        }
        button.tag = slot;
        [button addTarget:self action:@selector(tapHotbar:) forControlEvents:UIControlEventTouchUpInside];
        [_hotbarScroll addSubview:button];
        if (item && item->amount > 0) {
            UIImage* count = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"%d", item->amount]
                                                       scale:countScale
                                                       width:0
                                                       align:gp::TextAlign::Left];
            UIImageView* label = [self imageViewWith:count color:ui_parchment()];
            label.frame = CGRectMake(std::round(centre - count.size.width * 0.5),
                                     std::round(height * kHotbarCountPart - top), count.size.width,
                                     count.size.height);
            label.userInteractionEnabled = NO;
            [_hotbarScroll addSubview:label];
        }
    }
    const CGFloat dotsCentre = pageWidth * 0.5;
    for (NSInteger page = 0; page < pages; ++page) {
        const CGFloat x = dotsCentre + (CGFloat(page) - CGFloat(pages - 1) * 0.5) * kHotbarDotGap;
        UIView* dot = [[UIView alloc] initWithFrame:CGRectMake(std::round(x - kHotbarDot * 0.5),
                                                               dotsY - kHotbarDot * 0.5, kHotbarDot, kHotbarDot)];
        dot.layer.cornerRadius = kHotbarDot * 0.5;
        dot.userInteractionEnabled = NO;
        [_hotbar addSubview:dot];
        [_hotbarDots addObject:dot];
    }
    [self paintHotbarDots];
    UIButton* flip = [UIButton buttonWithType:UIButtonTypeCustom];
    flip.frame = CGRectMake(dotsCentre - kButton * 0.5, dotsY - kButton * 0.25, kButton, kButton * 0.5);
    [flip addTarget:self action:@selector(flipHotbar) forControlEvents:UIControlEventTouchUpInside];
    [_hotbar addSubview:flip];
    [self refreshSpellbar:first pitch:pitch top:top height:CGRectGetHeight(frame)];
    [self refreshStripArrows];
    const BOOL noHero = _state.hud.bars.health_max <= 0;
    [self setBarsHidden:noHero || self.screenOpen || self.dialogueOpen];
}

- (UIButton*)stripArrow:(BOOL)left beside:(UIView*)strip action:(SEL)action {
    const CGFloat width = CGRectGetWidth(self.bounds) * kStripArrowWidth / kVirtual;
    const CGFloat height = CGRectGetHeight(self.bounds) * kStripArrowHeight / kVirtual;
    const CGFloat centreX = left ? CGRectGetMinX(strip.frame) - width * 1.5 : CGRectGetMinX(strip.frame) + CGRectGetWidth(strip.frame) + width * 1.5;
    const CGFloat centreY = CGRectGetMinY(strip.frame) + kHotbarSlot * 0.5;
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = CGRectMake(std::round(centreX - kStripArrowTouch * 0.5), std::round(centreY - kStripArrowTouch * 0.5),
                              kStripArrowTouch, kStripArrowTouch);
    UIImageView* arrow = [[UIImageView alloc]
        initWithImage:glyph_image(left ? GameUiGlyphPrevious : GameUiGlyphNext, std::round(height), ui_parchment())];
    arrow.frame = CGRectMake(std::round((kStripArrowTouch - width) * 0.5), std::round((kStripArrowTouch - height) * 0.5),
                             std::round(width), std::round(height));
    arrow.contentMode = UIViewContentModeScaleToFill;
    arrow.userInteractionEnabled = NO;
    [button addSubview:arrow];
    button.tag = left ? -1 : 1;
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [self addSubview:button];
    return button;
}

- (void)refreshStripArrows {
    for (UIView* view in _stripArrows) [view removeFromSuperview];
    if (!_stripArrows) _stripArrows = [NSMutableArray array];
    [_stripArrows removeAllObjects];
    const BOOL hidden = _state.hud.bars.health_max <= 0 || self.screenOpen || self.dialogueOpen;
    if (hidden) return;
    NSInteger highest = -1;
    for (size_t i = 0; i < kQuickSlots; ++i) {
        if (_quick[i] >= 0) highest = NSInteger(i);
    }
    if (_hotbarPage == 0 && highest >= kHotbarPerPage) {
        [_stripArrows addObject:[self stripArrow:NO beside:_hotbar action:@selector(stepHotbar:)]];
    } else if (_hotbarPage > 0) {
        [_stripArrows addObject:[self stripArrow:YES beside:_hotbar action:@selector(stepHotbar:)]];
    }
    if (!_spellbarFilled) return;
    const std::vector<gp::UiItem>& spells = _state.inventory.spells;
    NSInteger last = -1;
    for (size_t i = 0; i < spells.size(); ++i) {
        if (spells[i].item >= 0) last = NSInteger(i);
    }
    const CGFloat pageWidth = CGRectGetWidth(_spellbarScroll.bounds);
    const NSInteger page = pageWidth > 0 ? NSInteger(std::lround(_spellbarScroll.contentOffset.x / pageWidth)) : 0;
    if (last >= (page + 1) * kSpellbarPerPage) {
        [_stripArrows addObject:[self stripArrow:NO beside:_spellbar action:@selector(stepSpellbar:)]];
    } else if (page > 0) {
        [_stripArrows addObject:[self stripArrow:YES beside:_spellbar action:@selector(stepSpellbar:)]];
    }
}

- (void)stepHotbar:(UIButton*)sender {
    const NSInteger pages = NSInteger(kQuickSlots) / kHotbarPerPage;
    _hotbarPage = std::clamp<NSInteger>(_hotbarPage + sender.tag, 0, pages - 1);
    [_hotbarScroll setContentOffset:CGPointMake(CGRectGetWidth(_hotbarScroll.bounds) * _hotbarPage, 0) animated:YES];
    [self paintHotbarDots];
    [self refreshStripArrows];
}

- (void)stepSpellbar:(UIButton*)sender {
    const CGFloat pageWidth = CGRectGetWidth(_spellbarScroll.bounds);
    if (pageWidth <= 0) return;
    const NSInteger pages = std::max<NSInteger>(1, NSInteger(std::lround(_spellbarScroll.contentSize.width / pageWidth)));
    const NSInteger page = std::clamp<NSInteger>(NSInteger(std::lround(_spellbarScroll.contentOffset.x / pageWidth)) + sender.tag, 0,
                                                 pages - 1);
    _spellbarScroll.contentOffset = CGPointMake(pageWidth * page, 0);
    [self refreshStripArrows];
}

- (void)setStripsHidden:(BOOL)hidden {
    if (_stripsHidden == hidden) return;
    _stripsHidden = hidden;
    [self setBarsHidden:_state.hud.bars.health_max <= 0 || self.screenOpen || self.dialogueOpen];
}

- (void)setBarsHidden:(BOOL)hidden {
    hidden = hidden || _stripsHidden;
#if TARGET_OS_MACCATALYST
    hidden = YES;
#endif
    _hotbar.hidden = hidden;
    _spellbar.hidden = hidden || !_spellbarFilled;
    for (UIView* view in _stripArrows) view.hidden = hidden;
}

- (void)refreshSpellbar:(CGFloat)first pitch:(CGFloat)pitch top:(CGFloat)top height:(CGFloat)height {
    if (!_spellbar) {
        _spellbar = [[UIView alloc] initWithFrame:CGRectZero];
        _spellbarScroll = [[GameUiHotbarScroll alloc] initWithFrame:CGRectZero];
        __weak GameUiView* weakSelf = self;
        _spellbarScroll.scrolled = ^{
            GameUiView* strongSelf = weakSelf;
            if (strongSelf && !strongSelf->_spellbarScroll.dragging && !strongSelf->_spellbarScroll.decelerating) {
                [strongSelf refreshStripArrows];
            }
        };
        [_spellbar addSubview:_spellbarScroll];
    }
    if (_spellbar.superview != self) [self addSubview:_spellbar];
    for (UIView* view in [_spellbarScroll.subviews copy]) [view removeFromSuperview];
    const std::vector<gp::UiItem>& spells = _state.inventory.spells;
    _spellbarFilled = NO;
    for (const gp::UiItem& spell : spells) {
        if (spell.item >= 0) _spellbarFilled = YES;
    }
    const NSInteger count = NSInteger(spells.size());
    const NSInteger pages = std::max<NSInteger>(1, (count + kSpellbarPerPage - 1) / kSpellbarPerPage);
    const CGFloat pageWidth = pitch * kSpellbarPerPage;
    _spellbar.frame = CGRectMake(std::round(first + pitch * kSpellbarOffset - pitch * 0.5), top, pageWidth, height);
    _spellbar.alpha = kHotbarAlpha;
    const CGRect scrollFrame = CGRectMake(0, 0, pageWidth, kHotbarSlot);
    if (!CGRectEqualToRect(_spellbarScroll.frame, scrollFrame)) {
        _spellbarScroll.frame = scrollFrame;
        _spellbarScroll.contentOffset = CGPointZero;
    }
    _spellbarScroll.contentSize = CGSizeMake(pageWidth * pages, kHotbarSlot);
    const CGFloat countScale = [self dialogueScale] * kHotbarCountScale;
    for (NSInteger slot = 0; slot < count; ++slot) {
        const CGFloat centre = pitch * (CGFloat(slot) + 0.5);
        const gp::UiItem* item = spells[size_t(slot)].item >= 0 ? &spells[size_t(slot)] : nullptr;
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(std::round(centre - kHotbarSlot * 0.5), 0, kHotbarSlot, kHotbarSlot);
        if (UIImage* back = _assets.hudQuickBack ?: _assets.quickEmpty) {
            [button setBackgroundImage:back forState:UIControlStateNormal];
        } else {
            button.layer.cornerRadius = kHotbarSlot * 0.5;
            button.backgroundColor = [UIColor colorWithWhite:0.04 alpha:0.75];
        }
        UIImage* picture = item ? [_icons iconForItem:*item] : _assets.spellGhost;
        if (picture) {
            UIImageView* view = [[UIImageView alloc] initWithImage:picture];
            view.contentMode = item ? UIViewContentModeScaleAspectFit : UIViewContentModeCenter;
            view.frame = item ? CGRectInset(button.bounds, 5, 5) : button.bounds;
            view.userInteractionEnabled = NO;
            [button addSubview:view];
        }
        if (item && item->amount > 1) {
            UIImage* text = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"%d", item->amount]
                                                      scale:countScale
                                                      width:0
                                                      align:gp::TextAlign::Left];
            UIImageView* label = [self imageViewWith:text color:ui_parchment()];
            label.frame = CGRectMake(std::round((kHotbarSlot - text.size.width) * 0.5), kHotbarSlot - text.size.height,
                                     text.size.width, text.size.height);
            label.userInteractionEnabled = NO;
            [button addSubview:label];
        }
        button.tag = slot;
        [button addTarget:self action:@selector(tapSpellbar:) forControlEvents:UIControlEventTouchUpInside];
        [_spellbarScroll addSubview:button];
    }
}

- (void)tapSpellbar:(UIButton*)sender {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(uiSpellKey:)]) [source uiSpellKey:sender.tag + 1];
}

- (void)hotbarScrolled {
    const CGFloat pageWidth = CGRectGetWidth(_hotbarScroll.bounds);
    if (pageWidth <= 0) return;
    const NSInteger pages = NSInteger(kQuickSlots) / kHotbarPerPage;
    const NSInteger page =
        std::clamp<NSInteger>(NSInteger(std::lround(_hotbarScroll.contentOffset.x / pageWidth)), 0, pages - 1);
    if (page == _hotbarPage) return;
    _hotbarPage = page;
    [self paintHotbarDots];
    [self refreshStripArrows];
}

- (void)paintHotbarDots {
    for (NSUInteger page = 0; page < _hotbarDots.count; ++page) {
        _hotbarDots[page].backgroundColor =
            [UIColor colorWithWhite:0.85 alpha:NSInteger(page) == _hotbarPage ? 0.75 : 0.3];
    }
}

- (void)flipHotbar {
    const NSInteger pages = NSInteger(kQuickSlots) / kHotbarPerPage;
    const NSInteger page = (_hotbarPage + 1) % pages;
    [_hotbarScroll setContentOffset:CGPointMake(CGRectGetWidth(_hotbarScroll.bounds) * page, 0) animated:YES];
}

- (void)tapHotbar:(UIButton*)sender {
    const size_t slot = size_t(sender.tag);
    if (slot >= kQuickSlots || _quick[slot] < 0) return;
    [self runItemAction:GameUiItemActionUse item:_quick[slot]];
}

- (void)refreshHud {
    [self pullHud];
    const gp::UiBars& bars = _state.hud.bars;
    _health.fraction = bars.health_max > 0 ? bars.health / bars.health_max : 0;
    _health.hidden = bars.health_max <= 0;
    _mana.fraction = bars.mana_max > 0 ? bars.mana / bars.mana_max : 0;
    _breath.fraction = bars.breath_max > 0 ? bars.breath / bars.breath_max : 0;
    _mana.hidden = bars.mana_max <= 0;
    _breath.hidden = !bars.diving;
    const BOOL noHero = bars.health_max <= 0 || _state.hud.hidden;
    if (noHero) {
        _hud.hidden = YES;
        _portraitButton.hidden = YES;
        [self setBarsHidden:YES];
    } else if (!self.screenOpen && !self.dialogueOpen) {
        _hud.hidden = NO;
        _portraitButton.hidden = NO;
        [self setBarsHidden:NO];
    }
    if (_state.hud.health_moved) _health.hidden = YES;
    if (_state.hud.mana_moved) _mana.hidden = YES;
    _health.alpha = _state.hud.health_alpha;
    _mana.alpha = _state.hud.mana_alpha;
    const gp::UiFocus& focus = _state.hud.focus;
    _focus.hidden = !focus.visible || focus.health_max <= 0 || _state.hud.hidden || _state.hud.focus_moved;
    _focus.alpha = _state.hud.focus_alpha;
    if (!_focus.hidden) {
        _focusBar.fraction = focus.health / focus.health_max;
    }
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    _hud.frame = self.bounds;
    if (_screen == GameUiScreenTrade || _screen == GameUiScreenContainer || _screen == GameUiScreenSteal) {
        _panelRect = self.bounds;
    } else if (_screen != GameUiScreenInventory) {
        _panelRect = panel_rect(self.bounds, safe);
    }
#if TARGET_OS_MACCATALYST
    if ([self macPcScreen]) _panelRect = self.bounds;
#endif

    const CGFloat barWidth = std::round(CGRectGetWidth(self.bounds) * kBarWidthPart);
    const CGFloat barHeight = std::round(CGRectGetHeight(self.bounds) * kBarHeightPart);
    const CGFloat portraitWidth = std::round(CGRectGetWidth(self.bounds) * kPortraitWidthPart);
    const CGFloat portraitHeight = std::round(CGRectGetHeight(self.bounds) * kPortraitHeightPart);
    const CGFloat left = std::max(kMargin, std::round(CGRectGetWidth(self.bounds) * kHudLeftPart));
    const CGFloat top = std::max(kMargin * 0.5, std::round(CGRectGetHeight(self.bounds) * kHudTopPart));
    _portraitImage.frame = CGRectMake(left, top, portraitWidth, portraitHeight);
    _portraitFrame.frame = _portraitImage.frame;
    const CGFloat barLeft = left + portraitWidth + 2;
    const CGFloat barTop = top + std::round((portraitHeight - barHeight * 2 - kBarGap) * 0.5);
    _health.frame = CGRectMake(barLeft, barTop, barWidth, barHeight);
    _mana.frame = CGRectMake(barLeft, CGRectGetMaxY(_health.frame) + kBarGap, barWidth, barHeight);
    _breath.frame = CGRectMake(barLeft, CGRectGetMaxY(_mana.frame) + kBarGap, barWidth, barHeight);

    const CGFloat focusWidth = std::round(CGRectGetWidth(self.bounds) * kFocusWidthPart);
    _focus.frame = CGRectMake(std::round(CGRectGetMidX(safe) - focusWidth * 0.5), barTop, focusWidth, barHeight);
    _focusBar.frame = _focus.bounds;

    _portraitButton.frame = CGRectMake(left, top, std::max(kButton, portraitWidth),
                                       std::max(kButton, portraitHeight));
#if TARGET_OS_MACCATALYST
    {
        const CGRect bounds = self.bounds;
        [self macUpdatePixel];
        const CGFloat px = _macPx;
        const CGFloat barY = std::round(CGRectGetMaxY(bounds) - kPcBarBottom * px);
        const CGFloat barWidth = std::round(kPcBarWidth * px);
        const CGFloat barHeight = std::round(kPcBarHeight * px);
        const CGFloat edge = std::round(kPcBarEdge * px);
        _health.frame = CGRectMake(edge, barY, barWidth, barHeight);
        _mana.frame = CGRectMake(CGRectGetMaxX(bounds) - edge - barWidth, barY, barWidth, barHeight);
        _breath.frame = CGRectMake(std::round(CGRectGetMidX(bounds) - barWidth * 0.5), barY, barWidth, barHeight);
        const CGFloat focusWidth = std::round(kPcBarWidth * kPcFocusScale * px);
        const CGFloat focusHeight = std::round(kPcBarHeight * kPcFocusScale * px);
        _focus.frame = CGRectMake(std::round(CGRectGetMidX(bounds) - focusWidth * 0.5), std::round(kPcFocusTop * px),
                                  focusWidth, focusHeight);
        _focusBar.frame = _focus.bounds;
        _portraitImage.hidden = YES;
        _portraitFrame.hidden = YES;
        _portraitButton.hidden = YES;
    }
#endif

    if (_overlay && !_overlay.hidden) {
        _overlay.frame = self.bounds;
        const CGFloat pauseRight = CGRectGetMinX(_panelRect) - 5;
        const CGFloat pauseX = std::max(CGRectGetMinX(safe), pauseRight - 45);
        _pauseLabel.frame = CGRectMake(pauseX, CGRectGetMinY(_panelRect) + 6, pauseRight - pauseX,
                                       barHeight * 1.6);
        if (!CGRectEqualToRect(_panelRect, _builtFrame)) [self rebuildScreen];
    }
    _dialogue.frame = self.bounds;
    if (_hotbar && _hotbarWidth != CGRectGetWidth(self.bounds)) [self refreshHotbar];
}

- (void)openStatus {
    [self openScreen:GameUiScreenStatus];
}

- (void)openJournal {
    _journalEntry = -1;
    [self openScreen:GameUiScreenJournal];
}

- (void)openInventory {
    [self openScreen:GameUiScreenInventory];
}

- (void)openMenu {
    [self openScreen:GameUiScreenMenu];
}

- (UIImage*)iconForUiItem:(const gp::UiItem&)item {
    return _icons ? [_icons iconForItem:item] : nil;
}

- (void)playVideos:(NSArray<NSString*>*)names completion:(void (^)(void))completion {
    if (names.count == 0) {
        if (completion) completion();
        return;
    }
    if (_gameDirectory && !GameVideo.shared.playing) {
        [GameVideo.shared setGameDirectory:_gameDirectory vfs:_assets ? std::shared_ptr<const gp::Vfs>(_assets.vfs) : nullptr];
    }
    __weak GameUiView* weakSelf = self;
    NSArray<NSString*>* rest = [names subarrayWithRange:NSMakeRange(1, names.count - 1)];
    [GameVideo.shared play:names.firstObject
               screenBlend:NO
               exitSession:NO
                completion:^(BOOL played) {
                    GameUiView* strongSelf = weakSelf;
                    if (strongSelf) {
                        [strongSelf playVideos:rest completion:completion];
                    } else if (completion) {
                        completion();
                    }
                }];
}

- (void)openStartMenu {
    if (_logosShown || !_gameDirectory || !gp::gothic_ini_bool(_gameDirectory.UTF8String, "GAME", "playLogoVideos", true)) {
        _logosShown = YES;
        [self openScreen:GameUiScreenStartMenu];
        return;
    }
    _logosShown = YES;
    __weak GameUiView* weakSelf = self;
    [self playVideos:@[ @"logo1.bik", @"logo2.bik" ]
          completion:^{
              [weakSelf openScreen:GameUiScreenStartMenu];
          }];
}

- (void)openMainMenu {
    _logosShown = YES;
    [self openScreen:GameUiScreenStartMenu];
}

- (void)runMenuEvent:(int32_t)function {
    gp::MenuScript* menus = _assets.menus;
    if (!menus) return;
    NSMutableArray<NSString*>* videos = [NSMutableArray array];
    __weak GameUiView* weakSelf = self;
    menus->call_event(
        function, [videos](const std::string& name) { [videos addObject:@(name.c_str())]; },
        [weakSelf](const std::string& external) { [weakSelf applyOptions:@(external.c_str())]; });
    [self playVideos:videos completion:nil];
}

- (void)applyOptions:(NSString*)external {
#if TARGET_OS_MACCATALYST
    if ([external isEqualToString:@"APPLY_OPTIONS_PERFORMANCE"]) [self macApplyPerformance];
    if ([external isEqualToString:@"APPLY_OPTIONS_VIDEO"]) [self macMenuLeave];
#endif
}

- (void)openDeath {
    _dead = YES;
    if (self.screenOpen && _screen != GameUiScreenMenu && _screen != GameUiScreenLoad) [self closeScreen];
}

- (BOOL)chapterOpen {
    return _chapter != nil;
}

#if TARGET_OS_MACCATALYST
- (BOOL)menuOpen {
    return _screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu;
}
#endif

- (void)showChapter:(NSString*)title
           subtitle:(NSString*)subtitle
            texture:(NSString*)texture
          titleFont:(NSString*)titleFont
       subtitleFont:(NSString*)subtitleFont
            seconds:(NSTimeInterval)seconds
         completion:(void (^)(void))completion {
    if (!_assets || _chapter) {
        if (completion) completion();
        return;
    }
    const CGRect bounds = self.bounds;
#if TARGET_OS_MACCATALYST
    [self macUpdatePixel];
    const CGFloat width = std::round(kPcChapterWidth * _macPx);
    const CGFloat height = std::round(kPcChapterHeight * _macPx);
#else
    const CGFloat width = std::min(CGRectGetWidth(bounds), std::round(CGRectGetHeight(bounds) * kChapterAspect));
    const CGFloat height = std::round(width / kChapterAspect);
#endif
    _chapter = [[UIControl alloc] initWithFrame:bounds];
    _chapter.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [_chapter addTarget:self action:@selector(closeChapter) forControlEvents:UIControlEventTouchUpInside];
    UIView* page = [[UIView alloc] initWithFrame:CGRectMake(std::round((CGRectGetWidth(bounds) - width) * 0.5),
                                                            std::round((CGRectGetHeight(bounds) - height) * 0.5), width, height)];
    page.userInteractionEnabled = NO;
    page.autoresizingMask = UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin |
                            UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleBottomMargin;
    if (UIImage* image = [_assets textureNamed:texture]) {
        UIImageView* back = [[UIImageView alloc] initWithImage:image];
        back.frame = page.bounds;
        [page addSubview:back];
    }
#if TARGET_OS_MACCATALYST
    const CGFloat scale = _macPx;
#else
    const CGFloat scale = height / kChapterLines;
#endif
    const auto print = [&](NSString* text, NSString* font, GameUiFont* fallback, CGFloat top) {
        UIImage* image = [[_assets fontNamed:font] ?: fallback imageForText:text
                                                                      scale:scale
                                                                      width:0
                                                                      align:gp::TextAlign::Left];
        if (!image) return;
        UIImageView* label = [self imageViewWith:image color:UIColor.whiteColor];
        const CGFloat band = height * kChapterBand / kVirtual;
        label.frame = CGRectMake(std::round((width - image.size.width) * 0.5),
                                 std::round(height * top / kVirtual + (band - image.size.height) * 0.5), image.size.width,
                                 image.size.height);
        [page addSubview:label];
    };
    print(title, titleFont, _assets.fontLarge ?: _assets.fontSmall, kChapterTitleTop);
    print(subtitle, subtitleFont, _assets.fontSmall, kChapterSubtitleTop);
    [_chapter addSubview:page];
    [self addSubview:_chapter];
    _chapterDone = [completion copy];
    _chapterTimer = [NSTimer scheduledTimerWithTimeInterval:seconds
                                                     target:self
                                                   selector:@selector(closeChapter)
                                                   userInfo:nil
                                                    repeats:NO];
}

- (void)closeChapter {
    if (!_chapter) return;
    [_chapterTimer invalidate];
    _chapterTimer = nil;
    [_chapter removeFromSuperview];
    _chapter = nil;
    void (^done)(void) = _chapterDone;
    _chapterDone = nil;
    if (done) done();
}

- (void)closeInventoryScreens {
    if (!self.screenOpen) return;
    if (_screen == GameUiScreenInventory || _screen == GameUiScreenContainer || _screen == GameUiScreenSteal) [self closeScreen];
}

- (BOOL)pausesWorld {
    return self.screenOpen && [self dimsGame];
}

- (BOOL)inventoryOpen {
    return _screen == GameUiScreenInventory;
}

- (BOOL)dimsGame {
    return _screen != GameUiScreenInventory && _screen != GameUiScreenTrade && _screen != GameUiScreenContainer &&
           _screen != GameUiScreenSteal && _screen != GameUiScreenDocument;
}

- (void)openScreen:(GameUiScreen)screen {
    if (!_assets) {
        _pendingScreen = screen;
        return;
    }
    _pendingScreen = GameUiScreenNone;
    if (_screen == GameUiScreenDialogue && screen != GameUiScreenTrade) [self closeDialogue];
    const BOOL was = self.screenOpen;
    if ((screen == GameUiScreenTrade || screen == GameUiScreenContainer || screen == GameUiScreenSteal) &&
        _screen != screen) {
        _containerClosed = NO;
        _tradeSide = -1;
        _tradeSelection = -1;
        _tradeAmount = 1;
        _amountOpen = NO;
        _windowFx = YES;
    }
#if TARGET_OS_MACCATALYST
    if (screen != _screen) {
        _macLogLevel = 0;
        _macSelected = 0;
        _macSide = 1;
        _macOffset[0] = 0;
        _macOffset[1] = 0;
        _macMenuStack.clear();
        _macMenuSel.clear();
        _macEditItem = -1;
        _macBindItem = -1;
        _macSaveSlot = 1;
        _macPendingRes = CGSizeZero;
    }
#endif
    _screen = screen;
    if (screen == GameUiScreenStartMenu) [self enterMenuMusic:"MENU_MAIN"];
    if (!_overlay) {
        _overlay = [[GameUiOverlay alloc] initWithFrame:self.bounds];
        _overlay.userInteractionEnabled = YES;
        [self addSubview:_overlay];
        _panel = [[GameUiPanel alloc] initWithFrame:CGRectZero];
        _panel.userInteractionEnabled = YES;
        [_overlay addSubview:_panel];
        _closeButton = [UIButton buttonWithType:UIButtonTypeCustom];
        [_closeButton addTarget:self action:@selector(closeOrBack) forControlEvents:UIControlEventTouchUpInside];
        [_overlay addSubview:_closeButton];
        _pauseLabel = [[UIImageView alloc] initWithFrame:CGRectZero];
        _pauseLabel.tintColor = ui_parchment();
        _pauseLabel.contentMode = UIViewContentModeRight;
        [_overlay addSubview:_pauseLabel];
    }
    if (screen != GameUiScreenTrade) [self refresh];
    _overlay.hidden = NO;
    _overlay.backgroundColor = [UIColor colorWithWhite:0 alpha:[self dimsGame] ? 0.45 : 0.0];
    _icons.animating = _screen == GameUiScreenInventory || _screen == GameUiScreenTrade;
    _closeButton.hidden = !self.closable;
    _portraitButton.hidden = YES;
    [self setBarsHidden:YES];
    _hud.hidden = [self dimsGame] || _screen == GameUiScreenTrade || _screen == GameUiScreenContainer ||
                  _screen == GameUiScreenSteal || _screen == GameUiScreenDocument;
    _builtFrame = CGRectNull;
    if (_pause) _pause(YES);
    if (!was && _screenChanged) _screenChanged(YES);
    [self setNeedsLayout];
    [self rebuildScreen];
}

- (void)enterMenuMusic:(const std::string&)name {
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus ? menus->menu(name) : nullptr;
    if (!menu || menu->music.empty() || !_menuMusic) return;
    _menuMusic(@(menu->music.c_str()), _assets.vfs);
}

- (void)closeOrBack {
    if (_screen == GameUiScreenLoad) {
        [self openScreen:_loadReturn == GameUiScreenMenu ? GameUiScreenMenu : GameUiScreenStartMenu];
        return;
    }
    if (_screen == GameUiScreenStartMenu) {
        if (_menuAction) _menuAction(GameUiMenuActionQuit);
        return;
    }
    if (_screen == GameUiScreenMenu && _menuExt) {
        _menuExt = NO;
        [self rebuildScreen];
        return;
    }
    if (_screen == GameUiScreenSettings) {
        if (_settingsStack.size() > 1) {
            _settingsStack.pop_back();
            [self rebuildScreen];
        } else {
            [self openScreen:_settingsReturn];
        }
        return;
    }
    if (_screen == GameUiScreenJournal && _journalEntry >= 0) {
        _journalEntry = -1;
        [self rebuildScreen];
        return;
    }
    [self closeScreen];
}

- (void)closeScreen {
    if (_screen == GameUiScreenNone) return;
    _menuExt = NO;
    if (_screen == GameUiScreenDialogue) {
        [self closeDialogue];
        return;
    }
#if TARGET_OS_MACCATALYST
    if (_screen == GameUiScreenDocument) {
        id<GameUiSource> source = self.source;
        if ([source respondsToSelector:@selector(uiCloseDocument)]) [source uiCloseDocument];
    }
#endif
    if (_screen == GameUiScreenTrade) {
        gp::UiDialogueSession* session = [self dialogueSession];
        if (session) session->close_trade();
        for (UIView* block in [_fadeBlocks copy]) [self closeFx:block zoom:NO];
        for (UIView* block in [_zoomBlocks copy]) [self closeFx:block zoom:YES];
        [_fadeBlocks removeAllObjects];
        [_zoomBlocks removeAllObjects];
    }
    if (_screen == GameUiScreenSteal) {
        id<GameUiSource> source = self.source;
        if ([source respondsToSelector:@selector(uiStealOpen)] && [source uiStealOpen] &&
            [source respondsToSelector:@selector(uiStealClose)]) {
            [source uiStealClose];
        }
        for (UIView* block in [_fadeBlocks copy]) [self closeFx:block zoom:NO];
        [_fadeBlocks removeAllObjects];
        [_zoomBlocks removeAllObjects];
    }
    if (_screen == GameUiScreenContainer) {
        id<GameUiSource> source = self.source;
        if (!_containerClosed && [source respondsToSelector:@selector(uiContainerLeave)]) [source uiContainerLeave];
        _containerClosed = YES;
        _containerHeld = YES;
        for (UIView* block in [_fadeBlocks copy]) [self closeFx:block zoom:NO];
        [_fadeBlocks removeAllObjects];
        [_zoomBlocks removeAllObjects];
    }
    _screen = GameUiScreenNone;
    _icons.animating = NO;
    _overlay.hidden = YES;
    for (UIView* view in [_overlay.subviews copy]) {
        if (view != _panel && view != _closeButton && view != _pauseLabel) [view removeFromSuperview];
    }
    _hud.hidden = NO;
    _portraitButton.hidden = NO;
    [self setBarsHidden:NO];
    [self refreshHotbar];
    if (_pause) _pause(NO);
    if (_screenChanged) _screenChanged(NO);
    gp::UiDialogueSession* session = [self dialogueSession];
    if (session && session->active()) [self openDialogue];
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if (self.hidden || self.alpha < 0.01 || !self.userInteractionEnabled) return nil;
    UIView* view = [super hitTest:point withEvent:event];
    return (view == self || view == _hud) ? nil : view;
}

- (CGRect)contentRect {
    const UIEdgeInsets insets = _assets ? _assets.panelInsets : UIEdgeInsetsZero;
    const CGFloat width = CGRectGetWidth(_panelRect);
    const CGFloat height = CGRectGetHeight(_panelRect);
    return CGRectMake(std::round(width * insets.left), std::round(height * insets.top),
                      std::round(width * (1 - insets.left - insets.right)),
                      std::round(height * (1 - insets.top - insets.bottom)));
}

- (CGFloat)vx:(int32_t)value {
    const CGRect content = [self contentRect];
    return CGRectGetMinX(content) + CGRectGetWidth(content) * CGFloat(value) / kVirtual;
}

- (CGFloat)vy:(int32_t)value {
    const CGRect content = [self contentRect];
    return CGRectGetMinY(content) + CGRectGetHeight(content) * CGFloat(value) / kVirtual;
}

- (CGFloat)vw:(int32_t)value {
    return CGRectGetWidth([self contentRect]) * CGFloat(value) / kVirtual;
}

- (CGFloat)vh:(int32_t)value {
    return CGRectGetHeight([self contentRect]) * CGFloat(value) / kVirtual;
}

- (CGFloat)rowPitch {
    return [self vh:kRowPitch];
}

- (CGFloat)bodyScale {
    const CGFloat height = _assets.fontSmall.height > 0 ? CGFloat(_assets.fontSmall.height) : 18;
    return std::max<CGFloat>(0.34, [self rowPitch] * 0.78 / height);
}

- (UIImageView*)imageViewWith:(UIImage*)image color:(UIColor*)color {
    UIImageView* view = [[UIImageView alloc] initWithImage:image];
    view.tintColor = color;
    return view;
}

- (UIScrollView*)scrollViewIn:(CGRect)frame content:(UIView*)content {
    UIScrollView* scroll = [[UIScrollView alloc] initWithFrame:frame];
    scroll.showsVerticalScrollIndicator = YES;
    scroll.indicatorStyle = UIScrollViewIndicatorStyleWhite;
    scroll.contentSize = CGSizeMake(CGRectGetWidth(frame), CGRectGetHeight(content.frame));
    [scroll addSubview:content];
    [self place:scroll];
    return scroll;
}

- (void)place:(UIView*)view {
    UIView* parent = _target ?: _panel;
    if (parent != _panel) {
        view.frame = CGRectOffset(view.frame, -CGRectGetMinX(parent.frame), -CGRectGetMinY(parent.frame));
    }
    [parent addSubview:view];
}

- (void)placeBehind:(UIView*)view {
    UIView* parent = _target ?: _panel;
    if (parent != _panel) {
        view.frame = CGRectOffset(view.frame, -CGRectGetMinX(parent.frame), -CGRectGetMinY(parent.frame));
    }
    [parent insertSubview:view atIndex:0];
}

- (UIView*)beginBlock:(CGRect)frame zoom:(BOOL)zoom {
    UIView* block = [[UIView alloc] initWithFrame:frame];
    [_panel addSubview:block];
    _target = block;
    if (!_fadeBlocks) _fadeBlocks = [NSMutableArray array];
    if (!_zoomBlocks) _zoomBlocks = [NSMutableArray array];
    [zoom ? _zoomBlocks : _fadeBlocks addObject:block];
    if (_windowFx) [self openFx:block zoom:zoom];
    return block;
}

- (void)openFx:(UIView*)view zoom:(BOOL)zoom {
    if (!zoom || ![self animatedWindows]) return;
    view.transform = CGAffineTransformMakeScale(kZoomFrom, kZoomFrom);
    [UIView animateWithDuration:kWindowFx
                          delay:0
                        options:UIViewAnimationOptionCurveLinear | UIViewAnimationOptionAllowUserInteraction
                     animations:^{
                         view.transform = CGAffineTransformIdentity;
                         view.alpha = 1;
                     }
                     completion:nil];
}

- (void)closeFx:(UIView*)view zoom:(BOOL)zoom {
    if (!view.superview) return;
    if (!zoom || ![self animatedWindows]) {
        [view removeFromSuperview];
        return;
    }
    const CGRect frame = [view.superview convertRect:view.frame toView:self];
    [view removeFromSuperview];
    view.frame = frame;
    view.userInteractionEnabled = NO;
    [self addSubview:view];
    [UIView animateWithDuration:kWindowFx
                          delay:0
                        options:UIViewAnimationOptionCurveLinear
                     animations:^{
                         if (zoom) {
                             view.transform = CGAffineTransformMakeScale(kZoomFrom, kZoomFrom);
                         } else {
                             view.alpha = 0;
                         }
                     }
                     completion:^(BOOL) {
                         [view removeFromSuperview];
                     }];
}

- (void)rebuildScreen {
    if (!_panel || _screen == GameUiScreenNone || _screen == GameUiScreenDialogue) return;
    _builtFrame = _panelRect;
    for (UIView* view in [_panel.subviews copy]) [view removeFromSuperview];
    for (UIView* view in [_overlay.subviews copy]) {
        if (view != _panel && view != _closeButton && view != _pauseLabel) [view removeFromSuperview];
    }

    _panel.frame = _panelRect;
    _panel.image = [self panelImage];
    _panel.backgroundColor = _panel.image || _screen == GameUiScreenInventory || _screen == GameUiScreenTrade ||
                                     _screen == GameUiScreenContainer || _screen == GameUiScreenSteal
                                 ? UIColor.clearColor
                                 : [UIColor colorWithWhite:0.02 alpha:0.78];
    _closeButton.frame = CGRectMake(CGRectGetMaxX(_panelRect) - kCloseSize - kCloseRight,
                                    CGRectGetMinY(_panelRect) + kCloseTop, kCloseSize, kCloseSize);
    const BOOL paused =
        [self dimsGame] && !_dead && _state.hud.bars.health_max > 0;
    _pauseLabel.hidden = !paused;
    _pauseLabel.image = paused ? [_assets.fontSmall imageForText:@"PAUSED"
                                                            scale:[self bodyScale] * 0.9
                                                            width:0
                                                            align:gp::TextAlign::Left]
                               : nil;
    const BOOL back = (_screen == GameUiScreenJournal && _journalEntry >= 0) || _screen == GameUiScreenLoad ||
                      _screen == GameUiScreenStartMenu || _screen == GameUiScreenSettings ||
                      (_screen == GameUiScreenMenu && _menuExt);
    [_closeButton setBackgroundImage:_assets.buttonSquare ?: _assets.slot forState:UIControlStateNormal];
    [_closeButton setBackgroundImage:_assets.buttonSquarePressed forState:UIControlStateHighlighted];
    _closeButton.backgroundColor = _assets.buttonSquare ? UIColor.clearColor : [UIColor colorWithWhite:0.02 alpha:0.68];
    UIImage* closeIcon = back ? (ui_asset(@"back", 2) ?: pack_icon(@"back"))
                              : (ui_asset(@"close", 2) ?: pack_icon(@"close"));
    if (closeIcon) closeIcon = padded_image(closeIcon, kCloseSize, kCloseIconPart);
    [_closeButton setImage:closeIcon ?: glyph_image(back ? GameUiGlyphBack : GameUiGlyphClose, kCloseGlyph,
                                                    ui_parchment())
                  forState:UIControlStateNormal];
    _closeButton.imageView.contentMode = UIViewContentModeScaleAspectFit;
    _closeButton.contentHorizontalAlignment = UIControlContentHorizontalAlignmentFill;
    _closeButton.contentVerticalAlignment = UIControlContentVerticalAlignmentFill;

#if TARGET_OS_MACCATALYST
    if ([self macPcScreen]) {
        [self macUpdatePixel];
        _panel.frame = self.bounds;
        _panel.image = nil;
        _panel.backgroundColor = UIColor.clearColor;
        _closeButton.hidden = YES;
        _pauseLabel.hidden = YES;
        if (_screen == GameUiScreenStatus) [self macBuildStatus];
        if (_screen == GameUiScreenJournal) [self macBuildJournal];
        if ([self macInventoryScreen]) [self macBuildInventory];
        if (_screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu) [self macBuildMenu];
        if (_screen == GameUiScreenDocument) [self macBuildDocument];
        if (_screen == GameUiScreenMap) [self macBuildMap];
        return;
    }
    _closeButton.hidden = NO;
#endif
    switch (_screen) {
        case GameUiScreenStatus: [self buildStatus]; break;
        case GameUiScreenJournal: [self buildJournal]; break;
        case GameUiScreenInventory: [self buildInventory]; break;
        case GameUiScreenTrade: [self buildTrade]; break;
        case GameUiScreenContainer:
        case GameUiScreenSteal: [self buildContainer]; break;
        case GameUiScreenMenu:
        case GameUiScreenStartMenu: [self buildMenu]; break;
        case GameUiScreenDocument: [self buildDocument]; break;
        case GameUiScreenLoad: [self buildLoadScreen]; break;
        case GameUiScreenMap: [self buildMap]; break;
        case GameUiScreenSettings: [self buildSettings]; break;
        default: break;
    }
}

- (UIImage*)panelImage {
    switch (_screen) {
        case GameUiScreenInventory:
        case GameUiScreenTrade:
        case GameUiScreenSteal:
        case GameUiScreenContainer: return nil;
        default: return _assets.panel;
    }
}

- (void)buildStatus {
    const CGRect area = [self contentRect];
    UIView* content = [[UIView alloc] initWithFrame:area];
    const CGFloat scale = [self bodyScale];
    const CGFloat pitch = [self rowPitch];
    CGFloat bottom = 0;
    for (int column = 0; column < 2; ++column) {
        const std::vector<gp::UiSection>& sections = column == 0 ? _state.status.left : _state.status.right;
        for (size_t index = 0; index < sections.size(); ++index) {
            const gp::UiSection& section = sections[index];
            const CGFloat x = [self vw:section.x];
            const CGFloat width = std::min([self vw:section.width], CGRectGetWidth(area) - x);
            if (!section.title.empty()) {
                const CGFloat y = [self vh:section.y];
                const CGFloat titleX = section.title_width > 0 ? [self vw:section.title_x] : x;
                const CGFloat titleWidth = section.title_width > 0 ? [self vw:section.title_width] : width;
                UIImageView* title = [self imageViewWith:[_assets.fontSmall imageForText:ui_string(section.title)
                                                                                   scale:scale
                                                                                   width:titleWidth
                                                                                   align:gp::TextAlign::Center]
                                                   color:ui_parchment()];
                title.frame = CGRectMake(titleX, y, titleWidth, pitch);
                [content addSubview:title];
                bottom = std::max(bottom, y + pitch);
            }
            for (const gp::UiRow& row : section.rows) {
                const CGFloat extraX = row.extra_x > 0 ? [self vw:row.extra_x - section.x] : width * 0.55;
                UIImage* image = [_assets.fontSmall imageForRow:ui_string(row.label)
                                                          extra:ui_string(row.extra)
                                                        extraAt:extraX
                                                          value:ui_string(row.value)
                                                          scale:scale
                                                          width:width];
                UIImageView* view = [self imageViewWith:image color:ui_parchment()];
                const CGFloat y = [self vh:row.y];
                view.frame = CGRectMake(x, y, width, pitch);
                [content addSubview:view];
                bottom = std::max(bottom, y + pitch);
            }
        }
    }
    content.frame = CGRectMake(0, 0, CGRectGetWidth(area), std::max(bottom, CGRectGetHeight(area)));
    [self addStatusDividers];
    [self scrollViewIn:area content:content];
}

- (void)addStatusDividers {
    [self addVerticalDividerAt:kStatusDividerX];
    const std::vector<gp::UiSection>& sections = _state.status.left;
    for (size_t index = 1; index < sections.size(); ++index) {
        if (sections[index].title.empty()) continue;
        [self addHorizontalDivider:_assets.dividerHorizontal
                                at:sections[index].y - kStatusDividerAbove
                              from:kDividerLeft
                                to:kStatusDividerX];
    }
}

- (void)addVerticalDividerAt:(int32_t)x {
    UIImage* image = _assets.dividerVertical;
    const CGFloat width = image ? std::round(image.size.width * CGRectGetHeight(_panelRect) / kDividerPixels) : 1;
    const CGFloat top = [self vy:kDividerTop];
    UIImageView* line = [[UIImageView alloc] initWithImage:image];
    line.frame = CGRectMake(std::round([self vx:x] - width * 0.5), top, width, [self vy:kDividerBottom] - top);
    if (!image) line.backgroundColor = [ui_gold() colorWithAlphaComponent:0.35];
    [_panel addSubview:line];
}

- (void)addHorizontalDivider:(UIImage*)image at:(int32_t)y from:(int32_t)left to:(int32_t)right {
    const CGFloat height = image ? std::round(image.size.height * CGRectGetHeight(_panelRect) / kDividerPixels) : 1;
    UIImageView* line = [[UIImageView alloc] initWithImage:image];
    line.frame = CGRectMake([self vx:left], std::round([self vy:y] - height * 0.5), [self vx:right] - [self vx:left],
                            height);
    if (!image) line.backgroundColor = [ui_gold() colorWithAlphaComponent:0.35];
    [_panel addSubview:line];
}

- (void)buildJournal {
    if (_journalEntry >= 0) {
        [self buildJournalEntry];
        return;
    }
    const gp::UiJournal& journal = _state.journal;
    const CGFloat scale = [self bodyScale];
    const CGFloat pitch = [self rowPitch];
    const CGFloat tabX = [self vx:kJournalTabX];
    const CGFloat tabWidth = [self vw:kJournalTabWidth];
    const CGFloat tabHeight = [self vh:kJournalTabHeight];
    const BOOL cells = _assets.tabCell != nil;
    for (NSInteger i = 0; i < NSInteger(gp::UiLogTab::Count); ++i) {
        const CGFloat tabY = [self vy:kJournalTabTop] + i * tabHeight;
        if (cells) {
            const BOOL first = i == 0 && _assets.tabCellTop;
            UIImageView* cell = [[UIImageView alloc] initWithImage:first ? _assets.tabCellTop : _assets.tabCell];
            const CGFloat cellY = first ? [self vy:kJournalFirstCellTop] : tabY;
            cell.frame = CGRectMake([self vx:kDividerLeft], cellY, [self vx:kJournalDividerX] - [self vx:kDividerLeft],
                                    tabY + tabHeight - cellY);
            [_panel addSubview:cell];
        }
        UIButton* tab = [UIButton buttonWithType:UIButtonTypeCustom];
        tab.frame = CGRectMake(tabX, tabY, tabWidth, tabHeight);
        tab.tag = i;
        if (!cells) [tab setBackgroundImage:_assets.tab forState:UIControlStateNormal];
        UIImage* image = [_assets.fontSmall imageForText:ui_string(journal.tab_titles[size_t(i)])
                                                   scale:scale
                                                   width:tabWidth - 8
                                                   align:gp::TextAlign::Center];
        UIImageView* label = [self imageViewWith:image color:i == _journalTab ? ui_bright() : ui_parchment()];
        label.frame = CGRectMake(4, (CGRectGetHeight(tab.bounds) - image.size.height) * 0.5, tabWidth - 8,
                                 image.size.height);
        label.userInteractionEnabled = NO;
        [tab addSubview:label];
        [tab addTarget:self action:@selector(selectJournalTab:) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:tab];
    }

    [self addVerticalDividerAt:kJournalDividerX];
    [self addHorizontalDivider:_assets.dividerPlain ?: _assets.dividerHorizontal
                            at:kJournalInfoDividerY
                          from:kDividerLeft
                            to:kJournalDividerX];

    NSArray<NSString*>* infoLabels = @[ ui_string(journal.day_label), ui_string(journal.time_label) ];
    NSArray<NSString*>* infoValues = @[
        [NSString stringWithFormat:@"%d", journal.day],
        [NSString stringWithFormat:@"%02d:%02d", journal.hour, journal.minute]
    ];
    const CGFloat infoWidth = [self vw:kJournalInfoWidth];
    for (NSUInteger i = 0; i < infoLabels.count; ++i) {
        const CGFloat y = [self vy:kJournalInfoY + int32_t(i) * kJournalInfoPitch];
        UIImageView* label = [self imageViewWith:[_assets.fontSmall imageForText:infoLabels[i]
                                                                           scale:scale
                                                                           width:infoWidth
                                                                           align:gp::TextAlign::Left]
                                           color:ui_parchment()];
        label.frame = CGRectMake([self vx:kJournalInfoLabelX], y, infoWidth, pitch);
        [_panel addSubview:label];
        UIImageView* value = [self imageViewWith:[_assets.fontSmall imageForText:infoValues[i]
                                                                           scale:scale
                                                                           width:infoWidth
                                                                           align:gp::TextAlign::Left]
                                           color:ui_parchment()];
        value.frame = CGRectMake([self vx:kJournalInfoValueX], y, infoWidth, pitch);
        [_panel addSubview:value];
    }

    const CGFloat listX = [self vx:kJournalListX];
    const CGFloat listWidth = [self vw:kJournalListWidth];
    const CGRect listFrame = CGRectMake(listX, [self vy:kJournalTabTop], listWidth, [self vh:kJournalListHeight]);
    UIView* content = [[UIView alloc] initWithFrame:CGRectMake(0, 0, listWidth, 0)];
    const std::vector<gp::UiLogEntry>& entries = _state.journal.tabs[size_t(_journalTab)];
    CGFloat top = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        UIImage* image = [_assets.fontSmall imageForText:ui_string(entries[i].title)
                                                   scale:scale
                                                   width:listWidth - 16
                                                   align:gp::TextAlign::Left];
        UIImageView* label = [self imageViewWith:image color:ui_bright()];
        const CGFloat height = std::max(pitch, image.size.height);
        label.frame = CGRectMake(8, 0, listWidth - 16, height);
        label.userInteractionEnabled = NO;
        button.frame = CGRectMake(0, top, listWidth, height + 4);
        button.tag = NSInteger(i);
        [button addSubview:label];
        [button addTarget:self action:@selector(selectJournalEntry:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
        top += height + 6;
    }
    content.frame = CGRectMake(0, 0, listWidth, std::max(top, CGRectGetHeight(listFrame)));
    [self scrollViewIn:listFrame content:content];
}

- (void)buildJournalEntry {
    const std::vector<gp::UiLogEntry>& entries = _state.journal.tabs[size_t(_journalTab)];
    if (_journalEntry >= NSInteger(entries.size())) {
        _journalEntry = -1;
        [self buildJournal];
        return;
    }
    const gp::UiLogEntry& entry = entries[size_t(_journalEntry)];
    const CGFloat scale = [self bodyScale];
    const CGFloat pitch = [self rowPitch];
    const CGFloat x = virtual_w(_panelRect, 700);
    const CGFloat width = virtual_w(_panelRect, 6800);
    const CGRect frame = CGRectMake(x, virtual_h(_panelRect, 700), width, virtual_h(_panelRect, 6700));
    UIView* content = [[UIView alloc] initWithFrame:CGRectMake(0, 0, width, 0)];
    UIImage* titleImage = [_assets.fontSmall imageForText:ui_string(entry.title)
                                                    scale:scale * 1.25
                                                    width:width
                                                    align:gp::TextAlign::Center];
    UIImageView* title = [self imageViewWith:titleImage color:ui_gold()];
    title.frame = CGRectMake(0, 0, width, titleImage.size.height);
    [content addSubview:title];
    CGFloat top = titleImage.size.height + pitch;
    for (const std::string& note : entry.notes) {
        UIImage* image = [_assets.fontSmall imageForText:ui_string(note)
                                                   scale:scale
                                                   width:width
                                                   align:gp::TextAlign::Left];
        UIImageView* line = [self imageViewWith:image color:ui_parchment()];
        line.frame = CGRectMake(0, top, width, image.size.height);
        [content addSubview:line];
        top += image.size.height + pitch * 0.6;
    }
    content.frame = CGRectMake(0, 0, width, std::max(top, CGRectGetHeight(frame)));
    [self scrollViewIn:frame content:content];
}

- (void)selectJournalTab:(UIButton*)sender {
    _journalTab = sender.tag;
    _journalEntry = -1;
    [self rebuildScreen];
}

- (void)selectJournalEntry:(UIButton*)sender {
    _journalEntry = sender.tag;
    [self rebuildScreen];
}

- (std::vector<const gp::UiItem*>)visibleItems {
    std::vector<const gp::UiItem*> out;
    for (const gp::UiItem& item : _state.inventory.items) {
        if (_inventoryCategory >= 0 && NSInteger(item.category) != _inventoryCategory) continue;
        out.push_back(&item);
    }
    return out;
}

- (UIButton*)slotButtonWithItem:(const gp::UiItem*)item frame:(CGRect)frame selected:(BOOL)selected {
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = frame;
    UIImage* background = _assets.slot;
    if (item && item->equipped) background = _assets.slotEquipped;
    if (selected && !_assets.cellsFromPort) background = _assets.slotFocus ?: _assets.slotEquipped;
    [button setBackgroundImage:background forState:UIControlStateNormal];
    if (selected && _assets.cellsFromPort && _assets.slotFocus) {
        UIImageView* overlay = [[UIImageView alloc] initWithImage:_assets.slotFocus];
        overlay.frame = button.bounds;
        overlay.userInteractionEnabled = NO;
        [button addSubview:overlay];
    }
    if (!_assets.cellsFromPort) button.backgroundColor = [UIColor colorWithWhite:0.02 alpha:kSlotShade];
    if (!item || item->item < 0) return button;
    UIImage* icon = [_icons iconForItem:*item];
    if (icon) {
        UIImageView* view = [[UIImageView alloc] initWithImage:icon];
        view.contentMode = UIViewContentModeScaleAspectFit;
        view.frame = CGRectInset(button.bounds, 4, 4);
        view.userInteractionEnabled = NO;
        [button addSubview:view];
    } else {
        UIImage* name = [_assets.fontSmall imageForText:ui_string(item->name)
                                                  scale:[self bodyScale] * 0.85
                                                  width:CGRectGetWidth(frame) - 8
                                                  align:gp::TextAlign::Center];
        UIImageView* label = [self imageViewWith:name color:ui_parchment()];
        label.frame = CGRectMake(4, (CGRectGetHeight(frame) - name.size.height) * 0.5, CGRectGetWidth(frame) - 8,
                                 name.size.height);
        label.userInteractionEnabled = NO;
        [button addSubview:label];
    }
    if (item->amount > 1) {
        UIImage* count = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"%d", item->amount]
                                                   scale:[self bodyScale] * 0.85
                                                   width:CGRectGetWidth(frame) - 8
                                                   align:gp::TextAlign::Right];
        UIImageView* badge = [self imageViewWith:count color:ui_gold()];
        badge.frame = CGRectMake(4, CGRectGetHeight(frame) - count.size.height - 3, CGRectGetWidth(frame) - 8,
                                 count.size.height);
        badge.userInteractionEnabled = NO;
        [button addSubview:badge];
    }
    return button;
}

- (void)buildInventory {
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat gridWidth = kSlotSize * 3 + kSlotGap * 2;
    const CGFloat railRight = CGRectGetMaxX(safe) - kSlotGap;
    const CGFloat gridX = railRight - kRailWidth - kSlotGap - gridWidth;
    const CGFloat titleTop = std::round(height * 0.028);
    const CGFloat titleHeight = std::round(height * 0.065);
    const CGFloat gridTop = std::round(height * 0.105);
    const CGFloat gridBottom = CGRectGetMaxY(safe) - kSlotGap;
    const CGRect frame = CGRectMake(gridX, 0, railRight - gridX, height);
    _panelRect = frame;
    _builtFrame = frame;
    _panel.frame = frame;
    _panel.image = nil;
    _closeButton.frame = CGRectMake(std::round(railRight - (kRailWidth + titleHeight) * 0.5), titleTop, titleHeight,
                                    titleHeight);

    const std::vector<const gp::UiItem*> items = [self visibleItems];
    const gp::UiItem* selected =
        _inventorySelection >= 0 && _inventorySelection < NSInteger(items.size()) ? items[size_t(_inventorySelection)]
                                                                                 : nullptr;
    [self buildInventoryTitle:CGRectInset(CGRectMake(0, titleTop, gridWidth, titleHeight), -kTitleOverhang, 0) item:nullptr];

    const CGRect gridFrame = CGRectMake(0, gridTop, gridWidth, gridBottom - gridTop);
    const NSInteger fits =
        std::max<NSInteger>(1, NSInteger((CGRectGetHeight(gridFrame) + kSlotGap) / (kSlotSize + kSlotGap)));
    const NSInteger rows = std::max(fits, NSInteger((items.size() + 2) / 3));
    UIView* content = [[UIView alloc] initWithFrame:CGRectMake(0, 0, gridWidth, rows * (kSlotSize + kSlotGap))];
    for (NSInteger i = 0; i < rows * 3; ++i) {
        const CGRect slot = CGRectMake((i % 3) * (kSlotSize + kSlotGap), (i / 3) * (kSlotSize + kSlotGap), kSlotSize,
                                       kSlotSize);
        const gp::UiItem* item = i < NSInteger(items.size()) ? items[size_t(i)] : nullptr;
        UIButton* button = [self slotButtonWithItem:item frame:slot selected:item && i == _inventorySelection];
        button.tag = i;
        button.userInteractionEnabled = item != nullptr;
        if (item) [self addSlotMarkTo:button item:*item];
        [button addTarget:self action:@selector(selectItem:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
    }
    UIScrollView* grid = [self scrollViewIn:gridFrame content:content];
    if (CGRectGetHeight(content.frame) > CGRectGetHeight(gridFrame) + 1) {
        if (UIImage* sprite = _assets.gridMore) {
            UIImageView* more = [[UIImageView alloc] initWithImage:sprite];
            more.frame = CGRectMake(std::round((gridWidth - sprite.size.width) * 0.5),
                                    std::round(CGRectGetMinY(gridFrame) + [self lastVisibleRowBottom:gridFrame] -
                                               sprite.size.height),
                                    sprite.size.width, sprite.size.height);
            more.userInteractionEnabled = NO;
            [_panel addSubview:more];
        } else {
            UIImageView* more =
                [[UIImageView alloc] initWithImage:glyph_image(GameUiGlyphDown, kChevron, ui_parchment())];
            more.frame = CGRectMake((gridWidth - kChevron) * 0.5, CGRectGetMaxY(gridFrame) - kChevron - 2, kChevron,
                                    kChevron);
            more.alpha = 0.75;
            [_panel addSubview:more];
        }
    }
    (void)grid;

    [self buildCategoryRailAt:gridWidth + kRailGap top:std::round(height * kRailTopPart)];

    const CGFloat equipRight = [self buildEquipmentColumn:safe top:gridTop bottom:gridBottom];
    [self buildQuickRows:safe from:equipRight to:gridX];
    if (selected && _slotPicking) {
        [self buildSlotPickTitle];
    } else if (selected) {
        [self buildItemPanel:*selected];
    }
}

- (CGFloat)lastVisibleRowBottom:(CGRect)gridFrame {
    const CGFloat pitch = kSlotSize + kSlotGap;
    const NSInteger rows = std::max<NSInteger>(1, NSInteger((CGRectGetHeight(gridFrame) + kSlotGap) / pitch));
    return rows * pitch - kSlotGap;
}

- (CGRect)itemPanelFrame {
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    return CGRectMake(std::round(width * kItemPanelLeft), std::round(height * kItemPanelTop),
                      std::round(width * (kItemPanelRight - kItemPanelLeft)),
                      std::round(height * (kItemPanelBottom - kItemPanelTop)));
}

- (void)buildSlotPickTitle {
    const CGRect frame = [self itemPanelFrame];
    UIImage* image = [_assets.fontSmall imageForText:@"Select a slot"
                                               scale:[self dialogueScale]
                                               width:CGRectGetWidth(frame)
                                               align:gp::TextAlign::Center];
    UIImageView* title = [self imageViewWith:image color:ui_parchment()];
    title.frame = CGRectMake(CGRectGetMinX(frame), CGRectGetMinY(frame) + kItemTitleTop, CGRectGetWidth(frame),
                             image.size.height);
    [_overlay insertSubview:title belowSubview:_panel];
}

- (void)buildInventoryTitle:(CGRect)frame item:(const gp::UiItem*)item {
    UIImageView* header = [[UIImageView alloc] initWithImage:_assets.titleBar];
    header.frame = frame;
    [_panel addSubview:header];
    NSString* text = nil;
    if (item) {
        text = item->amount > 1 ? [NSString stringWithFormat:@"%@: %d", ui_string(item->name), item->amount]
                                : ui_string(item->name);
    } else {
        text = [NSString stringWithFormat:@"%@: %d",
                                          _state.inventory.currency.empty() ? @"Gold"
                                                                            : ui_string(_state.inventory.currency),
                                          _state.inventory.gold];
    }
    UIImage* image = [_assets.fontSmall imageForText:text
                                               scale:[self dialogueScale]
                                               width:CGRectGetWidth(frame) - 12
                                               align:gp::TextAlign::Center];
    UIImageView* label = [self imageViewWith:image color:ui_parchment()];
    label.frame = CGRectMake(CGRectGetMinX(frame) + 6, CGRectGetMinY(frame) + (CGRectGetHeight(frame) -
                                                                               image.size.height) * 0.5,
                             CGRectGetWidth(frame) - 12, image.size.height);
    [_panel addSubview:label];
}

- (NSInteger)slotMarkFor:(const gp::UiItem&)item {
    if (item.item < 0) return -1;
    if (item.equipped) {
        switch (item.kind) {
            case gp::ItemKind::MeleeOneHanded:
            case gp::ItemKind::MeleeTwoHanded: return 0;
            case gp::ItemKind::Bow:
            case gp::ItemKind::Crossbow: return 1;
            default: break;
        }
    }
    for (size_t i = 0; i < kQuickSlots; ++i) {
        if (_quick[i] == item.item) return NSInteger(i) + 2;
    }
    return -1;
}

- (void)addSlotMarkTo:(UIButton*)button item:(const gp::UiItem&)item {
    const NSInteger mark = [self slotMarkFor:item];
    if (mark < 0) return;
    UIImageView* badge = nil;
    if (_assets.numerals) {
        badge = [[UIImageView alloc] initWithImage:_assets.numerals[NSUInteger(mark)]];
        badge.frame = CGRectMake(kSlotMarkX, kSlotMarkY, badge.image.size.width, badge.image.size.height);
    } else {
        if (mark < 2) return;
        UIImage* image = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"%ld", long(mark - 1)]
                                                   scale:[self bodyScale] * 0.8
                                                   width:CGRectGetWidth(button.bounds) - 6
                                                   align:gp::TextAlign::Left];
        badge = [self imageViewWith:image color:ui_gold()];
        badge.frame = CGRectMake(3, 2, CGRectGetWidth(button.bounds) - 6, image.size.height);
    }
    badge.userInteractionEnabled = NO;
    [button addSubview:badge];
}

- (CGFloat)buildEquipmentColumn:(CGRect)safe top:(CGFloat)top bottom:(CGFloat)bottom {
    const std::vector<gp::UiItem>& equipment = _state.inventory.equipment;
    const size_t count = equipment.size() > 6 && equipment[6].item < 0 ? 6 : equipment.size();
    if (count == 0) return CGRectGetMinX(safe);
    const CGFloat size = std::min(kSlotSize, (bottom - top + kSlotGap) / CGFloat(count) - kSlotGap);
    const CGFloat x = CGRectGetMinX(safe) + std::round(CGRectGetWidth(self.bounds) * 0.030);
    UIView* column = [[UIView alloc] initWithFrame:CGRectMake(x, top, size, bottom - top)];
    for (size_t i = 0; i < count; ++i) {
        const CGRect slot = CGRectMake(0, i * (size + kSlotGap), size, size);
        UIButton* button = [self slotButtonWithItem:&equipment[i] frame:slot selected:NO];
        if (equipment[i].item >= 0) {
            const std::vector<const gp::UiItem*> visible = [self visibleItems];
            const BOOL picked = _inventorySelection >= 0 && _inventorySelection < NSInteger(visible.size()) &&
                                visible[size_t(_inventorySelection)]->item == equipment[i].item;
            [button setBackgroundImage:picked ? (_assets.slotPicked ?: _assets.slot) : _assets.slot
                              forState:UIControlStateNormal];
        }
        if (equipment[i].item < 0) {
            UIImage* ghost = pack_icon_any(equip_icon_names(i));
            if (ghost && ghost.size.width > 0 && ghost.size.height > 0) {
                const CGFloat fit = std::min<CGFloat>(
                    1, std::min(size / ghost.size.width, size / ghost.size.height));
                const CGSize shown = CGSizeMake(ghost.size.width * fit, ghost.size.height * fit);
                UIImageView* view = [[UIImageView alloc] initWithImage:ghost];
                view.contentMode = UIViewContentModeScaleAspectFit;
                view.frame = CGRectMake(std::round((size - shown.width) * 0.5), std::round((size - shown.height) * 0.5),
                                        shown.width, shown.height);
                view.alpha = kEquipGhostAlpha;
                view.userInteractionEnabled = NO;
                [button addSubview:view];
            }
        }
        button.userInteractionEnabled = NO;
        [column addSubview:button];
    }
    [_overlay insertSubview:column belowSubview:_panel];
    return x + size;
}

- (BOOL)spellRowVisible {
    return !_state.inventory.spells.empty() && _inventoryCategory == NSInteger(gp::UiItemCategory::Runes);
}

- (void)buildQuickRows:(CGRect)safe from:(CGFloat)left to:(CGFloat)right {
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat centre = (left + right) * 0.5;
    const BOOL spells = [self spellRowVisible];
    [self buildRoundRow:spells ? @"Magic Circle" : @"Hotbar"
                 centre:centre
                      y:std::round(height * 0.86)
                  label:std::round(height * 0.775)
                  count:spells ? _state.inventory.spells.size() : kQuickSlots
                  spell:spells];
}

- (void)buildRoundRow:(NSString*)title
               centre:(CGFloat)centre
                    y:(CGFloat)y
                label:(CGFloat)labelY
                count:(size_t)count
                spell:(BOOL)spell {
    if (count == 0) return;
    const CGFloat width = count * kQuickSlot + (count - 1) * kQuickGap;
    const CGFloat left = std::round(centre - width * 0.5);
    UIImage* caption = [_assets.fontSmall imageForText:title
                                                 scale:[self bodyScale]
                                                 width:std::max<CGFloat>(width, 120)
                                                 align:gp::TextAlign::Center];
    UIImageView* label = [self imageViewWith:caption color:_slotPicking && !spell ? ui_quiet() : ui_parchment()];
    label.frame = CGRectMake(std::round(centre - std::max<CGFloat>(width, 120) * 0.5), labelY,
                             std::max<CGFloat>(width, 120), caption.size.height);
    [_overlay insertSubview:label belowSubview:_panel];
    for (size_t i = 0; i < count; ++i) {
        const gp::UiItem* item = nullptr;
        if (spell) {
            item = _state.inventory.spells[i].item >= 0 ? &_state.inventory.spells[i] : nullptr;
        } else {
            item = [self itemWithId:_quick[i]];
        }
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(left + i * (kQuickSlot + kQuickGap), y - kQuickSlot * 0.5, kQuickSlot, kQuickSlot);
        UIImage* back = spell ? (item ? _assets.spellSlotEquipped : _assets.spellSlot)
                              : (item ? _assets.quickSlotFilled : _assets.quickSlot);
        if (_assets.quickEmpty) back = _assets.quickEmpty;
        if (back) {
            [button setBackgroundImage:back forState:UIControlStateNormal];
        } else {
            button.layer.cornerRadius = kQuickSlot * 0.5;
            button.clipsToBounds = YES;
            button.backgroundColor = [UIColor colorWithWhite:0.04 alpha:0.75];
            button.layer.borderWidth = 1;
            button.layer.borderColor = (item ? ui_gold() : ui_dim()).CGColor;
        }
        button.tag = NSInteger(i);
        UIImage* icon = item ? [_icons iconForItem:*item] : nil;
        UIImage* ghost = spell ? _assets.spellGhost : _assets.quickGhost;
        if (icon) {
            UIImageView* view = [[UIImageView alloc] initWithImage:icon];
            view.contentMode = UIViewContentModeScaleAspectFit;
            view.frame = CGRectInset(button.bounds, 4, 4);
            view.userInteractionEnabled = NO;
            [button addSubview:view];
        } else if (!item && ghost) {
            UIImageView* view = [[UIImageView alloc] initWithImage:ghost];
            view.contentMode = UIViewContentModeCenter;
            view.frame = button.bounds;
            view.userInteractionEnabled = NO;
            [button addSubview:view];
        } else {
            UIImage* text = [_assets.fontSmall imageForText:item ? ui_string(item->name)
                                                                 : [NSString stringWithFormat:@"%zu", i + 1]
                                                      scale:[self bodyScale] * (item ? 0.75 : 1.0)
                                                      width:kQuickSlot - 6
                                                      align:gp::TextAlign::Center];
            UIImageView* caption2 = [self imageViewWith:text color:item ? ui_parchment() : ui_dim()];
            caption2.frame = CGRectMake(3, (kQuickSlot - std::min(text.size.height, kQuickSlot - 4)) * 0.5,
                                        kQuickSlot - 6, std::min(text.size.height, kQuickSlot - 4));
            caption2.userInteractionEnabled = NO;
            [button addSubview:caption2];
        }
        [button addTarget:self action:spell ? @selector(tapSpellSlot:) : @selector(tapQuickSlot:)
         forControlEvents:UIControlEventTouchUpInside];
        [_overlay insertSubview:button belowSubview:_panel];
    }
}

- (const gp::UiItem*)itemWithId:(int32_t)item {
    if (item < 0) return nullptr;
    for (const gp::UiItem& candidate : _state.inventory.items) {
        if (candidate.item == item) return &candidate;
    }
    return nullptr;
}

- (void)tapSpellSlot:(UIButton*)sender {
    const std::vector<const gp::UiItem*> items = [self visibleItems];
    if (!_slotPicking || _inventorySelection < 0 || _inventorySelection >= NSInteger(items.size())) return;
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(uiEquipSpell:slot:)]) {
        [source uiEquipSpell:items[size_t(_inventorySelection)]->item slot:sender.tag];
    }
    _inventorySelection = -1;
    _slotPicking = NO;
    [self refresh];
}

- (void)tapQuickSlot:(UIButton*)sender {
    const size_t slot = size_t(sender.tag);
    if (slot >= kQuickSlots) return;
    const std::vector<const gp::UiItem*> items = [self visibleItems];
    if (_slotPicking && _inventorySelection >= 0 && _inventorySelection < NSInteger(items.size())) {
        const int32_t item = items[size_t(_inventorySelection)]->item;
        for (size_t i = 0; i < kQuickSlots; ++i) {
            if (_quick[i] == item) _quick[i] = -1;
        }
        _quick[slot] = item;
        _inventorySelection = -1;
        _slotPicking = NO;
    } else if (_quick[slot] >= 0) {
        [self runItemAction:GameUiItemActionUse item:_quick[slot]];
        return;
    }
    [self rebuildScreen];
}

- (void)buildItemPanel:(const gp::UiItem&)item {
    const CGRect frame = [self itemPanelFrame];
    const CGFloat width = CGRectGetWidth(frame);
    const CGFloat height = CGRectGetHeight(frame);
    const CGFloat scale = [self dialogueScale];
    UIView* box = [[UIView alloc] initWithFrame:frame];
    box.backgroundColor = [UIColor colorWithWhite:0 alpha:kItemPanelShade];

    if (UIImage* icon = [_icons iconForItem:item]) {
        const CGFloat modelWidth = std::round(width * kItemModelWidth);
        const CGFloat modelHeight = std::round(height * kItemModelHeight);
        UIImageView* view = [[UIImageView alloc] initWithImage:icon];
        view.contentMode = UIViewContentModeScaleAspectFit;
        view.frame = CGRectMake(std::round(width * kItemModelX - modelWidth * 0.5),
                                std::round(height * kItemModelY - modelHeight * 0.5), modelWidth, modelHeight);
        view.userInteractionEnabled = NO;
        [box addSubview:view];
    }

    UIImage* title = [_assets.fontSmall imageForText:ui_string(item.name)
                                               scale:scale
                                               width:width
                                               align:gp::TextAlign::Center];
    UIImageView* name = [self imageViewWith:title color:ui_gold()];
    name.frame = CGRectMake(0, kItemTitleTop, width, title.size.height);
    [box addSubview:name];

    const CGFloat divider = std::round(height * kItemDividerPart);
    const CGFloat rowScale = scale * kItemRowPart;
    const CGFloat rowWidth = width - kItemRowLeft - kItemRowRight;
    const CGFloat pitch = [_assets.fontSmall lineHeight:rowScale];
    CGFloat y = divider - kItemRowGap - pitch * CGFloat(item.info.size());
    for (const gp::UiRow& row : item.info) {
        UIImage* image = [_assets.fontSmall imageForRow:ui_string(row.label)
                                                  extra:@""
                                                extraAt:0
                                                  value:ui_string(row.value)
                                                  scale:rowScale
                                                  width:rowWidth];
        UIImageView* line = [self imageViewWith:image color:ui_parchment()];
        line.frame = CGRectMake(kItemRowLeft, std::round(y), rowWidth, image.size.height);
        [box addSubview:line];
        y += pitch;
    }

    UIView* rule = [[UIView alloc] initWithFrame:CGRectMake(0, divider, width, 1.0 / 3.0)];
    rule.backgroundColor = ui_parchment();
    [box addSubview:rule];

    const CGFloat buttonsCentre = std::round((divider + height) * 0.5);
    [self addItemButtons:box centre:buttonsCentre width:width item:item];
    if (_assets.dropIcon && _assets.buttonSquare && [self canItemAction:GameUiItemActionDrop item:item.item]) {
        UIButton* draw = [UIButton buttonWithType:UIButtonTypeCustom];
        draw.frame = CGRectMake(width - kItemSquareRight - kItemButtonHeight,
                                std::round(buttonsCentre - kItemButtonHeight * 0.5), kItemButtonHeight,
                                kItemButtonHeight);
        [draw setBackgroundImage:_assets.buttonSquare forState:UIControlStateNormal];
        if (_assets.buttonSquarePressed) {
            [draw setBackgroundImage:_assets.buttonSquarePressed forState:UIControlStateHighlighted];
        }
        [draw setImage:padded_image(_assets.dropIcon, kItemButtonHeight, kItemSquareIconPart) forState:UIControlStateNormal];
        if (_assets.dropIconPressed) {
            [draw setImage:padded_image(_assets.dropIconPressed, kItemButtonHeight, kItemSquareIconPart)
                  forState:UIControlStateHighlighted];
        }
        draw.contentHorizontalAlignment = UIControlContentHorizontalAlignmentFill;
        draw.contentVerticalAlignment = UIControlContentVerticalAlignmentFill;
        draw.imageView.contentMode = UIViewContentModeScaleAspectFit;
        draw.tag = item.item;
        [draw addTarget:self action:@selector(dropItem:) forControlEvents:UIControlEventTouchUpInside];
        [box addSubview:draw];
    }
    [_overlay insertSubview:box belowSubview:_panel];
}

- (void)dropItem:(UIButton*)sender {
    _slotPicking = NO;
    [self runItemAction:GameUiItemActionDrop item:int32_t(sender.tag)];
}

- (void)drawWeapon {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiDrawWeapon)]) return;
    [self closeScreen];
    [source uiDrawWeapon];
}

- (BOOL)quickSlotHolds:(int32_t)item {
    for (size_t i = 0; i < kQuickSlots; ++i) {
        if (_quick[i] == item && item >= 0) return YES;
    }
    return NO;
}

- (void)addItemButtons:(UIView*)content centre:(CGFloat)centre width:(CGFloat)width item:(const gp::UiItem&)item {
    NSMutableArray<NSNumber*>* actions = [NSMutableArray array];
    NSMutableArray<NSString*>* labels = [NSMutableArray array];
    const NSInteger category = NSInteger(item.category) + 1;
    const BOOL consumable = item.category == gp::UiItemCategory::Food || item.category == gp::UiItemCategory::Potions;
    const BOOL equippable = category <= kEquipCategories && item.kind != gp::ItemKind::Ammo &&
                            item.kind != gp::ItemKind::Misc;
    const BOOL usable = category > kUseCategoryAbove;
    const BOOL equipped = consumable ? [self quickSlotHolds:item.item] : item.equipped;
    if (usable) {
        [actions addObject:@(GameUiItemActionUse)];
        [labels addObject:@"Use"];
    }
    if (equippable && equipped) {
        [actions addObject:@(consumable ? kItemButtonClearSlot : GameUiItemActionUnequip)];
        [labels addObject:@"Unequip"];
    }
    const BOOL spell = item.kind == gp::ItemKind::Rune || item.kind == gp::ItemKind::Scroll;
    const BOOL armorOrAmulet = item.category == gp::UiItemCategory::Armor || item.kind == gp::ItemKind::Amulet;
    if (equipped && !armorOrAmulet) {
        [actions addObject:@(kItemButtonPickSlot)];
        [labels addObject:@"Move"];
    } else if (equippable && !equipped) {
        [actions addObject:@(consumable || spell ? kItemButtonPickSlot : GameUiItemActionEquip)];
        [labels addObject:@"Equip"];
    }
    CGFloat x = kItemButtonInset;
    for (NSUInteger i = 0; i < actions.count; ++i) {
        UIImage* image = [_assets.fontSmall imageForText:labels[i]
                                                   scale:[self dialogueScale]
                                                   width:0
                                                   align:gp::TextAlign::Left];
        const CGFloat buttonWidth = std::max(kItemButtonMin, std::ceil(image.size.width) + kItemButtonPad * 2);
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(x, std::round(centre - kItemButtonHeight * 0.5), buttonWidth, kItemButtonHeight);
        button.tag = actions[i].integerValue;
        [button setBackgroundImage:_assets.itemButton ?: _assets.tab forState:UIControlStateNormal];
        if (_assets.itemButtonPressed) {
            [button setBackgroundImage:_assets.itemButtonPressed forState:UIControlStateHighlighted];
        }
        UIImageView* label = [self imageViewWith:image color:ui_parchment()];
        label.frame = CGRectMake(std::round((buttonWidth - image.size.width) * 0.5),
                                 std::round((kItemButtonHeight - image.size.height) * 0.5), image.size.width,
                                 image.size.height);
        label.userInteractionEnabled = NO;
        [button addSubview:label];
        [button addTarget:self action:@selector(tapItemButton:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
        x += buttonWidth + kItemButtonGap;
    }
}

- (BOOL)canItemAction:(GameUiItemAction)action item:(int32_t)item {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiCanItemAction:item:)]) return NO;
    return [source uiCanItemAction:action item:item];
}

- (void)runItemAction:(GameUiItemAction)action item:(int32_t)item {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(uiItemAction:item:)]) [source uiItemAction:action item:item];
    _inventorySelection = -1;
    [self refresh];
    [self pollContainer];
}

- (void)tapItemButton:(UIButton*)sender {
    const std::vector<const gp::UiItem*> items = [self visibleItems];
    if (_inventorySelection < 0 || _inventorySelection >= NSInteger(items.size())) return;
    const int32_t item = items[size_t(_inventorySelection)]->item;
    if (sender.tag == kItemButtonPickSlot) {
        _slotPicking = YES;
        [self rebuildScreen];
        return;
    }
    if (sender.tag == kItemButtonClearSlot) {
        for (size_t i = 0; i < kQuickSlots; ++i) {
            if (_quick[i] == item) _quick[i] = -1;
        }
        _inventorySelection = -1;
        _slotPicking = NO;
        [self rebuildScreen];
        return;
    }
    _slotPicking = NO;
    [self runItemAction:GameUiItemAction(sender.tag) item:item];
}

- (void)selectItem:(UIButton*)sender {
    _inventorySelection = _inventorySelection == sender.tag ? -1 : sender.tag;
    _slotPicking = NO;
    [self rebuildScreen];
}

- (void)selectCategory:(UIButton*)sender {
    _inventoryCategory = sender.tag;
    _inventorySelection = -1;
    [self rebuildScreen];
}

- (const std::vector<gp::UiItem>*)tradeItems:(const gp::UiTrade&)trade side:(NSInteger)side {
    switch (side) {
        case kTradeMerchant: return &trade.merchant.items;
        case kTradeMerchantOffer: return &trade.merchant_offer.items;
        case kTradePlayerOffer: return &trade.player_offer.items;
        case kTradePlayer: return &trade.player.items;
        default: return nullptr;
    }
}

- (void)buildTradeTitle:(NSString*)text frame:(CGRect)frame image:(UIImage*)image {
    [self buildTradeTitle:text frame:frame image:image color:ui_parchment()];
}

- (void)buildTradeTitle:(NSString*)text frame:(CGRect)frame image:(UIImage*)image color:(UIColor*)color {
    UIImageView* bar = [[UIImageView alloc] initWithImage:image];
    bar.frame = frame;
    [self place:bar];
    UIImage* caption = [_assets.fontSmall imageForText:text
                                                 scale:[self dialogueScale]
                                                 width:CGRectGetWidth(frame) - 12
                                                 align:gp::TextAlign::Center];
    UIImageView* label = [self imageViewWith:caption color:color];
    label.frame = CGRectMake(CGRectGetMinX(frame) + 6, CGRectGetMinY(frame) + (CGRectGetHeight(frame) -
                                                                               caption.size.height) * 0.5,
                             CGRectGetWidth(frame) - 12, caption.size.height);
    [self place:label];
}

- (void)buildTradeGrid:(const std::vector<gp::UiItem>&)items
                  side:(NSInteger)side
                 frame:(CGRect)frame
               columns:(NSInteger)columns
                  slot:(CGFloat)slot
                filter:(BOOL)filter {
    std::vector<size_t> shown;
    for (size_t i = 0; i < items.size(); ++i) {
        if (filter && _inventoryCategory >= 0 && NSInteger(items[i].category) != _inventoryCategory) continue;
        shown.push_back(i);
    }
    const NSInteger fits = std::max<NSInteger>(1, NSInteger((CGRectGetHeight(frame) + kSlotGap) / (slot + kSlotGap)));
    const NSInteger rows = std::max(fits, NSInteger((shown.size() + size_t(columns) - 1) / size_t(columns)));
    UIView* content =
        [[UIView alloc] initWithFrame:CGRectMake(0, 0, CGRectGetWidth(frame), rows * (slot + kSlotGap) - kSlotGap)];
    for (NSInteger i = 0; i < rows * columns; ++i) {
        const CGRect cell = CGRectMake((i % columns) * (slot + kSlotGap), (i / columns) * (slot + kSlotGap), slot, slot);
        const BOOL has = i < NSInteger(shown.size());
        const gp::UiItem* item = has ? &items[shown[size_t(i)]] : nullptr;
        const NSInteger index = has ? NSInteger(shown[size_t(i)]) : -1;
        UIButton* button = [self slotButtonWithItem:item
                                              frame:cell
                                           selected:has && side == _tradeSide && index == _tradeSelection];
        if (item && side == kTradePlayer) [self addSlotMarkTo:button item:*item];
        button.tag = side * kTradeSideStride + index;
        button.userInteractionEnabled = has;
        [button addTarget:self action:@selector(selectTradeItem:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
    }
    [self scrollViewIn:frame content:content];
    if (CGRectGetHeight(content.frame) > CGRectGetHeight(frame) + 1 && _assets.gridMore) {
        UIImageView* more = [[UIImageView alloc] initWithImage:_assets.gridMore];
        const CGFloat pitch = slot + kSlotGap;
        const CGFloat visible = std::max<CGFloat>(1, std::floor((CGRectGetHeight(frame) + kSlotGap) / pitch)) * pitch - kSlotGap;
        more.frame = CGRectMake(std::round(CGRectGetMidX(frame) - _assets.gridMore.size.width * 0.5),
                                std::round(CGRectGetMinY(frame) + visible - _assets.gridMore.size.height),
                                _assets.gridMore.size.width, _assets.gridMore.size.height);
        more.userInteractionEnabled = NO;
        [self place:more];
    }
}

- (void)buildCategoryRailAt:(CGFloat)x top:(CGFloat)top {
    if (_assets.railTile && _assets.railTileActive && _assets.categoryIcons) {
        UIButton* active = nil;
        NSInteger tiles = 0;
        for (NSInteger i = 0; i < NSInteger(gp::UiItemCategory::Count); ++i) {
            const BOOL on = i == _inventoryCategory;
            UIImage* tile = on ? _assets.railTileActive : _assets.railTile;
            const CGFloat tileWidth = on ? kRailReachActive : kRailReach;
            const CGFloat tileHeight = on ? kRailTilePitch + kRailActiveGrow * 2 : kRailTilePitch;
            UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
            button.frame = CGRectMake(x - kRailGap, std::round(top + i * kRailTilePitch - (on ? kRailActiveGrow : 0)),
                                      tileWidth, std::round(tileHeight));
            button.tag = i;
            [button setBackgroundImage:tile forState:UIControlStateNormal];
            [button setImage:(on ? _assets.categoryIconsActive : _assets.categoryIcons)[NSUInteger(i)]
                    forState:UIControlStateNormal];
            [button addTarget:self action:@selector(selectCategory:) forControlEvents:UIControlEventTouchUpInside];
            if (on) {
                active = button;
            } else {
                [self placeBehind:button];
                ++tiles;
            }
        }
        if (active) {
            [self placeBehind:active];
            [active.superview insertSubview:active atIndex:NSUInteger(tiles)];
        }
        return;
    }
    for (NSInteger i = 0; i < NSInteger(gp::UiItemCategory::Count); ++i) {
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(x, top + i * kRailPitch, kRailWidth, kRailPitch - 1);
        button.tag = i;
        const BOOL on = i == _inventoryCategory;
        if (on) button.frame = CGRectMake(x - kRailShift, top + i * kRailPitch, kRailWidth + kRailShift, kRailPitch - 1);
        UIImage* railBack = on ? _assets.slotRail : _assets.slot;
        [button setBackgroundImage:railBack forState:UIControlStateNormal];
        if (!railBack) button.backgroundColor = [UIColor colorWithWhite:0.02 alpha:on ? 0.55 : 0.35];
        UIImage* icon = pack_icon_any(category_icon_names(gp::UiItemCategory(i)));
        if (icon) {
            [button setImage:icon forState:UIControlStateNormal];
            button.imageView.contentMode = UIViewContentModeScaleAspectFit;
            button.alpha = on ? 1.0 : 0.7;
        } else {
            [button setImage:glyph_image(glyph_of_category(gp::UiItemCategory(i)), kRailPitch * 0.7,
                                         on ? ui_gold() : ui_parchment())
                    forState:UIControlStateNormal];
        }
        [button addTarget:self action:@selector(selectCategory:) forControlEvents:UIControlEventTouchUpInside];
        [self place:button];
    }
}

- (void)buildTrade {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->trading()) {
        [self closeScreen];
        return;
    }
    const gp::UiTrade& trade = session->trade();
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat gridWidth = kSlotSize * 3 + kSlotGap * 2;
    const CGFloat railRight = CGRectGetMaxX(safe) - kSlotGap;
    const CGFloat rightX = railRight - kRailWidth - kSlotGap - gridWidth;
    const CGFloat leftX = CGRectGetMinX(safe) + kSlotGap;
    const CGFloat titleTop = std::round(height * 0.028);
    const CGFloat titleHeight = std::round(height * 0.065);
    const CGFloat gridTop = std::round(height * 0.105);
    const CGFloat gridBottom = CGRectGetMaxY(safe) - kSlotGap;
    _panelRect = self.bounds;
    _builtFrame = _panelRect;
    _panel.frame = self.bounds;
    _panel.image = nil;
    _panel.backgroundColor = UIColor.clearColor;
    _closeButton.frame = CGRectMake(std::round(railRight - (kRailWidth + titleHeight) * 0.5), titleTop, titleHeight,
                                    titleHeight);

    const std::vector<gp::UiItem>* chosen = [self tradeItems:trade side:_tradeSide];
    if (!chosen || _tradeSelection < 0 || _tradeSelection >= NSInteger(chosen->size())) {
        _tradeSide = -1;
        _tradeSelection = -1;
    }
    const gp::UiItem* selected = _tradeSelection >= 0 ? &(*chosen)[size_t(_tradeSelection)] : nullptr;
    [_fadeBlocks removeAllObjects];
    [_zoomBlocks removeAllObjects];

    [self beginBlock:CGRectMake(leftX, titleTop, gridWidth, gridBottom - titleTop) zoom:NO];
    [self buildTradeTitle:ui_string(trade.partner)
                    frame:CGRectInset(CGRectMake(leftX, titleTop, gridWidth, titleHeight), -kTitleOverhang, 0)
                    image:_assets.tradeTitle];
    [self buildTradeGrid:trade.merchant.items
                    side:kTradeMerchant
                   frame:CGRectMake(leftX, gridTop, gridWidth, gridBottom - gridTop)
                 columns:3
                    slot:kSlotSize
                  filter:NO];
    _target = nil;
    [self beginBlock:CGRectMake(rightX - kRailShift, titleTop, railRight - rightX + kRailShift, gridBottom - titleTop)
                zoom:NO];
    NSString* currency = trade.player.currency.empty() ? @"Gold" : ui_string(trade.player.currency);
    [self buildTradeTitle:[NSString stringWithFormat:@"%@: %d", currency, trade.player.gold]
                    frame:CGRectInset(CGRectMake(rightX, titleTop, gridWidth, titleHeight), -kTitleOverhang, 0)
                    image:_assets.titleBar];
    [self buildTradeGrid:trade.player.items
                    side:kTradePlayer
                   frame:CGRectMake(rightX, gridTop, gridWidth, gridBottom - gridTop)
                 columns:3
                    slot:kSlotSize
                  filter:YES];
    [self buildCategoryRailAt:rightX + gridWidth + kRailGap top:std::round(height * kRailTopPart)];
    _target = nil;

    const CGFloat centerLeft = leftX + gridWidth + kSlotGap * 3;
    const CGFloat centerRight = rightX - kSlotGap * 3;
    const CGFloat centerX = std::round((centerLeft + centerRight) * 0.5);
    CGFloat panelTop = gridTop;
    if (trade.barter) {
        const CGFloat offerWidth = kOfferSlot * 2 + kSlotGap;
        const CGFloat dealSide = titleHeight + kDealGrow;
        const CGFloat leftOffer = std::round(centerX - dealSide * 0.5 - kSlotGap - offerWidth);
        const CGFloat rightOffer = std::round(centerX + dealSide * 0.5 + kSlotGap);
        const CGFloat offerHeight = kOfferSlot * kOfferRows + kSlotGap * (kOfferRows - 1);
        [self beginBlock:CGRectMake(leftOffer, titleTop, offerWidth, gridTop + offerHeight - titleTop) zoom:YES];
        [self buildTradeTitle:offer_text(trade.merchant_value)
                        frame:CGRectMake(leftOffer, titleTop, offerWidth, titleHeight)
                        image:_assets.tradeTitle
                        color:trade.merchant_value < trade.player_value ? ui_red() : ui_parchment()];
        [self buildTradeGrid:trade.merchant_offer.items
                        side:kTradeMerchantOffer
                       frame:CGRectMake(leftOffer, gridTop, offerWidth, offerHeight)
                     columns:2
                        slot:kOfferSlot
                      filter:NO];
        _target = nil;
        [self beginBlock:CGRectMake(rightOffer, titleTop, offerWidth, gridTop + offerHeight - titleTop) zoom:YES];
        [self buildTradeTitle:offer_text(trade.player_value)
                        frame:CGRectMake(rightOffer, titleTop, offerWidth, titleHeight)
                        image:_assets.tradeTitle
                        color:trade.player_value < trade.merchant_value ? ui_red() : ui_parchment()];
        [self buildTradeGrid:trade.player_offer.items
                        side:kTradePlayerOffer
                       frame:CGRectMake(rightOffer, gridTop, offerWidth, offerHeight)
                     columns:2
                        slot:kOfferSlot
                      filter:NO];
        _target = nil;
        UIButton* deal = [UIButton buttonWithType:UIButtonTypeCustom];
        deal.frame = CGRectMake(std::round(centerX - dealSide * 0.5), titleTop - kDealGrow * 0.5, dealSide, dealSide);
        [deal setBackgroundImage:_assets.buttonSquare ?: _assets.slot forState:UIControlStateNormal];
        [deal setBackgroundImage:_assets.buttonSquarePressed forState:UIControlStateHighlighted];
        if (!_assets.buttonSquare) deal.backgroundColor = [UIColor colorWithWhite:0.02 alpha:0.68];
        UIImage* scales = _assets.deal ? padded_image(_assets.deal, dealSide, kDealIconPart) : nil;
        [deal setImage:scales ?: glyph_image(GameUiGlyphClose, kCloseGlyph, ui_parchment()) forState:UIControlStateNormal];
        if (_assets.dealActive) {
            [deal setImage:padded_image(_assets.dealActive, dealSide, kDealIconPart) forState:UIControlStateHighlighted];
        }
        deal.contentHorizontalAlignment = UIControlContentHorizontalAlignmentFill;
        deal.contentVerticalAlignment = UIControlContentVerticalAlignmentFill;
        deal.imageView.contentMode = UIViewContentModeScaleAspectFit;
        [deal addTarget:self action:@selector(acceptDeal) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:deal];
        if (_windowFx) [self openFx:deal zoom:YES];
        panelTop = gridTop + offerHeight + kSlotGap * 2;
        if (trade.merchant_offer.items.empty() && trade.player_offer.items.empty()) {
            UIImage* hint = [_assets.fontSmall imageForText:@"Add an item to a trade slot"
                                                      scale:[self dialogueScale]
                                                      width:centerRight - centerLeft
                                                      align:gp::TextAlign::Center];
            UIImageView* label = [self imageViewWith:hint color:ui_parchment()];
            label.frame = CGRectMake(centerLeft, std::round(height * kHintTopPart), centerRight - centerLeft,
                                     hint.size.height);
            [_panel addSubview:label];
        } else if (!_amountOpen) {
            UIButton* close = [self wideButton:@"Close the deal" width:kDealWidth];
            close.frame = CGRectMake(std::round(centerX - CGRectGetWidth(close.frame) * 0.5), std::round(height * kDealTopPart),
                                     CGRectGetWidth(close.frame), CGRectGetHeight(close.frame));
            [close addTarget:self action:@selector(acceptDeal) forControlEvents:UIControlEventTouchUpInside];
            [_panel addSubview:close];
        }
    }
    if (selected) {
        NSInteger minimum = 1;
        NSInteger maximum = 0;
        NSInteger initial = 1;
        NSString* action = @"Move";
        if (trade.barter) {
            const BOOL mine = _tradeSide == kTradePlayer || _tradeSide == kTradePlayerOffer;
            maximum = session->offer_limit(mine, selected->item);
            if (maximum > 1) {
                const int32_t offered = session->offered(mine, selected->item);
                const BOOL offerSide = _tradeSide == kTradeMerchantOffer || _tradeSide == kTradePlayerOffer;
                minimum = offerSide ? 0 : 1;
                (void)panelTop;
                initial = offered > 0 ? offered : 1;
                action = @"Accept";
            }
        } else if (_tradeSide == kTradeMerchant || _tradeSide == kTradePlayer) {
            maximum = _tradeSide == kTradeMerchant ? session->buy_limit(size_t(_tradeSelection))
                                                   : session->sell_limit(size_t(_tradeSelection));
        }
        const CGFloat infoWidth = std::round(CGRectGetWidth(self.bounds) * kAmountWidthPart);
        const CGFloat infoTop = std::round(height * kInfoTopTradePart);
        [self buildTradePanel:*selected
                        frame:CGRectMake(std::round(centerX - infoWidth * 0.5), infoTop, infoWidth, gridBottom - infoTop)
                       barter:trade.barter
                      minimum:minimum
                      maximum:maximum
                      initial:initial
                      caption:maximum > 0 ? action : nil];
    }
    _windowFx = NO;
    _panelFx = NO;
}

- (void)buildTradePanel:(const gp::UiItem&)item
                  frame:(CGRect)frame
                 barter:(BOOL)barter
                minimum:(NSInteger)minimum
                maximum:(NSInteger)maximum
                initial:(NSInteger)initial
                caption:(NSString*)action {
    if (_amountOpen && action && maximum > 1 && _assets.amountBar && _assets.amountKnob) {
        [self buildAmountPicker:item area:frame minimum:minimum maximum:maximum initial:initial caption:action];
        return;
    }
    _amountLabel = nil;
    if (_amountFresh) _tradeAmount = initial;
    _amountFresh = NO;
    UIView* box = [[UIView alloc] initWithFrame:frame];
    box.backgroundColor = [UIColor colorWithWhite:0 alpha:kItemPanelShade];
    const CGFloat width = CGRectGetWidth(frame);
    const CGFloat height = CGRectGetHeight(frame);
    const CGFloat scale = [self dialogueScale];
    if (UIImage* icon = [_icons iconForItem:item]) {
        const CGFloat modelWidth = std::round(width * kInfoModelWidth);
        const CGFloat modelHeight = std::round(height * kInfoModelHeight);
        UIImageView* view = [[UIImageView alloc] initWithImage:icon];
        view.contentMode = UIViewContentModeScaleAspectFit;
        view.frame = CGRectMake(std::round(width * kInfoModelX - modelWidth * 0.5),
                                std::round(height * kInfoModelY - modelHeight * 0.5), modelWidth, modelHeight);
        view.userInteractionEnabled = NO;
        [box addSubview:view];
    }
    UIImage* title = [_assets.fontSmall imageForText:ui_string(item.name) scale:scale width:width align:gp::TextAlign::Center];
    UIImageView* name = [self imageViewWith:title color:ui_gold()];
    name.frame = CGRectMake(0, kInfoTitleTop, width, title.size.height);
    [box addSubview:name];
    std::vector<gp::UiRow> rows = item.info;
    if (!barter && item.price > 0) rows.push_back(gp::UiRow{"Price", std::to_string(item.price)});
    const CGFloat rowScale = scale * kItemRowPart;
    const CGFloat pitch = [_assets.fontSmall lineHeight:rowScale];
    const CGFloat rowWidth = width - kInfoRowLeft - kInfoRowRight;
    CGFloat y = height - kInfoRowBottom - pitch * CGFloat(rows.size());
    for (const gp::UiRow& row : rows) {
        UIImage* image = [_assets.fontSmall imageForRow:ui_string(row.label)
                                                  extra:@""
                                                extraAt:0
                                                  value:ui_string(row.value)
                                                  scale:rowScale
                                                  width:rowWidth];
        UIImageView* line = [self imageViewWith:image color:ui_parchment()];
        line.frame = CGRectMake(kInfoRowLeft, std::round(y), rowWidth, image.size.height);
        [box addSubview:line];
        y += pitch;
    }
    (void)minimum;
    (void)maximum;
    (void)action;
    [_panel addSubview:box];
    if (_panelFx || _windowFx) [self openFx:box zoom:NO];
}

- (UIButton*)wideButton:(NSString*)text width:(CGFloat)minimum {
    UIImage* caption = [_assets.fontSmall imageForText:text scale:[self dialogueScale] width:0 align:gp::TextAlign::Left];
    const CGFloat width = std::max(minimum, std::ceil(caption.size.width) + kItemButtonPad * 2);
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = CGRectMake(0, 0, width, kItemButtonHeight);
    [button setBackgroundImage:_assets.itemButton ?: _assets.tab forState:UIControlStateNormal];
    if (_assets.itemButtonPressed) [button setBackgroundImage:_assets.itemButtonPressed forState:UIControlStateHighlighted];
    UIImageView* label = [self imageViewWith:caption color:ui_parchment()];
    label.frame = CGRectMake(std::round((width - caption.size.width) * 0.5),
                             std::round((kItemButtonHeight - caption.size.height) * 0.5), caption.size.width,
                             caption.size.height);
    label.userInteractionEnabled = NO;
    [button addSubview:label];
    return button;
}

- (void)buildWeaponRow:(const std::vector<gp::UiItem>&)items {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiDrawWeapon)]) return;
    const gp::UiItem* weapons[2] = {nullptr, nullptr};
    for (const gp::UiItem& item : items) {
        if (!item.equipped) continue;
        if (item.kind == gp::ItemKind::MeleeOneHanded || item.kind == gp::ItemKind::MeleeTwoHanded) weapons[0] = &item;
        if (item.kind == gp::ItemKind::Bow || item.kind == gp::ItemKind::Crossbow) weapons[1] = &item;
    }
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat centres[2] = {std::round(width * kWeaponFirstPart), std::round(width * kWeaponSecondPart)};
    const CGFloat centreY = std::round(height * kWeaponCentrePart);
    for (int i = 0; i < 2; ++i) {
        UIButton* disc = [UIButton buttonWithType:UIButtonTypeCustom];
        disc.frame = CGRectMake(centres[i] - kWeaponDisc * 0.5, centreY - kWeaponDisc * 0.5, kWeaponDisc, kWeaponDisc);
        if (_assets.quickEmpty) [disc setBackgroundImage:_assets.quickEmpty forState:UIControlStateNormal];
        if (UIImage* icon = weapons[i] ? [_icons iconForItem:*weapons[i]] : nil) {
            UIImageView* view = [[UIImageView alloc] initWithImage:icon];
            view.contentMode = UIViewContentModeScaleAspectFit;
            view.frame = CGRectInset(disc.bounds, 4, 4);
            view.userInteractionEnabled = NO;
            [disc addSubview:view];
        }
        [disc addTarget:self action:@selector(drawWeapon) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:disc];
    }
    UIImage* caption = [_assets.fontSmall imageForText:@"Unsheathe Weapon"
                                                 scale:[self dialogueScale] * kHotbarCountScale
                                                 width:0
                                                 align:gp::TextAlign::Left];
    UIImageView* label = [self imageViewWith:caption color:ui_parchment()];
    label.frame = CGRectMake(std::round((centres[0] + centres[1] - caption.size.width) * 0.5),
                             std::round(height * kWeaponCaptionPart), caption.size.width, caption.size.height);
    label.userInteractionEnabled = NO;
    [_panel addSubview:label];
}

- (void)buildAmountPicker:(const gp::UiItem&)item
                     area:(CGRect)area
                  minimum:(NSInteger)minimum
                  maximum:(NSInteger)maximum
                  initial:(NSInteger)initial
                  caption:(NSString*)action {
    const CGFloat width = std::round(CGRectGetWidth(self.bounds) * kAmountWidthPart);
    const CGFloat height = std::round(CGRectGetHeight(self.bounds) * kAmountHeightPart);
    const CGRect frame = CGRectMake(std::round(CGRectGetMidX(area) - width * 0.5), CGRectGetMaxY(area) - height, width,
                                    height);
    UIView* box = [[UIView alloc] initWithFrame:frame];
    if (_assets.tradeBack) {
        UIImageView* back = [[UIImageView alloc] initWithImage:_assets.tradeBack];
        back.frame = box.bounds;
        [box addSubview:back];
    } else {
        box.backgroundColor = [UIColor colorWithWhite:0.02 alpha:0.85];
    }
    const CGFloat scale = [self dialogueScale];
    if (_amountFresh) _tradeAmount = initial;
    _amountFresh = NO;
    _tradeAmount = std::clamp<NSInteger>(_tradeAmount, minimum, maximum);

    _amountLabel = [[UIImageView alloc] initWithFrame:CGRectMake(0, kAmountTitleTop, width, [_assets.fontSmall lineHeight:scale])];
    _amountLabel.contentMode = UIViewContentModeTop;
    _amountLabel.tintColor = ui_white();
    [box addSubview:_amountLabel];
    [self showTradeAmount];

    UIButton* close = [UIButton buttonWithType:UIButtonTypeCustom];
    close.frame = CGRectMake(width - kAmountCloseRight - kAmountClose, kAmountCloseTop, kAmountClose, kAmountClose);
    if (UIImage* cross = _assets.closeCross ?: pack_icon(@"close")) {
        [close setImage:padded_image(cross, kAmountClose, 1) forState:UIControlStateNormal];
    }
    [close addTarget:self action:@selector(closeAmountPicker) forControlEvents:UIControlEventTouchUpInside];
    [box addSubview:close];

    UIImage* nameImage = [_assets.fontSmall imageForText:ui_string(item.name)
                                                   scale:scale
                                                   width:width
                                                   align:gp::TextAlign::Center];
    UIImageView* name = [self imageViewWith:nameImage color:ui_gold()];
    name.frame = CGRectMake(0, kAmountNameTop, width, nameImage.size.height);
    [box addSubview:name];

    const CGFloat barWidth = width - kAmountBarLeft - kAmountBarRight;
    const CGFloat barHeight = std::max(kAmountKnob, _assets.amountBar.size.height);
    GameUiAmountSlider* slider =
        [[GameUiAmountSlider alloc] initWithFrame:CGRectMake(kAmountBarLeft, kAmountBarCentre - barHeight * 0.5, barWidth,
                                                             barHeight)
                                              bar:_assets.amountBar
                                             knob:_assets.amountKnob
                                          pressed:_assets.amountKnobPressed];
    slider.minimum = minimum;
    slider.maximum = maximum;
    slider.value = _tradeAmount;
    [slider addTarget:self action:@selector(slideTradeAmount:) forControlEvents:UIControlEventValueChanged];
    [box addSubview:slider];

    UIImage* minus = _assets.amountMinus;
    UIImage* plus = _assets.amountPlus;
    if (minus && plus) {
        UIButton* down = [UIButton buttonWithType:UIButtonTypeCustom];
        down.frame = CGRectMake(kAmountArrowLeft, std::round(kAmountBarCentre - minus.size.height * 0.5), minus.size.width,
                                minus.size.height);
        [down setImage:minus forState:UIControlStateNormal];
        if (_assets.amountMinusPressed) [down setImage:_assets.amountMinusPressed forState:UIControlStateHighlighted];
        down.tag = -1;
        [down addTarget:self action:@selector(stepTradeAmount:) forControlEvents:UIControlEventTouchUpInside];
        [box addSubview:down];
        UIButton* up = [UIButton buttonWithType:UIButtonTypeCustom];
        up.frame = CGRectMake(width - kAmountArrowRight - plus.size.width,
                              std::round(kAmountBarCentre - plus.size.height * 0.5), plus.size.width, plus.size.height);
        [up setImage:plus forState:UIControlStateNormal];
        if (_assets.amountPlusPressed) [up setImage:_assets.amountPlusPressed forState:UIControlStateHighlighted];
        up.tag = 1;
        [up addTarget:self action:@selector(stepTradeAmount:) forControlEvents:UIControlEventTouchUpInside];
        [box addSubview:up];
    }

    const CGFloat limitScale = scale * kAmountLimitsPart;
    const NSInteger limits[2] = {minimum, maximum};
    for (int i = 0; i < 2; ++i) {
        UIImage* image = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"x%ld", long(limits[i])]
                                                   scale:limitScale
                                                   width:0
                                                   align:gp::TextAlign::Left];
        UIImageView* label = [self imageViewWith:image color:ui_quiet()];
        const CGFloat centre = kAmountBarLeft + (i == 0 ? kAmountKnobStart : barWidth - kAmountKnobEnd);
        label.frame = CGRectMake(std::round(centre - image.size.width * 0.5), kAmountLimitsTop, image.size.width,
                                 image.size.height);
        [box addSubview:label];
    }

    UIImage* captionImage = [_assets.fontSmall imageForText:action scale:scale width:0 align:gp::TextAlign::Left];
    const CGFloat buttonWidth = std::max(kAmountButtonWidth, std::ceil(captionImage.size.width) + kItemButtonCap * 2);
    UIButton* accept = [UIButton buttonWithType:UIButtonTypeCustom];
    accept.frame = CGRectMake(std::round((width - buttonWidth) * 0.5), kAmountButtonTop, buttonWidth, kItemButtonHeight);
    [accept setBackgroundImage:_assets.itemButton ?: _assets.tab forState:UIControlStateNormal];
    if (_assets.itemButtonPressed) [accept setBackgroundImage:_assets.itemButtonPressed forState:UIControlStateHighlighted];
    UIImageView* acceptLabel = [self imageViewWith:captionImage color:ui_parchment()];
    acceptLabel.frame = CGRectMake(std::round((buttonWidth - captionImage.size.width) * 0.5),
                                   std::round((kItemButtonHeight - captionImage.size.height) * 0.5),
                                   captionImage.size.width, captionImage.size.height);
    acceptLabel.userInteractionEnabled = NO;
    [accept addSubview:acceptLabel];
    [accept addTarget:self action:@selector(moveSelectedItem) forControlEvents:UIControlEventTouchUpInside];
    [box addSubview:accept];

    [_panel addSubview:box];
    if (_panelFx || _windowFx) [self openFx:box zoom:NO];
}

- (void)closeAmountPicker {
    _amountOpen = NO;
    _tradeAmount = 1;
    [self rebuildScreen];
}

- (void)slideTradeAmount:(GameUiAmountSlider*)sender {
    _tradeAmount = sender.value;
    [self showTradeAmount];
}

- (void)stepTradeAmount:(UIButton*)sender {
    for (UIView* view in sender.superview.subviews) {
        if (![view isKindOfClass:[GameUiAmountSlider class]]) continue;
        GameUiAmountSlider* slider = (GameUiAmountSlider*)view;
        slider.value = slider.value + sender.tag;
        _tradeAmount = slider.value;
        [self showTradeAmount];
    }
}

- (void)showTradeAmount {
    if (!_amountLabel) return;
    if (CGRectGetWidth(_amountLabel.frame) > 60) {
        _amountLabel.image = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"%@: %ld", _screen == GameUiScreenTrade ? @"For exchange" : @"Move", long(_tradeAmount)]
                                                       scale:[self dialogueScale]
                                                       width:CGRectGetWidth(_amountLabel.frame)
                                                       align:gp::TextAlign::Center];
        return;
    }
    _amountLabel.image = [[_assets.fontSmall imageForText:[NSString stringWithFormat:@"%ld", long(_tradeAmount)]
                                                    scale:[self bodyScale]
                                                    width:44
                                                    align:gp::TextAlign::Center]
        imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate];
}

- (void)changeTradeAmount:(UISlider*)sender {
    _tradeAmount = NSInteger(std::lround(sender.value));
    [self showTradeAmount];
}

- (void)selectTradeItem:(UIButton*)sender {
    const NSInteger side = sender.tag / kTradeSideStride;
    const NSInteger index = sender.tag % kTradeSideStride;
    const CFTimeInterval now = CACurrentMediaTime();
    const BOOL quick = sender.tag == _lastTradeTapTag && now - _lastTradeTap <= kDoubleTap;
    _lastTradeTapTag = sender.tag;
    _lastTradeTap = quick ? 0 : now;
    if (side == _tradeSide && index == _tradeSelection) {
        if (quick) [self transferSelected];
        return;
    }
    _tradeSide = side;
    _tradeSelection = index;
    _panelFx = YES;
    _amountOpen = NO;
    _amountFresh = YES;
    _tradeAmount = 1;
    [self rebuildScreen];
}

- (NSInteger)selectedMaximum {
    if (_screen == GameUiScreenContainer || _screen == GameUiScreenSteal) {
        const std::vector<gp::UiItem>& items =
            _tradeSide == kTradeMerchant ? _containerContents.items : _containerHero.items;
        if (_tradeSelection < 0 || _tradeSelection >= NSInteger(items.size())) return 0;
        const gp::UiItem& item = items[size_t(_tradeSelection)];
        if (_screen == GameUiScreenSteal) return _tradeSide == kTradeMerchant ? 1 : 0;
        return item.equipped && _tradeSide != kTradeMerchant ? 0 : item.amount;
    }
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session) return 0;
    const std::vector<gp::UiItem>* items = [self tradeItems:session->trade() side:_tradeSide];
    if (!items || _tradeSelection < 0 || _tradeSelection >= NSInteger(items->size())) return 0;
    const gp::UiItem& item = (*items)[size_t(_tradeSelection)];
    if (session->bartering()) {
        const BOOL mine = _tradeSide == kTradePlayer || _tradeSide == kTradePlayerOffer;
        return session->offer_limit(mine, item.item);
    }
    if (_tradeSide == kTradeMerchant) return session->buy_limit(size_t(_tradeSelection));
    if (_tradeSide == kTradePlayer) return session->sell_limit(size_t(_tradeSelection));
    return 0;
}

- (void)transferSelected {
    const NSInteger maximum = [self selectedMaximum];
    if (maximum < 1) return;
    if (maximum > 1) {
        gp::UiDialogueSession* session = [self dialogueSession];
        if (_screen == GameUiScreenTrade && session && session->bartering() &&
            (_tradeSide == kTradeMerchant || _tradeSide == kTradePlayer)) {
            const std::vector<gp::UiItem>* items = [self tradeItems:session->trade() side:_tradeSide];
            const BOOL mine = _tradeSide == kTradePlayer;
            if (items && _tradeSelection < NSInteger(items->size())) {
                const int32_t item = (*items)[size_t(_tradeSelection)].item;
                if (session->offered(mine, item) < 1) session->set_offer(mine, item, 1);
            }
        }
        _amountOpen = YES;
        _amountFresh = YES;
        _panelFx = YES;
        [self rebuildScreen];
        return;
    }
    _tradeAmount = 1;
    [self moveSelectedItem];
}

- (void)moveTradeItem {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session) return;
    const std::vector<gp::UiItem>* items = [self tradeItems:session->trade() side:_tradeSide];
    if (!items || _tradeSelection < 0 || _tradeSelection >= NSInteger(items->size())) return;
    const gp::UiItem item = (*items)[size_t(_tradeSelection)];
    const int32_t count = int32_t(std::clamp<NSInteger>(_tradeAmount, 1, item.amount));
    const size_t index = size_t(_tradeSelection);
    if (session->bartering()) {
        const BOOL mine = _tradeSide == kTradePlayer || _tradeSide == kTradePlayerOffer;
        if (session->offer_limit(mine, item.item) > 1) {
            session->set_offer(mine, item.item, int32_t(std::max<NSInteger>(_tradeAmount, 0)));
        } else {
            switch (_tradeSide) {
                case kTradeMerchant: session->offer(false, index, 1); break;
                case kTradePlayer: session->offer(true, index, 1); break;
                case kTradeMerchantOffer: session->withdraw(false, index, 1); break;
                case kTradePlayerOffer: session->withdraw(true, index, 1); break;
                default: break;
            }
        }
    } else if (_tradeSide == kTradeMerchant) {
        session->buy(index, count);
    } else if (_tradeSide == kTradePlayer) {
        session->sell(index, count);
    }
    _tradeSide = -1;
    _tradeSelection = -1;
    _tradeAmount = 1;
    _amountOpen = NO;
    [self rebuildScreen];
}

- (void)acceptDeal {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->bartering()) return;
    if (session->accept_barter()) {
        [self closeScreen];
        return;
    }
    _tradeSide = -1;
    _tradeSelection = -1;
    _tradeAmount = 1;
    [self rebuildScreen];
}

- (void)refreshStackedPrints {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiStackedPrints)] || !_assets) return;
    const std::vector<gp::StackedPrint>* list = [source uiStackedPrints];
    if (!list || list->empty()) {
        if (_stackedView) {
            [_stackedView removeFromSuperview];
            _stackedView = nil;
            _stackedLabels = nil;
        }
        return;
    }
    if (!_stackedView) {
        _stackedView = [[UIView alloc] initWithFrame:self.bounds];
        _stackedView.userInteractionEnabled = NO;
        _stackedLabels = [NSMutableDictionary dictionary];
    }
    if (_stackedView.superview != self) {
        if (_hud.superview == self) {
            [self insertSubview:_stackedView aboveSubview:_hud];
        } else {
            [self addSubview:_stackedView];
        }
    }
    _stackedView.frame = self.bounds;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    NSMutableSet<NSNumber*>* alive = [NSMutableSet set];
    for (const gp::StackedPrint& print : *list) {
        NSNumber* key = @(print.id);
        [alive addObject:key];
        UIImageView* label = _stackedLabels[key];
        if (!label) {
            GameUiFont* font = [_assets fontNamed:ui_string(print.font)] ?: _assets.fontSmall;
            UIImage* image = [font imageForText:ui_string(print.text) scale:[self printFontScale] width:0 align:gp::TextAlign::Left];
            if (!image) continue;
            UIColor* color = [UIColor colorWithRed:CGFloat((print.color >> 16) & 0xFF) / 255.0
                                             green:CGFloat((print.color >> 8) & 0xFF) / 255.0
                                              blue:CGFloat(print.color & 0xFF) / 255.0
                                             alpha:1.0];
            label = [self imageViewWith:image color:color];
            _stackedLabels[key] = label;
            [_stackedView addSubview:label];
        }
        const CGSize size = label.image.size;
        label.frame = CGRectMake(std::round(width * kStackedPrintX / kVirtual), std::round(height * CGFloat(print.y) / kVirtual),
                                 size.width, size.height);
        label.alpha = CGFloat(print.alpha) / 255.0;
    }
    for (NSNumber* key in _stackedLabels.allKeys) {
        if ([alive containsObject:key]) continue;
        [_stackedLabels[key] removeFromSuperview];
        [_stackedLabels removeObjectForKey:key];
    }
}

- (UIImage*)scriptTexture:(const std::string&)name color:(uint32_t)color {
    const uint32_t rgb = color & 0x00FFFFFFu;
    NSString* key = [NSString stringWithFormat:@"%s#%06X", name.c_str(), rgb];
    if (UIImage* cached = _scriptTextures[key]) return cached;
    NSString* plainKey = [NSString stringWithFormat:@"%s#FFFFFF", name.c_str()];
    UIImage* plain = _scriptTextures[plainKey];
    if (!plain) {
        plain = [_assets textureNamed:ui_string(name)];
        if (!plain) return nil;
        _scriptTextures[plainKey] = plain;
    }
    if (rgb == 0x00FFFFFFu) return plain;
    UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat preferredFormat];
    format.scale = plain.scale;
    UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:plain.size format:format];
    UIColor* tint = [UIColor colorWithRed:CGFloat((rgb >> 16) & 0xFF) / 255.0
                                    green:CGFloat((rgb >> 8) & 0xFF) / 255.0
                                     blue:CGFloat(rgb & 0xFF) / 255.0
                                    alpha:1.0];
    UIImage* tinted = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
        const CGRect rect = CGRectMake(0, 0, plain.size.width, plain.size.height);
        [plain drawInRect:rect];
        [tint setFill];
        UIRectFillUsingBlendMode(rect, kCGBlendModeMultiply);
        [plain drawInRect:rect blendMode:kCGBlendModeDestinationIn alpha:1.0];
    }];
    if (_scriptTextures.count > 256) [_scriptTextures removeAllObjects];
    _scriptTextures[key] = tinted;
    return tinted;
}

- (void)scriptLayerTapped {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiScriptKey:down:)]) return;
    [source uiScriptKey:kScriptKeyEscape down:YES];
    _scriptKeyRelease = 2;
}

static NSInteger highlighted_choice(UIView* view) {
    for (UIView* child in view.subviews) {
        if ([child isKindOfClass:GameUiChoiceButton.class]) {
            GameUiChoiceButton* button = (GameUiChoiceButton*)child;
            if (button.highlighted || (button.focusView && !button.focusView.hidden)) return button.tag;
        } else {
            const NSInteger found = highlighted_choice(child);
            if (found >= 0) return found;
        }
    }
    return -1;
}

- (NSInteger)scriptDialogueSelection {
    if (_scriptAnswerOpen) return _scriptAnswerRow;
    if (!_choiceBox) return -1;
#if TARGET_OS_MACCATALYST
    if ([self macPcDialogue]) return _macChoice;
#endif
    return highlighted_choice(_choiceBox);
}

- (void)refreshScriptViews {
    id<GameUiSource> source = self.source;
    gp::ScriptScreen* screen = [source respondsToSelector:@selector(uiScriptScreen)] ? [source uiScriptScreen] : nullptr;
    if (!screen || !_assets) {
        if (_scriptLayer) {
            [_scriptLayer removeFromSuperview];
            _scriptLayer = nil;
            _scriptViews = nil;
            _scriptViewKeys = nil;
            _scriptTexts = nil;
            _scriptTextKeys = nil;
        }
        return;
    }
    const CGFloat scale = std::max<CGFloat>(0.1, [self printFontScale]);
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    screen->set_size(int32_t(std::lround(width / scale)), int32_t(std::lround(height / scale)));
    if ([source respondsToSelector:@selector(uiScriptDialogueSelected:)]) [source uiScriptDialogueSelected:[self scriptDialogueSelection]];
    if (_choiceShown && _screen == GameUiScreenDialogue && [self topicTextsChanged]) [self rebuildDialogue];
    const std::vector<gp::ScriptViewDraw>& list = screen->draw_list();
    if (!_scriptLayer) {
        _scriptLayer = [[UIView alloc] initWithFrame:self.bounds];
        _scriptLayer.userInteractionEnabled = NO;
        _scriptViews = [NSMutableDictionary dictionary];
        _scriptViewKeys = [NSMutableDictionary dictionary];
        _scriptTexts = [NSMutableDictionary dictionary];
        _scriptTextKeys = [NSMutableDictionary dictionary];
        if (!_scriptTextures) _scriptTextures = [NSMutableDictionary dictionary];
    }
    if (_scriptLayer.superview != self) {
        if (_hud.superview == self) {
            [self insertSubview:_scriptLayer aboveSubview:_hud];
        } else {
            [self addSubview:_scriptLayer];
        }
    }
    _scriptLayer.frame = self.bounds;
    _scriptLayer.hidden = list.empty();
    if (_scriptKeyRelease > 0 && --_scriptKeyRelease == 0 && [source respondsToSelector:@selector(uiScriptKey:down:)]) {
        [source uiScriptKey:kScriptKeyEscape down:NO];
    }
#if !TARGET_OS_MACCATALYST
    bool covering = false;
    const float screenArea = float(screen->width()) * float(screen->height());
    for (const gp::ScriptViewDraw& item : list) {
        if (item.quad && float(item.width) * float(item.height) >= screenArea * 0.4f) covering = true;
    }
    _scriptLayer.userInteractionEnabled = covering;
    if (covering && _scriptLayer.gestureRecognizers.count == 0) {
        [_scriptLayer addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(scriptLayerTapped)]];
    }
#endif
    NSMutableSet<NSNumber*>* aliveViews = [NSMutableSet set];
    NSMutableSet<NSString*>* aliveTexts = [NSMutableSet set];
    NSUInteger order = 0;
    for (const gp::ScriptViewDraw& item : list) {
        const bool rendered = item.item >= 0;
        NSNumber* key = @(uint64_t(item.address) | (rendered ? (uint64_t(1) << 32) : 0) | (item.quad ? (uint64_t(2) << 32) : 0));
        [aliveViews addObject:key];
        UIImageView* view = _scriptViews[key];
        if (!view) {
            view = [[UIImageView alloc] initWithFrame:CGRectZero];
            view.contentMode = UIViewContentModeScaleToFill;
            _scriptViews[key] = view;
        }
        if (rendered) {
            NSString* content = [NSString stringWithFormat:@"item#%d", item.item];
            if (![_scriptViewKeys[key] isEqualToString:content] || !view.image) {
                gp::UiItem source;
                source.item = item.item;
                source.visual = item.item_visual;
                source.rot_x = item.item_rot_x;
                source.rot_y = item.item_rot_y;
                source.rot_z = item.item_rot_z;
                source.zbias = item.item_zbias;
                view.image = _icons ? [_icons iconForItem:source] : nil;
                view.contentMode = UIViewContentModeScaleAspectFit;
                view.layer.compositingFilter = nil;
                _scriptViewKeys[key] = content;
            }
        } else {
            NSString* content = [NSString stringWithFormat:@"%s#%06X#%d", item.texture.c_str(), item.color & 0x00FFFFFFu, item.alpha_func];
            if (![_scriptViewKeys[key] isEqualToString:content]) {
                _scriptViewKeys[key] = content;
                view.image = item.texture.empty() ? nil : [self scriptTexture:item.texture color:item.color];
                view.contentMode = UIViewContentModeScaleToFill;
                view.layer.compositingFilter = item.alpha_func == 3 ? @"linearDodgeBlendMode"
                                               : item.alpha_func == 5 || item.alpha_func == 6 ? @"multiplyBlendMode"
                                                                                              : nil;
            }
        }
        if (item.quad) {
            const CGFloat x0 = CGFloat(item.quad_x[0]) * scale;
            const CGFloat y0 = CGFloat(item.quad_y[0]) * scale;
            view.layer.anchorPoint = CGPointZero;
            view.bounds = CGRectMake(0, 0, 1, 1);
            view.layer.position = CGPointMake(x0, y0);
            view.layer.affineTransform =
                CGAffineTransformMake(CGFloat(item.quad_x[1]) * scale - x0, CGFloat(item.quad_y[1]) * scale - y0,
                                      CGFloat(item.quad_x[3]) * scale - x0, CGFloat(item.quad_y[3]) * scale - y0, 0, 0);
            view.layer.contentsRect = CGRectMake(item.quad_u[0], item.quad_v[0], item.quad_u[1] - item.quad_u[0],
                                                 item.quad_v[3] - item.quad_v[0]);
        } else {
            view.frame = CGRectMake(CGFloat(item.x) * scale, CGFloat(item.y) * scale, CGFloat(item.width) * scale,
                                    CGFloat(item.height) * scale);
        }
        view.alpha = rendered || item.alpha_func == 1 ? 1.0 : CGFloat((item.color >> 24) & 0xFF) / 255.0;
        view.hidden = view.image == nil;
        [_scriptLayer insertSubview:view atIndex:order++];
        for (size_t index = 0; index < item.texts.size(); ++index) {
            const gp::ScriptText& line = item.texts[index];
            NSString* textKey = [NSString stringWithFormat:@"%u:%zu", item.address, index];
            [aliveTexts addObject:textKey];
            NSString* textContent = [NSString stringWithFormat:@"%s#%s", line.font.c_str(), line.text.c_str()];
            UIImageView* label = _scriptTexts[textKey];
            if (!label || ![_scriptTextKeys[textKey] isEqualToString:textContent]) {
                std::string fontName = line.font;
                if (const size_t dot = fontName.rfind('.'); dot != std::string::npos) fontName.resize(dot);
                GameUiFont* font = [_assets fontNamed:ui_string(fontName)] ?: _assets.fontSmall;
                UIImage* image = [font imageForText:ui_string(line.text) scale:scale width:0 align:gp::TextAlign::Left];
                if (!label) {
                    label = [self imageViewWith:image color:UIColor.whiteColor];
                    _scriptTexts[textKey] = label;
                } else {
                    label.image = image;
                }
                _scriptTextKeys[textKey] = textContent;
            }
            label.tintColor = [UIColor colorWithRed:CGFloat((line.color >> 16) & 0xFF) / 255.0
                                              green:CGFloat((line.color >> 8) & 0xFF) / 255.0
                                               blue:CGFloat(line.color & 0xFF) / 255.0
                                              alpha:1.0];
            label.alpha = CGFloat((line.color >> 24) & 0xFF) / 255.0;
            const CGSize size = label.image.size;
            label.frame = CGRectMake(std::round(CGFloat(line.x) * scale), std::round(CGFloat(line.y) * scale), size.width,
                                     size.height);
            [_scriptLayer insertSubview:label atIndex:order++];
        }
    }
    for (NSNumber* key in _scriptViews.allKeys) {
        if ([aliveViews containsObject:key]) continue;
        [_scriptViews[key] removeFromSuperview];
        [_scriptViews removeObjectForKey:key];
        [_scriptViewKeys removeObjectForKey:key];
    }
    for (NSString* key in _scriptTexts.allKeys) {
        if ([aliveTexts containsObject:key]) continue;
        [_scriptTexts[key] removeFromSuperview];
        [_scriptTexts removeObjectForKey:key];
        [_scriptTextKeys removeObjectForKey:key];
    }
}

- (void)pollContainer {
    [self refreshScreenMessages];
    [self pollPrintLines];
    id<GameUiSource> reader = self.source;
    if ([reader respondsToSelector:@selector(uiDocument)]) {
        const BOOL reading = [reader uiDocument] != nullptr;
        if (reading && _screen != GameUiScreenDocument && _screen != GameUiScreenDialogue &&
            _screen != GameUiScreenTrade) {
            [self openScreen:GameUiScreenDocument];
            return;
        }
        if (!reading && _screen == GameUiScreenDocument) {
            [self closeScreen];
            return;
        }
    }
    id<GameUiSource> steal = self.source;
    if ([steal respondsToSelector:@selector(uiStealOpen)]) {
        const BOOL stealing = [steal uiStealOpen];
        if (stealing && _screen == GameUiScreenNone) {
            [self openScreen:GameUiScreenSteal];
            return;
        }
        if (!stealing && _screen == GameUiScreenSteal) {
            [self closeScreen];
            return;
        }
    }
    gp::UiDialogueSession* session = [self dialogueSession];
    if (session && session->active() && _screen == GameUiScreenNone) {
        [self openDialogue];
        return;
    }
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiContainerOpen)]) return;
    const BOOL open = [source uiContainerOpen];
    if (!open) _containerHeld = NO;
    if (open && !_containerHeld && _screen == GameUiScreenNone) {
        [self openScreen:GameUiScreenContainer];
    } else if (!open && _screen == GameUiScreenContainer) {
        _containerClosed = YES;
        [self closeScreen];
    }
}

- (void)buildContainer {
    id<GameUiSource> source = self.source;
    std::string name;
    const BOOL stealing = _screen == GameUiScreenSteal;
    const BOOL filled =
        stealing ? [source respondsToSelector:@selector(fillUiSteal:hero:name:)] &&
                       [source fillUiSteal:_containerContents hero:_containerHero name:name]
                 : [source respondsToSelector:@selector(fillUiContainer:hero:name:)] &&
                       [source fillUiContainer:_containerContents hero:_containerHero name:name];
    if (!filled) {
        _containerClosed = YES;
        [self closeScreen];
        return;
    }
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat gridWidth = kSlotSize * 3 + kSlotGap * 2;
    const CGFloat railRight = CGRectGetMaxX(safe) - kSlotGap;
    const CGFloat rightX = railRight - kRailWidth - kSlotGap - gridWidth;
    const CGFloat leftX = CGRectGetMinX(safe) + kSlotGap;
    const CGFloat titleTop = std::round(height * 0.028);
    const CGFloat titleHeight = std::round(height * 0.065);
    const CGFloat gridTop = std::round(height * 0.105);
    const CGFloat gridBottom = CGRectGetMaxY(safe) - kSlotGap;
    _panelRect = self.bounds;
    _builtFrame = _panelRect;
    _panel.frame = self.bounds;
    _panel.image = nil;
    _panel.backgroundColor = UIColor.clearColor;
    _closeButton.frame = CGRectMake(std::round(railRight - (kRailWidth + titleHeight) * 0.5), titleTop, titleHeight,
                                    titleHeight);
    const std::vector<gp::UiItem>& chest = _containerContents.items;
    const std::vector<gp::UiItem>& hero = _containerHero.items;
    const std::vector<gp::UiItem>* chosen = _tradeSide == kTradeMerchant ? &chest : &hero;
    if (_tradeSide < 0 || _tradeSelection < 0 || _tradeSelection >= NSInteger(chosen->size())) {
        _tradeSide = -1;
        _tradeSelection = -1;
    }
    [_fadeBlocks removeAllObjects];
    [_zoomBlocks removeAllObjects];

    [self beginBlock:CGRectMake(leftX, titleTop, gridWidth, gridBottom - titleTop) zoom:NO];
    [self buildTradeTitle:ui_string(name)
                    frame:CGRectInset(CGRectMake(leftX, titleTop, gridWidth, titleHeight), -kTitleOverhang, 0)
                    image:_assets.tradeTitle];
    const CGFloat chestBottom = stealing ? gridBottom : std::round(height * kChestGridBottomPart);
    [self buildTradeGrid:chest
                    side:kTradeMerchant
                   frame:CGRectMake(leftX, gridTop, gridWidth, chestBottom - gridTop)
                 columns:3
                    slot:kSlotSize
                  filter:NO];
    _target = nil;
    [self beginBlock:CGRectMake(rightX - kRailShift, titleTop, railRight - rightX + kRailShift, gridBottom - titleTop)
                zoom:NO];
    NSString* currency = _containerHero.currency.empty() ? @"Gold" : ui_string(_containerHero.currency);
    [self buildTradeTitle:[NSString stringWithFormat:@"%@: %d", currency, _containerHero.gold]
                    frame:CGRectInset(CGRectMake(rightX, titleTop, gridWidth, titleHeight), -kTitleOverhang, 0)
                    image:_assets.titleBar];
    [self buildTradeGrid:hero
                    side:kTradePlayer
                   frame:CGRectMake(rightX, gridTop, gridWidth, gridBottom - gridTop)
                 columns:3
                    slot:kSlotSize
                  filter:YES];
    [self buildCategoryRailAt:rightX + gridWidth + kRailGap top:std::round(height * kRailTopPart)];
    _target = nil;

    const CGFloat centerLeft = leftX + gridWidth + kSlotGap * 3;
    const CGFloat centerRight = rightX - kSlotGap * 3;
    const CGFloat centerX = std::round((centerLeft + centerRight) * 0.5);
    CGFloat panelTop = gridTop;
    if (!chest.empty() && !stealing) {
        UIButton* all = [self wideButton:@"Take all" width:kTakeAllWidth];
        all.frame = CGRectMake(std::round(leftX + (gridWidth - CGRectGetWidth(all.frame)) * 0.5),
                               std::round(height * kTakeAllTopPart), CGRectGetWidth(all.frame), CGRectGetHeight(all.frame));
        [all addTarget:self action:@selector(takeAllFromContainer) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:all];
        if (_windowFx) [self openFx:all zoom:NO];
    }
    if (!stealing) [self buildWeaponRow:hero];
    (void)centerLeft;
    (void)centerRight;
    if (_tradeSelection >= 0) {
        const gp::UiItem& item = (*chosen)[size_t(_tradeSelection)];
        const BOOL fixed = _screen == GameUiScreenSteal ? _tradeSide != kTradeMerchant : item.equipped;
        const CGFloat infoWidth = std::round(CGRectGetWidth(self.bounds) * kAmountWidthPart);
        const CGFloat infoTop = std::round(height * kInfoTopChestPart);
        const CGFloat infoBottom = stealing ? gridBottom : std::round(height * kInfoBottomChestPart);
        (void)panelTop;
        [self buildTradePanel:item
                        frame:CGRectMake(std::round(centerX - infoWidth * 0.5), infoTop, infoWidth, infoBottom - infoTop)
                       barter:YES
                      minimum:1
                      maximum:_screen == GameUiScreenSteal ? 1 : item.amount
                      initial:1
                      caption:fixed ? nil : (_screen == GameUiScreenSteal ? @"Take" : @"Move")];
    }
    _windowFx = NO;
    _panelFx = NO;
}

- (void)moveSelectedItem {
    _amountOpen = NO;
    id<GameUiSource> source = self.source;
    if (_screen == GameUiScreenSteal) {
        const std::vector<gp::UiItem>& goods = _containerContents.items;
        if (_tradeSide == kTradeMerchant && _tradeSelection >= 0 && _tradeSelection < NSInteger(goods.size()) &&
            [source respondsToSelector:@selector(uiStealTake:)]) {
            [source uiStealTake:goods[size_t(_tradeSelection)].item];
        }
        _tradeSide = -1;
        _tradeSelection = -1;
        if (![source uiStealOpen]) {
            [self closeScreen];
            return;
        }
        [self refresh];
        return;
    }
    if (_screen != GameUiScreenContainer) {
        [self moveTradeItem];
        return;
    }
    const std::vector<gp::UiItem>& items = _tradeSide == kTradeMerchant ? _containerContents.items : _containerHero.items;
    if (_tradeSelection >= 0 && _tradeSelection < NSInteger(items.size()) &&
        [source respondsToSelector:@selector(uiContainerMove:count:toHero:)]) {
        const gp::UiItem& item = items[size_t(_tradeSelection)];
        const int32_t count = int32_t(std::clamp<NSInteger>(_tradeAmount, 1, item.amount));
        [source uiContainerMove:item.item count:count toHero:_tradeSide == kTradeMerchant];
    }
    _tradeSide = -1;
    _tradeSelection = -1;
    _tradeAmount = 1;
    [self refresh];
}

- (void)buildDocument {
    id<GameUiSource> source = self.source;
    const gp::Document* document =
        [source respondsToSelector:@selector(uiDocument)] ? [source uiDocument] : nullptr;
    if (!document || document->pages.empty()) {
        [self closeDocument];
        return;
    }
    _panel.image = nil;
    _panel.backgroundColor = UIColor.clearColor;
    _panel.frame = CGRectZero;
    _closeButton.hidden = YES;
    _pauseLabel.hidden = YES;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    NSMutableArray<UIImage*>* images = [NSMutableArray array];
    CGFloat textureHeight = 1;
    for (const gp::DocumentPage& page : document->pages) {
        UIImage* image = page.texture.empty() ? nil : [_assets textureNamed:ui_string(page.texture)];
        [images addObject:image ?: [[UIImage alloc] init]];
        if (image) textureHeight = std::max(textureHeight, image.size.height);
    }
    const CGFloat pageHeight = std::round(height * kDocumentHeightPart);
    std::vector<CGSize> sizes;
    CGFloat total = 0;
    for (size_t i = 0; i < document->pages.size(); ++i) {
        const CGSize texture = images[i].size;
        if (texture.width <= 0 || texture.height <= 0) {
            sizes.push_back(CGSizeZero);
            continue;
        }
        const CGFloat shown = pageHeight * texture.height / textureHeight;
        const CGFloat aspect = document->pages[i].scaled ? width / height : kDocumentAspect * texture.width / texture.height;
        sizes.push_back(CGSizeMake(shown * aspect, shown));
        total += shown * aspect;
    }
    const CGFloat fit = total > width * kDocumentWidthPart ? width * kDocumentWidthPart / total : 1;
    CGFloat x = std::round((width - total * fit) * 0.5);
    const CGFloat top = std::round(height * kDocumentTopPart + pageHeight * (1 - fit) * 0.5);
    for (size_t i = 0; i < document->pages.size(); ++i) {
        const CGSize size = CGSizeMake(std::round(sizes[i].width * fit), std::round(sizes[i].height * fit));
        if (size.width <= 0) continue;
        const gp::DocumentPage& page = document->pages[i];
        UIImageView* sheet = [[UIImageView alloc] initWithImage:images[i]];
        sheet.frame = CGRectMake(x, top, size.width, size.height);
        [_overlay addSubview:sheet];
        [self printDocumentPage:page on:sheet texture:images[i].size];
        if (document->map && i == 0 && !document->level.empty()) {
            gp::UiMap level;
            level.world = document->level;
            level.left = float(document->level_coords[0]);
            level.top = float(document->level_coords[1]);
            level.right = float(document->level_coords[2]);
            level.bottom = float(document->level_coords[3]);
            [self addMapMarkerOn:sheet map:level];
        }
        x += size.width;
    }
    UIImage* close = [_assets.fontSmall imageForText:@"Close"
                                                scale:[self dialogueScale] * kDocumentClosePart
                                                width:0
                                                align:gp::TextAlign::Left];
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = CGRectMake(std::round((width - close.size.width) * 0.5) - kButton,
                              std::round(height * kDocumentCloseTop) - kMargin, close.size.width + kButton * 2,
                              close.size.height + kMargin * 2);
    UIImageView* label = [self imageViewWith:close color:ui_parchment()];
    label.frame = CGRectMake(kButton, kMargin, close.size.width, close.size.height);
    label.userInteractionEnabled = NO;
    [button addSubview:label];
    [button addTarget:self action:@selector(closeDocument) forControlEvents:UIControlEventTouchUpInside];
    [_overlay addSubview:button];
}

- (void)printDocumentPage:(const gp::DocumentPage&)page on:(UIView*)sheet texture:(CGSize)texture {
    if (page.lines.empty() || texture.width <= 0 || texture.height <= 0) return;
    GameUiFont* font = [_assets fontNamed:ui_string(page.font)] ?: _assets.fontSmall;
    const CGFloat sx = CGRectGetWidth(sheet.bounds) / texture.width;
    const CGFloat sy = CGRectGetHeight(sheet.bounds) / texture.height;
    const CGFloat scale = sy / kLineSpacing;
    const CGFloat pitch = [font lineHeight:scale];
    auto margin = [&](const gp::DocumentLine& line, size_t side) {
        const CGFloat value = CGFloat(line.margins[side]);
        if (line.pixels) return value * (side % 2 == 0 ? sx : sy);
        const CGFloat extent = side % 2 == 0 ? CGRectGetWidth(sheet.bounds) : CGRectGetHeight(sheet.bounds);
        return value * extent / CGFloat(kDocumentVirtual);
    };
    CGFloat y = margin(page.lines.front(), 1);
    for (const gp::DocumentLine& line : page.lines) {
        const CGFloat left = margin(line, 0);
        const CGFloat right = margin(line, 2);
        const CGFloat room = std::max<CGFloat>(1, CGRectGetWidth(sheet.bounds) - left - right);
        UIImage* image = [font imageForText:ui_string(line.text) scale:scale width:room align:gp::TextAlign::Left];
        if (image) {
            UIImageView* text = [self imageViewWith:image color:ui_ink()];
            text.frame = CGRectMake(std::round(left), std::round(y), room, image.size.height);
            [sheet addSubview:text];
        }
        const NSInteger lines = image ? std::max<NSInteger>(1, NSInteger(std::lround(image.size.height / pitch))) : 1;
        y += pitch * CGFloat(lines);
    }
}

- (NSString*)optionKey:(const gp::MenuItemDef&)item {
    if (item.option_section == "SOUND" && item.option == "soundVolume") return @"sound_volume";
    if (item.option_section == "SOUND" && item.option == "musicVolume") return @"music_volume";
    return [NSString stringWithFormat:@"opt.%s.%s", item.option_section.c_str(), item.option.c_str()];
}

- (float)optionValue:(const gp::MenuItemDef&)item {
    NSString* key = [self optionKey:item];
    id stored = [key hasPrefix:@"opt."] ? game_option(_gameDirectory, item.option_section, item.option)
                                        : [NSUserDefaults.standardUserDefaults objectForKey:key];
    if (stored) return [stored floatValue];
    std::string value;
    if (_gameDirectory && gp::gothic_ini_value(_gameDirectory.UTF8String, item.option_section, item.option, value)) {
        return float(std::atof(value.c_str()));
    }
    if (item.type == gp::MenuItemType::Slider && item.option_section == "VIDEO") return 0.5f;
    return item.type == gp::MenuItemType::Slider ? 1.0f : 0.0f;
}

- (BOOL)animatedWindows {
    NSString* stored = game_option(_gameDirectory, "GAME", "animatedWindows");
    return stored ? [stored intValue] != 0 : YES;
}

- (void)buildSettings {
#if TARGET_OS_MACCATALYST
    [self buildPcSettings];
#else
    [self buildMobileSettings];
#endif
}

- (CGFloat)addPcRow:(size_t)index y:(CGFloat)y width:(CGFloat)width row:(CGFloat)row content:(UIView*)content enabled:(BOOL)enabled {
    const MobileOption& option = _mobileRows[index];
    const CGFloat scale = [self bodyScale];
    const CGFloat half = std::round(width * 0.5);
    UIView* line = [[UIView alloc] initWithFrame:CGRectMake(0, y, width, row)];
    line.alpha = enabled ? 1.0 : kOptionDisabledAlpha;
    line.userInteractionEnabled = enabled;
    [content addSubview:line];
    UIImage* text = [_assets.fontSmall imageForText:[self mobileLabel:option] scale:scale width:half align:gp::TextAlign::Left];
    UIImageView* labelView = [self imageViewWith:text color:ui_parchment()];
    labelView.frame = CGRectMake(std::round(width * 0.08), std::round((row - text.size.height) * 0.5), half, text.size.height);
    labelView.userInteractionEnabled = NO;
    if (option.slider) {
        [line addSubview:labelView];
        const CGFloat barHeight = std::max(kAmountKnob, _assets.amountBar.size.height);
        GameUiAmountSlider* control =
            [[GameUiAmountSlider alloc] initWithFrame:CGRectMake(std::round(width * 0.55), std::round((row - barHeight) * 0.5),
                                                                 std::round(width * 0.37), barHeight)
                                                  bar:_assets.amountBar
                                                 knob:_assets.amountKnob
                                              pressed:_assets.amountKnobPressed];
        control.minimum = 0;
        control.maximum = kSettingsSliderSteps;
        control.value = NSInteger(std::lround(std::clamp([self mobileValue:option], 0.0f, 1.0f) * float(kSettingsSliderSteps)));
        control.tag = NSInteger(index);
        [control addTarget:self action:@selector(slidePcOption:) forControlEvents:UIControlEventValueChanged];
        [line addSubview:control];
        return y + row;
    }
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = line.bounds;
    [button addSubview:labelView];
    NSArray<NSString*>* choices = [self mobileChoices:option];
    const NSInteger count = std::max<NSInteger>(1, NSInteger(choices.count));
    const NSInteger chosen = std::clamp<NSInteger>(NSInteger(std::lround([self mobileValue:option])), 0, count - 1);
    NSString* value = choices.count > 0 ? choices[NSUInteger(chosen)] : @"";
    UIImage* valueImage = [_assets.fontSmall imageForText:value scale:scale width:0 align:gp::TextAlign::Left];
    UIImageView* valueView = [self imageViewWith:valueImage color:ui_white()];
    valueView.frame = CGRectMake(std::round(width * 0.62), std::round((row - valueImage.size.height) * 0.5),
                                 valueImage.size.width, valueImage.size.height);
    valueView.userInteractionEnabled = NO;
    [button addSubview:valueView];
    button.tag = NSInteger(index);
    [button addTarget:self action:option.kind == OptionKind::Link ? @selector(openMobileLink:) : @selector(nextMobileChoice:)
        forControlEvents:UIControlEventTouchUpInside];
    [line addSubview:button];
    return y + row;
}

- (void)slidePcOption:(GameUiAmountSlider*)sender {
    if (sender.tag < 0 || size_t(sender.tag) >= _mobileRows.size()) return;
    [self setMobileValue:float(sender.value) / float(kSettingsSliderSteps) row:_mobileRows[size_t(sender.tag)]];
}

- (void)buildPcGraphics {
    const CGRect area = [self contentRect];
    const CGFloat width = CGRectGetWidth(area);
    const CGFloat row = std::round(CGRectGetHeight(area) * kSettingsRow);
    UIView* content = [[UIView alloc] initWithFrame:CGRectMake(0, 0, width, CGRectGetHeight(area))];
    UIImage* title = [_assets.fontLarge imageForText:[self localText:@"GRAPHICS MODE"]
                                               scale:[self bodyScale]
                                               width:width
                                               align:gp::TextAlign::Center];
    UIImageView* titleView = [self imageViewWith:title color:ui_gold()];
    titleView.frame = CGRectMake(0, std::round(row * 0.3), width, title.size.height);
    [content addSubview:titleView];
    id<GameUiSource> source = self.source;
    _mobileRows = graphics_page_rows([source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1]);
    const BOOL enhanced = self.graphicsEnhanced;
    CGFloat y = std::round(CGRectGetHeight(area) * kSettingsTop);
    for (size_t index = 0; index < _mobileRows.size(); ++index) {
        y = [self addPcRow:index y:y width:width row:row content:content enabled:enhanced || _mobileRows[index].kind == OptionKind::Plain];
    }
    content.frame = CGRectMake(0, 0, width, std::max(y, CGRectGetHeight(area)));
    UIScrollView* scroll = [self scrollViewIn:area content:content];
    scroll.contentOffset = CGPointMake(0, std::min(_graphicsScroll, std::max<CGFloat>(0, y - CGRectGetHeight(area))));
    _graphicsScrollView = scroll;
    [_panel addSubview:scroll];
}

- (void)buildPcSettings {
    _graphicsScrollView = nil;
    if (!_settingsStack.empty() && _settingsStack.back() == kGraphicsPage) {
        [self buildPcGraphics];
        return;
    }
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus && !_settingsStack.empty() ? menus->menu(_settingsStack.back()) : nullptr;
    if (!menu) return;
    const BOOL inGame = _settingsReturn != GameUiScreenStartMenu;
    const CGRect area = [self contentRect];
    UIView* content = [[UIView alloc] initWithFrame:CGRectMake(0, 0, CGRectGetWidth(area), CGRectGetHeight(area))];
    const CGFloat scale = [self bodyScale];
    const CGFloat width = CGRectGetWidth(area);
    const CGFloat row = std::round(CGRectGetHeight(area) * kSettingsRow);
    CGFloat y = std::round(CGRectGetHeight(area) * kSettingsTop);
    const gp::MenuItemDef* previous = nullptr;
    BOOL titled = NO;
    _settingsItems.clear();
    for (size_t position = 0; position < menu->items.size(); ++position) {
        const gp::MenuItemDef& item = menu->items[position];
        const gp::MenuItemDef* label = previous;
        previous = &item;
        if (inGame ? !item.shown_in_game() : !item.shown_out_of_game()) continue;
        const BOOL option = !item.option.empty() &&
                            (item.type == gp::MenuItemType::ChoiceBox || item.type == gp::MenuItemType::Slider);
        const BOOL submenu = item.action[0] == gp::kMenuActionStartMenu && !item.action_target[0].empty();
        if (!titled && !item.selectable() && !option && !item.text[0].empty()) {
            titled = YES;
            UIImage* title = [_assets.fontLarge imageForText:ui_string(item.text[0])
                                                       scale:scale
                                                       width:width
                                                       align:gp::TextAlign::Center];
            UIImageView* view = [self imageViewWith:title color:ui_gold()];
            view.frame = CGRectMake(0, std::round(row * 0.3), width, title.size.height);
            [content addSubview:view];
            continue;
        }
        if (!option && !submenu) continue;
        NSString* caption = ui_string(submenu ? item.text[0] : label ? label->text[0] : std::string());
        NSString* value = nil;
        const BOOL slider = option && item.type == gp::MenuItemType::Slider;
        if (slider) {
            UIView* line = [[UIView alloc] initWithFrame:CGRectMake(0, y, width, row)];
            UIImage* text = [_assets.fontSmall imageForText:caption
                                                      scale:scale
                                                      width:std::round(width * 0.5)
                                                      align:gp::TextAlign::Left];
            UIImageView* labelView = [self imageViewWith:text color:ui_parchment()];
            labelView.frame = CGRectMake(std::round(width * 0.08), std::round((row - text.size.height) * 0.5),
                                         std::round(width * 0.5), text.size.height);
            [line addSubview:labelView];
            const CGFloat barHeight = std::max(kAmountKnob, _assets.amountBar.size.height);
            GameUiAmountSlider* control =
                [[GameUiAmountSlider alloc] initWithFrame:CGRectMake(std::round(width * 0.55), std::round((row - barHeight) * 0.5),
                                                                     std::round(width * 0.37), barHeight)
                                                      bar:_assets.amountBar
                                                     knob:_assets.amountKnob
                                                  pressed:_assets.amountKnobPressed];
            control.minimum = 0;
            control.maximum = kSettingsSliderSteps;
            control.value = NSInteger(std::lround(std::clamp([self optionValue:item], 0.0f, 1.0f) * float(kSettingsSliderSteps)));
            control.tag = NSInteger(_settingsItems.size());
            [control addTarget:self action:@selector(slideSetting:) forControlEvents:UIControlEventValueChanged];
            [line addSubview:control];
            _settingsItems.push_back(position);
            [content addSubview:line];
            y += row;
            continue;
        }
        if (option) {
            const float current = [self optionValue:item];
            NSArray<NSString*>* choices = [ui_string(item.text[0]) componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"#|"]];
            const NSInteger chosen = std::clamp<NSInteger>(NSInteger(current), 0, NSInteger(choices.count) - 1);
            value = choices.count > 0 ? choices[NSUInteger(chosen)] : @"";
        }
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(0, y, width, row);
        const CGFloat half = std::round(width * 0.5);
        UIImage* text = [_assets.fontSmall imageForText:caption
                                                  scale:scale
                                                  width:option ? half : width
                                                  align:option ? gp::TextAlign::Left : gp::TextAlign::Center];
        UIImageView* labelView = [self imageViewWith:text color:ui_parchment()];
        labelView.frame = CGRectMake(option ? std::round(width * 0.08) : 0, std::round((row - text.size.height) * 0.5),
                                     option ? half : width, text.size.height);
        labelView.userInteractionEnabled = NO;
        [button addSubview:labelView];
        if (value) {
            UIImage* valueImage = [_assets.fontSmall imageForText:value scale:scale width:0 align:gp::TextAlign::Left];
            UIImageView* valueView = [self imageViewWith:valueImage color:ui_white()];
            valueView.frame = CGRectMake(std::round(width * 0.62), std::round((row - valueImage.size.height) * 0.5),
                                         valueImage.size.width, valueImage.size.height);
            valueView.userInteractionEnabled = NO;
            [button addSubview:valueView];
        }
        button.tag = NSInteger(_settingsItems.size());
        _settingsItems.push_back(position);
        [button addTarget:self action:@selector(selectSetting:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
        y += row;
    }
    _mobileRows.clear();
    if (_settingsStack.back() == "MENU_OPT_VIDEO") {
        _mobileRows.push_back({"VIDEO", "perfQualityIndex", "enhanced_graphics", false, false, "Enhanced graphics",
                               "no|yes", 0, OptionKind::Link});
    } else if (_settingsStack.back() == "MENU_OPT_CONTROLS") {
        _mobileRows.push_back({"GAME", "controlMode", "enhanced_controls", false, false, "Control Mode",
                               "control.mode.choices", 0});
    }
    for (size_t index = 0; index < _mobileRows.size(); ++index) {
        y = [self addPcRow:index y:y width:width row:row content:content enabled:YES];
    }
    content.frame = CGRectMake(0, 0, width, std::max(y, CGRectGetHeight(area)));
    UIScrollView* scroll = [self scrollViewIn:area content:content];
    [_panel addSubview:scroll];
}

- (void)loadGameOptionText {
    if (_gameOptionText) return;
    _gameOptionText = [NSMutableDictionary dictionary];
    gp::MenuScript* menus = _assets.menus;
    if (!menus) return;
    for (const char* name : {"MENU_OPT_GAME", "MENU_OPT_VIDEO", "MENU_OPT_AUDIO", "MENU_OPT_CONTROLS", "MENU_OPT_GRAPHICS",
                             "MENU_OPT_EXT", "MENU_OPTIONS"}) {
        const gp::MenuDef* menu = menus->menu(name);
        if (!menu) continue;
        const gp::MenuItemDef* previous = nullptr;
        for (const gp::MenuItemDef& item : menu->items) {
            const gp::MenuItemDef* label = previous;
            previous = &item;
            if (item.option.empty() || (item.type != gp::MenuItemType::ChoiceBox && item.type != gp::MenuItemType::Slider)) {
                continue;
            }
            NSString* key = [NSString stringWithFormat:@"%s:%s", item.option_section.c_str(), item.option.c_str()];
            if (_gameOptionText[key] || !label || label->text[0].empty()) continue;
            _gameOptionText[key] = @[ ui_string(label->text[0]), ui_string(item.text[0]) ];
        }
    }
}

- (NSArray<NSString*>*)gameOptionText:(const MobileOption&)row {
    if (!row.from_game) return nil;
    [self loadGameOptionText];
    return _gameOptionText[[NSString stringWithFormat:@"%s:%s", row.section, row.key]];
}

- (NSString*)mobileLabel:(const MobileOption&)row {
    NSArray<NSString*>* text = [self gameOptionText:row];
    return text.firstObject.length > 0 ? text.firstObject : [self localText:@(row.label)];
}

- (NSArray<NSString*>*)mobileChoices:(const MobileOption&)row {
    NSString* text = [self gameOptionText:row].lastObject;
    if (text.length == 0 && row.choices && std::strcmp(row.choices, "no|yes") == 0) {
        [self loadGameOptionText];
        text = _gameOptionText[@"GAME:subTitles"].lastObject;
    }
    if (text.length == 0) text = row.choices ? [self localText:@(row.choices)] : @"";
    return [text componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"#|"]];
}

- (NSString*)detectGameLanguage {
    struct Word {
        const char* language;
        NSStringEncoding encoding;
        NSString* game;
        NSString* controls;
    };
    static const Word words[] = {
        {"en", NSWindowsCP1252StringEncoding, @"game", @"controls"},
        {"de", NSWindowsCP1252StringEncoding, @"spiel", @"steuerung"},
        {"pl", NSWindowsCP1250StringEncoding, @"gra", @"sterowanie"},
        {"ru", NSWindowsCP1251StringEncoding, @"\u0438\u0433\u0440\u0430", @"\u0443\u043f\u0440\u0430\u0432\u043b\u0435\u043d\u0438\u0435"},
        {"fr", NSWindowsCP1252StringEncoding, @"jeu", @"contr\u00f4les"},
        {"es", NSWindowsCP1252StringEncoding, @"juego", @"controles"},
        {"it", NSWindowsCP1252StringEncoding, @"gioco", @"controlli"},
        {"cs", NSWindowsCP1250StringEncoding, @"hra", @"ovl\u00e1d\u00e1n\u00ed"},
    };
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus ? menus->menu("MENU_OPTIONS") : nullptr;
    if (!menu) return @"en";
    for (const gp::MenuItemDef& item : menu->items) {
        if (item.action[0] != gp::kMenuActionStartMenu || item.text[0].empty()) continue;
        const std::string& target = item.action_target[0];
        const bool game = target == "MENU_OPT_GAME";
        const bool controls = target.rfind("MENU_OPT_CONTROLS", 0) == 0;
        if (!game && !controls) continue;
        for (const Word& word : words) {
            NSString* text = [[NSString alloc] initWithBytes:item.text[0].data()
                                                      length:item.text[0].size()
                                                    encoding:word.encoding];
            NSString* folded = [[text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet]
                lowercaseStringWithLocale:nil];
            if ([folded isEqualToString:game ? word.game : word.controls]) return @(word.language);
        }
    }
    return @"en";
}

- (NSString*)localText:(NSString*)key {
    if (!_gameLanguage) _gameLanguage = [self detectGameLanguage];
    NSBundle* bundle = NSBundle.mainBundle;
    NSString* path = [NSBundle.mainBundle pathForResource:_gameLanguage ofType:@"lproj"];
    if (NSBundle* local = path ? [NSBundle bundleWithPath:path] : nil) bundle = local;
    NSString* text = [bundle localizedStringForKey:key value:key table:@"GameText"];
    NSStringEncoding encoding = NSWindowsCP1252StringEncoding;
    if ([_gameLanguage isEqualToString:@"ru"]) encoding = NSWindowsCP1251StringEncoding;
    if ([_gameLanguage isEqualToString:@"pl"] || [_gameLanguage isEqualToString:@"cs"]) encoding = NSWindowsCP1250StringEncoding;
    NSData* bytes = [text dataUsingEncoding:encoding allowLossyConversion:YES];
    if (!bytes) return text;
    return ui_string(std::string(static_cast<const char*>(bytes.bytes), bytes.length));
}

- (NSString*)mobileTitle:(const std::string&)menuName fallback:(const char*)fallback {
    gp::MenuScript* menus = _assets.menus;
    if (const gp::MenuDef* menu = menus ? menus->menu(menuName) : nullptr) {
        for (const gp::MenuItemDef& item : menu->items) {
            if (item.type == gp::MenuItemType::Text && !item.selectable() && item.option.empty() && !item.text[0].empty()) {
                return ui_string(item.text[0]);
            }
        }
    }
    return [self localText:@(fallback)];
}

- (NSString*)mobileEntry:(const MobilePage&)page {
    if (page.own_text) return [self localText:@(page.entry)];
    gp::MenuScript* menus = _assets.menus;
    if (const gp::MenuDef* menu = menus ? menus->menu("MENU_OPTIONS") : nullptr) {
        for (const gp::MenuItemDef& item : menu->items) {
            if (item.action[0] == gp::kMenuActionStartMenu && item.action_target[0] == page.menu && !item.text[0].empty()) {
                return ui_string(item.text[0]);
            }
        }
    }
    return [self localText:@(page.entry)];
}

- (BOOL)graphicsEnhanced {
    return app_graphics_settings().enhanced;
}

- (float)mobileValue:(const MobileOption&)row {
    if (row.kind == OptionKind::Item) {
        NSString* off = [graphics_off_tokens() componentsJoinedByString:@","];
        const gp::GraphicsSettings all = gp::graphics_from_environment(true, TARGET_OS_MACCATALYST, off.UTF8String);
        for (const gp::GraphicsItem& item : gp::graphics_items()) {
            if (std::strcmp(item.key, row.key) == 0) return gp::graphics_item_on(all, item) ? 1 : 0;
        }
        return row.fallback;
    }
    if (row.kind == OptionKind::Distance) {
        const float distance = app_graphics_settings().view_distance;
        id stored = [NSUserDefaults.standardUserDefaults objectForKey:kViewDistanceKey];
        const float value = stored ? std::clamp([stored floatValue], kViewDistanceMin, kViewDistanceMax)
                                   : (self.graphicsEnhanced ? distance : kViewDistanceDefault);
        return (value - kViewDistanceMin) / (kViewDistanceMax - kViewDistanceMin);
    }
    if (row.defaults) {
        id stored = [NSUserDefaults.standardUserDefaults objectForKey:@(row.defaults)];
        if (stored && std::strcmp(row.defaults, "frame_rate") == 0) {
            NSArray<NSString*>* choices = [self mobileChoices:row];
            for (NSUInteger i = 0; i < choices.count; ++i) {
                if (choices[i].integerValue == [stored integerValue]) return float(i);
            }
            return row.fallback;
        }
        if (stored) return [stored floatValue];
    } else if (NSString* stored = game_option(_gameDirectory, row.section, row.key)) {
        return stored.floatValue;
    }
    std::string value;
    if (row.from_game && _gameDirectory && gp::gothic_ini_value(_gameDirectory.UTF8String, row.section, row.key, value)) {
        return float(std::atof(value.c_str()));
    }
    id<GameUiSource> source = self.source;
    if (std::strcmp(row.key, "subTitles") == 0 && [source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1]) {
        return 1;
    }
    return row.fallback;
}

- (void)setMobileValue:(float)value row:(const MobileOption&)row {
    NSString* key = nil;
    if (row.kind == OptionKind::Item) {
        NSMutableArray<NSString*>* tokens = [graphics_off_tokens() mutableCopy];
        NSString* token = @(row.key);
        [tokens removeObject:token];
        if (value == 0) [tokens addObject:token];
        [NSUserDefaults.standardUserDefaults setObject:[tokens componentsJoinedByString:@","] forKey:kGraphicsOffKey];
        if (_settingChanged) _settingChanged(kGraphicsOffKey, value);
        return;
    }
    if (row.kind == OptionKind::Distance) {
        const float distance = kViewDistanceMin + std::clamp(value, 0.0f, 1.0f) * (kViewDistanceMax - kViewDistanceMin);
        [NSUserDefaults.standardUserDefaults setFloat:distance forKey:kViewDistanceKey];
        if (_settingChanged) _settingChanged(kViewDistanceKey, distance);
        return;
    }
    if (row.defaults) {
        key = @(row.defaults);
        NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
        if (std::strcmp(row.defaults, "frame_rate") == 0) {
            NSArray<NSString*>* choices = [self mobileChoices:row];
            if (choices.count == 0) return;
            const NSInteger index = std::clamp<NSInteger>(NSInteger(std::lround(value)), 0, NSInteger(choices.count) - 1);
            value = float(choices[NSUInteger(index)].integerValue);
            [defaults setInteger:NSInteger(value) forKey:key];
        } else if (std::strcmp(row.defaults, "enhanced_graphics") == 0 || std::strcmp(row.defaults, "enhanced_controls") == 0) {
            [defaults setBool:value != 0 forKey:key];
        } else {
            [defaults setFloat:value forKey:key];
        }
    } else {
        key = [NSString stringWithFormat:@"opt.%s.%s", row.section, row.key];
        set_game_option(_gameDirectory, row.section, row.key, game_option_number(value));
    }
    if (_settingChanged) _settingChanged(key, value);
}

- (UIImage*)optionText:(NSString*)text width:(CGFloat)width align:(gp::TextAlign)align {
    const CGFloat height = _assets.fontLarge.height > 0 ? CGFloat(_assets.fontLarge.height) : 32;
    const CGFloat scale = std::max<CGFloat>(0.4, [self vh:kOptionRowPitch] * 0.62 / height);
    return [_assets.fontLarge imageForText:text scale:scale width:width align:align];
}

- (UIButton*)optionButton:(NSString*)text frame:(CGRect)frame action:(SEL)action tag:(NSInteger)tag {
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = frame;
    button.tag = tag;
    UIImage* image = [self optionText:text width:CGRectGetWidth(frame) align:gp::TextAlign::Center];
    UIImageView* label = [self imageViewWith:image color:ui_parchment()];
    label.frame = CGRectMake(0, std::round((CGRectGetHeight(frame) - image.size.height) * 0.5), CGRectGetWidth(frame),
                             image.size.height);
    label.userInteractionEnabled = NO;
    [button addSubview:label];
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [_panel addSubview:button];
    return button;
}

- (void)buildMobileSettings {
    _graphicsScrollView = nil;
    if (_settingsReturn == GameUiScreenStartMenu && _assets.startScreen) {
        UIImageView* back = [[UIImageView alloc] initWithImage:_assets.startScreen];
        back.contentMode = UIViewContentModeScaleAspectFill;
        back.clipsToBounds = YES;
        back.frame = self.bounds;
        [_overlay insertSubview:back belowSubview:_panel];
    }
    const std::string menuName = _settingsStack.empty() ? std::string("MENU_OPTIONS") : _settingsStack.back();
    const BOOL graphicsPage = menuName == kGraphicsPage;
    const MobilePage* page = graphicsPage ? nullptr : mobile_page(menuName);
    NSString* title = graphicsPage                      ? [self localText:@"GRAPHICS MODE"]
                      : page && page->own_text          ? [self localText:@(page->title)]
                                                        : [self mobileTitle:menuName fallback:page ? page->title : "SETTINGS"];
    UIImage* titleImage = [self optionText:title width:[self vw:kOptionTitleWidth] align:gp::TextAlign::Center];
    UIImageView* titleView = [self imageViewWith:titleImage color:ui_gold()];
    titleView.frame = CGRectMake([self vx:kOptionTitleX], [self vy:kOptionTitleY], [self vw:kOptionTitleWidth],
                                 titleImage.size.height);
    [_panel addSubview:titleView];
    _mobileRows.clear();
    if (graphicsPage) {
        id<GameUiSource> source = self.source;
        const bool gothic1 = [source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1];
        _mobileRows = graphics_page_rows(gothic1);
        const CGFloat top = [self vy:kOptionRowY];
        const CGFloat bottom = [self vy:kOptionResetY + kOptionRowPitch];
        UIScrollView* scroll = [[UIScrollView alloc] initWithFrame:CGRectMake(0, top, CGRectGetWidth(_panel.bounds), bottom - top)];
        scroll.showsVerticalScrollIndicator = NO;
        scroll.backgroundColor = UIColor.clearColor;
        const BOOL enhanced = self.graphicsEnhanced;
        for (size_t i = 0; i < _mobileRows.size(); ++i) {
            const BOOL enabled = enhanced || _mobileRows[i].kind == OptionKind::Plain;
            [self addMobileRow:i y:[self vy:kOptionRowY + int32_t(i) * kOptionRowPitch] - top host:scroll enabled:enabled];
        }
        scroll.contentSize = CGSizeMake(CGRectGetWidth(scroll.bounds),
                                        [self vy:kOptionRowY + int32_t(_mobileRows.size()) * kOptionRowPitch] - top);
        scroll.contentOffset = CGPointMake(0, std::min(_graphicsScroll, std::max<CGFloat>(0, scroll.contentSize.height -
                                                                                              CGRectGetHeight(scroll.bounds))));
        _graphicsScrollView = scroll;
        [_panel addSubview:scroll];
        return;
    }
    if (!page) {
        const std::vector<MobilePage>& pages = mobile_pages();
        for (size_t i = 0; i < pages.size(); ++i) {
            const CGRect frame = CGRectMake([self vx:kOptionPageX], [self vy:kOptionPageY + int32_t(i) * kOptionRowPitch],
                                            [self vw:kOptionPageWidth], [self vh:kOptionRowPitch]);
            [self optionButton:[self mobileEntry:pages[i]] frame:frame action:@selector(openMobilePage:) tag:NSInteger(i)];
        }
        return;
    }
    _mobileRows = page->rows;
    for (size_t i = 0; i < _mobileRows.size(); ++i) {
        [self addMobileRow:i y:[self vy:kOptionRowY + int32_t(i) * kOptionRowPitch] host:_panel enabled:YES];
    }
    if (page->reset) {
        const CGRect frame = CGRectMake([self vx:(gp::kMenuVirtualSize - kOptionResetWidth) / 2], [self vy:kOptionResetY],
                                        [self vw:kOptionResetWidth], [self vh:kOptionRowPitch]);
        [self optionButton:[self localText:@"Reset to defaults"] frame:frame action:@selector(resetMobilePage:) tag:0];
    }
}

- (void)addMobileRow:(size_t)index y:(CGFloat)y host:(UIView*)host enabled:(BOOL)enabled {
    const MobileOption& row = _mobileRows[index];
    UIView* line = [[UIView alloc] initWithFrame:CGRectMake(0, y, CGRectGetWidth(host.bounds), [self vh:kOptionRowPitch])];
    line.alpha = enabled ? 1.0 : kOptionDisabledAlpha;
    line.userInteractionEnabled = enabled;
    [host addSubview:line];
    UIImage* labelImage = [self optionText:[self mobileLabel:row] width:[self vw:kOptionLabelWidth] align:gp::TextAlign::Left];
    UIImageView* label = [self imageViewWith:labelImage color:ui_parchment()];
    label.frame = CGRectMake([self vx:kOptionLabelX], std::round(([self vh:kOptionRowPitch] - labelImage.size.height) * 0.5),
                             [self vw:kOptionLabelWidth], labelImage.size.height);
    [line addSubview:label];
    const CGFloat top = [self vh:kOptionControlInset];
    const CGFloat height = [self vh:kOptionControlHeight];
    if (row.slider) {
        GameUiOptionSlider* slider =
            [[GameUiOptionSlider alloc] initWithFrame:CGRectMake([self vx:kOptionSliderX], top, [self vw:kOptionSliderWidth], height)
                                                track:_assets.optionTrack
                                                 fill:_assets.optionFill
                                                 knob:_assets.optionKnob];
        slider.value = [self mobileValue:row];
        slider.tag = NSInteger(index);
        [slider addTarget:self action:@selector(slideMobileOption:) forControlEvents:UIControlEventValueChanged];
        [line addSubview:slider];
        return;
    }
    [self addMobileChoice:row index:NSInteger(index) top:top height:height host:line];
}

- (void)addMobileChoice:(const MobileOption&)row
                  index:(NSInteger)index
                    top:(CGFloat)top
                 height:(CGFloat)height
                   host:(UIView*)host {
    const BOOL link = row.kind == OptionKind::Link;
    NSArray<NSString*>* choices = [self mobileChoices:row];
    const NSInteger count = std::max<NSInteger>(1, NSInteger(choices.count));
    const NSInteger chosen = std::clamp<NSInteger>(NSInteger(std::lround([self mobileValue:row])), 0, count - 1);
    const CGRect box = CGRectMake([self vx:kOptionChoiceX], top, [self vw:kOptionChoiceWidth], height);
    UIButton* boxButton = [UIButton buttonWithType:UIButtonTypeCustom];
    boxButton.frame = box;
    boxButton.tag = index;
    if (_assets.optionBox) {
        [boxButton setBackgroundImage:_assets.optionBox forState:UIControlStateNormal];
    } else {
        boxButton.backgroundColor = [UIColor colorWithWhite:0.04 alpha:0.75];
    }
    NSString* value = choices.count > 0 ? choices[NSUInteger(chosen)] : @"";
    const CGFloat fontHeight = _assets.fontSmall.height > 0 ? CGFloat(_assets.fontSmall.height) : 18;
    UIImage* valueImage = [_assets.fontSmall imageForText:value
                                                    scale:std::max<CGFloat>(0.3, height * 0.42 / fontHeight)
                                                    width:CGRectGetWidth(box)
                                                    align:gp::TextAlign::Center];
    UIImageView* valueView = [self imageViewWith:valueImage color:ui_parchment()];
    valueView.frame = CGRectMake(0, std::round((height - valueImage.size.height) * 0.5), CGRectGetWidth(box), valueImage.size.height);
    valueView.userInteractionEnabled = NO;
    [boxButton addSubview:valueView];
    [boxButton addTarget:self action:link ? @selector(openMobileLink:) : @selector(nextMobileChoice:)
        forControlEvents:UIControlEventTouchUpInside];
    [host addSubview:boxButton];
    const CGFloat gap = [self vw:kOptionArrowGap];
    UIImage* left = _assets.optionArrow;
    UIImage* right = left ? [UIImage imageWithCGImage:left.CGImage scale:left.scale orientation:UIImageOrientationUpMirrored] : nil;
    for (int side = link ? 1 : 0; side < 2; ++side) {
        UIButton* arrow = [UIButton buttonWithType:UIButtonTypeCustom];
        arrow.frame = side == 0 ? CGRectMake(CGRectGetMinX(box) - gap - height, top, height, height)
                                : CGRectMake(CGRectGetMaxX(box) + gap, top, height, height);
        arrow.tag = index;
        if (UIImage* image = side == 0 ? left : right) [arrow setImage:image forState:UIControlStateNormal];
        arrow.imageView.contentMode = UIViewContentModeScaleAspectFit;
        arrow.contentHorizontalAlignment = UIControlContentHorizontalAlignmentFill;
        arrow.contentVerticalAlignment = UIControlContentVerticalAlignmentFill;
        [arrow addTarget:self
                      action:link ? @selector(openMobileLink:) : side == 0 ? @selector(previousMobileChoice:) : @selector(nextMobileChoice:)
            forControlEvents:UIControlEventTouchUpInside];
        [host addSubview:arrow];
    }
}

- (void)openMobilePage:(UIButton*)sender {
    const std::vector<MobilePage>& pages = mobile_pages();
    if (sender.tag < 0 || size_t(sender.tag) >= pages.size()) return;
    _settingsStack.push_back(pages[size_t(sender.tag)].menu);
    [self rebuildScreen];
}

- (void)openMobileLink:(UIButton*)sender {
    _graphicsScroll = 0;
    _settingsStack.push_back(kGraphicsPage);
    [self rebuildScreen];
}

- (void)slideMobileOption:(GameUiOptionSlider*)sender {
    if (sender.tag < 0 || size_t(sender.tag) >= _mobileRows.size()) return;
    [self setMobileValue:sender.value row:_mobileRows[size_t(sender.tag)]];
}

- (void)stepMobileChoice:(NSInteger)index by:(NSInteger)step {
    if (index < 0 || size_t(index) >= _mobileRows.size()) return;
    const MobileOption row = _mobileRows[size_t(index)];
    const NSInteger count = std::max<NSInteger>(1, NSInteger([self mobileChoices:row].count));
    const NSInteger current = std::clamp<NSInteger>(NSInteger(std::lround([self mobileValue:row])), 0, count - 1);
    [self setMobileValue:float((current + step + count) % count) row:row];
    if (_graphicsScrollView) _graphicsScroll = _graphicsScrollView.contentOffset.y;
    [self rebuildScreen];
}

- (void)previousMobileChoice:(UIButton*)sender {
    [self stepMobileChoice:sender.tag by:-1];
}

- (void)nextMobileChoice:(UIButton*)sender {
    [self stepMobileChoice:sender.tag by:1];
}

- (void)resetMobilePage:(UIButton*)sender {
    __weak GameUiView* weakSelf = self;
    [self confirmWithHeadline:[self localText:@"Reset to defaults?"]
                       detail:@""
                          yes:^{
                              GameUiView* strongSelf = weakSelf;
                              if (!strongSelf) return;
                              const std::vector<MobileOption> rows = strongSelf->_mobileRows;
                              for (const MobileOption& row : rows) [strongSelf setMobileValue:row.fallback row:row];
                              [strongSelf rebuildScreen];
                          }];
}

- (void)slideSetting:(GameUiAmountSlider*)sender {
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus && !_settingsStack.empty() ? menus->menu(_settingsStack.back()) : nullptr;
    if (!menu || size_t(sender.tag) >= _settingsItems.size()) return;
    const size_t position = _settingsItems[size_t(sender.tag)];
    if (position >= menu->items.size()) return;
    const gp::MenuItemDef& item = menu->items[position];
    const float next = float(sender.value) / float(kSettingsSliderSteps);
    NSString* key = [self optionKey:item];
    [NSUserDefaults.standardUserDefaults setFloat:next forKey:key];
    if (_settingChanged) _settingChanged(key, next);
}

- (void)selectSetting:(UIButton*)sender {
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus && !_settingsStack.empty() ? menus->menu(_settingsStack.back()) : nullptr;
    if (!menu || size_t(sender.tag) >= _settingsItems.size()) return;
    const size_t position = _settingsItems[size_t(sender.tag)];
    if (position >= menu->items.size()) return;
    const gp::MenuItemDef item = menu->items[position];
    if (item.action[0] == gp::kMenuActionStartMenu && !item.action_target[0].empty()) {
        _settingsStack.push_back(item.action_target[0]);
        [self rebuildScreen];
        return;
    }
    if (item.type == gp::MenuItemType::Slider) return;
    const float current = [self optionValue:item];
    NSString* key = [self optionKey:item];
    NSArray<NSString*>* choices = [ui_string(item.text[0]) componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"#|"]];
    const NSInteger count = std::max<NSInteger>(1, NSInteger(choices.count));
    const float next = float((NSInteger(current) + 1) % count);
    [NSUserDefaults.standardUserDefaults setInteger:NSInteger(next) forKey:key];
    if (_settingChanged) _settingChanged(key, next);
    [self rebuildScreen];
}

- (void)openMap {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiOwnedMaps)] || [source uiOwnedMaps].empty()) return;
    [self openScreen:GameUiScreenMap];
}

- (void)addMapMarkerOn:(UIView*)sheet map:(const gp::UiMap&)map {
    id<GameUiSource> source = self.source;
    float x = 0;
    float z = 0;
    float yaw = 0;
    std::string world;
    if (![source respondsToSelector:@selector(uiHeroX:z:yaw:world:)] || ![source uiHeroX:&x z:&z yaw:&yaw world:world]) return;
    const gp::UiMapMarker marker = gp::ui_map_marker(map, world, x, z, yaw);
    if (!marker.shown) return;
    UIImage* image = [_assets textureNamed:ui_string(marker.texture)];
    if (!image) return;
    const CGFloat width = CGRectGetWidth(self.bounds) * kMapMarker / kVirtual;
    const CGFloat height = CGRectGetHeight(self.bounds) * kMapMarker / kVirtual * CGRectGetWidth(self.bounds) /
                           std::max(CGRectGetHeight(self.bounds), CGFloat(1)) * 0.75;
    UIImageView* view = [[UIImageView alloc] initWithImage:image];
    view.frame = CGRectMake(std::round(marker.x * sheet.bounds.size.width - width * 0.5),
                            std::round(marker.y * sheet.bounds.size.height - height * 0.5), std::round(width),
                            std::round(height));
    [sheet addSubview:view];
}

- (void)buildMap {
    id<GameUiSource> source = self.source;
    const std::vector<gp::UiMap> maps =
        [source respondsToSelector:@selector(uiOwnedMaps)] ? [source uiOwnedMaps] : std::vector<gp::UiMap>{};
    _panel.image = nil;
    _panel.backgroundColor = UIColor.clearColor;
    _panel.frame = CGRectZero;
    _closeButton.hidden = YES;
    if (maps.empty()) {
        [self closeScreen];
        return;
    }
    if (_mapIndex < 0 || _mapIndex >= NSInteger(maps.size())) _mapIndex = 0;
    const gp::UiMap& map = maps[size_t(_mapIndex)];
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    UIImage* image = [_assets textureNamed:ui_string(map.texture)];
    CGFloat mapHeight = std::round(height * kMapHeightPart);
    CGFloat mapWidth = image.size.height > 0 ? mapHeight * image.size.width / image.size.height : mapHeight;
    const CGFloat arrow = width * kMapArrowWidth / kVirtual;
    if (mapWidth > width - arrow * 2) {
        mapHeight *= (width - arrow * 2) / mapWidth;
        mapWidth = width - arrow * 2;
    }
    const CGRect frame = CGRectMake(std::round((width - mapWidth) * 0.5), std::round((height - mapHeight) * 0.5),
                                    std::round(mapWidth), std::round(mapHeight));
    UIImageView* sheet = [[UIImageView alloc] initWithImage:image];
    sheet.frame = frame;
    [_overlay addSubview:sheet];
    [self addMapMarkerOn:sheet map:map];
    const CGFloat arrowHeight = height * kMapArrowHeight / kVirtual;
    for (int side = 0; side < 2; ++side) {
        const BOOL shown = side == 0 ? _mapIndex > 0 : _mapIndex < NSInteger(maps.size()) - 1;
        if (!shown) continue;
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(side == 0 ? CGRectGetMinX(frame) - arrow : CGRectGetMaxX(frame),
                                  std::round(CGRectGetMidY(frame) - arrowHeight * 0.5), std::round(arrow), std::round(arrowHeight));
        [button setImage:glyph_image(side == 0 ? GameUiGlyphPrevious : GameUiGlyphNext, std::round(arrow * 0.8), ui_parchment())
                forState:UIControlStateNormal];
        button.tag = side == 0 ? -1 : 1;
        [button addTarget:self action:@selector(stepMap:) forControlEvents:UIControlEventTouchUpInside];
        [_overlay addSubview:button];
    }
    const CGFloat closeSize = std::round(width * kMapCloseSize / kVirtual);
    UIButton* close = [UIButton buttonWithType:UIButtonTypeCustom];
    close.frame = CGRectMake(CGRectGetMaxX(frame) - closeSize - std::round(width * kMapCloseInset / kVirtual),
                             CGRectGetMinY(frame) + std::round(height * kMapCloseInset / kVirtual), closeSize, closeSize);
    UIImage* closeIcon = ui_asset(@"close", 2) ?: pack_icon(@"close");
    [close setImage:closeIcon ? padded_image(closeIcon, closeSize, kCloseIconPart)
                              : glyph_image(GameUiGlyphClose, kCloseGlyph, ui_parchment())
           forState:UIControlStateNormal];
    [close setBackgroundImage:_assets.buttonSquare forState:UIControlStateNormal];
    [close addTarget:self action:@selector(closeScreen) forControlEvents:UIControlEventTouchUpInside];
    [_overlay addSubview:close];
}

- (void)stepMap:(UIButton*)sender {
    _mapIndex += sender.tag;
    [self rebuildScreen];
}

- (void)closeDocument {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(uiCloseDocument)]) [source uiCloseDocument];
    [self closeScreen];
}

- (CGFloat)printFontScale {
#if TARGET_OS_MACCATALYST
    [self macUpdatePixel];
    return _macPx > 0 ? _macPx : 1;
#else
    return [self gameFontScale];
#endif
}

- (CGFloat)gameFontScale {
    const CGFloat fontHeight = _assets.fontSmall.height > 0 ? CGFloat(_assets.fontSmall.height) : 18;
    return CGRectGetHeight(self.bounds) * kGameFontShare / fontHeight;
}

- (void)pollPrintLines {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiTakePrintLines)] || !_assets) return;
    const std::vector<std::string> lines = [source uiTakePrintLines];
    if ([source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1]) return;
    if (!_printLines) _printLines = [NSMutableArray array];
    BOOL changed = NO;
    for (const std::string& line : lines) {
        [_printLines addObject:ui_string(line)];
        changed = YES;
    }
    const CFTimeInterval now = CACurrentMediaTime();
    const double interval = [source respondsToSelector:@selector(uiPrintScrollSeconds)] ? [source uiPrintScrollSeconds] : 1.0;
    if (_printScrollAt <= 0 || (changed && _printLines.count == lines.size())) _printScrollAt = now + interval;
    while (_printLines.count > 0 && now >= _printScrollAt) {
        [_printLines removeObjectAtIndex:0];
        _printScrollAt += interval;
        changed = YES;
    }
    while (_printLines.count > NSUInteger(kPrintLines)) {
        [_printLines removeObjectAtIndex:0];
        changed = YES;
    }
    if (_printLines.count == 0) _printScrollAt = 0;
    if (!changed) return;
    [_printView removeFromSuperview];
    _printView = nil;
    if (_printLines.count == 0) return;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat scale = [self printFontScale];
    const CGFloat line = [_assets.fontSmall lineHeight:scale];
#if TARGET_OS_MACCATALYST
    const CGFloat band = std::min(width, std::round(kPcPrintWidth * scale));
#else
    const CGFloat band = std::round(width * kPrintWidthPart);
#endif
    _printView = [[UIView alloc] initWithFrame:CGRectMake(std::round((width - band) * 0.5), std::round(line * 2), band,
                                                          line * kPrintLines)];
    _printView.userInteractionEnabled = NO;
    CGFloat y = 0;
    for (NSString* text in _printLines) {
        UIImage* image = [_assets.fontSmall imageForText:text scale:scale width:band align:gp::TextAlign::Left];
        if (!image) continue;
        UIImageView* label = [self imageViewWith:image color:UIColor.whiteColor];
        label.frame = CGRectMake(0, y, image.size.width, image.size.height);
        [_printView addSubview:label];
        y += image.size.height;
    }
    if (_hud.superview == self) {
        [self insertSubview:_printView aboveSubview:_hud];
    } else {
        [self addSubview:_printView];
    }
}

- (void)showBarkFrom:(NSString*)speaker text:(NSString*)text seconds:(float)seconds {
    [_barkView removeFromSuperview];
    _barkView = nil;
    if (!_assets || text.length == 0) return;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat scale = [self gameFontScale];
    GameUiFont* font = _assets.fontSmall;
    const CGFloat line = [font lineHeight:scale];
    const CGFloat indent = width * kBarkIndent / kVirtual;
    UIImage* spaces = [font imageForText:@"        " scale:scale width:0 align:gp::TextAlign::Left];
    UIImage* single = [font imageForText:text scale:scale width:0 align:gp::TextAlign::Left];
    const CGFloat boxWidth = std::clamp(single.size.width + spaces.size.width, width * kBarkMinWidth / kVirtual,
                                        width * kBarkMaxWidth / kVirtual);
    UIImage* body = [font imageForText:text scale:scale width:boxWidth - indent * 2 align:gp::TextAlign::Left];
    const CGFloat nameGap = speaker.length > 0 ? line + height * kBarkTextGap / kVirtual : 0;
    const CGFloat lines = std::ceil((body.size.height + nameGap) / std::max(line, CGFloat(1)));
    const CGFloat frame = height * kBarkFrame / kVirtual;
    const CGFloat boxHeight = std::clamp(lines * line + frame, line + frame,
                                         kBarkMaxLines * line + height * kBarkFrameTall / kVirtual);
    _barkView = [[UIImageView alloc] initWithImage:_assets.dialogueBox];
    _barkView.frame = CGRectMake(std::round((width - boxWidth) * 0.5), std::round(height * kBarkCentreY / kVirtual - boxHeight * 0.5),
                                 std::round(boxWidth), std::round(boxHeight));
    if (!_assets.dialogueBox) _barkView.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6];
    _barkView.userInteractionEnabled = NO;
    CGFloat y = std::round((boxHeight - body.size.height - nameGap) * 0.5);
    if (speaker.length > 0) {
        UIImage* name = [font imageForText:speaker scale:scale width:boxWidth - indent * 2 align:gp::TextAlign::Left];
        UIImageView* nameView = [self imageViewWith:name color:ui_speaker()];
        nameView.frame = CGRectMake(indent, y, name.size.width, name.size.height);
        [_barkView addSubview:nameView];
        y += nameGap;
    }
    UIImageView* bodyView = [self imageViewWith:body color:ui_red()];
    bodyView.frame = CGRectMake(indent, y, body.size.width, body.size.height);
    [_barkView addSubview:bodyView];
    if (_hud.superview == self) {
        [self insertSubview:_barkView aboveSubview:_hud];
    } else {
        [self addSubview:_barkView];
    }
    UIView* shown = _barkView;
    __weak GameUiView* weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(double(seconds) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        GameUiView* strongSelf = weakSelf;
        if (!strongSelf || strongSelf->_barkView != shown) return;
        [shown removeFromSuperview];
        strongSelf->_barkView = nil;
    });
}

- (void)refreshScreenMessages {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiScreenMessages)] || !_assets) return;
    const std::vector<gp::ScreenMessage>* list = [source uiScreenMessages];
    NSMutableString* key = [NSMutableString string];
    if (list) {
        for (const gp::ScreenMessage& message : *list) {
            [key appendFormat:@"%s|%d|%d|%s\n", message.text.c_str(), message.x, message.y, message.font.c_str()];
        }
    }
    if ([key isEqualToString:_messageKey ?: @""]) return;
    _messageKey = key;
    [_messages removeFromSuperview];
    _messages = nil;
    if (!list || list->empty()) return;
    _messages = [[UIView alloc] initWithFrame:self.bounds];
    _messages.userInteractionEnabled = NO;
    if (_hud.superview == self) {
        [self insertSubview:_messages aboveSubview:_hud];
    } else {
        [self addSubview:_messages];
    }
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat scale = [self printFontScale];
    for (const gp::ScreenMessage& message : *list) {
        GameUiFont* font = [_assets fontNamed:ui_string(message.font)] ?: _assets.fontSmall;
        UIImage* image = [font imageForText:ui_string(message.text) scale:scale width:0 align:gp::TextAlign::Left];
        if (!image) continue;
        UIImageView* label = [self imageViewWith:image color:UIColor.whiteColor];
        const CGFloat x = message.x < 0 ? (width - image.size.width) * 0.5 : width * CGFloat(message.x) / 100;
        const CGFloat y = message.y < 0 ? (height - image.size.height) * 0.5 : height * CGFloat(message.y) / 100;
        label.frame = CGRectMake(std::round(x), std::round(y), image.size.width, image.size.height);
        [_messages addSubview:label];
    }
}

- (void)takeAllFromContainer {
    id<GameUiSource> source = self.source;
    if ([source respondsToSelector:@selector(uiContainerTakeAll)]) [source uiContainerTakeAll];
    _tradeSide = -1;
    _tradeSelection = -1;
    [self refresh];
}

- (void)buildMenu {
    if (_screen == GameUiScreenStartMenu && _assets.startScreen) {
        UIImageView* back = [[UIImageView alloc] initWithImage:_assets.startScreen];
        back.contentMode = UIViewContentModeScaleAspectFill;
        back.clipsToBounds = YES;
        back.frame = self.bounds;
        [_overlay insertSubview:back belowSubview:_panel];
    }
    gp::MenuScript* menus = _assets.menus;
    id<GameUiSource> source = self.source;
    if (!menus && [source respondsToSelector:@selector(uiMenus)]) menus = [source uiMenus];
    _menu = gp::UiMenu{};
    if (menus) _menu = gp::build_ui_menu(*menus, "MENU_MAIN", _screen != GameUiScreenStartMenu);
    if (_screen == GameUiScreenStartMenu) {
        [self buildStartMenu];
        return;
    }

    if (!_menu.title_pic.empty()) {
        UIImage* logo = _assets.logo ?: [_assets textureNamed:ui_string(_menu.title_pic)];
        if (logo) {
            UIImageView* view = [[UIImageView alloc] initWithImage:logo];
            view.contentMode = UIViewContentModeScaleAspectFit;
            view.frame = CGRectMake([self vx:kMenuLogoX], [self vy:kMenuLogoY], [self vw:kMenuLogoWidth],
                                    [self vh:kMenuLogoHeight]);
            [_panel addSubview:view];
        }
    }

#if TARGET_OS_MACCATALYST
    std::vector<NSInteger> slots;
    for (size_t i = 0; i < _menu.entries.size(); ++i) slots.push_back(NSInteger(i));
    const size_t count = std::max<size_t>(slots.size(), 1);
    const int32_t pitch = std::min<int32_t>(kMenuEntryHeight, (kMenuEntryBottom - kMenuEntryY) / int32_t(count));
#else
    const std::vector<NSInteger> slots = [self menuSlots];
    const int32_t pitch = kMenuEntryHeight;
#endif
    const CGFloat height = CGFloat(_assets.fontLarge.height > 0 ? _assets.fontLarge.height : 32);
    const CGFloat scale = std::max<CGFloat>(0.4, [self vh:pitch] * 0.62 / height);
    const CGFloat itemWidth = [self vw:kMenuEntryWidth];
    const CGFloat itemHeight = [self vh:pitch];
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i] < 0 && slots[i] != kMenuExtTag) continue;
        const gp::UiMenuEntry ext{.label = "Main Menu", .enabled = true};
        const gp::UiMenuEntry& entry = slots[i] == kMenuExtTag ? ext : _menu.entries[size_t(slots[i])];
        BOOL enabled = entry.enabled;
        if (entry.target == "MENU_SAVEGAME_SAVE") {
            id<GameUiSource> source = self.source;
            const BOOL gothic1 = [source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1];
            enabled = enabled && (gothic1 || ([source respondsToSelector:@selector(uiSaveAllowed)] && [source uiSaveAllowed]));
        }
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake([self vx:kMenuEntryX], [self vy:kMenuEntryY + int32_t(i) * pitch], itemWidth,
                                  itemHeight);
        button.tag = slots[i];
        UIImage* image = [_assets.fontLarge imageForText:ui_string(entry.label)
                                                   scale:scale
                                                   width:itemWidth
                                                   align:gp::TextAlign::Center];
        UIImageView* label = [self imageViewWith:image color:enabled ? ui_parchment() : ui_dim()];
        label.frame = CGRectMake(0, (itemHeight - image.size.height) * 0.5, itemWidth, image.size.height);
        label.userInteractionEnabled = NO;
        [button addSubview:label];
        button.enabled = enabled;
        [button addTarget:self action:@selector(selectMenuEntry:) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:button];
    }
#if !TARGET_OS_MACCATALYST
    if (_menuExt) return;
#endif
    for (NSInteger quick = 0; quick < 2; ++quick) {
        UIButton* button = [self wideButton:quick == 0 ? @"Quickload" : @"Quicksave" width:[self vw:kMenuQuickWidth]];
        const int32_t x = quick == 0 ? kMenuQuickX : 8192 - kMenuQuickX - kMenuQuickWidth;
        button.frame = CGRectMake([self vx:x], [self vy:kMenuQuickY], [self vw:kMenuQuickWidth], [self vh:kMenuQuickHeight]);
        button.tag = quick;
        [button addTarget:self action:@selector(selectQuick:) forControlEvents:UIControlEventTouchUpInside];
        [_panel addSubview:button];
    }
}

- (std::vector<NSInteger>)menuSlots {
    auto find = [&](std::initializer_list<const char*> targets) -> NSInteger {
        for (size_t i = 0; i < _menu.entries.size(); ++i) {
            for (const char* target : targets) {
                if (_menu.entries[i].target == target) return NSInteger(i);
            }
        }
        return -1;
    };
    if (!_menuExt) return {kMenuExtTag, find({"MENU_OPTIONS"}), find({"LEAVE_GAME", "MENU_LEAVE_GAME"})};
    std::vector<NSInteger> scripted;
    for (size_t i = 0; i < _menu.entries.size(); ++i) {
        if (_menu.entries[i].execute > 0 && _menu.entries[i].action == gp::kMenuActionNone) scripted.push_back(NSInteger(i));
    }
    NSInteger credits = find({"MENU_CREDITS"});
    if (credits < 0 && scripted.size() > 1) credits = scripted[1];
    return {find({"MENU_SAVEGAME_SAVE"}), find({"MENU_SAVEGAME_LOAD"}), find({"NEW_GAME"}),
            scripted.empty() ? -1 : scripted[0], credits};
}

- (void)buildStartMenu {
    std::vector<size_t> order;
    for (size_t i = 0; i < _menu.entries.size(); ++i) {
        if (_menu.entries[i].target == "MENU_SAVEGAME_LOAD") order.push_back(i);
    }
    for (size_t i = 0; i < _menu.entries.size(); ++i) {
        const gp::UiMenuEntry& entry = _menu.entries[i];
        if (entry.target == "MENU_SAVEGAME_LOAD" || entry.target == "LEAVE_GAME" || entry.target == "MENU_LEAVE_GAME") {
            continue;
        }
        order.push_back(i);
    }
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    UIImage* logo = _assets.logo ?: (_menu.title_pic.empty() ? nil : [_assets textureNamed:ui_string(_menu.title_pic)]);
    if (logo) logo = opaque_part(logo);
    if (logo) {
        UIImageView* view = [[UIImageView alloc] initWithImage:logo];
        view.contentMode = UIViewContentModeScaleAspectFit;
        view.frame = CGRectMake(std::round(width * kStartLogoLeft), std::round(height * kStartLogoTop),
                                std::round(width * (kStartLogoRight - kStartLogoLeft)),
                                std::round(height * (kStartLogoBottom - kStartLogoTop)));
        [self placeOnScreen:view];
    }
    GameUiFont* font = _assets.fontLarge;
    const CGFloat fontHeight = font.height > 0 ? CGFloat(font.height) : 32;
    const CGFloat scale = kStartEntryLine / (fontHeight * kLineSpacing);
    const CGFloat pitch = std::round(height * kStartEntryPitch);
    const CGFloat itemWidth = std::round(width * (kStartLogoRight - kStartLogoLeft));
    for (size_t k = 0; k < order.size(); ++k) {
        const gp::UiMenuEntry& entry = _menu.entries[order[k]];
        UIImage* image = [font imageForText:ui_string(entry.label) scale:scale width:itemWidth align:gp::TextAlign::Center];
        UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(std::round((width - itemWidth) * 0.5),
                                  std::round(height * kStartEntryFirst + CGFloat(k) * pitch - pitch * 0.5), itemWidth, pitch);
        button.tag = NSInteger(order[k]);
        UIImageView* label = [self imageViewWith:image color:ui_parchment()];
        label.frame = CGRectMake(0, std::round((pitch - image.size.height) * 0.5), itemWidth, image.size.height);
        label.userInteractionEnabled = NO;
        [button addSubview:label];
        [button addTarget:self action:@selector(selectMenuEntry:) forControlEvents:UIControlEventTouchUpInside];
        [self placeOnScreen:button];
    }
    NSString* version = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    if (version.length > 0) {
        UIImage* image = [_assets.fontSmall imageForText:[NSString stringWithFormat:@"v. %@", version]
                                                   scale:[self dialogueScale] * kHotbarCountScale
                                                   width:0
                                                   align:gp::TextAlign::Left];
        UIImageView* label = [self imageViewWith:image color:ui_quiet()];
        label.frame = CGRectMake(std::round((width - image.size.width) * 0.5),
                                 std::round(height * kStartVersionCentre - image.size.height * 0.5), image.size.width,
                                 image.size.height);
        [self placeOnScreen:label];
    }
}

- (void)placeOnScreen:(UIView*)view {
    view.frame = CGRectOffset(view.frame, -CGRectGetMinX(_panel.frame), -CGRectGetMinY(_panel.frame));
    [_panel addSubview:view];
}

- (void)buildLoadScreen {
    if (_assets.startScreen) {
        UIImageView* back = [[UIImageView alloc] initWithImage:_assets.startScreen];
        back.contentMode = UIViewContentModeScaleAspectFill;
        back.clipsToBounds = YES;
        back.frame = self.bounds;
        [_overlay insertSubview:back belowSubview:_panel];
    }
    id<GameUiSource> source = self.source;
    const BOOL saves = [source respondsToSelector:@selector(uiSaveInfo:)];
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat scale = [self dialogueScale];
    const CGFloat listLeft = std::round(width * kLoadListLeft);
    const CGFloat listWidth = std::round(width * (kLoadListRight - kLoadListLeft));
    const CGFloat listTop = std::round(height * kLoadListTop);
    _loadSlot = std::clamp<NSInteger>(_loadSlot, 0, kLoadSlots - 1);

    UIView* list = [[UIView alloc] initWithFrame:CGRectZero];
    UIImage* barImage = _assets.loadTitle ?: _assets.tab;
    const CGFloat barHeight = barImage ? barImage.size.height : 32;
    const NSInteger firstSlot = _saveMode ? 1 : 0;
    if (_loadSlot < firstSlot) _loadSlot = firstSlot;
    CGFloat y = std::round(height * kLoadRowFirst - kLoadRowPitch * 1.5) - listTop;
    for (NSInteger slot = firstSlot; slot < kLoadSlots; ++slot) {
        GameUiSaveInfo* info = saves ? [source uiSaveInfo:slot] : nil;
        NSString* text = slot == 0 ? [self menuText:"MENUITEM_LOAD_SLOT0" fallback:@"- Quick Save -"]
                                   : info.title.length > 0 ? info.title : @"---";
        UIButton* row = [UIButton buttonWithType:UIButtonTypeCustom];
        row.frame = CGRectMake(0, y, listWidth, kLoadRowPitch);
        if (slot == _loadSlot && barImage) {
            UIImageView* bar = [[UIImageView alloc] initWithImage:barImage];
            bar.frame = CGRectMake(0, std::round((kLoadRowPitch - barHeight) * 0.5), listWidth, barHeight);
            bar.userInteractionEnabled = NO;
            [row addSubview:bar];
        }
        UIImage* image = [_assets.fontSmall imageForText:text scale:scale width:listWidth align:gp::TextAlign::Center];
        UIColor* color = slot == _loadSlot ? [UIColor colorWithWhite:0.67 alpha:1] : ui_parchment();
        UIImageView* label = [self imageViewWith:image color:color];
        label.frame = CGRectMake(0, std::round((kLoadRowPitch - image.size.height) * 0.5), listWidth, image.size.height);
        label.userInteractionEnabled = NO;
        [row addSubview:label];
        row.tag = slot;
        [row addTarget:self action:@selector(selectLoadSlot:) forControlEvents:UIControlEventTouchUpInside];
        [list addSubview:row];
        y += kLoadRowPitch;
    }
    list.frame = CGRectMake(0, 0, listWidth, y);
    const CGFloat trackX = std::round(width * kLoadTrackX) - listLeft;
    GameUiLineScroll* scroll =
        [[GameUiLineScroll alloc] initWithFrame:CGRectMake(listLeft, listTop, trackX + kLoadThumbWidth,
                                                           std::round(height * kLoadListBottom) - listTop)
                                         trackX:trackX];
    [scroll setContent:list];
    [self placeOnScreen:scroll];

    GameUiSaveInfo* info = saves ? [source uiSaveInfo:_loadSlot] : nil;
    const CGFloat infoLeft = std::round(width * kLoadInfoLeft);
    UIImageView* thumb = [[UIImageView alloc] initWithImage:info.thumbnail];
    thumb.contentMode = UIViewContentModeScaleAspectFill;
    thumb.clipsToBounds = YES;
    thumb.backgroundColor = [UIColor colorWithWhite:0 alpha:0.35];
    thumb.frame = CGRectMake(infoLeft, std::round(height * kLoadDividerTop), std::round(width * kLoadThumbRight) - infoLeft,
                             std::round(height * (kLoadThumbBottom - kLoadDividerTop)));
    [self placeOnScreen:thumb];
    const struct {
        NSString* label;
        NSArray<NSString*>* values;
        CGFloat top;
    } fields[3] = {
        {[self menuText:"MENUITEM_LOADSAVE_LEVELNAME" fallback:@"World:"], info.world.length ? @[ info.world ] : @[],
         kLoadWorldTop},
        {[self menuText:"MENUITEM_LOADSAVE_DATETIME" fallback:@"saved:"], info.saved.length ? @[ info.saved ] : @[],
         kLoadSavedTop},
        {[self menuText:"MENUITEM_LOADSAVE_GAMETIME" fallback:@"Playing time:"],
         [@[ info.gameTime ?: @"", info.playTime ?: @"" ]
             filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"length > 0"]],
         kLoadTimeTop},
    };
    for (const auto& field : fields) {
        if (!info) break;
        CGFloat top = std::round(height * field.top);
        UIImage* image = [_assets.fontSmall imageForText:field.label scale:scale width:0 align:gp::TextAlign::Left];
        UIImageView* label = [self imageViewWith:image color:ui_white()];
        label.frame = CGRectMake(infoLeft, top, image.size.width, image.size.height);
        [self placeOnScreen:label];
        for (NSString* value in field.values) {
            top += std::round(height * kLoadValueGap);
            UIImage* valueImage = [_assets.fontSmall imageForText:value scale:scale width:0 align:gp::TextAlign::Left];
            UIImageView* valueLabel = [self imageViewWith:valueImage color:ui_gold()];
            valueLabel.frame = CGRectMake(infoLeft, top, valueImage.size.width, valueImage.size.height);
            [self placeOnScreen:valueLabel];
        }
    }

    const CGFloat buttonsTop = std::round(height * kLoadButtonsTop);
    UIButton* remove = [UIButton buttonWithType:UIButtonTypeCustom];
    remove.frame = CGRectMake(std::round(width * kLoadDeleteLeft), buttonsTop, kLoadButtonHeight, kLoadButtonHeight);
    [remove setBackgroundImage:_assets.buttonSquare forState:UIControlStateNormal];
    if (_assets.buttonSquarePressed) [remove setBackgroundImage:_assets.buttonSquarePressed forState:UIControlStateHighlighted];
    if (_assets.deleteIcon) {
        [remove setImage:padded_image(_assets.deleteIcon, kLoadButtonHeight, kItemSquareIconPart) forState:UIControlStateNormal];
    }
    remove.enabled = info != nil && [source respondsToSelector:@selector(uiDeleteSlot:)];
    remove.alpha = remove.enabled ? 1 : 0.5;
    [remove addTarget:self action:@selector(deleteLoadSlot) forControlEvents:UIControlEventTouchUpInside];
    [self placeOnScreen:remove];
    UIButton* load = [self wideButton:_saveMode ? @"Save" : @"Load" width:kLoadButtonWidth];
    load.frame = CGRectMake(std::round(width * kLoadButtonLeft), buttonsTop, CGRectGetWidth(load.frame), kLoadButtonHeight);
    if (_saveMode) {
        load.enabled = _loadSlot > 0 && [source respondsToSelector:@selector(uiSaveSlot:)];
        [load addTarget:self action:@selector(saveSelectedSlot) forControlEvents:UIControlEventTouchUpInside];
    } else {
        load.enabled = info != nil && [source respondsToSelector:@selector(uiLoadSlot:)];
        [load addTarget:self action:@selector(loadSelectedSlot) forControlEvents:UIControlEventTouchUpInside];
    }
    load.alpha = load.enabled ? 1 : 0.5;
    [self placeOnScreen:load];
}

- (NSString*)menuText:(const char*)item fallback:(NSString*)fallback {
    gp::MenuScript* menus = _assets.menus;
    if (menus) {
        for (const char* name : {"MENU_SAVEGAME_LOAD", "MENU_SAVEGAME_SAVE"}) {
            const gp::MenuDef* menu = menus->menu(name);
            const gp::MenuItemDef* def = menu ? menu->item(item) : nullptr;
            if (!def || def->text[0].empty()) continue;
            NSString* text = ui_string(def->text[0]);
            text = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            if (text.length > 0) return text;
        }
    }
    return fallback;
}

- (void)confirmWithHeadline:(NSString*)headline detail:(NSString*)detail yes:(dispatch_block_t)yes {
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    const CGFloat scale = [self dialogueScale];
    UIView* shade = [[UIView alloc] initWithFrame:self.bounds];
    shade.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6];
    shade.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    const CGRect box = CGRectMake(std::round(width * 0.25), std::round(height * 0.3), std::round(width * 0.5),
                                  std::round(height * 0.4));
    UIImageView* panel = [[UIImageView alloc] initWithImage:_assets.panel];
    panel.frame = box;
    panel.backgroundColor = _assets.panel ? UIColor.clearColor : [UIColor colorWithWhite:0.05 alpha:0.9];
    [shade addSubview:panel];
    CGFloat top = CGRectGetMinY(box) + std::round(box.size.height * 0.2);
    for (NSString* line in @[ headline, detail ]) {
        UIImage* image = [_assets.fontSmall imageForText:line scale:scale width:box.size.width align:gp::TextAlign::Center];
        UIImageView* label = [self imageViewWith:image color:line == headline ? ui_white() : ui_parchment()];
        label.frame = CGRectMake(CGRectGetMinX(box), top, box.size.width, image.size.height);
        [shade addSubview:label];
        top += image.size.height + 6;
    }
    __weak UIView* weakShade = shade;
    const CGFloat buttonsTop = CGRectGetMaxY(box) - std::round(box.size.height * 0.2) - kItemButtonHeight;
    NSArray<NSString*>* captions = @[ @"Yes", @"No" ];
    for (NSUInteger i = 0; i < captions.count; ++i) {
        UIButton* button = [self wideButton:captions[i] width:kLoadButtonWidth];
        const CGFloat x = CGRectGetMidX(box) + (i == 0 ? -kLoadButtonWidth - 10 : 10);
        button.frame = CGRectMake(std::round(x), buttonsTop, CGRectGetWidth(button.frame), kItemButtonHeight);
        dispatch_block_t action = nil;
        if (i == 0) action = yes;
        [button addAction:[UIAction actionWithHandler:^(UIAction*) {
                    [weakShade removeFromSuperview];
                    if (action) action();
                }]
         forControlEvents:UIControlEventTouchUpInside];
        [shade addSubview:button];
    }
    [_overlay addSubview:shade];
}

- (void)selectLoadSlot:(UIButton*)sender {
    _loadSlot = sender.tag;
    [self rebuildScreen];
}

- (void)loadSelectedSlot {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiLoadSlot:)]) return;
    [source uiLoadSlot:_loadSlot];
}

- (void)saveSelectedSlot {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiSaveSlot:)] || _loadSlot <= 0) return;
    const NSInteger slot = _loadSlot;
    __weak GameUiView* weakSelf = self;
    void (^save)(void) = ^{
        GameUiView* strongSelf = weakSelf;
        if (!strongSelf) return;
        id<GameUiSource> owner = strongSelf.source;
        if ([owner uiSaveSlot:slot]) [strongSelf rebuildScreen];
    };
    GameUiSaveInfo* existing = [source respondsToSelector:@selector(uiSaveInfo:)] ? [source uiSaveInfo:slot] : nil;
    if (!existing) {
        save();
        return;
    }
    [self confirmWithHeadline:@"Are you sure to overwrite selected save?" detail:@"(Previous progress will be lost)" yes:save];
}

- (void)selectQuick:(UIButton*)sender {
    const GameUiMenuAction action = sender.tag == 0 ? GameUiMenuActionQuickLoad : GameUiMenuActionQuickSave;
    [self closeScreen];
    if (_menuAction) _menuAction(action);
}

- (void)deleteLoadSlot {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiDeleteSlot:)]) return;
    const NSInteger slot = _loadSlot;
    __weak GameUiView* weakSelf = self;
    [self confirmWithHeadline:@"Are you sure to delete save?"
                       detail:@"(Progress will be lost)"
                          yes:^{
                              GameUiView* strongSelf = weakSelf;
                              if (!strongSelf) return;
                              id<GameUiSource> owner = strongSelf.source;
                              [owner uiDeleteSlot:slot];
                              [strongSelf rebuildScreen];
                          }];
}

- (void)selectMenuEntry:(UIButton*)sender {
    if (sender.tag == kMenuExtTag) {
        _menuExt = YES;
        [self rebuildScreen];
        return;
    }
    if (sender.tag < 0 || size_t(sender.tag) >= _menu.entries.size()) return;
    const gp::UiMenuEntry entry = _menu.entries[size_t(sender.tag)];
    if (entry.target == "MENU_SAVEGAME_LOAD" || entry.target == "MENU_SAVEGAME_SAVE") {
        _loadReturn = _screen;
        _saveMode = entry.target == "MENU_SAVEGAME_SAVE";
        if (_saveMode && _loadSlot == 0) _loadSlot = 1;
        [self openScreen:GameUiScreenLoad];
        return;
    }
    if (entry.execute > 0 && entry.action == gp::kMenuActionNone) {
        [self runMenuEvent:entry.execute];
        return;
    }
    if (_screen == GameUiScreenStartMenu) {
        if (entry.target != "NEW_GAME" && entry.target != "MENU_OPTIONS") return;
    }
    const BOOL quit = entry.target == "LEAVE_GAME" || entry.target == "MENU_LEAVE_GAME";
    GameUiMenuAction action = GameUiMenuActionResume;
    if (quit) {
        action = GameUiMenuActionQuit;
    } else if (entry.target == "NEW_GAME") {
        action = GameUiMenuActionNewGame;
    } else if (entry.target == "MENU_SAVEGAME_LOAD") {
        action = GameUiMenuActionLoadGame;
    } else if (entry.target == "MENU_SAVEGAME_SAVE") {
        action = GameUiMenuActionSaveGame;
    } else if (entry.target == "MENU_OPTIONS") {
        _settingsReturn = _screen;
        _settingsStack = {"MENU_OPTIONS"};
        [self openScreen:GameUiScreenSettings];
        if (_menuAction) _menuAction(GameUiMenuActionSettings);
        return;
    } else if (entry.action != gp::kMenuActionBack) {
        return;
    }
    if (action == GameUiMenuActionResume || action == GameUiMenuActionNewGame) [self closeScreen];
    if (_menuAction) _menuAction(action);
    if (quit) {
        id<GameUiSource> source = self.source;
        if ([source respondsToSelector:@selector(uiLeaveGame)]) [source uiLeaveGame];
        [self closeScreen];
    }
}

- (gp::UiDialogueSession*)dialogueSession {
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiDialogue)]) return nullptr;
    return [source uiDialogue];
}

- (void)openDialogue {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!_assets || !session || !session->active()) return;
    if (self.screenOpen) [self closeScreen];
    const BOOL was = _screen == GameUiScreenDialogue;
    _screen = GameUiScreenDialogue;
    if (!was && _screenChanged) _screenChanged(YES);
    [self rebuildDialogue];
}

- (void)closeDialogue {
    if (_choiceBox) [self closeFx:_choiceBox zoom:YES];
    _choiceBox = nil;
    _choiceShown = NO;
#if TARGET_OS_MACCATALYST
    _macTalkWidest = 0;
    _macTalkLongest.clear();
#endif
    const BOOL was = _screen == GameUiScreenDialogue;
    _screen = GameUiScreenNone;
    [_dialogue removeFromSuperview];
    _dialogue = nil;
    _hud.hidden = NO;
    _portraitButton.hidden = NO;
    [self setBarsHidden:NO];
    if (was && _screenChanged) _screenChanged(NO);
}

- (void)rebuildDialogue {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->active()) {
        [self closeDialogue];
        return;
    }
    if (session->trading()) {
        [self openScreen:GameUiScreenTrade];
        return;
    }
    [_dialogue removeFromSuperview];
    _dialogue = [[UIView alloc] initWithFrame:self.bounds];
    [self addSubview:_dialogue];
    _hud.hidden = YES;
    _portraitButton.hidden = YES;
    [self setBarsHidden:YES];

    const gp::UiDialogue& state = session->state();
#if TARGET_OS_MACCATALYST
    if ([self macPcDialogue]) {
        [self macBuildDialogue:state];
        return;
    }
#endif
    const CGFloat screenWidth = CGRectGetWidth(self.bounds);
    const CGFloat screenHeight = CGRectGetHeight(self.bounds);
    const CGFloat scale = [self dialogueScale];
    if (state.mode == gp::UiDialogueMode::Line) {
        _choiceShown = NO;
        const CGFloat width = std::round(screenWidth * kLineWidthPart);
        const CGFloat x = std::round((screenWidth - width) * 0.5);
        CGFloat y = kLineTop;

        UIControl* tap = [[UIControl alloc] initWithFrame:_dialogue.bounds];
        [tap addTarget:self action:@selector(tapDialogueLine) forControlEvents:UIControlEventTouchUpInside];
        [_dialogue addSubview:tap];
        if (state.line.text.empty() && state.line.speaker.empty()) return;
        UIImageView* back = nil;
        if (_assets.dialogueLineBack) {
            back = [[UIImageView alloc] initWithImage:_assets.dialogueLineBack];
            back.userInteractionEnabled = NO;
            [_dialogue addSubview:back];
        }

        if (!state.line.hero && !state.line.speaker.empty()) {
            UIImage* image = [_assets.fontSmall imageForText:ui_string(state.line.speaker)
                                                       scale:scale
                                                       width:width
                                                       align:gp::TextAlign::Center];
            UIImageView* speaker = [self imageViewWith:image color:ui_speaker()];
            speaker.frame = CGRectMake(x, y, width, image.size.height);
            [_dialogue addSubview:speaker];
            y += [_assets.fontSmall lineHeight:scale];
        }
        UIImage* image = [_assets.fontSmall imageForText:ui_string(state.line.text)
                                                   scale:scale
                                                   width:width
                                                   align:gp::TextAlign::Center];
        UIImageView* line = [self imageViewWith:image color:state.line.hero ? ui_hero_line() : ui_npc_line()];
        line.frame = CGRectMake(x, y, width, image.size.height);
        [_dialogue addSubview:line];
        back.frame = CGRectMake(x, 0, width,
                                std::max(std::round(screenHeight * kLineBackPart),
                                         std::round(CGRectGetMaxY(line.frame) + kLineBackBelow)));

        [_dialogue addSubview:[self skipButtonWithScale:scale * kSkipTextPart]];
        return;
    }

    const CGFloat left = std::round(screenWidth * kChoiceLeftPart);
    const CGFloat width = std::round(screenWidth * kChoiceRightPart) - left;
    const CGFloat textWidth = width - kChoiceInset - kChoiceBarZone;
    const CGFloat lineHeight = [_assets.fontSmall lineHeight:scale];
    UIView* content = [[UIView alloc] initWithFrame:CGRectZero];
    CGFloat height = kChoicePad - kChoiceClipTop;
    [self rememberTopics:state];
    for (size_t i = 0; i < state.topics.size(); ++i) {
        UIImage* image = [_assets.fontSmall imageForText:ui_string(_shownTopics[i])
                                                   scale:scale
                                                   width:textWidth
                                                   align:gp::TextAlign::Left];
        const CGFloat rowHeight = std::max(kChoiceRow, std::round(image.size.height + kChoiceRow - lineHeight));
        GameUiChoiceButton* button = [GameUiChoiceButton buttonWithType:UIButtonTypeCustom];
        button.frame = CGRectMake(0, height, width, rowHeight);
        if (_assets.dialogueFocus) {
            UIImageView* focus = [[UIImageView alloc] initWithImage:_assets.dialogueFocus];
            focus.frame = CGRectMake(kChoiceFocusLeft, 0, width - kChoiceFocusLeft - kChoiceFocusRight, rowHeight);
            focus.hidden = YES;
            focus.userInteractionEnabled = NO;
            [button addSubview:focus];
            button.focusView = focus;
        }
        UIImageView* label = [self imageViewWith:image color:ui_hero_line()];
        label.frame = CGRectMake(kChoiceInset, std::round((rowHeight - image.size.height) * 0.5), textWidth,
                                 image.size.height);
        label.userInteractionEnabled = NO;
        [button addSubview:label];
        button.tag = NSInteger(i);
        [button addTarget:self action:@selector(chooseTopic:) forControlEvents:UIControlEventTouchUpInside];
        [content addSubview:button];
        height += rowHeight;
    }
    height += kChoicePad - kChoiceClipBottom;
    content.frame = CGRectMake(0, 0, width, height);

    const CGFloat top = std::round(screenHeight * kChoiceTopPart);
    const CGFloat limit = std::round(screenHeight * kChoiceBottomLimitPart) - top;
    const CGFloat boxHeight = std::min(limit, height + kChoiceClipTop + kChoiceClipBottom);
    GameUiScrollBox* box = [[GameUiScrollBox alloc] initWithFrame:CGRectMake(left, top, width, boxHeight)
                                                           assets:_assets
                                                             clip:UIEdgeInsetsMake(kChoiceClipTop, 0, kChoiceClipBottom, 0)
                                                         barRight:kChoiceBarRight];
    if (_assets.dialogueBox) {
        UIImageView* frame = [[UIImageView alloc] initWithImage:_assets.dialogueBox];
        frame.frame = box.bounds;
        [box insertSubview:frame atIndex:0];
    } else {
        box.backgroundColor = [UIColor colorWithWhite:0 alpha:0.7];
        box.layer.borderWidth = 1;
        box.layer.borderColor = [UIColor colorWithRed:0.45 green:0.42 blue:0.37 alpha:1].CGColor;
    }
    [box setContent:content];
    [_dialogue addSubview:box];
    _choiceBox = box;
#if TARGET_OS_MACCATALYST
    [self macDialogueStep:1];
#endif
    if (!_choiceShown) [self openFx:box zoom:YES];
    _choiceShown = YES;
}

- (CGFloat)dialogueScale {
    const CGFloat height = _assets.fontSmall.height > 0 ? CGFloat(_assets.fontSmall.height) : 18;
    return kDialogueLine / (height * kLineSpacing);
}

- (UIButton*)skipButtonWithScale:(CGFloat)scale {
    const CGFloat screenWidth = CGRectGetWidth(self.bounds);
    const CGFloat center = std::round(CGRectGetHeight(self.bounds) * kSkipCenterPart);
    const CGFloat right = std::round(screenWidth * kSkipRightPart);
    UIImage* text = [_assets.fontSmall imageForText:@"Skip" scale:scale width:0 align:gp::TextAlign::Left];
    UIImage* arrow = _assets.skipArrow;
    const CGFloat arrowWidth = arrow ? arrow.size.width : 0;
    const CGFloat gap = arrow ? kSkipArrowGap : 0;
    const CGFloat width = text.size.width + gap + arrowWidth;
    const CGFloat height = std::max(kButton, arrow ? arrow.size.height : 0);
    UIButton* skip = [UIButton buttonWithType:UIButtonTypeCustom];
    skip.frame = CGRectMake(right - width, std::round(center - height * 0.5), width, height);
    UIImageView* label = [self imageViewWith:text color:ui_parchment()];
    label.frame = CGRectMake(0, std::round((height - text.size.height) * 0.5), text.size.width, text.size.height);
    label.userInteractionEnabled = NO;
    [skip addSubview:label];
    if (arrow) {
        UIImageView* chevron = [[UIImageView alloc] initWithImage:arrow highlightedImage:_assets.skipArrowPressed];
        chevron.contentMode = UIViewContentModeCenter;
        chevron.frame = CGRectMake(width - arrowWidth, std::round((height - arrow.size.height) * 0.5), arrowWidth,
                                   arrow.size.height);
        chevron.userInteractionEnabled = NO;
        [skip addSubview:chevron];
        [skip addTarget:self action:@selector(skipPressed:) forControlEvents:UIControlEventTouchDown | UIControlEventTouchDragEnter];
        [skip addTarget:self
                      action:@selector(skipReleased:)
            forControlEvents:UIControlEventTouchDragExit | UIControlEventTouchCancel | UIControlEventTouchUpOutside];
    }
    [skip addTarget:self action:@selector(advanceDialogue) forControlEvents:UIControlEventTouchUpInside];
    return skip;
}

- (void)skipPressed:(UIButton*)sender {
    for (UIView* view in sender.subviews) {
        if ([view isKindOfClass:[UIImageView class]]) ((UIImageView*)view).highlighted = YES;
    }
}

- (void)skipReleased:(UIButton*)sender {
    for (UIView* view in sender.subviews) {
        if ([view isKindOfClass:[UIImageView class]]) ((UIImageView*)view).highlighted = NO;
    }
}

- (void)tapDialogueLine {
    const CFTimeInterval now = CACurrentMediaTime();
    if (now - _lastLineTap <= kDoubleTap) {
        _lastLineTap = 0;
        [self advanceDialogue];
        return;
    }
    _lastLineTap = now;
}

- (void)advanceDialogue {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session) return;
    session->advance();
    [self rebuildDialogue];
}

- (std::string)topicText:(size_t)index state:(const gp::UiDialogue&)state {
    const std::string& raw = state.topics[index].text;
    id<GameUiSource> source = self.source;
    if (![source respondsToSelector:@selector(uiScriptDialogueText:raw:)]) return raw;
    return [source uiScriptDialogueText:index raw:raw];
}

- (void)rememberTopics:(const gp::UiDialogue&)state {
    _shownTopics.clear();
    for (size_t i = 0; i < state.topics.size(); ++i) _shownTopics.push_back([self topicText:i state:state]);
}

- (BOOL)topicTextsChanged {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->active() || session->state().mode != gp::UiDialogueMode::Topics) return NO;
    const gp::UiDialogue& state = session->state();
    if (state.topics.size() != _shownTopics.size()) return NO;
    for (size_t i = 0; i < state.topics.size(); ++i) {
        if ([self topicText:i state:state] != _shownTopics[i]) return YES;
    }
    return NO;
}

- (UIViewController*)presenter {
    UIViewController* controller = self.window.rootViewController;
    while (controller.presentedViewController) controller = controller.presentedViewController;
    return controller;
}

- (BOOL)scriptAnswerTap:(NSInteger)index {
    id<GameUiSource> source = self.source;
    if (_scriptAnswerOpen) return YES;
    if (![source respondsToSelector:@selector(uiScriptDialogueKey:)]) return NO;
#if TARGET_OS_MACCATALYST
    if ([self macPcDialogue]) _macChoice = index;
    [source uiScriptDialogueSelected:index];
    return [source uiScriptDialogueKey:kScriptKeyMouseLeft];
#else
    [source uiScriptDialogueSelected:index];
    if (![source uiScriptDialogueKey:kScriptKeyReturn]) return NO;
    gp::UiDialogueSession* session = [self dialogueSession];
    UIViewController* presenter = [self presenter];
    if (!session || !presenter) {
        [source uiScriptDialogueKey:kScriptKeyEscape];
        return YES;
    }
    _scriptAnswerOpen = YES;
    _scriptAnswerRow = index;
    const std::string title = size_t(index) < _shownTopics.size() ? _shownTopics[size_t(index)] : std::string();
    UIAlertController* alert = [UIAlertController alertControllerWithTitle:ui_string(title)
                                                                   message:nil
                                                            preferredStyle:UIAlertControllerStyleAlert];
    [alert addTextFieldWithConfigurationHandler:^(UITextField* field) {
        field.keyboardType = UIKeyboardTypeASCIICapable;
        field.autocorrectionType = UITextAutocorrectionTypeNo;
        field.spellCheckingType = UITextSpellCheckingTypeNo;
    }];
    __weak GameUiView* weakSelf = self;
    __weak UIAlertController* weakAlert = alert;
    [alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction*) {
        GameUiView* strongSelf = weakSelf;
        if (!strongSelf) return;
        strongSelf->_scriptAnswerOpen = NO;
        id<GameUiSource> inner = strongSelf.source;
        if ([inner respondsToSelector:@selector(uiScriptDialogueKey:)]) [inner uiScriptDialogueKey:kScriptKeyEscape];
    }]];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:^(UIAlertAction*) {
        GameUiView* strongSelf = weakSelf;
        if (!strongSelf) return;
        NSString* text = weakAlert.textFields.firstObject.text ?: @"";
        id<GameUiSource> inner = strongSelf.source;
        const NSInteger row = strongSelf->_scriptAnswerRow;
        BOOL held = YES;
        if ([inner respondsToSelector:@selector(uiScriptDialogueType:)]) {
            [inner uiScriptDialogueType:text];
            held = [inner uiScriptDialogueKey:kScriptKeyReturn];
        }
        strongSelf->_scriptAnswerOpen = NO;
        if (!held) [strongSelf chooseTopicAt:row];
    }]];
    [presenter presentViewController:alert animated:YES completion:nil];
    return YES;
#endif
}

- (void)showMenuInformation:(const std::string&)text {
    if (text.empty()) return;
#if TARGET_OS_MACCATALYST
    _macMenuInformation = text;
    if (_screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu) [self macBuildMenu];
#else
    UIViewController* presenter = [self presenter];
    if (!presenter) return;
    UIAlertController* alert = [UIAlertController alertControllerWithTitle:nil
                                                                   message:ui_string(text)
                                                            preferredStyle:UIAlertControllerStyleAlert];
    [alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
    [presenter presentViewController:alert animated:YES completion:nil];
#endif
}

- (void)chooseTopic:(UIButton*)sender {
    if ([self scriptAnswerTap:sender.tag]) return;
    [self chooseTopicAt:sender.tag];
}

- (void)chooseTopicAt:(NSInteger)index {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->active() || session->state().mode != gp::UiDialogueMode::Topics) return;
    if (index < 0 || size_t(index) >= session->state().topics.size()) return;
    if (_choiceBox) [self closeFx:_choiceBox zoom:YES];
    _choiceBox = nil;
    _choiceShown = NO;
    session->choose(size_t(index));
    [self rebuildDialogue];
}

#if TARGET_OS_MACCATALYST
- (void)macCollectChoices:(UIView*)view into:(NSMutableArray<GameUiChoiceButton*>*)choices {
    for (UIView* child in view.subviews) {
        if ([child isKindOfClass:GameUiChoiceButton.class]) {
            [choices addObject:(GameUiChoiceButton*)child];
        } else {
            [self macCollectChoices:child into:choices];
        }
    }
}

- (NSArray<GameUiChoiceButton*>*)macChoices {
    NSMutableArray<GameUiChoiceButton*>* choices = [NSMutableArray array];
    if (_choiceBox) [self macCollectChoices:_choiceBox into:choices];
    [choices sortUsingComparator:^NSComparisonResult(GameUiChoiceButton* a, GameUiChoiceButton* b) {
        return a.tag < b.tag ? NSOrderedAscending : a.tag > b.tag ? NSOrderedDescending : NSOrderedSame;
    }];
    return choices;
}

- (BOOL)macOption:(const char*)section key:(const char*)key fallback:(BOOL)fallback {
    NSString* stored = game_option(_gameDirectory, section, key);
    if (stored.length) return stored.integerValue != 0;
    return _gameDirectory ? gp::gothic_ini_bool(_gameDirectory.UTF8String, section, key, fallback) : fallback;
}

- (BOOL)macPcDialogue {
    return [_assets textureNamed:@"DLG_CHOICE.TGA"] != nil;
}

- (GameUiFont*)macDefaultFont {
    GameUiFont* font = _state.default_font.empty() ? nil : [_assets fontNamed:ui_string(_state.default_font)];
    return font ?: _assets.fontSmall;
}

- (void)macBuildDialogue:(const gp::UiDialogue&)state {
    [self macUpdatePixel];
    const CGFloat px = _macPx;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    GameUiFont* font = [self macDefaultFont];
    const CGFloat line = std::round([font lineHeight:px]);
    if (state.mode == gp::UiDialogueMode::Line) {
        _choiceShown = NO;
        _choiceBox = nil;
        if (state.line.text.empty()) return;
        if (![self macOption:"GAME" key:"subTitles" fallback:NO]) return;
        if (state.line.hero && ![self macOption:"GAME" key:"subTitlesPlayer" fallback:YES]) return;
        NSString* text = ui_string(state.line.text);
        UIImage* spaces = [font imageForText:@"    " scale:px width:0 align:gp::TextAlign::Left];
        if (_macTalkLongest.size() < state.line.text.size()) _macTalkLongest = state.line.text;
        UIImage* single = [font imageForText:ui_string(_macTalkLongest) scale:px width:0 align:gp::TextAlign::Left];
        _macTalkWidest = std::min(single.size.width, width * kPcTalkMaxWidth / kVirtual);
        const CGFloat textWidth = _macTalkWidest;
        const CGFloat boxWidth = textWidth + spaces.size.width;
        const CGFloat boxHeight = line * kPcTalkLines;
        const CGRect box = CGRectMake(std::round((width - textWidth) * 0.5), std::round(kPcTalkTop * px), std::round(boxWidth),
                                      boxHeight);
        UIImageView* back = [[UIImageView alloc] initWithImage:[_assets textureNamed:@"DLG_CONVERSATION.TGA"]];
        back.frame = box;
        back.userInteractionEnabled = NO;
        [_dialogue addSubview:back];
        const CGFloat indent = std::round(kPcTalkIndent * px);
        const CGFloat inner = std::max<CGFloat>(1, CGRectGetWidth(box) - indent * 2);
        UIImage* name = state.line.hero || state.line.speaker.empty()
                            ? nil
                            : [font imageForText:ui_string(state.line.speaker) scale:px width:inner align:gp::TextAlign::Left];
        UIImage* body = [font imageForText:text scale:px width:inner align:gp::TextAlign::Left];
        const CGFloat block = (name ? line : 0) + body.size.height;
        CGFloat y = CGRectGetMinY(box) + std::max<CGFloat>(0, std::round((boxHeight - block) * 0.5));
        if (name) {
            UIImageView* view = [self imageViewWith:name color:ui_speaker()];
            view.frame = CGRectMake(CGRectGetMinX(box) + indent, y, name.size.width, name.size.height);
            [_dialogue addSubview:view];
            y += line;
        }
        UIColor* color = state.line.hero ? UIColor.whiteColor : [UIColor colorWithRed:1 green:1 blue:0 alpha:1];
        UIImageView* view = [self imageViewWith:body color:color];
        view.frame = CGRectMake(CGRectGetMinX(box) + indent, y, body.size.width, body.size.height);
        [_dialogue addSubview:view];
        return;
    }
    const NSInteger count = NSInteger(state.topics.size());
    if (!_choiceShown) _macChoice = 0;
    _macChoice = count == 0 ? 0 : std::clamp<NSInteger>(_macChoice, 0, count - 1);
    const CGFloat boxWidth = std::min(width, std::round(kPcChoiceWidth * px));
    const CGFloat boxHeight = std::min(height, std::round(kPcChoiceHeight * px));
    const CGRect frame = CGRectMake(std::round((width - boxWidth) * 0.5), height - boxHeight, boxWidth, boxHeight);
    UIView* box = [[UIView alloc] initWithFrame:frame];
    box.clipsToBounds = YES;
    UIImageView* back = [[UIImageView alloc] initWithImage:[_assets textureNamed:@"DLG_CHOICE.TGA"]];
    back.frame = box.bounds;
    [box addSubview:back];
    const CGFloat left = std::round(kPcChoiceBorderLeft * px);
    const CGFloat top = std::round(kPcChoiceBorderTop * px);
    const CGFloat textWidth = boxWidth - left - std::round(kPcChoiceBorderRight * px);
    const CGFloat visible = boxHeight - top - std::round(kPcChoiceBorderBottom * px);
    std::vector<UIImage*> images;
    std::vector<CGFloat> tops;
    CGFloat total = 0;
    [self rememberTopics:state];
    for (const std::string& text : _shownTopics) {
        UIImage* image = [font imageForText:ui_string(text) scale:px width:textWidth align:gp::TextAlign::Left];
        images.push_back(image);
        tops.push_back(total);
        total += std::max(line, image ? image.size.height : line);
    }
    CGFloat offset = 0;
    if (_macChoice < count) {
        const CGFloat rowTop = tops[size_t(_macChoice)];
        const CGFloat rowBottom = rowTop + std::max(line, images[size_t(_macChoice)] ? images[size_t(_macChoice)].size.height : line);
        if (rowBottom > visible) offset = rowBottom - visible;
    }
    UIView* clip = [[UIView alloc] initWithFrame:CGRectMake(left, top, textWidth, visible)];
    clip.clipsToBounds = YES;
    [box addSubview:clip];
    for (NSInteger i = 0; i < count; ++i) {
        UIImage* image = images[size_t(i)];
        const CGFloat rowHeight = std::max(line, image ? image.size.height : line);
        UIButton* row = [UIButton buttonWithType:UIButtonTypeCustom];
        row.frame = CGRectMake(0, tops[size_t(i)] - offset, textWidth, rowHeight);
        row.tag = i;
        [row addTarget:self action:@selector(chooseTopic:) forControlEvents:UIControlEventTouchUpInside];
        if (image) {
            UIColor* color = i == _macChoice ? UIColor.whiteColor : [UIColor colorWithWhite:kPcChoiceGrey alpha:1];
            UIImageView* label = [self imageViewWith:image color:color];
            label.frame = CGRectMake(0, 0, image.size.width, image.size.height);
            label.userInteractionEnabled = NO;
            [row addSubview:label];
        }
        [clip addSubview:row];
    }
    [_dialogue addSubview:box];
    _choiceBox = box;
    if (!_choiceShown && [self macOption:"GAME" key:"animatedWindows" fallback:YES]) [self openFx:box zoom:YES];
    _choiceShown = YES;
}

- (void)macDialogueStep:(NSInteger)step {
    if ([self macPcDialogue]) {
        gp::UiDialogueSession* session = [self dialogueSession];
        if (!session || session->state().mode != gp::UiDialogueMode::Topics) return;
        const NSInteger count = NSInteger(session->state().topics.size());
        if (count == 0) return;
        _macChoice = ((_macChoice + step) % count + count) % count;
        [self rebuildDialogue];
        return;
    }
    NSArray<GameUiChoiceButton*>* choices = [self macChoices];
    if (choices.count == 0) return;
    NSInteger selected = -1;
    for (NSUInteger i = 0; i < choices.count; ++i) {
        if (!choices[i].focusView.hidden) selected = NSInteger(i);
    }
    const NSInteger count = NSInteger(choices.count);
    selected = selected < 0 ? (step > 0 ? 0 : count - 1) : ((selected + step) % count + count) % count;
    for (NSUInteger i = 0; i < choices.count; ++i) choices[i].focusView.hidden = NSInteger(i) != selected;
    GameUiChoiceButton* chosen = choices[NSUInteger(selected)];
    for (UIView* view = chosen.superview; view && view != _choiceBox; view = view.superview) {
        if ([view isKindOfClass:UIScrollView.class]) {
            [(UIScrollView*)view scrollRectToVisible:[chosen convertRect:chosen.bounds toView:view] animated:NO];
            break;
        }
    }
}

- (void)macDialogueSelect:(NSInteger)index {
    if ([self macPcDialogue]) {
        gp::UiDialogueSession* session = [self dialogueSession];
        if (!session || session->state().mode != gp::UiDialogueMode::Topics) return;
        if (index < 0 || index >= NSInteger(session->state().topics.size())) return;
        _macChoice = index;
        [self rebuildDialogue];
        return;
    }
    NSArray<GameUiChoiceButton*>* choices = [self macChoices];
    if (index < 0 || index >= NSInteger(choices.count)) return;
    for (NSUInteger i = 0; i < choices.count; ++i) choices[i].focusView.hidden = NSInteger(i) != index;
}

- (BOOL)macDialogueCancel {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->active() || session->state().mode != gp::UiDialogueMode::Line) return NO;
    [self advanceDialogue];
    return YES;
}

- (void)macDialogueConfirm {
    gp::UiDialogueSession* session = [self dialogueSession];
    if (!session || !session->active()) return;
    if (session->state().mode == gp::UiDialogueMode::Line) {
        [self advanceDialogue];
        return;
    }
    if ([self macPcDialogue]) {
        [self chooseTopicAt:_macChoice];
        return;
    }
    NSArray<GameUiChoiceButton*>* choices = [self macChoices];
    for (GameUiChoiceButton* choice in choices) {
        if (!choice.focusView.hidden) {
            [self chooseTopicAt:choice.tag];
            return;
        }
    }
    if (choices.count > 0) [self chooseTopicAt:choices.firstObject.tag];
}
#endif

#if TARGET_OS_MACCATALYST
- (gp::MenuScript*)macMenus {
    gp::MenuScript* menus = _assets.menus;
    id<GameUiSource> source = self.source;
    if (!menus && [source respondsToSelector:@selector(uiMenus)]) menus = [source uiMenus];
    if (menus && menus != _macTextedMenus && [source respondsToSelector:@selector(uiApplyMenuTexts:)]) {
        [source uiApplyMenuTexts:menus];
        _macTextedMenus = menus;
    }
    return menus;
}

- (CGSize)macDocumentPageSize:(const gp::DocumentPage&)page image:(UIImage*)image {
    const CGSize screen = self.bounds.size;
    if (page.scaled || !image || _macPx <= 0) return screen;
    const CGSize pixels = image.size;
    if (pixels.width > 0 && pixels.height > 0 && pixels.width < screen.width / _macPx && pixels.height < screen.height / _macPx) {
        return CGSizeMake(std::round(pixels.width * _macPx), std::round(pixels.height * _macPx));
    }
    return screen;
}

- (void)macPrintDocumentPage:(const gp::DocumentPage&)page on:(UIView*)sheet {
    if (page.lines.empty()) return;
    GameUiFont* font = [_assets fontNamed:ui_string(page.font)] ?: _assets.fontSmall;
    const CGFloat scale = _macPx > 0 ? _macPx : 1;
    const CGFloat pitch = [font lineHeight:scale];
    const CGSize size = sheet.bounds.size;
    auto margin = [&](const gp::DocumentLine& line, size_t side) {
        const CGFloat value = CGFloat(line.margins[side]);
        if (line.pixels) return value * scale;
        return value * (side % 2 == 0 ? size.width : size.height) / CGFloat(kDocumentVirtual);
    };
    CGFloat y = margin(page.lines.front(), 1);
    for (const gp::DocumentLine& line : page.lines) {
        const CGFloat left = margin(line, 0);
        const CGFloat room = std::max<CGFloat>(1, size.width - left - margin(line, 2));
        UIImage* image = [font imageForText:ui_string(line.text) scale:scale width:line.wrap ? room : 0 align:gp::TextAlign::Left];
        if (image) {
            UIImageView* text = [[UIImageView alloc] initWithImage:[image imageWithRenderingMode:UIImageRenderingModeAlwaysOriginal]];
            text.frame = CGRectMake(std::round(left), std::round(y), image.size.width, image.size.height);
            [sheet addSubview:text];
        }
        const NSInteger lines = image ? std::max<NSInteger>(1, NSInteger(std::lround(image.size.height / pitch))) : 1;
        y += pitch * CGFloat(lines);
    }
}

- (void)macBuildDocument {
    id<GameUiSource> source = self.source;
    const gp::Document* document = [source respondsToSelector:@selector(uiDocument)] ? [source uiDocument] : nullptr;
    if (!document || document->pages.empty()) {
        [self closeDocument];
        return;
    }
    const CGSize screen = self.bounds.size;
    const size_t count = document->pages.size();
    for (size_t i = 0; i < count; ++i) {
        const gp::DocumentPage& page = document->pages[i];
        UIImage* image = page.texture.empty() ? nil : [_assets textureNamed:ui_string(page.texture)];
        const CGSize size = [self macDocumentPageSize:page image:image];
        CGFloat x = std::round((screen.width - size.width) * 0.5);
        if (count > 1) x = std::round(screen.width * 0.5 - CGFloat(count) * size.width * 0.5 + CGFloat(i) * size.width);
        const CGFloat y = std::round((screen.height - size.height) * 0.5);
        UIImageView* sheet = [[UIImageView alloc] initWithImage:image];
        sheet.frame = CGRectMake(x, y, size.width, size.height);
        [_panel addSubview:sheet];
        [self macPrintDocumentPage:page on:sheet];
        if (document->map && i == 0 && !document->level.empty()) {
            gp::UiMap level;
            level.world = document->level;
            level.left = float(document->level_coords[0]);
            level.top = float(document->level_coords[1]);
            level.right = float(document->level_coords[2]);
            level.bottom = float(document->level_coords[3]);
            [self addMapMarkerOn:sheet map:level];
        }
    }
}

- (void)macBuildMap {
    id<GameUiSource> source = self.source;
    const std::vector<gp::UiMap> maps =
        [source respondsToSelector:@selector(uiOwnedMaps)] ? [source uiOwnedMaps] : std::vector<gp::UiMap>{};
    if (maps.empty()) {
        [self closeScreen];
        return;
    }
    if (_mapIndex < 0 || _mapIndex >= NSInteger(maps.size())) _mapIndex = 0;
    const gp::UiMap& map = maps[size_t(_mapIndex)];
    UIImageView* sheet = [[UIImageView alloc] initWithImage:[_assets textureNamed:ui_string(map.texture)]];
    sheet.frame = self.bounds;
    [_panel addSubview:sheet];
    [self addMapMarkerOn:sheet map:map];
}

- (BOOL)macPcScreen {
    if ([self macInventoryScreen]) return YES;
    if (_screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu) {
        gp::MenuScript* menus = [self macMenus];
        return menus && menus->menu("MENU_MAIN");
    }
    if (_screen == GameUiScreenDocument || _screen == GameUiScreenMap) return YES;
    return (_screen == GameUiScreenStatus || _screen == GameUiScreenJournal) && _assets.menus;
}

- (BOOL)macInventoryScreen {
    if (_screen != GameUiScreenInventory && _screen != GameUiScreenContainer && _screen != GameUiScreenSteal &&
        _screen != GameUiScreenTrade) {
        return NO;
    }
    if (_screen == GameUiScreenTrade) {
        gp::UiDialogueSession* session = [self dialogueSession];
        if (session && session->bartering()) return NO;
    }
    return [_assets textureNamed:@"INV_SLOT.TGA"] != nil;
}

- (CGRect)macMenuRect:(const gp::MenuDef&)menu {
    const CGRect bounds = self.bounds;
    const CGFloat screenWidth = CGRectGetWidth(bounds);
    const CGFloat screenHeight = CGRectGetHeight(bounds);
    CGFloat width = screenWidth * CGFloat(menu.width) / kVirtual;
    CGFloat height = screenHeight * CGFloat(menu.height) / kVirtual;
    CGFloat x = screenWidth * CGFloat(menu.x) / kVirtual;
    CGFloat y = screenHeight * CGFloat(menu.y) / kVirtual;
    if (menu.flags & kMacMenuDontScaleDim) {
        const CGFloat px = _macPx > 0 ? _macPx : 1;
        width = kMacMenuBaseWidth * px * CGFloat(menu.width) / kVirtual;
        height = kMacMenuBaseHeight * px * CGFloat(menu.height) / kVirtual;
        x = kMacMenuBaseWidth * px * CGFloat(menu.x) / kVirtual;
        y = kMacMenuBaseHeight * px * CGFloat(menu.y) / kVirtual;
    }
    if (menu.flags & kMacMenuAlignCenter) {
        x = (screenWidth - width) * 0.5;
        y = (screenHeight - height) * 0.5;
    }
    return CGRectMake(std::round(x), std::round(y), std::round(width), std::round(height));
}

- (void)macUpdatePixel {
    _macResY = mac_game_resolution(_gameDirectory).height;
    const CGFloat height = CGRectGetHeight(self.bounds);
    _macPx = height > 0 ? height / _macResY : 1;
}

- (CGFloat)macFontScale:(CGRect)menuRect {
    return _macPx > 0 ? _macPx : 1;
}

- (CGRect)macItemFrame:(const gp::MenuItemDef&)item in:(CGRect)menuRect {
    const CGFloat x = CGRectGetMinX(menuRect) + CGRectGetWidth(menuRect) * CGFloat(item.x) / kVirtual;
    const CGFloat y = CGRectGetMinY(menuRect) + CGRectGetHeight(menuRect) * CGFloat(item.y) / kVirtual;
    const CGFloat width = item.width > 0 ? CGRectGetWidth(menuRect) * CGFloat(item.width) / kVirtual
                                         : CGRectGetMaxX(menuRect) - x;
    const CGFloat height = item.height > 0 ? CGRectGetHeight(menuRect) * CGFloat(item.height) / kVirtual : 0;
    return CGRectMake(std::round(x), std::round(y), std::round(width), std::round(height));
}

- (UIImageView*)macText:(NSString*)text
                   item:(const gp::MenuItemDef&)item
                  frame:(CGRect)frame
                  scale:(CGFloat)scale
               selected:(BOOL)selected {
    if (text.length == 0) return nil;
    NSString* fontName = ui_string(item.font);
    GameUiFont* font = nil;
    if (selected && fontName.length) {
        NSString* hi = [[fontName.stringByDeletingPathExtension stringByAppendingString:@"_hi"] stringByAppendingPathExtension:@"tga"];
        font = [_assets fontNamed:hi];
    }
    if (!font) font = [_assets fontNamed:fontName] ?: _assets.fontSmall;
    const BOOL hiFont = selected || [fontName.lowercaseString containsString:@"_hi"];
    const CGFloat room = item.width > 0 ? CGRectGetWidth(frame) : 0;
    const gp::TextAlign align = item.centered() && room > 0 ? gp::TextAlign::Center : gp::TextAlign::Left;
    UIImage* image = [font imageForText:text scale:scale width:room align:align];
    if (!image) return nil;
    UIImageView* view = [self imageViewWith:image color:hiFont ? ui_bright() : ui_parchment()];
    const CGFloat height = CGRectGetHeight(frame) > 0 ? CGRectGetHeight(frame) : image.size.height;
    const CGFloat top = CGRectGetHeight(frame) > 0 ? std::round((height - image.size.height) * 0.5) : 0;
    const CGFloat width = room > 0 ? room : image.size.width;
    view.frame = CGRectMake(CGRectGetMinX(frame), CGRectGetMinY(frame) + top, width, image.size.height);
    return view;
}

- (void)macAddBack:(const std::string&)picture frame:(CGRect)frame {
    if (picture.empty()) return;
    UIImage* image = [_assets textureNamed:ui_string(picture)];
    if (!image) return;
    UIImageView* back = [[UIImageView alloc] initWithImage:image];
    back.frame = frame;
    [_panel addSubview:back];
}

- (UIButton*)macButton:(CGRect)frame action:(SEL)action tag:(NSInteger)tag navigable:(BOOL)navigable {
    UIButton* button = [UIButton buttonWithType:UIButtonTypeCustom];
    button.frame = frame;
    button.tag = tag;
    [button addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    UIHoverGestureRecognizer* hover = [[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(macHovered:)];
    [button addGestureRecognizer:hover];
    [_panel addSubview:button];
    if (navigable) [_macButtons addObject:button];
    return button;
}

- (void)macHovered:(UIHoverGestureRecognizer*)hover {
    if (hover.state != UIGestureRecognizerStateBegan) return;
    const NSUInteger index = [_macButtons indexOfObject:(UIButton*)hover.view];
    if (index == NSNotFound || NSInteger(index) == _macSelected) return;
    _macSelected = NSInteger(index);
    dispatch_async(dispatch_get_main_queue(), ^{
        [self rebuildScreen];
    });
}

- (void)macBuildStatus {
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus ? menus->menu("MENU_STATUS") : nullptr;
    if (!menu) return;
    _macButtons = [NSMutableArray array];
    const CGRect rect = [self macMenuRect:*menu];
    [self macAddBack:menu->back_pic frame:rect];
    const CGFloat scale = [self macFontScale:rect];
    std::unordered_map<std::string, std::string> texts;
    for (const auto& [name, text] : _state.status.texts) texts[name] = text;
    for (const gp::MenuItemDef& item : menu->items) {
        const CGRect frame = [self macItemFrame:item in:rect];
        [self macAddBack:item.back_pic frame:frame];
        const auto found = texts.find(item.name);
        const std::string& text = found != texts.end() ? found->second : item.text[0];
        if (UIImageView* view = [self macText:ui_string(text) item:item frame:frame scale:scale selected:NO]) {
            [_panel addSubview:view];
        }
    }
}

- (std::vector<std::string>)macLogTabNames {
    return {"MENU_ITEM_SEL_MISSIONS_ACT", "MENU_ITEM_SEL_MISSIONS_OLD", "MENU_ITEM_SEL_MISSIONS_FAILED", "MENU_ITEM_SEL_LOG"};
}

- (std::vector<std::string>)macLogListNames {
    return {"MENU_ITEM_LIST_MISSIONS_ACT", "MENU_ITEM_LIST_MISSIONS_OLD", "MENU_ITEM_LIST_MISSIONS_FAILED", "MENU_ITEM_LIST_LOG"};
}

- (void)macBuildJournal {
    gp::MenuScript* menus = _assets.menus;
    const gp::MenuDef* menu = menus ? menus->menu("MENU_LOG") : nullptr;
    if (!menu) return;
    _macButtons = [NSMutableArray array];
    const CGRect rect = [self macMenuRect:*menu];
    const CGFloat scale = [self macFontScale:rect];
    const gp::UiJournal& journal = _state.journal;
    const size_t tab = size_t(std::clamp<NSInteger>(_journalTab, 0, NSInteger(gp::UiLogTab::Count) - 1));
    const std::vector<gp::UiLogEntry>& entries = journal.tabs[tab];
    if (_macLogLevel == 2 && _journalEntry >= 0 && size_t(_journalEntry) < entries.size()) {
        const gp::MenuItemDef* viewer = menu->item("MENU_ITEM_CONTENT_VIEWER");
        const CGRect frame = viewer ? [self macItemFrame:*viewer in:rect] : rect;
        [self macAddBack:viewer ? viewer->back_pic : std::string("LOG_PAPER.TGA") frame:frame];
        const gp::UiLogEntry& entry = entries[size_t(_journalEntry)];
        std::string text = entry.title;
        for (const std::string& note : entry.notes) text += "\n\n" + note;
        GameUiFont* font = viewer ? ([_assets fontNamed:ui_string(viewer->font)] ?: _assets.fontSmall) : _assets.fontSmall;
        const CGRect inner = CGRectInset(frame, std::round(CGRectGetWidth(frame) * kMacLogMargin),
                                         std::round(CGRectGetHeight(frame) * kMacLogMargin));
        UIImage* image = [font imageForText:ui_string(text) scale:scale width:CGRectGetWidth(inner) align:gp::TextAlign::Left];
        UIImageView* page = [self imageViewWith:image color:ui_ink()];
        page.frame = CGRectMake(0, 0, CGRectGetWidth(inner), image.size.height);
        UIScrollView* scroll = [[UIScrollView alloc] initWithFrame:inner];
        scroll.contentSize = CGSizeMake(CGRectGetWidth(inner), image.size.height);
        [scroll addSubview:page];
        [_panel addSubview:scroll];
        UIButton* back = [self macButton:frame action:@selector(macLogBack) tag:0 navigable:YES];
        back.backgroundColor = UIColor.clearColor;
        return;
    }
    [self macAddBack:menu->back_pic frame:rect];
    const std::vector<std::string> tabs = [self macLogTabNames];
    const std::vector<std::string> lists = [self macLogListNames];
    for (const gp::MenuItemDef& item : menu->items) {
        const CGRect frame = [self macItemFrame:item in:rect];
        if (item.type == gp::MenuItemType::ListBox) {
            if (item.name != lists[tab]) continue;
            [self macAddBack:item.back_pic frame:frame];
            GameUiFont* font = [_assets fontNamed:ui_string(item.font)] ?: _assets.fontSmall;
            const CGFloat line = [font lineHeight:scale];
            for (size_t i = 0; i < entries.size(); ++i) {
                const CGRect row = CGRectMake(CGRectGetMinX(frame), CGRectGetMinY(frame) + CGFloat(i) * line,
                                              CGRectGetWidth(frame), line);
                if (CGRectGetMaxY(row) > CGRectGetMaxY(frame)) break;
                const BOOL selected = _macLogLevel == 1 && NSInteger(i) == _macSelected;
                UIButton* button = [self macButton:row action:@selector(macLogTopic:) tag:NSInteger(i) navigable:_macLogLevel == 1];
                if (UIImageView* view = [self macText:ui_string(entries[i].title) item:item frame:CGRectMake(0, 0, CGRectGetWidth(row), line) scale:scale selected:selected]) {
                    view.userInteractionEnabled = NO;
                    [button addSubview:view];
                }
            }
            continue;
        }
        if (item.name == "MENU_ITEM_CONTENT_VIEWER") continue;
        const auto tabIt = std::find(tabs.begin(), tabs.end(), item.name);
        std::string text = item.text[0];
        if (item.name == "MENU_ITEM_DAY") text = std::to_string(journal.day);
        if (item.name == "MENU_ITEM_TIME") {
            char clock[8];
            std::snprintf(clock, sizeof(clock), "%d:%02d", journal.hour, journal.minute);
            text = clock;
        }
        if (tabIt != tabs.end()) {
            const size_t index = size_t(tabIt - tabs.begin());
            const BOOL selected = (_macLogLevel == 0 && NSInteger(index) == _macSelected) || index == tab;
            UIButton* button = [self macButton:frame action:@selector(macLogTab:) tag:NSInteger(index) navigable:_macLogLevel == 0];
            if (UIImageView* view = [self macText:ui_string(text) item:item frame:CGRectMake(0, 0, CGRectGetWidth(frame), CGRectGetHeight(frame)) scale:scale selected:selected]) {
                view.userInteractionEnabled = NO;
                [button addSubview:view];
            }
            continue;
        }
        [self macAddBack:item.back_pic frame:frame];
        if (UIImageView* view = [self macText:ui_string(text) item:item frame:frame scale:scale selected:NO]) {
            [_panel addSubview:view];
        }
    }
}

- (void)macLogTab:(UIButton*)sender {
    if (_journalTab == sender.tag && _macLogLevel == 1) return;
    _journalTab = sender.tag;
    _journalEntry = -1;
    _macLogLevel = _state.journal.tabs[size_t(sender.tag)].empty() ? 0 : 1;
    _macSelected = _macLogLevel == 1 ? 0 : sender.tag;
    [self rebuildScreen];
}

- (void)macLogTopic:(UIButton*)sender {
    _journalEntry = sender.tag;
    _macLogLevel = 2;
    [self rebuildScreen];
}

- (void)macLogBack {
    _macLogLevel = 1;
    _macSelected = std::max<NSInteger>(0, _journalEntry);
    _journalEntry = -1;
    [self rebuildScreen];
}

struct MacInvEntry {
    const gp::UiItem* item = nullptr;
    NSInteger index = -1;
};

struct MacInvSide {
    std::vector<MacInvEntry> entries;
    NSInteger mode = 0;
    std::string title;
    BOOL present = NO;
};

struct MacInvLayout {
    CGFloat margin = 0;
    CGFloat marginY = 0;
    CGFloat available = 0;
    CGFloat line = 0;
    NSInteger columns = 2;
    NSInteger rows = 2;
};

static const char* mac_category_name(gp::UiItemCategory category) {
    switch (category) {
        case gp::UiItemCategory::Weapons: return "COMBAT";
        case gp::UiItemCategory::Potions: return "POTION";
        case gp::UiItemCategory::Food: return "FOOD";
        case gp::UiItemCategory::Armor: return "ARMOR";
        case gp::UiItemCategory::Magic: return "MAGIC";
        case gp::UiItemCategory::Runes: return "RUNE";
        case gp::UiItemCategory::Documents: return "DOCS";
        default: return "OTHER";
    }
}

- (NSInteger)macIniInt:(const char*)key fallback:(NSInteger)fallback {
    std::string value;
    if (!_gameDirectory || !gp::gothic_ini_value(_gameDirectory.UTF8String, "GAME", key, value) || value.empty()) {
        return fallback;
    }
    return NSInteger(std::strtol(value.c_str(), nullptr, 10));
}

- (std::vector<std::string>)macCategoryOrder {
    std::string value;
    if (!_gameDirectory || !gp::gothic_ini_value(_gameDirectory.UTF8String, "GAME", "invCatOrder", value) ||
        value.empty()) {
        value = "COMBAT,POTION,FOOD,ARMOR,MAGIC,RUNE,DOCS,OTHER,NONE";
    }
    std::vector<std::string> out;
    std::string word;
    for (char c : value + ",") {
        if (c == ',') {
            if (!word.empty()) out.push_back(word);
            word.clear();
        } else if (c != ' ' && c != '\t') {
            word += char(std::toupper(static_cast<unsigned char>(c)));
        }
    }
    return out;
}

- (std::vector<MacInvEntry>)macEntries:(const gp::UiInventory&)inventory gold:(BOOL)gold {
    const std::vector<std::string> order = [self macCategoryOrder];
    const auto rank = [&order](const char* name) {
        const auto found = std::find(order.begin(), order.end(), name);
        return size_t(found - order.begin());
    };
    std::vector<std::pair<size_t, MacInvEntry>> ranked;
    for (size_t i = 0; i < inventory.items.size(); ++i) {
        const gp::UiItem& item = inventory.items[i];
        if (item.item < 0) continue;
        ranked.push_back({rank(mac_category_name(item.category)), MacInvEntry{&item, NSInteger(i)}});
    }
    if (gold && inventory.currency_stack.item >= 0) {
        ranked.push_back({rank("NONE"), MacInvEntry{&inventory.currency_stack, -1}});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<MacInvEntry> out;
    out.reserve(ranked.size());
    for (const auto& entry : ranked) out.push_back(entry.second);
    return out;
}

- (GameUiFont*)macInvFont {
    GameUiFont* font = _state.inventory_font.empty() ? nil : [_assets fontNamed:ui_string(_state.inventory_font)];
    return font ?: _assets.fontSmall;
}

- (NSString*)macInvBack:(NSInteger)mode {
    switch (mode) {
        case kPcInvModeContainer: return @"INV_BACK_CONTAINER.TGA";
        case 2: return @"INV_BACK_PLUNDER.TGA";
        case kPcInvModeSteal: return @"INV_BACK_STEAL.TGA";
        case kPcInvModeBuy: return @"INV_BACK_BUY.TGA";
        case kPcInvModeSell: return @"INV_BACK_SELL.TGA";
        default: return @"INV_BACK.TGA";
    }
}

- (MacInvLayout)macInvLayout:(BOOL)split {
    MacInvLayout layout;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    layout.line = std::round([[self macInvFont] lineHeight:_macPx]);
    NSInteger fits = std::max<NSInteger>(1, NSInteger(std::floor((width - (kPcInvCell * _macPx)) / (kPcInvCell * _macPx))));
    layout.margin = std::round((width - CGFloat(fits) * (kPcInvCell * _macPx)) * 0.5);
    layout.marginY = std::round(layout.margin * height / std::max<CGFloat>(width, 1));
    layout.available = height - layout.marginY - (kPcInvCell * _macPx) - layout.line * kPcInvDescLines - (kPcInvBottom * _macPx);
    if (split) fits /= 2;
    fits = std::max<NSInteger>(2, fits);
    const NSInteger maxColumns = [self macIniInt:"invMaxColumns" fallback:5];
    layout.columns = maxColumns > 0 ? std::min(maxColumns, fits) : fits;
    const NSInteger rowsFit = std::max<NSInteger>(2, NSInteger(std::floor(layout.available / (kPcInvCell * _macPx))));
    const NSInteger maxRows = [self macIniInt:"invMaxRows" fallback:0];
    layout.rows = maxRows > 0 ? std::min(maxRows, rowsFit) : rowsFit;
    return layout;
}

- (UIImageView*)macInvImage:(NSString*)name frame:(CGRect)frame alpha:(CGFloat)alpha {
    UIImage* image = [_assets textureNamed:name];
    if (!image) return nil;
    UIImageView* view = [[UIImageView alloc] initWithImage:image];
    view.frame = frame;
    view.alpha = alpha;
    view.userInteractionEnabled = NO;
    [_panel addSubview:view];
    return view;
}

- (UIImageView*)macInvText:(NSString*)text at:(CGPoint)point anchor:(CGFloat)anchor alpha:(CGFloat)alpha {
    if (text.length == 0) return nil;
    UIImage* image = [[self macInvFont] imageForText:text scale:_macPx width:0 align:gp::TextAlign::Left];
    if (!image) return nil;
    UIImageView* view = [self imageViewWith:image color:UIColor.whiteColor];
    view.frame = CGRectMake(std::round(point.x - image.size.width * anchor), std::round(point.y), image.size.width,
                            image.size.height);
    view.alpha = alpha;
    view.userInteractionEnabled = NO;
    [_panel addSubview:view];
    return view;
}

- (void)macInvTitle:(const std::string&)title mode:(NSInteger)mode right:(BOOL)right layout:(const MacInvLayout&)layout {
    if (title.empty()) return;
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat height = CGRectGetHeight(self.bounds);
    UIImage* text = [[self macInvFont] imageForText:ui_string(title) scale:_macPx width:0 align:gp::TextAlign::Left];
    const CGFloat titleWidth = std::max((kPcInvCell * _macPx) * 2, text.size.width + (kPcInvEdge * _macPx) * 2);
    const CGFloat titleHeight = std::round((kPcInvCell * _macPx) * 0.5);
    const CGFloat inset = layout.margin - (kPcInvEdge * _macPx);
    const CGFloat x = right ? width - titleWidth - inset : inset;
    const CGFloat y = std::round(inset * height / std::max<CGFloat>(width, 1) + (kPcInvCell * _macPx) * 0.5);
    const CGRect frame = CGRectMake(x, y, titleWidth, titleHeight);
    [self macInvImage:[self macInvBack:mode] frame:frame alpha:1];
    [self macInvImage:[self macGothic1] ? @"INV_TITEL.TGA" : @"INV_TITLE.TGA" frame:frame alpha:1];
    if (!text) return;
    UIImageView* label = [self imageViewWith:text color:UIColor.whiteColor];
    label.frame = CGRectMake(std::round(x + (titleWidth - text.size.width) * 0.5),
                             std::round(y + (titleHeight - text.size.height) * 0.5), text.size.width, text.size.height);
    [_panel addSubview:label];
}

- (NSString*)macInvMark:(const gp::UiItem&)item {
    if (!item.equipped) return nil;
    if (item.category == gp::UiItemCategory::Weapons) {
        switch (item.kind) {
            case gp::ItemKind::MeleeOneHanded:
            case gp::ItemKind::MeleeTwoHanded: return @"1";
            case gp::ItemKind::Bow:
            case gp::ItemKind::Crossbow: return @"2";
            default: return nil;
        }
    }
    const std::vector<gp::UiItem>& spells = _state.inventory.spells;
    for (size_t i = 0; i < spells.size(); ++i) {
        const NSInteger key = NSInteger(i) + 1;
        if (spells[i].item == item.item && key < 10) return [NSString stringWithFormat:@"%ld", long(key + 3)];
    }
    return nil;
}

- (void)macInvSide:(const MacInvSide&)side
             index:(NSInteger)sideIndex
             right:(BOOL)right
            active:(BOOL)active
            layout:(const MacInvLayout&)layout {
    const CGFloat width = CGRectGetWidth(self.bounds);
    const CGFloat gridWidth = CGFloat(layout.columns) * (kPcInvCell * _macPx);
    const CGFloat gridHeight = CGFloat(layout.rows) * (kPcInvCell * _macPx);
    const CGFloat x = right ? width - gridWidth - layout.margin + (kPcInvEdge * _macPx) : layout.margin - (kPcInvEdge * _macPx);
    const CGFloat y = layout.marginY + (kPcInvCell * _macPx) + std::round((layout.available - gridHeight) * 0.5);
    const CGFloat alpha = active ? 1 : kPcInvInactive;
    [self macInvImage:[self macInvBack:side.mode] frame:CGRectMake(x, y, gridWidth, gridHeight) alpha:alpha];
    [self macInvTitle:side.title mode:side.mode right:right layout:layout];
    const NSInteger offset = _macOffset[sideIndex];
    const NSInteger count = NSInteger(side.entries.size());
    for (NSInteger i = 0; i < layout.columns * layout.rows; ++i) {
        const NSInteger index = offset * layout.columns + i;
        const CGRect frame = CGRectMake(x + CGFloat(i % layout.columns) * (kPcInvCell * _macPx),
                                        y + CGFloat(i / layout.columns) * (kPcInvCell * _macPx), (kPcInvCell * _macPx), (kPcInvCell * _macPx));
        const gp::UiItem* item = index < count ? side.entries[size_t(index)].item : nullptr;
        const BOOL selected = active && index == _macSelected;
        NSString* slot = @"INV_SLOT.TGA";
        if (item) {
            if (item->equipped) {
                slot = selected ? @"INV_SLOT_EQUIPPED_HIGHLIGHTED.TGA" : @"INV_SLOT_EQUIPPED.TGA";
            } else if (selected) {
                slot = @"INV_SLOT_HIGHLIGHTED.TGA";
            }
        } else if (active && index == 0 && count == 0) {
            slot = @"INV_SLOT_HIGHLIGHTED.TGA";
        }
        [self macInvImage:slot frame:frame alpha:alpha];
        if (item) {
            if (UIImage* icon = [self iconForUiItem:*item]) {
                UIImageView* view = [[UIImageView alloc] initWithImage:icon];
                view.frame = frame;
                view.contentMode = UIViewContentModeScaleAspectFit;
                view.alpha = alpha;
                view.userInteractionEnabled = NO;
                [_panel addSubview:view];
            }
            const CGFloat line = layout.line;
            if (item->amount > 1) {
                [self macInvText:[NSString stringWithFormat:@"%d", item->amount]
                              at:CGPointMake(CGRectGetMinX(frame) + (kPcInvCell * _macPx) * kPcInvAmountX / kVirtual,
                                             CGRectGetMinY(frame) + (kPcInvCell * _macPx) * kPcInvAmountY / kVirtual - line)
                          anchor:1
                           alpha:alpha];
            }
            if (NSString* mark = [self macInvMark:*item]) {
                [self macInvText:mark
                              at:CGPointMake(CGRectGetMinX(frame) + (kPcInvCell * _macPx) * kPcInvMarkX / kVirtual,
                                             CGRectGetMinY(frame) + (kPcInvCell * _macPx) * kPcInvMarkY / kVirtual - line * 0.5)
                          anchor:0
                           alpha:alpha];
            }
        }
        UIButton* button = [self macButton:frame action:@selector(macInvCell:) tag:sideIndex * 0x10000 + index navigable:NO];
        button.enabled = item != nullptr;
    }
}

- (BOOL)macGothic1 {
    id<GameUiSource> source = self.source;
    return [source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1];
}

- (void)macInvInfo:(const gp::UiItem&)item mode:(NSInteger)mode layout:(const MacInvLayout&)layout {
    const BOOL gothic1 = [self macGothic1];
    const CGFloat screenWidth = CGRectGetWidth(self.bounds);
    const CGFloat screenHeight = CGRectGetHeight(self.bounds);
    const CGFloat line = layout.line;
    const CGFloat height = line * kPcInvDescLines;
    const CGFloat width = std::min(((gothic1 ? kPcInvDescWidthG1 : kPcInvDescWidth) * _macPx), screenWidth);
    const CGFloat x = std::round((screenWidth - width) * 0.5);
    const CGFloat y = screenHeight - height - (kPcInvBottom * _macPx);
    [self macInvImage:gothic1 ? @"DLG_AMBIENT.TGA" : [self macInvBack:mode] frame:CGRectMake(x, y, width, height) alpha:1];
    if (UIImage* icon = [self iconForUiItem:item]) {
        UIImageView* view = [[UIImageView alloc] initWithImage:icon];
        const CGFloat modelX = gothic1 ? kPcInvModelXG1 : kPcInvModelX;
        view.frame = CGRectMake(std::round(x + width * modelX / kVirtual - height * 0.5), y, height, height);
        view.contentMode = UIViewContentModeScaleAspectFit;
        view.userInteractionEnabled = NO;
        [_panel addSubview:view];
    }
    const std::string& heading = item.description.empty() ? item.name : item.description;
    if (UIImage* text = [[self macInvFont] imageForText:ui_string(heading) scale:_macPx width:width align:gp::TextAlign::Center]) {
        UIImageView* view = [self imageViewWith:text color:UIColor.whiteColor];
        view.frame = CGRectMake(x, std::round(y + line * 0.5), width, text.size.height);
        [_panel addSubview:view];
    }
    for (const gp::UiRow& row : item.info) {
        const CGFloat rowY = y + line * 2.5 + CGFloat(row.y) * line;
        [self macInvText:ui_string(row.label) at:CGPointMake(x + width * kPcInvTextX / kVirtual, rowY) anchor:0 alpha:1];
        std::string value = row.value;
        if (mode == kPcInvModeSell && size_t(row.y) == kPcInvValueRow && item.price > 0) value = std::to_string(item.price);
        [self macInvText:ui_string(value) at:CGPointMake(x + width * kPcInvValueRight / kVirtual, rowY) anchor:1 alpha:1];
    }
}

- (std::string)macGoldTitle:(const gp::UiInventory&)inventory {
    std::string prefix = _state.inventory.currency_prefix;
    if (prefix.empty()) prefix = (inventory.currency.empty() ? std::string("Gold") : inventory.currency) + ": ";
    return prefix + std::to_string(inventory.gold);
}

- (BOOL)macInvSides:(MacInvSide*)sides {
    sides[0] = MacInvSide();
    sides[1] = MacInvSide();
    sides[1].present = YES;
    id<GameUiSource> source = self.source;
    switch (_screen) {
        case GameUiScreenInventory:
            sides[1].entries = [self macEntries:_state.inventory gold:YES];
            sides[1].title = [self macGoldTitle:_state.inventory];
            return YES;
        case GameUiScreenContainer:
        case GameUiScreenSteal: {
            const BOOL stealing = _screen == GameUiScreenSteal;
            std::string name;
            const BOOL filled =
                stealing ? [source respondsToSelector:@selector(fillUiSteal:hero:name:)] &&
                               [source fillUiSteal:_containerContents hero:_containerHero name:name]
                         : [source respondsToSelector:@selector(fillUiContainer:hero:name:)] &&
                               [source fillUiContainer:_containerContents hero:_containerHero name:name];
            if (!filled) return NO;
            sides[0].present = YES;
            sides[0].mode = stealing ? kPcInvModeSteal : kPcInvModeContainer;
            sides[0].entries = [self macEntries:_containerContents gold:YES];
            sides[0].title = name;
            sides[1].entries = [self macEntries:_containerHero gold:YES];
            sides[1].title = [self macGoldTitle:_containerHero];
            return YES;
        }
        case GameUiScreenTrade: {
            gp::UiDialogueSession* session = [self dialogueSession];
            if (!session || !session->trading()) return NO;
            const gp::UiTrade& trade = session->trade();
            sides[0].present = YES;
            sides[0].mode = kPcInvModeBuy;
            sides[0].entries = [self macEntries:trade.merchant gold:NO];
            sides[0].title = trade.partner;
            sides[1].mode = kPcInvModeSell;
            sides[1].entries = [self macEntries:trade.player gold:NO];
            sides[1].title = [self macGoldTitle:trade.player];
            return YES;
        }
        default: return NO;
    }
}

- (void)macBuildInventory {
    MacInvSide sides[2];
    if (![self macInvSides:sides]) {
        if (_screen == GameUiScreenContainer || _screen == GameUiScreenSteal) _containerClosed = YES;
        [self closeScreen];
        return;
    }
    _macButtons = [NSMutableArray array];
    const BOOL split = sides[0].present;
    if (!split || (_macSide != 0 && _macSide != 1)) _macSide = 1;
    const MacInvLayout layout = [self macInvLayout:split];
    for (NSInteger s = 0; s < 2; ++s) {
        _macPicks[s].clear();
        for (const MacInvEntry& entry : sides[s].entries) {
            const BOOL spell = entry.item->category == gp::UiItemCategory::Runes ||
                               entry.item->category == gp::UiItemCategory::Magic;
            _macPicks[s].push_back(
                MacInvPick{entry.item->item, entry.index, entry.item->amount, entry.item->equipped, bool(spell)});
        }
    }
    const NSInteger count = NSInteger(sides[_macSide].entries.size());
    _macSelected = count == 0 ? 0 : std::clamp<NSInteger>(_macSelected, 0, count - 1);
    const NSInteger row = _macSelected / layout.columns;
    NSInteger& offset = _macOffset[_macSide];
    if (row < offset) offset = row;
    if (row >= offset + layout.rows) offset = row - layout.rows + 1;
    const NSInteger lastRow = count == 0 ? 0 : (count - 1) / layout.columns;
    offset = std::clamp<NSInteger>(offset, 0, std::max<NSInteger>(0, lastRow - layout.rows + 1));
    for (NSInteger s = 0; s < 2; ++s) {
        if (!sides[s].present) continue;
        [self macInvSide:sides[s] index:s right:s == 1 active:s == _macSide layout:layout];
    }
    if (_macSelected < count) {
        [self macInvInfo:*sides[_macSide].entries[size_t(_macSelected)].item mode:sides[_macSide].mode layout:layout];
    }
}

- (void)macInvCell:(UIButton*)sender {
    const NSInteger side = sender.tag / 0x10000;
    const NSInteger index = sender.tag % 0x10000;
    if (side == _macSide && index == _macSelected) {
        [self macInvActivate:NO];
        return;
    }
    _macSide = side;
    _macSelected = index;
    [self rebuildScreen];
}

- (void)macInvActivate:(BOOL)stack {
    if (_macSide < 0 || _macSide > 1 || _macSelected < 0 || _macSelected >= NSInteger(_macPicks[_macSide].size())) return;
    const MacInvPick pick = _macPicks[_macSide][size_t(_macSelected)];
    const int32_t count = stack ? std::max(1, pick.amount) : 1;
    id<GameUiSource> source = self.source;
    switch (_screen) {
        case GameUiScreenInventory:
            if (pick.spell && !pick.equipped && [source respondsToSelector:@selector(uiEquipSpell:slot:)]) {
                const std::vector<gp::UiItem>& spells = _state.inventory.spells;
                for (size_t i = 0; i < std::min(spells.size(), kMacSpellKeys); ++i) {
                    if (spells[i].item >= 0) continue;
                    [source uiEquipSpell:pick.item slot:NSInteger(i)];
                    [self refresh];
                    return;
                }
            }
            if (pick.equipped && [self canItemAction:GameUiItemActionUnequip item:pick.item]) {
                [self runItemAction:GameUiItemActionUnequip item:pick.item];
            } else if ([self canItemAction:GameUiItemActionEquip item:pick.item]) {
                [self runItemAction:GameUiItemActionEquip item:pick.item];
            } else if ([self canItemAction:GameUiItemActionUse item:pick.item]) {
                [self runItemAction:GameUiItemActionUse item:pick.item];
            }
            return;
        case GameUiScreenContainer:
            if (_macSide == 1 && pick.equipped) return;
            if ([source respondsToSelector:@selector(uiContainerMove:count:toHero:)]) {
                [source uiContainerMove:pick.item count:count toHero:_macSide == 0];
            }
            [self refresh];
            return;
        case GameUiScreenSteal:
            if (_macSide != 0) return;
            if ([source respondsToSelector:@selector(uiStealTake:)]) [source uiStealTake:pick.item];
            if (![source uiStealOpen]) {
                [self closeScreen];
                return;
            }
            [self refresh];
            return;
        case GameUiScreenTrade: {
            gp::UiDialogueSession* session = [self dialogueSession];
            if (!session || pick.index < 0) return;
            if (_macSide == 0) {
                session->buy(size_t(pick.index), count);
            } else {
                session->sell(size_t(pick.index), count);
            }
            [self rebuildScreen];
            return;
        }
        default: return;
    }
}

- (BOOL)macSpellDigit:(NSInteger)slot {
    if (_screen != GameUiScreenInventory || ![self macInventoryScreen]) return NO;
    if (_macSelected < 0 || _macSelected >= NSInteger(_macPicks[_macSide].size())) return YES;
    const MacInvPick pick = _macPicks[_macSide][size_t(_macSelected)];
    id<GameUiSource> source = self.source;
    if (!pick.spell || slot < 0 || ![source respondsToSelector:@selector(uiEquipSpell:slot:)]) return YES;
    [source uiEquipSpell:pick.item slot:slot];
    [self refresh];
    return YES;
}

- (BOOL)macInvKey:(GameUiMacKey)key {
    const NSInteger count = NSInteger(_macPicks[_macSide].size());
    const MacInvLayout layout = [self macInvLayout:_screen != GameUiScreenInventory];
    const NSInteger columns = layout.columns;
    const BOOL split = _screen != GameUiScreenInventory;
    switch (key) {
        case GameUiMacKeyLeft:
            if (_macSelected % columns == 0 || count == 0) {
                if (split && _macSide == 1 && !_macPicks[0].empty()) {
                    _macSide = 0;
                    _macSelected = std::min<NSInteger>(_macSelected / columns * columns + columns - 1,
                                                       NSInteger(_macPicks[0].size()) - 1);
                }
            } else {
                --_macSelected;
            }
            break;
        case GameUiMacKeyRight:
            if (_macSelected % columns == columns - 1 || _macSelected + 1 >= count) {
                if (split && _macSide == 0 && !_macPicks[1].empty()) {
                    _macSide = 1;
                    _macSelected = std::min<NSInteger>(_macSelected / columns * columns, NSInteger(_macPicks[1].size()) - 1);
                }
            } else {
                ++_macSelected;
            }
            break;
        case GameUiMacKeyUp:
            if (_macSelected >= columns) _macSelected -= columns;
            break;
        case GameUiMacKeyDown:
            if (_macSelected + columns < count) {
                _macSelected += columns;
            } else if (_macSelected / columns < (count - 1) / columns) {
                _macSelected = count - 1;
            }
            break;
        case GameUiMacKeyConfirm:
            [self macInvActivate:NO];
            return YES;
        case GameUiMacKeyConfirmStack:
            [self macInvActivate:YES];
            return YES;
        case GameUiMacKeyBack:
        case GameUiMacKeyInventory:
            [self closeOrBack];
            return YES;
        case GameUiMacKeyToggle: return YES;
    }
    [self rebuildScreen];
    return YES;
}

- (std::string)macMenuName {
    return _macMenuStack.empty() ? std::string("MENU_MAIN") : _macMenuStack.back();
}

- (const gp::MenuDef*)macMenuDef {
    gp::MenuScript* menus = [self macMenus];
    return menus ? menus->menu([self macMenuName]) : nullptr;
}

- (BOOL)macMenuItemShown:(const gp::MenuItemDef&)item {
    return _screen == GameUiScreenStartMenu ? item.shown_out_of_game() : item.shown_in_game();
}

- (BOOL)macMenuItemEnabled:(const gp::MenuItemDef&)item {
    if (item.has(gp::kMenuItemDisabled) || ![self macMenuItemShown:item]) return NO;
    for (size_t a = 0; a < gp::kMenuItemActions; ++a) {
        if (item.action[a] != gp::kMenuActionStartMenu || item.action_target[a] != "MENU_SAVEGAME_SAVE") continue;
        id<GameUiSource> source = self.source;
        const BOOL gothic1 = [source respondsToSelector:@selector(uiGothic1)] && [source uiGothic1];
        return gothic1 || ([source respondsToSelector:@selector(uiSaveAllowed)] && [source uiSaveAllowed]);
    }
    return YES;
}

- (NSInteger)macMenuSlot:(const gp::MenuItemDef&)item {
    const size_t at = item.name.rfind("_SLOT");
    if (at == std::string::npos || at + 5 >= item.name.size()) return -1;
    const std::string digits = item.name.substr(at + 5);
    if (digits.find_first_not_of("0123456789") != std::string::npos) return -1;
    return NSInteger(std::atoi(digits.c_str()));
}

- (GameUiSaveInfo*)macMenuSaveInfo:(NSInteger)slot {
    id<GameUiSource> source = self.source;
    return slot >= 0 && [source respondsToSelector:@selector(uiSaveInfo:)] ? [source uiSaveInfo:slot] : nil;
}

- (std::string)macStoredOption:(const std::string&)section key:(const std::string&)key {
    NSString* stored = game_option(_gameDirectory, section, key);
    if (stored.length) return stored.UTF8String;
    std::string value;
    if (_gameDirectory && gp::gothic_ini_value(_gameDirectory.UTF8String, section, key, value)) return value;
    return {};
}

- (std::vector<uint16_t>)macMenuKeys:(const gp::MenuItemDef&)item {
    std::string value = [self macStoredOption:item.option_section key:item.option];
    if (value.empty() && _gameDirectory) gp::gothic_ini_value(_gameDirectory.UTF8String, "KEYSDEFAULT0", item.option, value);
    return pc_parse_keys(value);
}

- (void)macMenuStoreKeys:(const std::vector<uint16_t>&)codes item:(const gp::MenuItemDef&)item {
    const std::string value = codes.empty() ? pc_format_keys({0}) : pc_format_keys(codes);
    set_game_option(_gameDirectory, item.option_section, item.option, @(value.c_str()));
}

- (BOOL)macMenuKeyItem:(const gp::MenuItemDef&)item {
    return item.type == gp::MenuItemType::Input && item.option_section == "KEYS" && !item.option.empty();
}

- (std::vector<PcVideoMode>)macVideoModes {
    std::vector<PcVideoMode> modes;
    const BOOL extended = std::atoi([self macStoredOption:"INTERNAL" key:"extendedMenu"].c_str()) != 0;
    CGSize native = self.window.screen.nativeBounds.size;
    if (native.width <= 0 || native.height <= 0) native = CGSizeMake(kPcVideoModes[std::size(kPcVideoModes) - 1].width, kPcVideoModes[std::size(kPcVideoModes) - 1].height);
    if (native.height > native.width) native = CGSizeMake(native.height, native.width);
    for (const PcVideoMode& mode : kPcVideoModes) {
        if (mode.width < kPcModeMinWidth || mode.height < kPcModeMinHeight) continue;
        if (mode.width > native.width || mode.height > native.height) continue;
        const float aspect = float(mode.width) / float(mode.height);
        if (!extended && (mode.width > kPcModeMaxWidth || mode.height > kPcModeMaxHeight || aspect < kPcModeMinAspect ||
                          aspect > kPcModeMaxAspect)) {
            continue;
        }
        modes.push_back(mode);
    }
    const CGSize current = mac_game_resolution(_gameDirectory);
    const PcVideoMode configured{int(current.width), int(current.height)};
    const auto same = [&](const PcVideoMode& mode) { return mode.width == configured.width && mode.height == configured.height; };
    if (std::find_if(modes.begin(), modes.end(), same) == modes.end()) {
        const auto at = std::find_if(modes.begin(), modes.end(), [&](const PcVideoMode& mode) {
            return mode.width > configured.width || (mode.width == configured.width && mode.height > configured.height);
        });
        modes.insert(at, configured);
    }
    return modes;
}

- (BOOL)macResolutionItem:(const gp::MenuItemDef&)item {
    return item.name == "MENUITEM_VID_RESOLUTION_CHOICE";
}

- (NSArray<NSString*>*)macChoiceOptions:(const gp::MenuItemDef&)item {
    if ([self macResolutionItem:item]) {
        NSMutableArray<NSString*>* list = [NSMutableArray array];
        for (const PcVideoMode& mode : [self macVideoModes]) {
            [list addObject:[NSString stringWithFormat:@"%dx%dx%d", mode.width, mode.height, kPcModeBits]];
        }
        return list;
    }
    if (item.name == "MENUITEM_VID_DEVICE_CHOICE") {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        return device.name.length ? @[ device.name ] : @[ @"" ];
    }
    return [ui_string(item.text[0]) componentsSeparatedByCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"#|"]];
}

- (NSInteger)macChoiceValue:(const gp::MenuItemDef&)item options:(NSArray<NSString*>*)options {
    const NSInteger count = NSInteger(options.count);
    if (count == 0) return 0;
    if ([self macResolutionItem:item]) {
        const std::vector<PcVideoMode> modes = [self macVideoModes];
        const CGSize current = _macPendingRes.width > 0 ? _macPendingRes : mac_game_resolution(_gameDirectory);
        for (size_t i = 0; i < modes.size(); ++i) {
            if (modes[i].width == int(current.width) && modes[i].height == int(current.height)) return NSInteger(i);
        }
        return 0;
    }
    if (item.option.empty()) return 0;
    return std::clamp<NSInteger>(NSInteger([self optionValue:item]), 0, count - 1);
}

- (float)macSliderValue:(const gp::MenuItemDef&)item {
    return item.option.empty() ? 0.0f : std::clamp([self optionValue:item], 0.0f, 1.0f);
}

- (NSString*)macMenuItemText:(const gp::MenuItemDef&)item index:(size_t)index info:(GameUiSaveInfo*)info {
    if (NSInteger(index) == _macEditItem) return [(_macEditText ?: @"") stringByAppendingString:@"_"];
    const NSInteger slot = [self macMenuSlot:item];
    if (slot > 0) {
        GameUiSaveInfo* own = [self macMenuSaveInfo:slot];
        return own.title.length ? pc_font_text(own.title) : @"---";
    }
    if (item.name == "MENUITEM_LOADSAVE_LEVELNAME_VALUE") return info.world ?: @"";
    if (item.name == "MENUITEM_LOADSAVE_DATETIME_VALUE") return info.saved ?: @"";
    if (item.name == "MENUITEM_LOADSAVE_GAMETIME_VALUE") return info.gameTime ?: @"";
    if (item.name == "MENUITEM_LOADSAVE_PLAYTIME_VALUE") return info.playTime ?: @"";
    if ([self macMenuKeyItem:item]) {
        NSMutableArray<NSString*>* names = [NSMutableArray array];
        for (uint16_t code : [self macMenuKeys:item]) {
            const char* name = pc_key_name(code);
            if (*name) [names addObject:@(name)];
        }
        return [names componentsJoinedByString:@", "];
    }
    return ui_string(item.text[0]);
}

- (void)macMenuSlider:(const gp::MenuItemDef&)item frame:(CGRect)frame {
    [self macAddBack:item.back_pic frame:frame];
    UIImage* thumb = item.user_string[0].empty() ? nil : [_assets textureNamed:ui_string(item.user_string[0])];
    if (!thumb || CGRectGetWidth(frame) <= 0) return;
    const float steps = item.user_float[0];
    const float value = [self macSliderValue:item];
    const int32_t stepWidth = steps <= 1.0f ? kPcSliderWhole : int32_t(kPcSliderSpan / steps);
    const int32_t index = int32_t(steps * value);
    const CGFloat size = std::round(kPcSliderThumb * _macPx);
    const CGFloat x = CGRectGetMinX(frame) + CGRectGetWidth(frame) * CGFloat(stepWidth * index + kPcSliderOffset) / kVirtual - size * 0.5;
    const CGFloat y = CGRectGetMinY(frame) + std::round((CGRectGetHeight(frame) - size) * 0.5);
    UIImageView* view = [[UIImageView alloc] initWithImage:thumb];
    view.frame = CGRectMake(std::round(x), y, size, size);
    view.userInteractionEnabled = NO;
    [_panel addSubview:view];
}

- (void)macMenuChoice:(const gp::MenuItemDef&)item frame:(CGRect)frame scale:(CGFloat)scale {
    [self macAddBack:item.back_pic frame:frame];
    NSArray<NSString*>* options = [self macChoiceOptions:item];
    if (options.count == 0) return;
    NSString* text = options[NSUInteger([self macChoiceValue:item options:options])];
    if (text.length == 0) return;
    GameUiFont* font = [_assets fontNamed:ui_string(item.font)] ?: _assets.fontSmall;
    const BOOL centered = item.centered();
    const CGFloat indent = centered ? 0 : std::round(kPcChoiceIndent * _macPx);
    const CGFloat room = std::max<CGFloat>(1, CGRectGetWidth(frame) - indent);
    UIImage* image = [font imageForText:text scale:scale width:room align:centered ? gp::TextAlign::Center : gp::TextAlign::Left];
    if (!image) return;
    UIImageView* view = [self imageViewWith:image color:ui_parchment()];
    const CGFloat top = centered ? std::round((CGRectGetHeight(frame) - image.size.height) * 0.5) : 0;
    view.frame = CGRectMake(CGRectGetMinX(frame) + indent, CGRectGetMinY(frame) + top, room, image.size.height);
    view.userInteractionEnabled = NO;
    [_panel addSubview:view];
}

- (void)macBuildMenu {
    gp::MenuScript* menus = [self macMenus];
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menus || !menu) return;
    _macButtons = [NSMutableArray array];
    _macMenuItems.clear();
    if (_screen == GameUiScreenStartMenu && _assets.startScreen) {
        UIImageView* back = [[UIImageView alloc] initWithImage:_assets.startScreen];
        back.contentMode = UIViewContentModeScaleAspectFill;
        back.clipsToBounds = YES;
        back.frame = self.bounds;
        [_panel addSubview:back];
    }
    for (size_t i = 0; i < menu->items.size(); ++i) {
        const gp::MenuItemDef& item = menu->items[i];
        if (item.selectable() && [self macMenuItemEnabled:item]) _macMenuItems.push_back(i);
    }
    const NSInteger count = NSInteger(_macMenuItems.size());
    _macSelected = count == 0 ? 0 : std::clamp<NSInteger>(_macSelected, 0, count - 1);
    const size_t active = count == 0 ? SIZE_MAX : _macMenuItems[size_t(_macSelected)];
    if (active != SIZE_MAX) {
        const NSInteger slot = [self macMenuSlot:menu->items[active]];
        if (slot >= 0) _macSaveSlot = slot;
    }
    const BOOL slots = [self macMenuName] == "MENU_SAVEGAME_LOAD" || [self macMenuName] == "MENU_SAVEGAME_SAVE";
    GameUiSaveInfo* info = slots ? [self macMenuSaveInfo:_macSaveSlot] : nil;
    const CGRect rect = [self macMenuRect:*menu];
    [self macAddBack:menu->back_pic frame:rect];
    const CGFloat scale = [self macFontScale:rect];
    for (size_t i = 0; i < menu->items.size(); ++i) {
        const gp::MenuItemDef& item = menu->items[i];
        CGRect frame = [self macItemFrame:item in:rect];
        if (item.type == gp::MenuItemType::Slider) {
            [self macMenuSlider:item frame:frame];
            continue;
        }
        if (item.type == gp::MenuItemType::ChoiceBox) {
            [self macMenuChoice:item frame:frame scale:scale];
            continue;
        }
        if (item.name == "MENUITEM_LOADSAVE_THUMBPIC") {
            if (info.thumbnail) {
                UIImageView* thumb = [[UIImageView alloc] initWithImage:info.thumbnail];
                thumb.frame = frame;
                thumb.userInteractionEnabled = NO;
                [_panel addSubview:thumb];
            }
            continue;
        }
        NSString* text = [self macMenuItemText:item index:i info:info];
        const BOOL selected = i == active;
        if (!item.selectable()) {
            [self macAddBack:item.back_pic frame:frame];
            if (UIImageView* view = [self macText:text item:item frame:frame scale:scale selected:NO]) [_panel addSubview:view];
            continue;
        }
        const BOOL enabled = [self macMenuItemEnabled:item];
        UIImageView* view = [self macText:text item:item frame:CGRectMake(0, 0, CGRectGetWidth(frame), CGRectGetHeight(frame))
                                    scale:scale
                                 selected:selected];
        if (CGRectGetHeight(frame) <= 0) frame.size.height = view ? CGRectGetHeight(view.frame) : std::round(kPcSliderThumb * _macPx);
        if (CGRectGetWidth(view.frame) > 0 && item.width <= 0) frame.size.width = CGRectGetWidth(view.frame);
        [self macAddBack:item.back_pic frame:frame];
        UIButton* button = [self macButton:frame action:@selector(macMenuClicked:) tag:NSInteger(i) navigable:enabled];
        button.enabled = enabled;
        if (view) {
            view.userInteractionEnabled = NO;
            if (!enabled) {
                CGFloat red = 0, green = 0, blue = 0, alpha = 0;
                [ui_parchment() getRed:&red green:&green blue:&blue alpha:&alpha];
                view.tintColor = [UIColor colorWithRed:red * kPcMenuDisabledGrey
                                                 green:green * kPcMenuDisabledGrey
                                                  blue:blue * kPcMenuDisabledGrey
                                                 alpha:kPcMenuDisabledAlpha];
            }
            [button addSubview:view];
        }
    }
    if (!_macMenuInformation.empty() && (menu->flags & kMacMenuShowInfo)) {
        [self macMenuInfo:_macMenuInformation menus:*menus rect:rect scale:scale];
    } else if (active != SIZE_MAX && (menu->flags & kMacMenuShowInfo)) {
        [self macMenuInfo:menu->items[active].text[1] menus:*menus rect:rect scale:scale];
    }
}

- (void)macMenuClicked:(UIButton*)sender {
    if (_macEditItem >= 0 || _macBindItem >= 0) return;
    const auto it = std::find(_macMenuItems.begin(), _macMenuItems.end(), size_t(sender.tag));
    if (it == _macMenuItems.end()) return;
    _macSelected = NSInteger(it - _macMenuItems.begin());
    [self macMenuActivate:size_t(sender.tag) from:0];
}

- (void)macMenuPush:(const std::string&)name {
    gp::MenuScript* menus = [self macMenus];
    if (!menus || !menus->menu(name)) return;
    _macMenuSel.push_back(_macSelected);
    _macMenuStack.push_back(name);
    _macSelected = 0;
    if (_screen == GameUiScreenStartMenu) [self enterMenuMusic:name];
    [self rebuildScreen];
}

- (void)macApplyPerformance {
    const int index = std::atoi([self macStoredOption:"INTERNAL" key:"perfQualityIndex"].c_str());
    if (index >= 1 && index <= int(std::size(kPcPerfPresets))) {
        const PcPerfPreset& preset = kPcPerfPresets[size_t(index - 1)];
        set_game_option(_gameDirectory, "PERFORMANCE", "sightValue", game_option_number(float(preset.sight)));
        set_game_option(_gameDirectory, "INTERNAL", "texDetailIndex", game_option_number(preset.texture));
        set_game_option(_gameDirectory, "PERFORMANCE", "modelDetail", game_option_number(preset.model));
        set_game_option(_gameDirectory, "SOUND", "musicEnabled", preset.music ? @"1" : @"0");
    }
    [GameAudio.shared playInterfaceSound:@"TORCH_ENLIGHT"];
    [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
    [self rebuildScreen];
}

- (void)macMenuLeave {
    if (_macPendingRes.width <= 0) return;
    set_game_option(_gameDirectory, "VIDEO", "zVidResFullscreenX", [NSString stringWithFormat:@"%d", int(_macPendingRes.width)]);
    set_game_option(_gameDirectory, "VIDEO", "zVidResFullscreenY", [NSString stringWithFormat:@"%d", int(_macPendingRes.height)]);
    set_game_option(_gameDirectory, "VIDEO", "zVidResFullscreenBPP", [NSString stringWithFormat:@"%d", kPcModeBits]);
    _macPendingRes = CGSizeZero;
    [self.superview setNeedsLayout];
    [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
}

- (void)macMenuBack {
    if (!_macMenuStack.empty()) {
        [self macMenuLeave];
        _macMenuStack.pop_back();
        if (_screen == GameUiScreenStartMenu) [self enterMenuMusic:[self macMenuName]];
        _macSelected = _macMenuSel.empty() ? 0 : _macMenuSel.back();
        if (!_macMenuSel.empty()) _macMenuSel.pop_back();
        [self rebuildScreen];
        return;
    }
    if (_screen == GameUiScreenStartMenu) return;
    [self closeScreen];
}

- (void)macMenuClose:(const std::string&)target {
    id<GameUiSource> source = self.source;
    if (target == "NEW_GAME") {
        [self closeScreen];
        if (_menuAction) _menuAction(GameUiMenuActionNewGame);
        return;
    }
    if (target == "LEAVE_GAME") {
        if (_menuAction) _menuAction(GameUiMenuActionQuit);
        if ([source respondsToSelector:@selector(uiLeaveGame)]) [source uiLeaveGame];
        [self closeScreen];
        return;
    }
    if (target == "SAVEGAME_LOAD") {
        const NSInteger slot = _macSaveSlot;
        if (![self macMenuSaveInfo:slot] || ![source respondsToSelector:@selector(uiLoadSlot:)]) return;
        [source uiLoadSlot:slot];
        return;
    }
    if (target == "SAVEGAME_SAVE") {
        const NSInteger slot = _macSaveSlot;
        NSString* title = _macEditText;
        _macEditText = nil;
        if (slot <= 0) return;
        [self closeScreen];
        if ([source respondsToSelector:@selector(uiSaveSlot:title:)]) {
            [source uiSaveSlot:slot title:title];
        } else if ([source respondsToSelector:@selector(uiSaveSlot:)]) {
            [source uiSaveSlot:slot];
        }
        return;
    }
    [self closeScreen];
}

- (void)macMenuResetKeys:(const char*)section {
    gp::MenuScript* menus = [self macMenus];
    if (!menus) return;
    for (const char* name : {"MENU_OPT_CONTROLS", "MENU_OPT_CONTROLS_EXTKEYS"}) {
        const gp::MenuDef* menu = menus->menu(name);
        if (!menu) continue;
        for (const gp::MenuItemDef& item : menu->items) {
            if (![self macMenuKeyItem:item]) continue;
            std::string value;
            if (_gameDirectory && gp::gothic_ini_value(_gameDirectory.UTF8String, section, item.option, value)) {
                set_game_option(_gameDirectory, "KEYS", item.option, @(value.c_str()));
            }
        }
    }
    [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
    [self rebuildScreen];
}

- (void)macMenuCommand:(const std::string&)command {
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menu) return;
    if (command.rfind("RUN ", 0) == 0) {
        const std::string name = command.substr(4);
        for (size_t i = 0; i < menu->items.size(); ++i) {
            if (menu->items[i].name != name) continue;
            _macBindItem = NSInteger(i);
            [self rebuildScreen];
            return;
        }
        return;
    }
    if (command == "SETDEFAULT") [self macMenuResetKeys:"KEYSDEFAULT0"];
    if (command == "SETALTERNATIVE") [self macMenuResetKeys:"KEYSDEFAULT1"];
}

- (void)macMenuActivate:(size_t)index from:(size_t)first {
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menu || index >= menu->items.size()) return;
    const gp::MenuItemDef item = menu->items[index];
    if (![self macMenuItemEnabled:item]) return;
    for (size_t a = first; a < gp::kMenuItemActions && item.action[a] != gp::kMenuActionNone; ++a) {
        const std::string& target = item.action_target[a];
        switch (item.action[a]) {
            case gp::kMenuActionBack: [self macMenuBack]; return;
            case gp::kMenuActionStartMenu: [self macMenuPush:target]; return;
            case gp::kMenuActionStartItem:
                for (size_t i = 0; i < menu->items.size(); ++i) {
                    if (menu->items[i].name != target) continue;
                    const NSInteger slot = [self macMenuSlot:menu->items[i]];
                    GameUiSaveInfo* existing = slot > 0 ? [self macMenuSaveInfo:slot] : nil;
                    _macEditItem = NSInteger(i);
                    _macEditNext = NSInteger(a + 1);
                    _macEditText = existing.title.length ? pc_font_text(existing.title) : @"";
                    [self rebuildScreen];
                    return;
                }
                return;
            case gp::kMenuActionClose: [self macMenuClose:target]; return;
            case gp::kMenuActionCommands: [self macMenuCommand:target]; return;
            default: break;
        }
    }
    if (first == 0 && item.action[0] == gp::kMenuActionNone && item.event_function[gp::kMenuEventExecute] > 0) {
        [self runMenuEvent:item.event_function[gp::kMenuEventExecute]];
    }
}

- (void)macStoreOption:(const gp::MenuItemDef&)item key:(NSString*)key value:(float)value {
    if (![key hasPrefix:@"opt."]) [NSUserDefaults.standardUserDefaults setFloat:value forKey:key];
    set_game_option(_gameDirectory, item.option_section, item.option, game_option_number(value));
}

- (void)macMenuToggle:(size_t)index step:(NSInteger)step wrap:(BOOL)wrap {
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menu || index >= menu->items.size()) return;
    const gp::MenuItemDef item = menu->items[index];
    if (item.type == gp::MenuItemType::ChoiceBox) {
        NSArray<NSString*>* options = [self macChoiceOptions:item];
        const NSInteger count = NSInteger(options.count);
        if (count == 0) return;
        NSInteger value = [self macChoiceValue:item options:options] + step;
        if (wrap) {
            if (value < 0) value = count - 1;
            if (value >= count) value = 0;
        } else {
            value = std::clamp<NSInteger>(value, 0, count - 1);
        }
        if ([self macResolutionItem:item]) {
            const std::vector<PcVideoMode> modes = [self macVideoModes];
            if (size_t(value) < modes.size()) _macPendingRes = CGSizeMake(modes[size_t(value)].width, modes[size_t(value)].height);
            set_game_option(_gameDirectory, "INTERNAL", "vidResIndex", game_option_number(float(value)));
        } else if (!item.option.empty()) {
            NSString* key = [self optionKey:item];
            [self macStoreOption:item key:key value:float(value)];
            if (_settingChanged) _settingChanged(key, float(value));
        }
    } else if (item.type == gp::MenuItemType::Slider) {
        const float steps = item.user_float[0];
        if (steps <= 0 || item.option.empty()) return;
        int32_t notch = int32_t(steps * [self macSliderValue:item]) + int32_t(step);
        if (float(notch) > steps) notch = int32_t(steps);
        if (notch < 0) notch = 0;
        const float value = float(notch) / steps;
        NSString* key = [self optionKey:item];
        [self macStoreOption:item key:key value:value];
        if (_settingChanged) _settingChanged(key, value);
    } else {
        return;
    }
    if (item.has(gp::kMenuItemPerfOption) && !item.has(gp::kMenuItemNeedsApply)) {
        set_game_option(_gameDirectory, "INTERNAL", "perfQualityIndex", @"0");
    }
    [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
    [self rebuildScreen];
}

- (BOOL)macMenuKey:(GameUiMacKey)key {
    if (_macEditItem >= 0 || _macBindItem >= 0) return YES;
    _macMenuInformation.clear();
    const gp::MenuDef* menu = [self macMenuDef];
    const NSInteger count = NSInteger(_macMenuItems.size());
    const size_t active = count > 0 && _macSelected >= 0 && _macSelected < count ? _macMenuItems[size_t(_macSelected)] : SIZE_MAX;
    switch (key) {
        case GameUiMacKeyUp:
            if (count > 0) _macSelected = (_macSelected - 1 + count) % count;
            [self rebuildScreen];
            return YES;
        case GameUiMacKeyDown:
            if (count > 0) _macSelected = (_macSelected + 1) % count;
            [self rebuildScreen];
            return YES;
        case GameUiMacKeyLeft:
        case GameUiMacKeyRight:
        case GameUiMacKeyToggle: {
            if (!menu || active == SIZE_MAX) return YES;
            size_t target = active;
            if (menu->items[active].has(gp::kMenuItemEffects) && active + 1 < menu->items.size()) target = active + 1;
            [self macMenuToggle:target step:key == GameUiMacKeyLeft ? -1 : 1 wrap:key == GameUiMacKeyToggle];
            return YES;
        }
        case GameUiMacKeyConfirm:
        case GameUiMacKeyConfirmStack:
            if (active != SIZE_MAX) [self macMenuActivate:active from:0];
            return YES;
        case GameUiMacKeyBack:
        case GameUiMacKeyInventory:
            [self macMenuBack];
            return YES;
    }
    return NO;
}

- (void)macMenuBind:(uint16_t)code item:(size_t)index {
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menu || index >= menu->items.size()) return;
    const gp::MenuItemDef& item = menu->items[index];
    if (![self macMenuKeyItem:item]) return;
    std::vector<uint16_t> codes = [self macMenuKeys:item];
    if (std::find(codes.begin(), codes.end(), code) != codes.end()) return;
    if (codes.size() < kPcKeySlots) {
        codes.push_back(code);
    } else {
        codes[0] = codes[1];
        codes[1] = code;
    }
    [self macMenuStoreKeys:codes item:item];
    for (size_t i = 0; i < menu->items.size(); ++i) {
        const gp::MenuItemDef& other = menu->items[i];
        if (i == index || ![self macMenuKeyItem:other]) continue;
        std::vector<uint16_t> list = [self macMenuKeys:other];
        const auto end = std::remove(list.begin(), list.end(), code);
        if (end == list.end()) continue;
        list.erase(end, list.end());
        [self macMenuStoreKeys:list item:other];
    }
    [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
}

- (void)macMenuClearKeys {
    const gp::MenuDef* menu = [self macMenuDef];
    const NSInteger count = NSInteger(_macMenuItems.size());
    if (!menu || _macSelected < 0 || _macSelected >= count) return;
    const gp::MenuItemDef& item = menu->items[_macMenuItems[size_t(_macSelected)]];
    if (item.action[0] != gp::kMenuActionCommands || item.action_target[0].rfind("RUN ", 0) != 0) return;
    const std::string name = item.action_target[0].substr(4);
    for (const gp::MenuItemDef& input : menu->items) {
        if (input.name != name || ![self macMenuKeyItem:input]) continue;
        [self macMenuStoreKeys:{} item:input];
        [NSNotificationCenter.defaultCenter postNotificationName:GameUiMacOptionsChanged object:self];
        [self rebuildScreen];
        return;
    }
}

- (BOOL)macMenuCode:(uint16_t)code {
    if ((_screen != GameUiScreenMenu && _screen != GameUiScreenStartMenu) || ![self macPcScreen]) return NO;
    if (_macBindItem >= 0) {
        if (code == 0 || code == kPcDikEnter || (code & kPcKeyFlagged)) return YES;
        const size_t index = size_t(_macBindItem);
        _macBindItem = -1;
        if (code != kPcDikEscape && *pc_key_name(code)) [self macMenuBind:code item:index];
        [self rebuildScreen];
        return YES;
    }
    if (_macEditItem >= 0) {
        if (code == kPcDikEnter || code == kPcDikPadEnter) {
            const size_t index = size_t(_macEditItem);
            const size_t next = size_t(std::max<NSInteger>(_macEditNext, 0));
            _macEditItem = -1;
            [self macMenuActivate:index from:next];
            if (_screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu) [self rebuildScreen];
        } else if (code == kPcDikEscape) {
            _macEditItem = -1;
            _macEditText = nil;
            [self rebuildScreen];
        } else if (code == kPcDikBack && _macEditText.length > 0) {
            const NSRange last = [_macEditText rangeOfComposedCharacterSequenceAtIndex:_macEditText.length - 1];
            _macEditText = [_macEditText substringToIndex:last.location];
            [self rebuildScreen];
        }
        return YES;
    }
    switch (code) {
        case kPcDikEscape: return [self macMenuKey:GameUiMacKeyBack];
        case kPcDikEnter:
        case kPcDikPadEnter: return [self macMenuKey:GameUiMacKeyConfirm];
        case kPcDikUp: return [self macMenuKey:GameUiMacKeyUp];
        case kPcDikDown:
        case kPcDikTab: return [self macMenuKey:GameUiMacKeyDown];
        case kPcDikLeft: return [self macMenuKey:GameUiMacKeyLeft];
        case kPcDikRight: return [self macMenuKey:GameUiMacKeyRight];
        case kPcDikSpace: return [self macMenuKey:GameUiMacKeyToggle];
        case kPcDikDelete: [self macMenuClearKeys]; return YES;
        default: return YES;
    }
}

- (BOOL)macMenuText:(NSString*)text {
    if ((_screen != GameUiScreenMenu && _screen != GameUiScreenStartMenu) || ![self macPcScreen]) return NO;
    if (_macEditItem < 0 || text.length == 0) return NO;
    const unichar first = [text characterAtIndex:0];
    if (first < 0x20 || first == 0x7f || (first >= 0xf700 && first <= 0xf8ff)) return NO;
    text = pc_font_text(text);
    const gp::MenuDef* menu = [self macMenuDef];
    if (!menu || size_t(_macEditItem) >= menu->items.size()) return YES;
    const gp::MenuItemDef& item = menu->items[size_t(_macEditItem)];
    NSString* next = [(_macEditText ?: @"") stringByAppendingString:text];
    GameUiFont* font = [_assets fontNamed:ui_string(item.font)] ?: _assets.fontSmall;
    UIImage* image = [font imageForText:[next stringByAppendingString:@"_"] scale:_macPx > 0 ? _macPx : 1 width:0 align:gp::TextAlign::Left];
    const CGRect frame = [self macItemFrame:item in:[self macMenuRect:*menu]];
    if (image && image.size.width > CGRectGetWidth(frame)) return YES;
    _macEditText = next;
    [self rebuildScreen];
    return YES;
}

- (void)macMenuInfo:(const std::string&)hint menus:(const gp::MenuScript&)menus rect:(CGRect)rect scale:(CGFloat)scale {
    if (hint.empty()) return;
    const int32_t infoX = menus.int_constant("MENU_INFO_X", kMacMenuInfoX);
    const int32_t infoY = menus.int_constant("MENU_INFO_Y", kMacMenuInfoY);
    const std::string fontName = menus.string_constant("MENU_FONT_INFO", "font_default.tga");
    GameUiFont* font = [_assets fontNamed:ui_string(fontName)] ?: _assets.fontSmall;
    const CGFloat x = CGRectGetMinX(rect) + CGRectGetWidth(rect) * CGFloat(infoX) / kVirtual;
    const CGFloat y = CGRectGetMinY(rect) + CGRectGetHeight(rect) * CGFloat(infoY) / kVirtual;
    const CGFloat width = CGRectGetWidth(rect) * CGFloat((kVirtual / 2 - infoX) * 2) / kVirtual;
    UIImage* image = [font imageForText:ui_string(hint) scale:scale width:width align:gp::TextAlign::Center];
    if (!image) return;
    UIImageView* view = [self imageViewWith:image color:UIColor.whiteColor];
    view.frame = CGRectMake(std::round(x), std::round(y), std::round(width), image.size.height);
    view.userInteractionEnabled = NO;
    [_panel addSubview:view];
}

- (BOOL)macScreenKey:(GameUiMacKey)key {
    if (![self macPcScreen]) {
        if (key == GameUiMacKeyBack) {
            [self closeOrBack];
            return YES;
        }
        return NO;
    }
    if ([self macInventoryScreen]) return [self macInvKey:key];
    if (_screen == GameUiScreenMenu || _screen == GameUiScreenStartMenu) return [self macMenuKey:key];
    if (_screen == GameUiScreenDocument) {
        if (key == GameUiMacKeyBack || key == GameUiMacKeyInventory || key == GameUiMacKeyConfirm ||
            key == GameUiMacKeyConfirmStack) {
            [self closeDocument];
        }
        return YES;
    }
    if (_screen == GameUiScreenMap) {
        if (key == GameUiMacKeyLeft || key == GameUiMacKeyRight) {
            _mapIndex += key == GameUiMacKeyLeft ? -1 : 1;
            [self rebuildScreen];
        } else if (key == GameUiMacKeyBack || key == GameUiMacKeyInventory || key == GameUiMacKeyConfirm ||
                   key == GameUiMacKeyConfirmStack) {
            [self closeScreen];
        }
        return YES;
    }
    if (key == GameUiMacKeyInventory) return NO;
    if (key == GameUiMacKeyConfirmStack) key = GameUiMacKeyConfirm;
    if (_screen == GameUiScreenStatus) {
        if (key == GameUiMacKeyBack || key == GameUiMacKeyConfirm) [self closeScreen];
        return YES;
    }
    const NSInteger count = NSInteger(_macButtons.count);
    switch (key) {
        case GameUiMacKeyUp:
        case GameUiMacKeyLeft:
            if (count > 0 && _macLogLevel < 2) {
                _macSelected = (_macSelected - 1 + count) % count;
                [self rebuildScreen];
            }
            return YES;
        case GameUiMacKeyDown:
        case GameUiMacKeyRight:
            if (count > 0 && _macLogLevel < 2) {
                _macSelected = (_macSelected + 1) % count;
                [self rebuildScreen];
            }
            return YES;
        case GameUiMacKeyConfirm:
            if (_macSelected >= 0 && _macSelected < count) {
                [_macButtons[NSUInteger(_macSelected)] sendActionsForControlEvents:UIControlEventTouchUpInside];
            }
            return YES;
        case GameUiMacKeyBack:
            if (_macLogLevel == 2) {
                [self macLogBack];
            } else if (_macLogLevel == 1) {
                _macLogLevel = 0;
                _macSelected = _journalTab;
                [self rebuildScreen];
            } else {
                [self closeScreen];
            }
            return YES;
        default: return NO;
    }
    return NO;
}
#endif

@end

@implementation GameUiLoadingView {
    UIImageView* _backdrop;
    UIImageView* _picture;
    UIImageView* _frame;
    UIImageView* _logo;
    UIImageView* _progressBack;
    UIView* _progressClip;
    UIImageView* _progressFill;
    CGRect _window;
    CGRect _pictureWindow;
    CGFloat _aspect;
    float _progress;
    BOOL _saving;
    BOOL _kmlib;
    NSString* _gameDirectory;
}

+ (instancetype)installInView:(UIView*)host
                 gameDirectory:(NSString*)gameDirectory
                         world:(NSString*)world
                      fallback:(UIImage*)fallback {
    GameUiLoadingView* view = [[GameUiLoadingView alloc] initWithFrame:host.bounds];
    view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    view.backgroundColor = UIColor.blackColor;
    UIImage* frame = ui_asset(@"frame-loading", 1);
    [view setUpLayers:frame];
#if !TARGET_OS_MACCATALYST
    if (frame) {
        view->_pictureWindow = clear_window(frame);
        view->_picture.backgroundColor = UIColor.blackColor;
    }
#endif
    view->_backdrop.image = fallback;
    view->_gameDirectory = [gameDirectory copy];
    view->_kmlib = game_has_kmlib(gameDirectory);
    [host addSubview:view];
    [view loadFrom:gameDirectory
          pictures:gp::ui_loading_images(world.length > 0 ? world.UTF8String : "")
          backdrop:"STARTSCREEN.TGA"];
    return view;
}

+ (instancetype)installSavingInView:(UIView*)host gameDirectory:(NSString*)gameDirectory world:(NSString*)world {
    GameUiLoadingView* view = [[GameUiLoadingView alloc] initWithFrame:host.bounds];
    view.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    view.backgroundColor = UIColor.clearColor;
    view->_saving = YES;
    view->_gameDirectory = [gameDirectory copy];
    view->_kmlib = game_has_kmlib(gameDirectory);
    UIImage* frame = ui_asset(@"frame-saving", 1);
    [view setUpLayers:frame];
#if !TARGET_OS_MACCATALYST
    if (frame) {
        view->_pictureWindow = clear_window(frame);
        view->_picture.backgroundColor = UIColor.blackColor;
        view->_picture.contentMode = UIViewContentModeScaleAspectFill;
    }
#endif
    [host addSubview:view];
#if TARGET_OS_MACCATALYST
    [view loadFrom:gameDirectory pictures:{"SAVING.TGA"} backdrop:""];
#else
    std::vector<std::string> pictures = frame ? gp::ui_loading_images(world.length > 0 ? world.UTF8String : "")
                                              : std::vector<std::string>{};
    pictures.push_back("SAVING.TGA");
    [view loadFrom:gameDirectory pictures:pictures backdrop:""];
#endif
    return view;
}

- (void)setUpLayers:(UIImage*)frame {
    _backdrop = [[UIImageView alloc] initWithFrame:CGRectZero];
    _backdrop.contentMode = UIViewContentModeScaleAspectFill;
    _backdrop.clipsToBounds = YES;
    [self addSubview:_backdrop];
    _pictureWindow = CGRectMake(0, 0, 1, 1);
    _picture = [[UIImageView alloc] initWithFrame:CGRectZero];
    _picture.contentMode = UIViewContentModeScaleToFill;
    _picture.clipsToBounds = YES;
    [self addSubview:_picture];
    _frame = [[UIImageView alloc] initWithImage:frame];
    _frame.contentMode = UIViewContentModeScaleToFill;
    [self addSubview:_frame];
    _logo = [[UIImageView alloc] initWithFrame:CGRectZero];
    _logo.contentMode = UIViewContentModeScaleAspectFit;
    [self addSubview:_logo];
}

- (void)loadFrom:(NSString*)gameDirectory pictures:(std::vector<std::string>)pictures backdrop:(std::string)backdrop {
    __weak GameUiLoadingView* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        std::shared_ptr<gp::Vfs> vfs = shared_vfs(gameDirectory);
        if (!vfs) return;
        UIImage* picture = nil;
        for (const std::string& name : pictures) {
            picture = decode_texture(*vfs, name);
            if (picture) break;
        }
        UIImage* back = backdrop.empty() ? nil : decode_texture(*vfs, backdrop);
        gp::Image logo_pixels;
        UIImage* logo = !backdrop.empty() && decode_image(*vfs, "MENU_GOTHIC.TGA", logo_pixels) ? crop_opaque(logo_pixels) : nil;
        gp::Image frame_pixels;
        gp::Image fill_pixels;
        UIImage* bar = nil;
        UIImage* fill = nil;
        CGRect window = CGRectMake(0, 0, 1, 1);
        CGFloat aspect = 8;
        if (decode_image(*vfs, "PROGRESS.TGA", frame_pixels)) {
            bar = image_from_rgba(frame_pixels);
            window = frame_window(frame_pixels);
            if (frame_pixels.height > 0) aspect = CGFloat(frame_pixels.width) / CGFloat(frame_pixels.height);
        }
#if TARGET_OS_MACCATALYST
        if (decode_image(*vfs, "PROGRESS_BAR.TGA", fill_pixels)) fill = image_from_rgba(fill_pixels);
#else
        if (decode_image(*vfs, "PROGRESS_BAR.TGA", fill_pixels)) fill = crop_opaque(fill_pixels);
#endif
        dispatch_async(dispatch_get_main_queue(), ^{
            GameUiLoadingView* strongSelf = weakSelf;
            if (!strongSelf) return;
            if (picture) strongSelf->_picture.image = picture;
            if (back) strongSelf->_backdrop.image = back;
            if (logo) {
                strongSelf->_logo.image = logo;
                [strongSelf setNeedsLayout];
            }
            [strongSelf applyProgressBack:bar fill:fill window:window aspect:aspect];
        });
    });
}

- (void)applyProgressBack:(UIImage*)back fill:(UIImage*)fill window:(CGRect)window aspect:(CGFloat)aspect {
    _window = window;
    _aspect = aspect > 0 ? aspect : 8;
    if (!_progressBack) {
        _progressBack = [[UIImageView alloc] initWithImage:back];
        _progressClip = [[UIView alloc] initWithFrame:CGRectZero];
        _progressClip.clipsToBounds = YES;
        _progressFill = [[UIImageView alloc] initWithImage:fill];
        [_progressClip addSubview:_progressFill];
        [self addSubview:_progressBack];
        [self addSubview:_progressClip];
    }
    _progressBack.image = back;
    _progressFill.image = fill;
    [self setNeedsLayout];
}

- (void)setProgress:(float)progress {
    _progress = std::clamp(progress, 0.0f, 1.0f);
    [self setNeedsLayout];
}

- (float)progress {
    return _progress;
}

- (void)setStage:(NSString*)stage of:(NSInteger)done total:(NSInteger)total {
    (void)stage;
    if (total > 0) self.progress = float(done) / float(total);
    [self setNeedsLayout];
}

#if TARGET_OS_MACCATALYST
- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect bounds = self.bounds;
    _backdrop.hidden = YES;
    _frame.hidden = YES;
    _logo.hidden = YES;
    CGRect picture = bounds;
    CGRect part = _kmlib ? kPcKmLibLoadingBar : kPcLoadingBar;
    if (_saving) {
        const CGFloat lines = std::max(mac_game_resolution(_gameDirectory).height, CGFloat(1));
        const CGFloat px = CGRectGetHeight(bounds) / lines;
        const CGFloat width = std::round(kPcSavingSize.width * px);
        const CGFloat height = std::round(kPcSavingSize.height * px);
        picture = CGRectMake(std::round(CGRectGetMidX(bounds) - width * 0.5), std::round(CGRectGetMidY(bounds) - height * 0.5),
                             width, height);
        part = _kmlib ? kPcKmLibLoadingBar : kPcSavingBar;
    }
    _picture.frame = picture;
    const CGFloat width = CGRectGetWidth(picture);
    const CGFloat height = CGRectGetHeight(picture);
    const CGRect bar = CGRectMake(std::round(CGRectGetMinX(picture) + width * CGRectGetMinX(part) / kVirtual),
                                  std::round(CGRectGetMinY(picture) + height * CGRectGetMinY(part) / kVirtual),
                                  std::round(width * CGRectGetWidth(part) / kVirtual),
                                  std::round(height * CGRectGetHeight(part) / kVirtual));
    _progressBack.frame = bar;
    const CGFloat barWidth = CGRectGetWidth(bar);
    const CGFloat barHeight = CGRectGetHeight(bar);
    _progressClip.frame = CGRectMake(std::round(CGRectGetMinX(bar) + barWidth * kPcBarInset / kVirtual),
                                     std::round(CGRectGetMinY(bar) + barHeight * kPcBarInset / kVirtual),
                                     std::round(barWidth * kPcBarInner * _progress / kVirtual),
                                     std::round(barHeight * kPcBarInner / kVirtual));
    _progressFill.frame = _progressClip.bounds;
}
#else
- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect bounds = self.bounds;
    _backdrop.frame = bounds;
    const BOOL pad = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad;
    const CGSize box = _saving ? CGSizeMake(kSavingBox, kSavingBox)
                               : (pad ? kLoadingBoxPad : kLoadingBoxPhone);
    const CGFloat aspect = _saving ? kSavingAspect : kLoadingAspect;
    CGFloat width = CGRectGetWidth(bounds) * box.width;
    CGFloat height = width / aspect;
    if (height > CGRectGetHeight(bounds) * box.height) {
        height = CGRectGetHeight(bounds) * box.height;
        width = height * aspect;
    }
    const CGRect picture = CGRectMake(std::round(CGRectGetMidX(bounds) - width * 0.5),
                                      std::round(CGRectGetMidY(bounds) - height * 0.5), std::round(width), std::round(height));
    _picture.frame = CGRectMake(std::round(CGRectGetMinX(picture) + width * CGRectGetMinX(_pictureWindow)),
                                std::round(CGRectGetMinY(picture) + height * CGRectGetMinY(_pictureWindow)),
                                std::round(width * CGRectGetWidth(_pictureWindow)),
                                std::round(height * CGRectGetHeight(_pictureWindow)));
    _frame.frame = picture;
    const CGSize logo = _logo.image.size;
    if (logo.width > 0 && logo.height > 0) {
        const CGFloat logoWidth = std::round(width * kLoadingLogoWidth);
        const CGFloat logoHeight = std::round(logoWidth * logo.height / logo.width);
        _logo.frame = CGRectMake(std::round(CGRectGetMinX(picture) + width * kLoadingLogoLeft),
                                 std::round(CGRectGetMinY(picture) + height * kLoadingLogoTop - logoHeight * 0.5), logoWidth,
                                 logoHeight);
    }
    const CGRect part = _kmlib ? kKmLibLoadingBar : _saving ? kSavingBar : kLoadingBar;
    [self placeBar:CGRectMake(std::round(CGRectGetMinX(picture) + width * part.origin.x),
                              std::round(CGRectGetMinY(picture) + height * part.origin.y),
                              std::round(width * part.size.width), std::round(height * part.size.height))];
}
#endif

- (void)placeBar:(CGRect)bar {
    const CGFloat barWidth = CGRectGetWidth(bar);
    const CGFloat barHeight = CGRectGetHeight(bar);
    _progressBack.frame = bar;
    const CGRect window = CGRectMake(std::round(CGRectGetMinX(bar) + barWidth * CGRectGetMinX(_window)),
                                     std::round(CGRectGetMinY(bar) + barHeight * CGRectGetMinY(_window)),
                                     std::round(barWidth * CGRectGetWidth(_window)),
                                     std::round(barHeight * CGRectGetHeight(_window)));
    _progressFill.frame = CGRectMake(0, 0, CGRectGetWidth(window), CGRectGetHeight(window));
    _progressClip.frame = CGRectMake(CGRectGetMinX(window), CGRectGetMinY(window),
                                     CGRectGetWidth(window) * _progress, CGRectGetHeight(window));
}

- (void)dismissAfter:(NSTimeInterval)delay {
    [self dismissAfter:delay completion:nil];
}

- (void)dismissAfter:(NSTimeInterval)delay completion:(void (^)(void))completion {
    self.progress = 1;
    [UIView animateWithDuration:0
        delay:delay
        options:UIViewAnimationOptionCurveEaseOut
        animations:^{
            self.alpha = 0;
        }
        completion:^(BOOL finished) {
            [self removeFromSuperview];
            if (completion) completion();
        }];
}

@end
