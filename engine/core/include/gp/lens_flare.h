#pragma once

#include "gp/math.h"
#include "gp/texture.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gp {

enum class LensFlareType : uint8_t { Corona, Glow, Flare };
enum class LensFlareVisibility : uint8_t { Always, Mixed, GlowOnly };

struct LensFlareDef {
    std::string texture;
    LensFlareType type = LensFlareType::Glow;
    float size = 0;
    float alpha = 0;
    float range_min = 0;
    float range_max = 0;
    float pos_scale = 0;
    Vec3 color{255, 255, 255};
};

struct LensFlareFxDef {
    std::string name;
    std::vector<LensFlareDef> flares;
    LensFlareVisibility visibility = LensFlareVisibility::Always;
};

constexpr float kLensFlareMaxDistance = 10000.0f;
constexpr float kLensFlareFadePerMs = 0.005f;
constexpr float kLensFlareGlowPull = 40.0f;
constexpr float kLensFlareTraceScale = 0.98f;
constexpr float kSunFlareTraceDistance = 50000.0f;
constexpr float kLensFlareQuadHalfSize = 50.0f;
constexpr const char* kLensFlareDiscTexture = "*FLAREDISC";
constexpr uint32_t kLensFlareDiscSize = 128;

float sun_flare_alpha(float facing, float sun_alpha, float rain_weight);

bool parse_lens_flares(std::span<const std::byte> data, std::vector<LensFlareFxDef>& fx, std::string* error = nullptr);
bool read_lens_flares(const std::string& game_dir, std::vector<LensFlareFxDef>& fx, std::string* error = nullptr);
float lens_flare_alpha(const LensFlareDef& flare, float depth);
bool has_flare_rings(const LensFlareFxDef& fx);
LensFlareFxDef sun_flare_with_rings(const LensFlareFxDef& fx);
Image lens_flare_disc(uint32_t size);

}
