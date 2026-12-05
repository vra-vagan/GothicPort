#include "gp/script_screen.h"

#include "gp/daedalus.h"
#include "gp/font.h"
#include "gp/ikarus_memory.h"
#include "gp/script_libraries.h"
#include "gp/vfs.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string_view>

namespace gp {

namespace {

constexpr uint32_t kViewSize = 0x100;
constexpr uint32_t kNext = 0x0C;
constexpr uint32_t kViewId = 0x10;
constexpr uint32_t kFlags = 0x14;
constexpr uint32_t kIntFlags = 0x18;
constexpr uint32_t kOnDesk = 0x1C;
constexpr uint32_t kAlphaFunc = 0x20;
constexpr uint32_t kColor = 0x24;
constexpr uint32_t kSimpleVertexSize = 24;
constexpr uint32_t kAlpha = 0x28;
constexpr uint32_t kChildCount = 0x30;
constexpr uint32_t kChildLast = 0x34;
constexpr uint32_t kChildFirst = 0x38;
constexpr uint32_t kOwner = 0x3C;
constexpr uint32_t kBackTex = 0x40;
constexpr uint32_t kVPosX = 0x44;
constexpr uint32_t kVPosY = 0x48;
constexpr uint32_t kVSizeX = 0x4C;
constexpr uint32_t kVSizeY = 0x50;
constexpr uint32_t kPPosX = 0x54;
constexpr uint32_t kPPosY = 0x58;
constexpr uint32_t kPSizeX = 0x5C;
constexpr uint32_t kPSizeY = 0x60;
constexpr uint32_t kFont = 0x64;
constexpr uint32_t kFontColor = 0x68;
constexpr uint32_t kPx1 = 0x6C;
constexpr uint32_t kPy1 = 0x70;
constexpr uint32_t kPx2 = 0x74;
constexpr uint32_t kPy2 = 0x78;
constexpr uint32_t kWinX = 0x7C;
constexpr uint32_t kWinY = 0x80;
constexpr uint32_t kTextData = 0x84;
constexpr uint32_t kTextNext = 0x88;
constexpr uint32_t kFxOpen = 0x94;
constexpr uint32_t kFxClose = 0x98;
constexpr uint32_t kTimeDialog = 0x9C;
constexpr uint32_t kTimeOpen = 0xA0;
constexpr uint32_t kTimeClose = 0xA4;
constexpr uint32_t kSpeedOpen = 0xA8;
constexpr uint32_t kSpeedClose = 0xAC;
constexpr uint32_t kIsOpen = 0xB0;
constexpr uint32_t kIsClosed = 0xB4;
constexpr uint32_t kContinueOpen = 0xB8;
constexpr uint32_t kContinueClose = 0xBC;
constexpr uint32_t kTextPosX = 0x04;
constexpr uint32_t kTextPosY = 0x08;
constexpr uint32_t kTextText = 0x0C;
constexpr uint32_t kTextFont = 0x20;
constexpr uint32_t kTextTimer = 0x24;
constexpr uint32_t kTextColor = 0x2C;
constexpr uint32_t kTextTimed = 0x30;
constexpr uint32_t kTextColored = 0x34;
constexpr uint32_t kFontHeight = 0x14;
constexpr uint32_t kFontWidths = 0x1C;
constexpr uint32_t kFontSize = 0x11C;
constexpr int32_t kVirtual = 8192;
constexpr uint32_t kWhite = 0xFFFFFFFFu;
constexpr uint32_t kFontManagerAddress = 0xAB39D4;
constexpr uint32_t kGamePointerAddress = 0xAB0884;
constexpr uint32_t kInformationUpdate = 0x660BB0;
constexpr uint32_t kChoiceHandleEvent = 0x68EBA0;
constexpr int32_t kKeyReturn = 28;
constexpr int32_t kKeyLeftShift = 42;

struct ScanRow {
    int32_t first;
    std::string_view plain;
    std::string_view shifted;
};

constexpr ScanRow kUsScanRows[] = {
    {2, "1234567890-=", "!@#$%^&*()_+"},
    {16, "qwertyuiop[]", "QWERTYUIOP{}"},
    {30, "asdfghjkl;'`", "ASDFGHJKL:\"~"},
    {43, "\\zxcvbnm,./", "|ZXCVBNM<>?"},
    {57, " ", " "},
};

bool us_scan_code(char c, int32_t& code, bool& shift) {
    for (const ScanRow& row : kUsScanRows) {
        if (const size_t at = row.plain.find(c); at != std::string_view::npos) {
            code = row.first + int32_t(at);
            shift = false;
            return true;
        }
        if (const size_t at = row.shifted.find(c); at != std::string_view::npos) {
            code = row.first + int32_t(at);
            shift = true;
            return true;
        }
    }
    return false;
}
constexpr uint32_t kInfoNpc = 32;
constexpr uint32_t kInfoPlayer = 36;
constexpr uint32_t kInfoInfo = 40;
constexpr uint32_t kInfoMode = 84;
constexpr uint32_t kInfoChoiceView = 28;
constexpr uint32_t kChoiceLines = 172;
constexpr uint32_t kChoiceLinesAlloc = 176;
constexpr uint32_t kChoiceLinesCount = 180;
constexpr uint32_t kChoiceActivated = 244;
constexpr uint32_t kChoiceSelected = 256;
constexpr uint32_t kChoiceCount = 260;
constexpr uint32_t kInfoChoiceList = 88;
constexpr uint32_t kChoiceTextSize = 60;
constexpr uint32_t kChoiceTextText = 20;
constexpr uint32_t kInfoChoiceSize = 24;
constexpr const char* kDefaultFont = "FONT_OLD_10_WHITE.TGA";

std::string upper(std::string text) {
    for (char& c : text) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return text;
}

std::string address_name(uint32_t address) {
    char text[16];
    std::snprintf(text, sizeof(text), "0X%08X", address);
    return text;
}

}

ScriptScreen::ScriptScreen(DaedalusVm& vm, IkarusMemory& memory, ScriptLibraries& libraries)
    : vm_(vm), memory_(memory), libraries_(libraries) {}

ScriptScreen::~ScriptScreen() = default;

int32_t ScriptScreen::get(uint32_t object, uint32_t offset) const {
    return object ? memory_.read_int(object + offset) : 0;
}

void ScriptScreen::put(uint32_t object, uint32_t offset, int32_t value) {
    if (object) memory_.write_int(object + offset, value);
}

float ScriptScreen::get_float(uint32_t object, uint32_t offset) const { return std::bit_cast<float>(get(object, offset)); }

void ScriptScreen::put_float(uint32_t object, uint32_t offset, float value) { put(object, offset, std::bit_cast<int32_t>(value)); }

int32_t ScriptScreen::nax(uint32_t view, int32_t value) const {
    return int32_t(std::lround(float(get(view, kPSizeX) * value) * (1.0f / float(kVirtual))));
}

int32_t ScriptScreen::nay(uint32_t view, int32_t value) const {
    return int32_t(std::lround(float(get(view, kPSizeY) * value) * (1.0f / float(kVirtual))));
}

void ScriptScreen::calc_pixel_pos(uint32_t view) {
    const uint32_t owner = uint32_t(get(view, kOwner));
    int32_t x = 0;
    int32_t y = 0;
    if (owner) {
        x = get(owner, kPPosX) + nax(owner, get(view, kVPosX));
        y = get(owner, kPPosY) + nay(owner, get(view, kVPosY));
    }
    put(view, kPPosX, x);
    put(view, kPPosY, y);
}

void ScriptScreen::pixel_size(uint32_t view) {
    const uint32_t owner = uint32_t(get(view, kOwner));
    int32_t w = 0;
    int32_t h = 0;
    if (owner) {
        w = nax(owner, get(view, kVSizeX));
        h = nay(owner, get(view, kVSizeY));
    }
    put(view, kPSizeX, std::max(1, w));
    put(view, kPSizeY, std::max(1, h));
}

void ScriptScreen::recalc_children(uint32_t view) {
    for (uint32_t child = uint32_t(get(view, kChildFirst)), guard = 0; child && guard < 4096;
         child = uint32_t(get(child, kNext)), ++guard) {
        calc_pixel_pos(child);
        pixel_size(child);
        recalc_children(child);
    }
}

void ScriptScreen::init_view(uint32_t view) {
    put(view, kViewId, 2);
    put(view, kFlags, 0);
    put(view, kIntFlags, 0);
    put(view, kOnDesk, 0);
    put(view, kAlpha, 0xFF);
    put(view, kAlphaFunc, 1);
    for (uint32_t offset : {kOwner, kVPosX, kVPosY, kVSizeX, kVSizeY, kPPosX, kPPosY, kPSizeX, kPSizeY, kFont, kPx1, kPy1,
                            kPx2, kPy2, kWinX, kWinY, 0x8Cu, 0x90u, kNext, kBackTex}) {
        put(view, offset, 0);
    }
    put(view, kColor, int32_t(kWhite));
    put(view, kFontColor, int32_t(kWhite));
    put(view, kFxOpen, 1);
    put(view, kFxClose, 1);
    put(view, kIsOpen, 1);
    for (uint32_t offset : {kIsClosed, kContinueOpen, kContinueClose, 0xC0u, 0xC4u, 0xC8u, kTimeOpen, kTimeClose,
                            kTimeDialog, 0x08u, kChildCount, kChildLast, kChildFirst, kTextData, kTextNext}) {
        put(view, offset, 0);
    }
    put(view, kSpeedOpen, 0x3B449BA6);
    put(view, kSpeedClose, 0x3B449BA6);
}

void ScriptScreen::init_view(uint32_t view, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t type) {
    put(view, kViewId, type);
    put(view, kPx1, 0);
    put(view, kPy1, 0);
    put(view, kPx2, 0x1FFF);
    put(view, kPy2, 0x1FFF);
    if (type == 0) {
        put(view, kVPosX, 0);
        put(view, kVPosY, 0);
        put(view, kVSizeX, x2 - x1 + 1);
        put(view, kVSizeY, y2 - y1 + 1);
        put(view, kPPosX, 0);
        put(view, kPPosY, 0);
        put(view, kPSizeX, width_);
        put(view, kPSizeY, height_);
    } else {
        const int32_t owner = get(view, kOwner);
        if (!owner) put(view, kOwner, int32_t(screen_));
        put(view, kVPosX, x1);
        put(view, kVPosY, y1);
        calc_pixel_pos(view);
        recalc_children(view);
        put(view, kVSizeX, std::max(1, x2 - x1 + 1));
        put(view, kVSizeY, std::max(1, y2 - y1 + 1));
        pixel_size(view);
        if (!owner) put(view, kOwner, 0);
    }
    put(view, kFont, int32_t(font_at(0)));
    put(view, kFlags, get(view, kFlags) | 0x200);
}

bool ScriptScreen::has_child(uint32_t parent, uint32_t child) const {
    for (uint32_t node = uint32_t(get(parent, kChildFirst)), guard = 0; node && guard < 4096;
         node = uint32_t(get(node, kNext)), ++guard) {
        if (node == child) return true;
    }
    return false;
}

void ScriptScreen::remove_child(uint32_t parent, uint32_t child) {
    uint32_t previous = 0;
    for (uint32_t node = uint32_t(get(parent, kChildFirst)), guard = 0; node && guard < 4096;
         node = uint32_t(get(node, kNext)), ++guard) {
        if (node != child) {
            previous = node;
            continue;
        }
        const int32_t next = get(node, kNext);
        if (previous) {
            put(previous, kNext, next);
        } else {
            put(parent, kChildFirst, next);
        }
        if (uint32_t(get(parent, kChildLast)) == node) put(parent, kChildLast, int32_t(previous));
        put(parent, kChildCount, std::max(0, get(parent, kChildCount) - 1));
        put(node, kNext, 0);
        put(child, kOwner, 0);
        put(child, kOnDesk, 0);
        return;
    }
    if (uint32_t(get(child, kOwner)) == parent) put(child, kOwner, 0);
}

void ScriptScreen::insert_item(uint32_t parent, uint32_t child, bool top) {
    if (!parent || !child || get(child, kOnDesk)) return;
    if (get(child, kFlags) & 0x40) top = true;
    const int32_t vsize_x = get(child, kVSizeX);
    const int32_t vsize_y = get(child, kVSizeY);
    put(child, kOnDesk, 1);
    put(child, kOwner, int32_t(parent));
    calc_pixel_pos(child);
    recalc_children(child);
    put(child, kVSizeX, std::max(1, vsize_x));
    put(child, kVSizeY, std::max(1, vsize_y));
    pixel_size(child);
    if (top) put(child, kFlags, get(child, kFlags) | 0x800);
    if (has_child(parent, child)) return;
    uint32_t after = 0;
    if (!top) {
        for (uint32_t node = uint32_t(get(parent, kChildFirst)), guard = 0; node && guard < 4096;
             node = uint32_t(get(node, kNext)), ++guard) {
            if (!(get(node, kFlags) & 0x800)) after = node;
        }
        if (after && uint32_t(get(parent, kChildLast)) == after) after = 0;
    }
    if (after) {
        put(child, kNext, get(after, kNext));
        put(after, kNext, int32_t(child));
        put(parent, kChildCount, get(parent, kChildCount) + 1);
        return;
    }
    put(child, kNext, 0);
    const uint32_t last = uint32_t(get(parent, kChildLast));
    if (last) {
        put(last, kNext, int32_t(child));
    } else {
        put(parent, kChildFirst, int32_t(child));
    }
    put(parent, kChildLast, int32_t(child));
    put(parent, kChildCount, get(parent, kChildCount) + 1);
}

void ScriptScreen::delete_texts(uint32_t view) {
    put(view, kTextData, 0);
    uint32_t node = uint32_t(get(view, kTextNext));
    for (int guard = 0; node && guard < 4096; ++guard) {
        const uint32_t next = uint32_t(get(node, 4));
        const uint32_t text = uint32_t(get(node, 0));
        if (text) memory_.free(text);
        memory_.free(node);
        node = next;
    }
    put(view, kTextNext, 0);
}

void ScriptScreen::open(uint32_t view) {
    if (get_float(view, kTimeOpen) > 0.0f || get_float(view, kTimeClose) > 0.0f) return;
    put(view, kPx1, 50);
    put(view, kPy1, 50);
    put(view, kTimeOpen, 0);
    put(view, kTimeClose, 0);
    put(view, kIsOpen, 0);
    put(view, kIsClosed, 0);
    put(view, kContinueOpen, 1);
    put(view, kContinueClose, 0);
    put(view, kPx2, 0x1FCE);
    put(view, kPy2, 0x1FCE);
    if (!(get(view, kIntFlags) & 1)) put(view, kIntFlags, get(view, kIntFlags) | 1);
    delete_texts(view);
    put(view, kWinX, get(view, kPx1));
    put(view, kWinY, get(view, kPy1));
    insert_item(screen_, view, false);
}

void ScriptScreen::close(uint32_t view) {
    if (get_float(view, kTimeClose) > 0.0f) return;
    put_float(view, kTimeClose, get(view, kContinueOpen) ? 1.0f - get_float(view, kTimeOpen) : 0.0f);
    put(view, kTimeOpen, 0);
    put(view, kIsOpen, 0);
    put(view, kIsClosed, 0);
    put(view, kContinueOpen, 0);
    put(view, kContinueClose, 1);
}

void ScriptScreen::top(uint32_t view) {
    for (int guard = 0; guard < 64; ++guard) {
        const uint32_t owner = uint32_t(get(view, kOwner));
        if (!owner || (get(view, kFlags) & 8) || get(view, kViewId) == 1) return;
        remove_child(owner, view);
        insert_item(owner, view, false);
        view = owner;
    }
}

void ScriptScreen::apply_open_close(uint32_t view, float dt_ms) {
    if (get_float(view, kTimeDialog) > 0.0f) {
        const float left = get_float(view, kTimeDialog) - dt_ms;
        put_float(view, kTimeDialog, left);
        if (left <= 0.0f) {
            put(view, kTimeDialog, 0);
            close(view);
        }
    }
    if (get(view, kContinueOpen)) {
        if (get_float(view, kTimeOpen) < 1.0f) {
            put_float(view, kTimeOpen, 2.0f);
        } else {
            put(view, kTimeOpen, 0);
            put(view, kContinueOpen, 0);
            put(view, kIsOpen, 1);
            put(view, kIsClosed, 0);
        }
    } else if (get(view, kContinueClose)) {
        if (get_float(view, kTimeClose) < 1.0f) {
            put_float(view, kTimeClose, 2.0f);
        } else {
            put(view, kTimeClose, 0);
            put(view, kContinueClose, 0);
            put(view, kIsOpen, 0);
            put(view, kIsClosed, 1);
            if (has_child(screen_, view)) {
                remove_child(screen_, view);
            } else if (uint32_t(get(view, kOwner)) == screen_) {
                put(view, kOwner, 0);
            }
        }
    }
}

void ScriptScreen::check_timed_text(uint32_t view, float dt_ms) {
    uint32_t previous = 0;
    uint32_t node = uint32_t(get(view, kTextNext));
    for (int guard = 0; node && guard < 4096; ++guard) {
        const uint32_t next = uint32_t(get(node, 4));
        const uint32_t text = uint32_t(get(node, 0));
        if (text && get(text, kTextTimed)) {
            const float left = get_float(text, kTextTimer) - dt_ms;
            put_float(text, kTextTimer, left);
            if (left <= 0.0f) {
                if (previous) {
                    put(previous, 4, int32_t(next));
                } else {
                    put(view, kTextNext, int32_t(next));
                }
                memory_.free(node);
                memory_.free(text);
                node = next;
                continue;
            }
        }
        previous = node;
        node = next;
    }
}

void ScriptScreen::collect(uint32_t view, float dt_ms) {
    if (view != screen_ && get(view, kViewId) != 1) {
        apply_open_close(view, dt_ms);
        const int32_t x = get(view, kPPosX);
        const int32_t y = get(view, kPPosY);
        const int32_t w = get(view, kPSizeX);
        const int32_t h = get(view, kPSizeY);
        const bool visible = x <= width_ - 1 && y <= height_ - 1 && x + w - 1 >= 0 && y + h - 1 >= 0;
        if (visible) {
            ScriptViewDraw item;
            item.address = view;
            item.x = x;
            item.y = y;
            item.width = w;
            item.height = h;
            uint32_t color = uint32_t(get(view, kColor));
            color = (color & 0x00FFFFFFu) | (uint32_t(get(view, kAlpha) & 0xFF) << 24);
            put(view, kColor, int32_t(color));
            item.color = color;
            item.alpha_func = get(view, kAlphaFunc);
            if (const uint32_t texture = uint32_t(get(view, kBackTex))) item.texture = texture_name(texture);
            check_timed_text(view, dt_ms);
            if (get(view, kIsOpen)) {
                for (uint32_t node = uint32_t(get(view, kTextNext)), guard = 0; node && guard < 4096;
                     node = uint32_t(get(node, 4)), ++guard) {
                    const uint32_t text = uint32_t(get(node, 0));
                    if (!text) continue;
                    uint32_t font = uint32_t(get(text, kTextFont));
                    if (!font) font = font_at(0);
                    put(view, kFont, int32_t(font));
                    if (get(text, kTextColored)) put(view, kFontColor, get(text, kTextColor));
                    ScriptText line;
                    line.x = nax(view, get(text, kTextPosX)) + x;
                    line.y = nay(view, get(text, kTextPosY)) + y;
                    line.text = memory_.read_string(text + kTextText);
                    line.font = font_name(font);
                    line.color = uint32_t(get(view, kFontColor));
                    if (!line.text.empty()) item.texts.push_back(std::move(line));
                }
            }
            if (!item.texture.empty() || !item.texts.empty()) draw_.push_back(std::move(item));
        }
    }
    for (uint32_t child = uint32_t(get(view, kChildFirst)), guard = 0; child && guard < 4096; ++guard) {
        const uint32_t next = uint32_t(get(child, kNext));
        collect(child, dt_ms);
        child = next;
    }
}

void ScriptScreen::render_item(uint32_t item, uint32_t view) {
    if (!item || !view) return;
    DaedalusInstance* instance = memory_.view(item);
    if (!instance) return;
    ScriptViewDraw draw;
    draw.address = view;
    draw.x = get(view, kPPosX);
    draw.y = get(view, kPPosY);
    draw.width = get(view, kPSizeX);
    draw.height = get(view, kPSizeY);
    draw.item = int32_t(instance->symbol);
    draw.item_visual = vm_.get_string(*instance, "C_ITEM.VISUAL");
    draw.item_rot_x = vm_.get_int(*instance, "C_ITEM.INV_ROTX");
    draw.item_rot_y = vm_.get_int(*instance, "C_ITEM.INV_ROTY");
    draw.item_rot_z = vm_.get_int(*instance, "C_ITEM.INV_ROTZ");
    draw.item_zbias = vm_.get_int(*instance, "C_ITEM.INV_ZBIAS");
    if (!draw.item_visual.empty()) draw_.push_back(std::move(draw));
}

void ScriptScreen::update(float dt_ms) {
    draw_.clear();
    if (!screen_) return;
    frame_dt_ = dt_ms;
    if (render_hook_ >= 0) {
        const size_t stack = vm_.stack_size();
        rendering_ = true;
        vm_.call(uint32_t(render_hook_));
        rendering_ = false;
        vm_.truncate_stack(stack);
        vm_.clear_error();
    }
    collect(screen_, dt_ms);
    if (sprite_hook_ >= 0) {
        const size_t stack = vm_.stack_size();
        sprites_ = true;
        vm_.call(uint32_t(sprite_hook_));
        sprites_ = false;
        vm_.truncate_stack(stack);
        vm_.clear_error();
    }
}

void ScriptScreen::set_size(int32_t width, int32_t height) {
    width = std::max(1, width);
    height = std::max(1, height);
    if (width == width_ && height == height_) return;
    width_ = width;
    height_ = height;
    if (!screen_) return;
    put(screen_, kPSizeX, width_);
    put(screen_, kPSizeY, height_);
    recalc_children(screen_);
    layout_status_bars();
}

int32_t ScriptScreen::load_font(const std::string& name) {
    const std::string key = upper(name);
    for (size_t i = 0; i < fonts_.size(); ++i) {
        if (upper(memory_.read_string(fonts_[i])) == key) return int32_t(i);
    }
    const uint32_t font = memory_.alloc(kFontSize);
    if (!font) return -1;
    memory_.write_string(font, key);
    Font source;
    std::string file = key;
    if (const size_t dot = file.rfind('.'); dot != std::string::npos) file.resize(dot);
    if (vfs_ && gp::load_font(*vfs_, file, source)) {
        put(font, kFontHeight, int32_t(source.height));
        for (uint32_t c = 0; c < 256; ++c) memory_.write_byte(font + kFontWidths + c, uint8_t(source.advance(uint8_t(c))));
    }
    fonts_.push_back(font);
    return int32_t(fonts_.size() - 1);
}

uint32_t ScriptScreen::font_at(int32_t index) const {
    return index >= 0 && size_t(index) < fonts_.size() ? fonts_[size_t(index)] : 0;
}

int32_t ScriptScreen::font_width(uint32_t font, const std::string& text) const {
    if (!font) return 0;
    int32_t width = 0;
    for (char c : text) {
        if (!c) break;
        width += 1 + memory_.read_byte(font + kFontWidths + uint8_t(c));
    }
    return width;
}

std::string ScriptScreen::font_name(uint32_t font) const { return font ? memory_.read_string(font) : std::string(); }

uint32_t ScriptScreen::load_texture(const std::string& name) {
    const std::string key = upper(name);
    if (key.empty()) return 0;
    const auto found = textures_.find(key);
    if (found != textures_.end() && upper(memory_.read_string(found->second)) == key) return found->second;
    const uint32_t texture = memory_.alloc(64);
    if (!texture) return 0;
    memory_.write_string(texture, key);
    textures_[key] = texture;
    return texture;
}

std::string ScriptScreen::texture_name(uint32_t texture) const {
    return texture ? memory_.read_string(texture) : std::string();
}

uint32_t ScriptScreen::make_status_bar(int32_t x, int32_t y, int32_t width, int32_t height) {
    const int32_t symbol = vm_.script().index_of("OCVIEWSTATUSBAR");
    const uint32_t size = std::max<uint32_t>(352, symbol >= 0 ? vm_.class_size(uint32_t(symbol)) : 0);
    const uint32_t bar = memory_.alloc(size);
    if (!bar) return 0;
    init_view(bar);
    init_view(bar, x, y, x + width - 1, y + height - 1, 2);
    const int32_t range_offset = symbol >= 0 ? int32_t(vm_.script().symbols[size_t(vm_.script().index_of("OCVIEWSTATUSBAR.RANGE_BAR"))].vary) : 284;
    const int32_t value_offset = symbol >= 0 ? int32_t(vm_.script().symbols[size_t(vm_.script().index_of("OCVIEWSTATUSBAR.VALUE_BAR"))].vary) : 288;
    for (int32_t offset : {range_offset, value_offset}) {
        const uint32_t part = memory_.alloc(kViewSize);
        init_view(part);
        init_view(part, 0, 0, kVirtual - 1, kVirtual - 1, 2);
        put(part, kOwner, int32_t(bar));
        calc_pixel_pos(part);
        pixel_size(part);
        put(bar, uint32_t(offset), int32_t(part));
    }
    return bar;
}

void ScriptScreen::layout_status_bars() {
    const int32_t w = int32_t(std::lround(180.0 * kVirtual / double(width_)));
    const int32_t h = int32_t(std::lround(20.0 * kVirtual / double(height_)));
    const struct {
        uint32_t bar;
        int32_t x;
        int32_t y;
    } bars[] = {{hp_bar_, 100, kVirtual - 100 - h},
                {mana_bar_, kVirtual - 100 - w, kVirtual - 100 - h},
                {swim_bar_, (kVirtual - w) / 2, kVirtual - 100 - h},
                {focus_bar_, (kVirtual - w) / 2, 420}};
    for (const auto& item : bars) {
        if (!item.bar) continue;
        if (get(item.bar, kVPosX) < kVirtual && get(item.bar, kVPosY) < kVirtual) {
            put(item.bar, kVPosX, item.x);
            if (item.bar != focus_bar_ || get(item.bar, kVPosY) == 0) put(item.bar, kVPosY, item.y);
        }
        put(item.bar, kVSizeX, w);
        put(item.bar, kVSizeY, h);
        put(item.bar, kOwner, int32_t(screen_));
        calc_pixel_pos(item.bar);
        pixel_size(item.bar);
        recalc_children(item.bar);
        put(item.bar, kOwner, 0);
    }
}

ScriptStatusBar ScriptScreen::status_bar(uint32_t bar) const {
    ScriptStatusBar state;
    if (!bar) return state;
    state.hidden = get(bar, kVPosX) >= kVirtual || get(bar, kVPosY) >= kVirtual;
    state.alpha = std::clamp(get(bar, kAlpha), 0, 255);
    return state;
}

void ScriptScreen::bind_globals() {
    const int32_t game = vm_.script().index_of("MEM_GAME");
    if (game >= 0 && game_) vm_.set_instance_of(uint32_t(game), memory_.view(game_));
    const int32_t information = vm_.script().index_of("MEM_INFORMATIONMAN");
    if (information >= 0 && information_) vm_.set_instance_of(uint32_t(information), memory_.view(information_));
    const int32_t world = vm_.script().index_of("MEM_WORLD");
    if (world >= 0 && world_) vm_.set_instance_of(uint32_t(world), memory_.view(world_));
}

void ScriptScreen::write_choice_list(DaedalusInstance* info, const ScriptDialogueState& state) {
    const int32_t info_class = vm_.script().index_of("OCINFO");
    if (!info || info_class < 0) return;
    const size_t count = state.lines.size();
    while (info_choices_.size() < count * 2) {
        info_choices_.push_back(memory_.alloc(kInfoChoiceSize));
        info_choices_.push_back(memory_.alloc(8));
    }
    uint32_t first = 0;
    uint32_t previous = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint32_t choice = info_choices_[i * 2];
        const uint32_t node = info_choices_[i * 2 + 1];
        memory_.write_string(choice, state.lines[i]);
        put(choice, 20, i < state.functions.size() ? state.functions[i] : 0);
        put(node, 0, int32_t(choice));
        put(node, 4, 0);
        if (previous) put(previous, 4, int32_t(node));
        else first = node;
        previous = node;
    }
    *vm_.foreign_word(*info, info_class, kInfoChoiceList) = int32_t(first);
}

void ScriptScreen::set_dialogue(const ScriptDialogueState& state) {
    if (!information_ || !choice_view_) return;
    dialogue_infos_ = state.infos;
    const size_t count = state.active ? state.lines.size() : 0;
    while (choice_texts_.size() < count) choice_texts_.push_back(memory_.alloc(kChoiceTextSize));
    uint32_t lines = uint32_t(get(choice_view_, kChoiceLines));
    if (get(choice_view_, kChoiceLinesAlloc) < int32_t(count)) {
        if (lines) memory_.free(lines);
        lines = memory_.alloc(uint32_t(std::max<size_t>(count, 8) * 4));
        put(choice_view_, kChoiceLines, int32_t(lines));
        put(choice_view_, kChoiceLinesAlloc, int32_t(std::max<size_t>(count, 8)));
    }
    const bool changed = count != dialogue_raw_.size() || !std::equal(dialogue_raw_.begin(), dialogue_raw_.end(), state.lines.begin());
    for (size_t i = 0; i < count; ++i) {
        if (changed) memory_.write_string(choice_texts_[i] + kChoiceTextText, state.lines[i]);
        put(lines, uint32_t(i * 4), int32_t(choice_texts_[i]));
    }
    if (changed) dialogue_raw_.assign(state.lines.begin(), state.lines.begin() + std::ptrdiff_t(count));
    put(choice_view_, kChoiceLinesCount, int32_t(count));
    put(choice_view_, kChoiceActivated, state.active ? 1 : 0);
    put(choice_view_, kChoiceSelected, state.active ? state.selected : -1);
    put(choice_view_, kChoiceCount, int32_t(count));
    put(information_, kInfoNpc, state.npc ? int32_t(memory_.address_of(state.npc)) : 0);
    put(information_, kInfoPlayer, state.player ? int32_t(memory_.address_of(state.player)) : 0);
    put(information_, kInfoInfo, state.active && state.info ? int32_t(memory_.address_of(state.info)) : 0);
    put(information_, kInfoMode, state.active ? state.mode : 0);
    if (state.active && state.mode == 2) write_choice_list(state.info, state);
    if ((state.active || dialogue_was_active_) && libraries_.has_engine_hooks(kInformationUpdate)) {
        libraries_.run_engine_hooks(vm_, kInformationUpdate);
    }
    dialogue_was_active_ = state.active;
}

std::string ScriptScreen::dialogue_text(size_t index, const std::string& raw) const {
    if (index >= dialogue_raw_.size() || dialogue_raw_[index] != raw) return raw;
    return dialogue_line(index);
}

bool ScriptScreen::dialogue_key(int32_t key) {
    if (!information_ || !libraries_.has_engine_hooks(kChoiceHandleEvent)) return false;
    if (!event_stack_) event_stack_ = memory_.alloc(16);
    memory_.write_int(event_stack_ + 4, key);
    vm_.set_global_int("ESP", int32_t(event_stack_));
    vm_.set_global_int("EDI", key);
    libraries_.run_engine_hooks(vm_, kChoiceHandleEvent);
    return vm_.global_int("EDI") == 0 || memory_.read_int(event_stack_ + 4) == 0;
}

void ScriptScreen::dialogue_type(const std::string& text) {
    for (const char c : text) {
        int32_t code = 0;
        bool shift = false;
        if (!us_scan_code(c, code, shift)) continue;
        if (shift) {
            libraries_.set_key(kKeyLeftShift, true);
            dialogue_key(kKeyLeftShift);
        }
        dialogue_key(code);
        if (shift) libraries_.set_key(kKeyLeftShift, false);
    }
}

bool ScriptScreen::dialogue_return() {
    return dialogue_key(kKeyReturn);
}

std::string ScriptScreen::dialogue_line(size_t index) const {
    if (index >= choice_texts_.size() || int32_t(index) >= get(choice_view_, kChoiceLinesCount)) return std::string();
    return memory_.read_string(choice_texts_[index] + kChoiceTextText);
}

void ScriptScreen::reset_world_npcs() {
    npc_nodes_.clear();
    npc_addresses_.clear();
    if (!npc_list_) return;
    uint32_t node = uint32_t(get(npc_list_, 8));
    while (node && npc_nodes_.size() < 65536) {
        npc_nodes_.push_back(node);
        node = uint32_t(get(node, 8));
    }
}

void ScriptScreen::set_world_npcs(const std::vector<DaedalusInstance*>& npcs) {
    if (!npc_list_) return;
    std::vector<uint32_t> addresses;
    addresses.reserve(npcs.size());
    for (DaedalusInstance* npc : npcs) {
        if (const uint32_t address = memory_.address_of(npc)) addresses.push_back(address);
    }
    if (addresses == npc_addresses_) return;
    while (npc_nodes_.size() < addresses.size()) npc_nodes_.push_back(memory_.alloc(12));
    uint32_t previous = npc_list_;
    for (size_t i = 0; i < addresses.size(); ++i) {
        const uint32_t node = npc_nodes_[i];
        put(node, 0, 0);
        put(node, 4, int32_t(addresses[i]));
        put(previous, 8, int32_t(node));
        previous = node;
    }
    put(previous, 8, 0);
    npc_addresses_ = std::move(addresses);
}

void ScriptScreen::install() {
    const DaedalusScript& script = vm_.script();
    auto member = [&](const char* name, uint32_t fallback) {
        const int32_t symbol = script.index_of(name);
        return symbol >= 0 ? script.symbols[size_t(symbol)].vary : fallback;
    };
    screen_ = memory_.alloc(kViewSize);
    init_view(screen_);
    init_view(screen_, 0, 0, kVirtual - 1, kVirtual - 1, 0);
    font_manager_ = memory_.alloc(16);
    memory_.set_engine_word(kFontManagerAddress, int32_t(font_manager_));
    const int32_t game_class = script.index_of("OCGAME");
    game_ = memory_.alloc(std::max<uint32_t>(396, game_class >= 0 ? vm_.class_size(uint32_t(game_class)) : 0));
    memory_.set_engine_word(kGamePointerAddress, int32_t(game_));
    put(game_, member("OCGAME._ZCSESSION_VIEWPORT", 24), int32_t(screen_));
    const int32_t world_class = script.index_of("OWORLD");
    if (world_class >= 0 && script.index_of("OWORLD.VOBLIST_NPCS") >= 0) {
        world_ = memory_.alloc(std::max<uint32_t>(4, vm_.class_size(uint32_t(world_class))));
        put(game_, member("OCGAME._ZCSESSION_WORLD", 8), int32_t(world_));
        npc_list_ = memory_.alloc(12);
        put(world_, member("OWORLD.VOBLIST_NPCS", 0), int32_t(npc_list_));
    }
    const uint32_t print_view = memory_.alloc(kViewSize);
    init_view(print_view);
    init_view(print_view, 0, 0, kVirtual - 1, kVirtual - 1, 2);
    put(print_view, kFxOpen, 0);
    put(print_view, kFxClose, 0);
    insert_item(screen_, print_view, false);
    put(print_view, kIsOpen, 1);
    put(game_, member("OCGAME.ARRAY_VIEW", 48), int32_t(print_view));
    hp_bar_ = make_status_bar(0, 0, 1, 1);
    mana_bar_ = make_status_bar(0, 0, 1, 1);
    swim_bar_ = make_status_bar(0, 0, 1, 1);
    focus_bar_ = make_status_bar(0, 0, 1, 1);
    layout_status_bars();
    put(game_, member("OCGAME.HPBAR", 140), int32_t(hp_bar_));
    put(game_, member("OCGAME.SWIMBAR", 144), int32_t(swim_bar_));
    put(game_, member("OCGAME.MANABAR", 148), int32_t(mana_bar_));
    put(game_, member("OCGAME.FOCUSBAR", 152), int32_t(focus_bar_));
    const int32_t information_class = script.index_of("OCINFORMATIONMANAGER");
    const int32_t choice_class = script.index_of("ZCVIEWDIALOGCHOICE");
    if (information_class >= 0 && choice_class >= 0) {
        information_ = memory_.alloc(std::max<uint32_t>(88, vm_.class_size(uint32_t(information_class))));
        choice_view_ = memory_.alloc(std::max<uint32_t>(280, vm_.class_size(uint32_t(choice_class))));
        put(information_, member("OCINFORMATIONMANAGER.DLGCHOICE", kInfoChoiceView), int32_t(choice_view_));
        put(game_, member("OCGAME.INFOMAN", 292), int32_t(memory_.alloc(20)));
    }
    bind_globals();
    vm_.override_function("MEM_INITGLOBALINST", [this](DaedalusVm&) { bind_globals(); });

    auto native = [this](uint32_t address, NativeFunction function) {
        libraries_.register_native(address_name(address), std::move(function));
    };
    native(0x7A5700, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (!view) return 0;
        init_view(view);
        auto arg = [&](size_t k) { return k < call.ints.size() ? call.ints[k] : 0; };
        init_view(view, arg(0), arg(1), arg(2), arg(3), arg(4));
        return int32_t(view);
    });
    native(0x7A57C0, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (const uint32_t owner = uint32_t(get(view, kOwner))) remove_child(owner, view);
        put(view, kFont, 0);
        put(view, kOwner, 0);
        put(view, kNext, 0);
        put(view, kBackTex, 0);
        delete_texts(view);
        return 0;
    });
    native(0x7A6C00, [this](const NativeCall& call) {
        open(uint32_t(call.self));
        return 0;
    });
    native(0x7A6E30, [this](const NativeCall& call) {
        close(uint32_t(call.self));
        return 0;
    });
    native(0x7A6130, [this](const NativeCall& call) {
        put(uint32_t(call.self), kBackTex, int32_t(load_texture(call.strings.empty() ? std::string() : call.strings[0])));
        return 0;
    });
    native(0x7A77A0, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (call.ints.size() < 2) return 0;
        put(view, kVSizeX, std::max(1, call.ints[0]));
        put(view, kVSizeY, std::max(1, call.ints[1]));
        pixel_size(view);
        return 0;
    });
    native(0x7A76E0, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (call.ints.size() < 2) return 0;
        put(view, kVPosX, get(view, kVPosX) + call.ints[0]);
        put(view, kVPosY, get(view, kVPosY) + call.ints[1]);
        calc_pixel_pos(view);
        recalc_children(view);
        return 0;
    });
    native(0x7A75B0, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (call.ints.size() < 2) return 0;
        put(view, kVPosX, call.ints[0]);
        put(view, kVPosY, call.ints[1]);
        calc_pixel_pos(view);
        recalc_children(view);
        return 0;
    });
    native(0x7A6790, [this](const NativeCall& call) {
        top(uint32_t(call.self));
        return 0;
    });
    native(0x7AC210, [this](const NativeCall& call) {
        const uint32_t view = uint32_t(call.self);
        if (rendering_ && view && view != screen_) collect(view, frame_dt_);
        return 0;
    });
    native(0x713AC0, [this](const NativeCall& call) {
        if (rendering_ && call.ints.size() >= 2) render_item(uint32_t(call.self), uint32_t(call.ints[1]));
        return 0;
    });
    render_hook_ = script.index_of("_RENDER_HOOK");
    native(0x7ABAD0, [this](const NativeCall& call) {
        if (!call.ints.empty()) insert_item(uint32_t(call.self), uint32_t(call.ints[0]), call.ints.size() > 1 && call.ints[1]);
        return 0;
    });
    native(0x7ABD10, [this](const NativeCall& call) {
        if (!call.ints.empty()) remove_child(uint32_t(call.self), uint32_t(call.ints[0]));
        return 0;
    });
    native(0x7A6070, [this](const NativeCall& call) {
        if (!call.ints.empty()) put(uint32_t(call.self), kAlphaFunc, memory_.read_int(uint32_t(call.ints[0])));
        return 0;
    });
    native(0x7A6060, [this](const NativeCall& call) {
        if (!call.ints.empty()) put(uint32_t(call.self), kAlpha, call.ints[0]);
        return 0;
    });
    native(0x7A9910, [this](const NativeCall& call) {
        if (!call.ints.empty()) put(uint32_t(call.self), kFontColor, memory_.read_int(uint32_t(call.ints[0])));
        return 0;
    });
    native(0x7882D0, [this](const NativeCall& call) {
        if (fonts_.empty()) load_font(kDefaultFont);
        return load_font(call.strings.empty() ? std::string() : call.strings[0]);
    });
    native(0x7884B0, [this](const NativeCall& call) {
        if (fonts_.empty()) load_font(kDefaultFont);
        return int32_t(font_at(call.ints.empty() ? 0 : call.ints[0]));
    });
    native(0x7894F0, [this](const NativeCall& call) {
        return font_width(uint32_t(call.self), call.strings.empty() ? std::string() : call.strings[0]);
    });
    native(0x7894E0, [this](const NativeCall& call) { return get(uint32_t(call.self), kFontHeight); });
    native(0x7894A0, [](const NativeCall& call) { return call.self; });
    native(0x5F36A0, [this](const NativeCall& call) {
        return int32_t(load_texture(call.strings.empty() ? std::string() : call.strings[0]));
    });
    native(0x644EF0, [](const NativeCall&) { return 0; });
    native(0x652610, [this](const NativeCall& call) {
        if (!call.ints.empty()) blend_func_ = memory_.read_int(uint32_t(call.ints[0]));
        return 0;
    });
    native(0x64AC30, [this](const NativeCall& call) {
        if (!sprites_ || call.ints.size() < 3 || call.ints[2] < 4) return 0;
        const uint32_t vertices = uint32_t(call.ints[1]);
        ScriptViewDraw draw;
        draw.address = vertices;
        draw.quad = true;
        draw.alpha_func = blend_func_;
        if (const uint32_t texture = uint32_t(call.ints[0])) draw.texture = texture_name(texture);
        for (uint32_t k = 0; k < 4; ++k) {
            const uint32_t vertex = vertices + k * kSimpleVertexSize;
            draw.quad_x[k] = get_float(vertex, 0);
            draw.quad_y[k] = get_float(vertex, 4);
            draw.quad_u[k] = get_float(vertex, 12);
            draw.quad_v[k] = get_float(vertex, 16);
        }
        draw.color = uint32_t(get(vertices, 20));
        const auto [min_x, max_x] = std::minmax_element(draw.quad_x.begin(), draw.quad_x.end());
        const auto [min_y, max_y] = std::minmax_element(draw.quad_y.begin(), draw.quad_y.end());
        draw.x = int32_t(std::floor(*min_x));
        draw.y = int32_t(std::floor(*min_y));
        draw.width = int32_t(std::ceil(*max_x - *min_x));
        draw.height = int32_t(std::ceil(*max_y - *min_y));
        if (!draw.texture.empty()) draw_.push_back(std::move(draw));
        return 0;
    });
    native(0x702F30, [this](const NativeCall& call) {
        const int32_t index = call.ints.size() >= 3 ? call.ints[2] : -1;
        if (index < 0 || size_t(index) >= dialogue_infos_.size() || !dialogue_infos_[size_t(index)]) return 0;
        return int32_t(memory_.address_of(dialogue_infos_[size_t(index)]));
    });
    sprite_hook_ = script.index_of("_SPRITE_DORENDER");
}

}
