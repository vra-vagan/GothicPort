#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gp {

class DaedalusVm;
class IkarusMemory;
class ScriptLibraries;
class Vfs;
struct DaedalusInstance;
struct Font;

struct ScriptText {
    int32_t x = 0;
    int32_t y = 0;
    std::string text;
    std::string font;
    uint32_t color = 0xFFFFFFFFu;
};

struct ScriptViewDraw {
    uint32_t address = 0;
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
    std::string texture;
    uint32_t color = 0xFFFFFFFFu;
    int32_t alpha_func = 1;
    std::vector<ScriptText> texts;
    int32_t item = -1;
    std::string item_visual;
    int32_t item_rot_x = 0;
    int32_t item_rot_y = 0;
    int32_t item_rot_z = 0;
    int32_t item_zbias = 0;
    bool quad = false;
    std::array<float, 4> quad_x{};
    std::array<float, 4> quad_y{};
    std::array<float, 4> quad_u{};
    std::array<float, 4> quad_v{};
};

struct ScriptDialogueState {
    bool active = false;
    int32_t mode = 0;
    int32_t selected = -1;
    DaedalusInstance* npc = nullptr;
    DaedalusInstance* player = nullptr;
    DaedalusInstance* info = nullptr;
    std::vector<std::string> lines;
    std::vector<DaedalusInstance*> infos;
    std::vector<int32_t> functions;
};

struct ScriptStatusBar {
    bool hidden = false;
    int32_t alpha = 255;
};

class ScriptScreen {
public:
    ScriptScreen(DaedalusVm& vm, IkarusMemory& memory, ScriptLibraries& libraries);
    ~ScriptScreen();

    void install();
    void set_vfs(std::shared_ptr<const Vfs> vfs) { vfs_ = std::move(vfs); }
    void set_size(int32_t width, int32_t height);
    int32_t width() const { return width_; }
    int32_t height() const { return height_; }
    void update(float dt_ms);
    void set_world_npcs(const std::vector<DaedalusInstance*>& npcs);
    void reset_world_npcs();
    void set_dialogue(const ScriptDialogueState& state);
    std::string dialogue_line(size_t index) const;
    std::string dialogue_text(size_t index, const std::string& raw) const;
    bool dialogue_key(int32_t key);
    bool dialogue_return();
    void dialogue_type(const std::string& text);
    uint32_t world() const { return world_; }
    const std::vector<ScriptViewDraw>& draw_list() const { return draw_; }
    uint32_t screen() const { return screen_; }
    ScriptStatusBar health_bar() const { return status_bar(hp_bar_); }
    ScriptStatusBar mana_bar() const { return status_bar(mana_bar_); }
    ScriptStatusBar focus_bar() const { return status_bar(focus_bar_); }
    ScriptStatusBar swim_bar() const { return status_bar(swim_bar_); }
    std::string texture_name(uint32_t texture) const;
    std::string font_name(uint32_t font) const;

private:
    int32_t get(uint32_t object, uint32_t offset) const;
    void put(uint32_t object, uint32_t offset, int32_t value);
    float get_float(uint32_t object, uint32_t offset) const;
    void put_float(uint32_t object, uint32_t offset, float value);
    int32_t nax(uint32_t view, int32_t value) const;
    int32_t nay(uint32_t view, int32_t value) const;
    void calc_pixel_pos(uint32_t view);
    void recalc_children(uint32_t view);
    void pixel_size(uint32_t view);
    void init_view(uint32_t view);
    void init_view(uint32_t view, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t type);
    bool has_child(uint32_t parent, uint32_t child) const;
    void insert_item(uint32_t parent, uint32_t child, bool top);
    void remove_child(uint32_t parent, uint32_t child);
    void delete_texts(uint32_t view);
    void open(uint32_t view);
    void close(uint32_t view);
    void top(uint32_t view);
    void apply_open_close(uint32_t view, float dt_ms);
    void check_timed_text(uint32_t view, float dt_ms);
    void collect(uint32_t view, float dt_ms);
    void render_item(uint32_t item, uint32_t view);
    int32_t load_font(const std::string& name);
    uint32_t font_at(int32_t index) const;
    int32_t font_width(uint32_t font, const std::string& text) const;
    uint32_t load_texture(const std::string& name);
    uint32_t make_status_bar(int32_t x, int32_t y, int32_t width, int32_t height);
    ScriptStatusBar status_bar(uint32_t bar) const;
    void layout_status_bars();
    void bind_globals();

    DaedalusVm& vm_;
    IkarusMemory& memory_;
    ScriptLibraries& libraries_;
    std::shared_ptr<const Vfs> vfs_;
    int32_t width_ = 1280;
    int32_t height_ = 720;
    uint32_t screen_ = 0;
    uint32_t game_ = 0;
    uint32_t world_ = 0;
    uint32_t npc_list_ = 0;
    std::vector<uint32_t> npc_nodes_;
    std::vector<uint32_t> npc_addresses_;
    uint32_t font_manager_ = 0;
    uint32_t hp_bar_ = 0;
    uint32_t mana_bar_ = 0;
    uint32_t focus_bar_ = 0;
    uint32_t swim_bar_ = 0;
    std::vector<uint32_t> fonts_;
    std::unordered_map<uint32_t, std::string> font_names_;
    std::unordered_map<uint32_t, std::vector<uint8_t>> font_widths_;
    std::unordered_map<uint32_t, int32_t> font_heights_;
    std::unordered_map<std::string, uint32_t> textures_;
    std::unordered_map<uint32_t, std::string> texture_names_;
    std::vector<ScriptViewDraw> draw_;
    bool rendering_ = false;
    float frame_dt_ = 0;
    int32_t render_hook_ = -1;
    int32_t sprite_hook_ = -1;
    bool sprites_ = false;
    int32_t blend_func_ = 2;
    uint32_t information_ = 0;
    uint32_t choice_view_ = 0;
    std::vector<uint32_t> choice_texts_;
    std::vector<uint32_t> info_choices_;
    std::vector<DaedalusInstance*> dialogue_infos_;
    bool dialogue_was_active_ = false;
    std::vector<std::string> dialogue_raw_;
    uint32_t event_stack_ = 0;
    void write_choice_list(DaedalusInstance* info, const ScriptDialogueState& state);
};

}
