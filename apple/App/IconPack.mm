#import "IconPack.h"

#include <cstdlib>

NSString* gp_ui_assets_directory(void) {
    static NSString* directory = nil;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        if (const char* value = std::getenv("GP_UI_ASSETS")) {
            directory = [NSString stringWithUTF8String:value];
        }
    });
    return directory;
}

static NSString* own_art_file(NSString* name) {
#if TARGET_OS_MACCATALYST
    (void)name;
    return nil;
#else
    return name.length ? [NSBundle.mainBundle pathForResource:name ofType:@"png" inDirectory:@"UiArt"] : nil;
#endif
}

static NSString* borrowed_art_file(NSString* name) {
    NSString* external = name.length ? gp_ui_assets_directory() : nil;
    if (!external) return nil;
    NSString* file = [[external stringByAppendingPathComponent:name] stringByAppendingPathExtension:@"png"];
    return [NSFileManager.defaultManager fileExistsAtPath:file] ? file : nil;
}

NSString* gp_ui_art_file(NSString* name) {
    return borrowed_art_file(name) ?: own_art_file(name);
}

UIImage* gp_pack_icon(NSString* name) {
    NSString* file = gp_ui_art_file(name);
    return file ? [UIImage imageWithContentsOfFile:file] : nil;
}
