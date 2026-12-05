#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gp {

class DaedalusVm;
class IkarusMemory;
class ScriptScreen;
class Vfs;
struct DaedalusInstance;

struct ScriptWorld {
    std::function<int32_t(const std::string& name)> find_vob;
    std::function<int32_t(int32_t vob)> mover_state;
    std::function<bool(int32_t vob, std::array<float, 12>& trafo)> transform;
    std::function<std::string(int32_t vob)> class_name;
};

struct NativeCall {
    std::vector<int32_t> ints;
    std::vector<std::string> strings;
    int32_t self = 0;
};

using NativeFunction = std::function<int32_t(const NativeCall& call)>;

struct KmMusicCommand {
    uint32_t serial = 0;
    bool override = false;
    int32_t track = 0;
};

struct LegoFrameFunction {
    uint32_t function = 0;
    int32_t delay = 0;
    int32_t cycles = -1;
    int32_t next = 0;
    int32_t data = 0;
    bool has_data = false;
    bool game_time = false;
    bool removed = false;
};

class ScriptLibraries {
public:
    using Globals = std::vector<std::pair<std::string, std::vector<int32_t>>>;

    ScriptLibraries();
    ~ScriptLibraries();
    void install(DaedalusVm& vm);
    IkarusMemory* memory() { return memory_.get(); }
    const IkarusMemory* memory() const { return memory_.get(); }
    ScriptScreen* screen() { return screen_.get(); }
    const ScriptScreen* screen() const { return screen_.get(); }
    void set_vfs(std::shared_ptr<const Vfs> vfs);
    void set_game_dir(std::string game_dir) { game_dir_ = std::move(game_dir); }
    void set_key(int32_t code, bool down);
    bool has_engine_hooks(uint32_t address) const;
    void run_engine_hooks(DaedalusVm& vm, uint32_t address);
    bool lego() const { return lego_; }
    bool ikarus() const { return ikarus_; }
    void set_world(ScriptWorld world) { world_ = std::move(world); }
    void set_npcs(std::function<void(std::vector<DaedalusInstance*>& npcs)> npcs) { npcs_ = std::move(npcs); }
    void update(DaedalusVm& vm, float dt, bool paused);
    void capture(const DaedalusVm& vm, Globals& globals) const;
    void restore(const DaedalusVm& vm, const Globals& globals);
    const std::vector<LegoFrameFunction>& frame_functions() const { return frames_; }
    size_t frame_calls() const { return frame_calls_; }
    bool kmlib() const { return kmlib_; }
    bool kmlib_menu() const { return km_menu_; }
    const std::string& kmlib_version_name() const { return km_version_name_; }
    int32_t kmlib_save_version() const { return km_save_version_; }
    bool ai_function(DaedalusVm& vm, const std::string& animation);
    size_t ai_function_calls() const { return ai_function_calls_; }
    void register_native(const std::string& name, NativeFunction function);
    const KmMusicCommand& km_music() const { return km_music_; }
    void set_music_host(std::function<void(const KmMusicCommand& command)> host);
    const std::unordered_map<std::string, size_t>& native_calls() const { return native_calls_; }

private:
    void apply(uint32_t function, int32_t delay, int32_t cycles, bool has_data, int32_t data, bool game_time);
    bool active(uint32_t function, bool match_data, int32_t data) const;
    void remove(uint32_t function, bool all, bool match_data, int32_t data);
    int32_t timer(bool game_time) const;
    void compact();
    void install_calls(DaedalusVm& vm);
    std::string unescape(const DaedalusVm& vm, const std::string& text) const;
    void install_kmlib();
    void install_strings(DaedalusVm& vm);
    void install_string_builder(DaedalusVm& vm);
    std::string escape(const DaedalusVm& vm, const std::string& text) const;
    int32_t proc_address(const std::string& name);
    void dispatch(int32_t address, int32_t self);
    DaedalusInstance* vob_instance(DaedalusVm& vm, int32_t vob);
    void refresh(DaedalusVm& vm, int32_t vob, DaedalusInstance& instance);

    DaedalusVm* vm_ = nullptr;
    bool lego_ = false;
    bool ikarus_ = false;
    bool kmlib_ = false;
    bool km_menu_ = false;
    std::string km_version_name_;
    int32_t km_save_version_ = 0;
    bool ai_functions_ = false;
    size_t ai_function_calls_ = 0;
    std::vector<std::string> proc_names_;
    std::unordered_map<std::string, NativeFunction> natives_;
    std::unordered_map<std::string, size_t> native_calls_;
    std::vector<int32_t> call_ints_;
    std::vector<std::string> call_strings_;
    int32_t call_result_ = 0;
    bool call_recyclable_ = false;
    int32_t call_put_result_ = 0;
    std::unique_ptr<IkarusMemory> memory_;
    std::unique_ptr<ScriptScreen> screen_;
    KmMusicCommand km_music_;
    std::function<void(const KmMusicCommand& command)> music_host_;
    std::function<void(std::vector<DaedalusInstance*>& npcs)> npcs_;
    std::string game_dir_;
    std::unordered_map<std::string, std::string> gothic_options_;
    void install_options(DaedalusVm& vm);
    void install_hooks(DaedalusVm& vm);
    std::unordered_map<uint32_t, std::vector<int32_t>> engine_hooks_;
    bool gothic_option(const std::string& section, const std::string& key, std::string& value) const;
    std::vector<DaedalusInstance*> npc_scratch_;
    ScriptWorld world_;
    std::unordered_map<int32_t, DaedalusInstance*> vob_instances_;
    std::unordered_map<const DaedalusInstance*, int32_t> instance_vobs_;
    int32_t timer_symbol_ = -1;
    int32_t timer_gt_symbol_ = -1;
    int32_t pause_in_menu_symbol_ = -1;
    float carry_ = 0;
    float carry_gt_ = 0;
    size_t frame_calls_ = 0;
    std::vector<LegoFrameFunction> frames_;
    std::unordered_map<int32_t, std::string> builders_;
    int32_t builder_current_ = 0;
    int32_t builder_next_ = 0;
};

}
