#import "GameOptions.h"

#include "gp/sky.h"

namespace {

NSString* defaults_name(const std::string& section, const std::string& key) {
    return [NSString stringWithFormat:@"opt.%s.%s", section.c_str(), key.c_str()];
}

NSString* defaults_value(const std::string& section, const std::string& key) {
    id stored = [NSUserDefaults.standardUserDefaults objectForKey:defaults_name(section, key)];
    if ([stored isKindOfClass:NSString.class]) return stored;
    if ([stored isKindOfClass:NSNumber.class]) return [stored stringValue];
    return nil;
}

#if TARGET_OS_MACCATALYST
NSString* const kMigratedKey = @"opt_migrated_games";

void migrate(NSString* gameDirectory) {
    NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
    NSString* folder = gameDirectory.stringByStandardizingPath;
    NSArray<NSString*>* done = [defaults stringArrayForKey:kMigratedKey] ?: @[];
    if ([done containsObject:folder]) return;
    const std::string dir = folder.UTF8String;
    NSDictionary<NSString*, id>* all = defaults.dictionaryRepresentation;
    for (NSString* name in all) {
        if (![name hasPrefix:@"opt."]) continue;
        NSArray<NSString*>* parts = [name componentsSeparatedByString:@"."];
        if (parts.count != 3) continue;
        const std::string section = parts[1].UTF8String;
        const std::string key = parts[2].UTF8String;
        NSString* value = defaults_value(section, key);
        if (value) gp::set_gothic_ini_value(dir, section, key, value.UTF8String);
    }
    [defaults setObject:[done arrayByAddingObject:folder] forKey:kMigratedKey];
}
#endif

}

NSString* game_option_number(float value) {
    if (value == float(int(value))) return [NSString stringWithFormat:@"%d", int(value)];
    return [NSString stringWithFormat:@"%g", value];
}

NSString* game_option(NSString* gameDirectory, const std::string& section, const std::string& key) {
#if TARGET_OS_MACCATALYST
    if (gameDirectory.length == 0) return defaults_value(section, key);
    migrate(gameDirectory);
    std::string value;
    if (!gp::gothic_ini_value(gameDirectory.UTF8String, section, key, value)) return nil;
    return @(value.c_str());
#else
    return defaults_value(section, key);
#endif
}

void set_game_option(NSString* gameDirectory, const std::string& section, const std::string& key, NSString* value) {
#if TARGET_OS_MACCATALYST
    if (gameDirectory.length > 0) {
        migrate(gameDirectory);
        gp::set_gothic_ini_value(gameDirectory.UTF8String, section, key, value.UTF8String);
        return;
    }
#endif
    [NSUserDefaults.standardUserDefaults setObject:value forKey:defaults_name(section, key)];
}

NSString* const kGraphicsOffKey = @"graphics_off";
NSString* const kViewDistanceKey = @"view_distance";

gp::GraphicsSettings app_graphics_settings() {
    NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
    NSString* off = [defaults stringForKey:kGraphicsOffKey] ?: @"";
    return gp::graphics_from_environment([defaults boolForKey:@"enhanced_graphics"], TARGET_OS_MACCATALYST, off.UTF8String,
                                         [defaults floatForKey:kViewDistanceKey]);
}
