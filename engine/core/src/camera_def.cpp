#include "gp/camera_def.h"

#include "gp/daedalus.h"
#include "gp/mapped_file.h"
#include "gp/population.h"
#include "gp/vfs.h"

#include <memory>

namespace gp {

namespace {

void read_setup(DaedalusVm& vm, const DaedalusInstance& values, CameraSetup& setup) {
    const auto range = [&](const char* member) { return vm.get_float(values, member) * 100.0f; };
    setup.best_range = range("CCamSys.bestRange");
    setup.min_range = range("CCamSys.minRange");
    setup.max_range = range("CCamSys.maxRange");
    setup.best_elevation = vm.get_float(values, "CCamSys.bestElevation");
    setup.min_elevation = vm.get_float(values, "CCamSys.minElevation");
    setup.max_elevation = vm.get_float(values, "CCamSys.maxElevation");
    setup.rot_offset_x = vm.get_float(values, "CCamSys.rotOffsetX");
    setup.rot_offset_y = vm.get_float(values, "CCamSys.rotOffsetY");
    setup.target_offset_y = vm.get_float(values, "CCamSys.targetOffsetY");
    setup.best_azimuth = vm.get_float(values, "CCamSys.bestAzimuth");
    setup.velo_trans = vm.get_float(values, "CCamSys.veloTrans");
    setup.velo_rot = vm.get_float(values, "CCamSys.veloRot");
    setup.collision = vm.get_int(values, "CCamSys.collision") != 0;
    if (setup.best_range <= 0) setup.best_range = 300;
    if (setup.max_range < setup.best_range) setup.max_range = setup.best_range;
    if (setup.max_elevation <= setup.min_elevation) setup.max_elevation = setup.min_elevation + 90;
}

std::unique_ptr<MappedFile> open_camera_script(const std::string& game_dir, DaedalusScript& script, std::string* error) {
    const std::string path = find_compiled_script(game_dir, "CAMERA.DAT");
    if (path.empty()) {
        if (error) *error = "no CAMERA.DAT in " + game_dir;
        return nullptr;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return nullptr;
    if (!script.load(file->bytes(), error)) return nullptr;
    return file;
}

}

bool load_camera_setup(const std::string& game_dir, const std::string& instance, CameraSetup& setup,
                       std::string* error) {
    DaedalusScript script;
    auto file = open_camera_script(game_dir, script, error);
    if (!file) return false;
    const int32_t symbol = script.index_of(instance);
    if (symbol < 0) {
        if (error) *error = "no camera instance " + instance;
        return false;
    }
    DaedalusVm vm(script);
    const DaedalusInstance* values = vm.init_instance(static_cast<uint32_t>(symbol));
    if (!values) {
        if (error) *error = "cannot initialise " + instance;
        return false;
    }
    read_setup(vm, *values, setup);
    return true;
}

bool load_camera_modes(const std::string& game_dir, CameraModes& modes, std::string* error) {
    modes.clear();
    DaedalusScript script;
    auto file = open_camera_script(game_dir, script, error);
    if (!file) return false;
    const int32_t cls = script.index_of("CCamSys");
    if (cls < 0) {
        if (error) *error = "no CCamSys in CAMERA.DAT";
        return false;
    }
    DaedalusVm vm(script);
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& symbol = script.symbols[i];
        if (symbol.type != DaedalusType::Instance) continue;
        const DaedalusInstance* values = vm.init_instance(i);
        if (!values || values->class_symbol != static_cast<uint32_t>(cls)) continue;
        CameraSetup setup;
        read_setup(vm, *values, setup);
        modes[to_upper_ascii(symbol.name)] = setup;
    }
    return !modes.empty();
}

float mobile_camera_speed(const std::string& mode) {
    static const std::unordered_map<std::string, float> kSpeeds = {
        {"CAMMODCLIMB", 10},  {"CAMMODDEATH", 10},       {"CAMMODDIALOG", 10}, {"CAMMODDIVE", 10},
        {"CAMMODFALL", 10},   {"CAMMODJUMP", 10},        {"CAMMODJUMPUP", 10}, {"CAMMODRANGEDSHORT", 10},
        {"CAMMODSWIM", 10},   {"CAMMODFIRSTPERSON", 100}, {"CAMMODLOOKBACK", 100}};
    const auto found = kSpeeds.find(to_upper_ascii(mode));
    return found != kSpeeds.end() ? found->second : 5.0f;
}

void apply_mobile_camera_speeds(CameraModes& modes) {
    for (auto& [name, setup] : modes) setup.velo_trans = mobile_camera_speed(name);
}

}
