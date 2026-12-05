#include "gp/menu_def.h"

#include "gp/mapped_file.h"
#include "gp/population.h"

#include <algorithm>

namespace gp {

namespace {

std::string unescape(std::string text) {
    size_t at = 0;
    while ((at = text.find("\\n", at)) != std::string::npos) {
        text.replace(at, 2, "\n");
        at += 1;
    }
    return text;
}

std::string upper(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    }
    return out;
}

}

const MenuItemDef* MenuDef::item(std::string_view item_name) const {
    const std::string key = upper(item_name);
    for (const MenuItemDef& entry : items) {
        if (entry.name == key) return &entry;
    }
    return nullptr;
}

bool MenuScript::load(const std::string& game_dir, std::string* error) {
    const std::string path = find_compiled_script(game_dir, "MENU.DAT");
    if (path.empty()) {
        if (error) *error = "MENU.DAT not found";
        return false;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return false;
    return load_data(file->bytes(), error);
}

bool MenuScript::load_data(std::span<const std::byte> data, std::string* error) {
    auto script = std::make_unique<DaedalusScript>();
    if (!script->load(data, error)) return false;
    if (script->index_of("C_MENU") < 0 || script->index_of("C_MENU_ITEM") < 0) {
        if (error) *error = "no C_MENU in the script";
        return false;
    }
    script_ = std::move(script);
    vm_ = std::make_unique<DaedalusVm>(*script_);
    menus_.clear();
    return true;
}

const MenuDef* MenuScript::menu(std::string_view name) {
    if (!vm_) return nullptr;
    const std::string key = upper(name);
    const auto known = menus_.find(key);
    if (known != menus_.end()) return &known->second;

    const int32_t symbol = script_->index_of(key);
    if (symbol < 0) return nullptr;
    DaedalusInstance* instance = vm_->init_instance(uint32_t(symbol));
    if (!instance) return nullptr;
    if (script_->symbols[instance->class_symbol].name != "C_MENU") return nullptr;

    MenuDef def;
    def.name = key;
    def.back_pic = vm_->get_string(*instance, "C_MENU.BACKPIC");
    def.music = vm_->get_string(*instance, "C_MENU.MUSICTHEME");
    def.x = vm_->get_int(*instance, "C_MENU.POSX");
    def.y = vm_->get_int(*instance, "C_MENU.POSY");
    def.width = vm_->get_int(*instance, "C_MENU.DIMX");
    def.height = vm_->get_int(*instance, "C_MENU.DIMY");
    def.flags = vm_->get_int(*instance, "C_MENU.FLAGS");
    if (def.width <= 0) def.width = kMenuVirtualSize;
    if (def.height <= 0) def.height = kMenuVirtualSize;

    const int32_t item_class = script_->index_of("C_MENU_ITEM");
    for (uint32_t i = 0; i < 150; ++i) {
        const std::string item_name = vm_->get_string(*instance, "C_MENU.ITEMS", i);
        if (item_name.empty()) continue;
        const int32_t item_symbol = script_->index_of(item_name);
        if (item_symbol < 0) continue;
        DaedalusInstance* item = vm_->init_instance(uint32_t(item_symbol));
        if (!item || int32_t(item->class_symbol) != item_class) continue;

        MenuItemDef entry;
        entry.name = upper(item_name);
        entry.font = vm_->get_string(*item, "C_MENU_ITEM.FONTNAME");
        entry.back_pic = vm_->get_string(*item, "C_MENU_ITEM.BACKPIC");
        for (uint32_t t = 0; t < kMenuItemTexts; ++t) {
            entry.text[t] = unescape(vm_->get_string(*item, "C_MENU_ITEM.TEXT", t));
        }
        for (uint32_t a = 0; a < kMenuItemActions; ++a) {
            entry.action[a] = vm_->get_int(*item, "C_MENU_ITEM.ONSELACTION", a);
            entry.action_target[a] = vm_->get_string(*item, "C_MENU_ITEM.ONSELACTION_S", a);
        }
        for (uint32_t e = 0; e < kMenuItemEvents; ++e) {
            entry.event_function[e] = vm_->get_int(*item, "C_MENU_ITEM.ONEVENTACTION", e);
        }
        const int32_t type = vm_->get_int(*item, "C_MENU_ITEM.TYPE");
        entry.type = type >= 0 && type <= int32_t(MenuItemType::ListBox) ? MenuItemType(type) : MenuItemType::Undefined;
        entry.flags = vm_->get_int(*item, "C_MENU_ITEM.FLAGS");
        entry.x = vm_->get_int(*item, "C_MENU_ITEM.POSX");
        entry.y = vm_->get_int(*item, "C_MENU_ITEM.POSY");
        entry.width = vm_->get_int(*item, "C_MENU_ITEM.DIMX");
        entry.height = vm_->get_int(*item, "C_MENU_ITEM.DIMY");
        entry.option = vm_->get_string(*item, "C_MENU_ITEM.ONCHGSETOPTION");
        entry.option_section = vm_->get_string(*item, "C_MENU_ITEM.ONCHGSETOPTIONSECTION");
        for (size_t u = 0; u < entry.user_float.size(); ++u) {
            entry.user_float[u] = vm_->get_float(*item, "C_MENU_ITEM.USERFLOAT", uint32_t(u));
        }
        for (size_t u = 0; u < entry.user_string.size(); ++u) {
            entry.user_string[u] = vm_->get_string(*item, "C_MENU_ITEM.USERSTRING", uint32_t(u));
        }
        if (const auto text = item_texts_.find(entry.name); text != item_texts_.end()) entry.text[0] = text->second;
        def.items.push_back(std::move(entry));
    }
    return &menus_.emplace(key, std::move(def)).first->second;
}

void MenuScript::set_item_text(std::string_view item, std::string text) {
    const std::string key = upper(item);
    for (auto& [name, def] : menus_) {
        for (MenuItemDef& entry : def.items) {
            if (entry.name == key) entry.text[0] = text;
        }
    }
    item_texts_[key] = std::move(text);
}

std::vector<std::string> MenuScript::names() {
    std::vector<std::string> out;
    if (!vm_) return out;
    const int32_t menu_class = script_->index_of("C_MENU");
    for (uint32_t i = 0; i < script_->symbols.size(); ++i) {
        if (script_->symbols[i].type != DaedalusType::Instance) continue;
        DaedalusInstance* instance = vm_->init_instance(i);
        if (!instance || int32_t(instance->class_symbol) != menu_class) continue;
        out.push_back(script_->symbols[i].name);
    }
    return out;
}

const char* menu_item_type_name(MenuItemType type) {
    switch (type) {
        case MenuItemType::Text: return "text";
        case MenuItemType::Slider: return "slider";
        case MenuItemType::Input: return "input";
        case MenuItemType::Cursor: return "cursor";
        case MenuItemType::ChoiceBox: return "choice";
        case MenuItemType::Button: return "button";
        case MenuItemType::ListBox: return "list";
        default: return "undefined";
    }
}

int32_t MenuScript::int_constant(std::string_view name, int32_t fallback) const {
    if (!script_) return fallback;
    const int32_t symbol = script_->index_of(name);
    if (symbol < 0 || script_->symbols[size_t(symbol)].words.empty()) return fallback;
    return script_->symbols[size_t(symbol)].words[0];
}

std::string MenuScript::string_constant(std::string_view name, std::string fallback) const {
    if (!script_) return fallback;
    const int32_t symbol = script_->index_of(name);
    if (symbol < 0 || script_->symbols[size_t(symbol)].strings.empty()) return fallback;
    const std::string& value = script_->symbols[size_t(symbol)].strings[0];
    return value.empty() ? fallback : value;
}

bool MenuScript::call_event(int32_t function, const std::function<void(const std::string& video)>& play_video,
                            const std::function<void(const std::string& external)>& apply) {
    if (!vm_ || function <= 0 || size_t(function) >= script_->symbols.size()) return false;
    if (script_->symbols[size_t(function)].type != DaedalusType::Function) return false;
    vm_->register_external("PLAYVIDEO", [play_video](DaedalusVm& v) {
        const std::string name = v.pop_string();
        if (play_video) play_video(name);
        v.push_int(1);
    });
    vm_->register_external("PLAYVIDEOEX", [play_video](DaedalusVm& v) {
        v.pop_int();
        v.pop_int();
        const std::string name = v.pop_string();
        if (play_video) play_video(name);
        v.push_int(1);
    });
    for (const char* name : {"APPLY_OPTIONS_PERFORMANCE", "APPLY_OPTIONS_VIDEO", "APPLY_OPTIONS_AUDIO", "APPLY_OPTIONS_GAME",
                             "APPLY_OPTIONS_CONTROLS"}) {
        const std::string external = name;
        vm_->register_external(external, [apply, external](DaedalusVm& v) {
            if (apply) apply(external);
            v.push_int(0);
        });
    }
    const size_t depth = vm_->stack_size();
    const bool ok = vm_->call(uint32_t(function));
    vm_->truncate_stack(depth);
    return ok;
}

}
