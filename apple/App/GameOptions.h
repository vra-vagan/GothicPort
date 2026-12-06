#import <Foundation/Foundation.h>

#include "gp/graphics.h"

#include <string>

NSString* _Nullable game_option(NSString* _Nullable gameDirectory, const std::string& section, const std::string& key);
void set_game_option(NSString* _Nullable gameDirectory, const std::string& section, const std::string& key,
                     NSString* _Nonnull value);
NSString* _Nonnull game_option_number(float value);

extern NSString* const _Nonnull kGraphicsOffKey;
extern NSString* const _Nonnull kViewDistanceKey;
gp::GraphicsSettings app_graphics_settings();
