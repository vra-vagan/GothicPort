#pragma once

#include <string>
#include <unordered_map>

namespace gp {

struct CameraSetup {
    float best_range = 300;
    float min_range = 200;
    float max_range = 1000;
    float best_elevation = 30;
    float min_elevation = 0;
    float max_elevation = 90;
    float rot_offset_x = 23;
    float rot_offset_y = 0;
    float target_offset_y = 0;
    float best_azimuth = 0;
    float velo_trans = 40;
    float velo_rot = 2;
    bool collision = true;
};

using CameraModes = std::unordered_map<std::string, CameraSetup>;

bool load_camera_setup(const std::string& game_dir, const std::string& instance, CameraSetup& setup,
                       std::string* error = nullptr);
bool load_camera_modes(const std::string& game_dir, CameraModes& modes, std::string* error = nullptr);
float mobile_camera_speed(const std::string& mode);
void apply_mobile_camera_speeds(CameraModes& modes);

}
