#import "MacResolution.h"

#import "GameOptions.h"

#include <cstdlib>
#include <string>

#include "gp/sky.h"

namespace {

constexpr CGFloat kDefaultWidth = 800;
constexpr CGFloat kDefaultHeight = 600;

CGFloat resolution_value(NSString* gameDirectory, const char* key, CGFloat fallback) {
    NSString* stored = game_option(gameDirectory, "VIDEO", key);
    std::string value = stored.length ? std::string(stored.UTF8String) : std::string();
    if (value.empty() && gameDirectory) gp::gothic_ini_value(gameDirectory.UTF8String, "VIDEO", key, value);
    const CGFloat parsed = value.empty() ? 0 : CGFloat(std::strtod(value.c_str(), nullptr));
    return parsed > 0 ? parsed : fallback;
}

}

CGSize mac_game_resolution(NSString* gameDirectory) {
    return CGSizeMake(resolution_value(gameDirectory, "zVidResFullscreenX", kDefaultWidth),
                      resolution_value(gameDirectory, "zVidResFullscreenY", kDefaultHeight));
}
