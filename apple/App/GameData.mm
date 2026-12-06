#import "GameData.h"

#include "gp/population.h"
#include "gp/texture.h"
#include "gp/vfs.h"
#include "gp/zip.h"

@implementation GameData

+ (GameDataCheck)checkGameAt:(NSString*)directory world:(NSString*)world addon:(BOOL)addon {
    gp::Vfs vfs;
    if (vfs.mount_game(directory.UTF8String) == 0) return GameDataCheckNoArchives;
    if (world.length && !vfs.find(world.UTF8String)) return GameDataCheckNoWorld;
    if (addon && !vfs.find("ADDONWORLD.ZEN")) return GameDataCheckNoAddon;
    if (gp::find_compiled_script(directory.UTF8String, "GOTHIC.DAT").empty()) return GameDataCheckNoScripts;
    return GameDataCheckComplete;
}

+ (NSArray<NSString*>*)unusedArchivesOfGameAt:(NSString*)directory excluding:(NSArray<NSString*>*)names {
    const auto data = gp::find_child_ci(directory.UTF8String, "Data");
    if (!data) return @[];
    NSMutableSet<NSString*>* skipped = [NSMutableSet set];
    for (NSString* name in names) [skipped addObject:name.uppercaseString];
    NSArray<NSString*>* entries = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:@(data->c_str()) error:nil]
        sortedArrayUsingSelector:@selector(compare:)];
    std::vector<std::string> archives;
    for (NSString* entry in entries) {
        NSString* extension = entry.pathExtension.uppercaseString;
        if (![extension isEqualToString:@"VDF"] && ![extension isEqualToString:@"MOD"]) continue;
        if ([skipped containsObject:entry.uppercaseString]) continue;
        archives.push_back([@(data->c_str()) stringByAppendingPathComponent:entry].UTF8String);
    }
    gp::Vfs vfs;
    if (vfs.mount_archives(archives) == 0) return @[];
    NSMutableArray<NSString*>* paths = [NSMutableArray array];
    for (const std::string& path : vfs.unused_archives()) {
        NSString* text = [NSString stringWithUTF8String:path.c_str()];
        if (text) [paths addObject:text];
    }
    return paths;
}

+ (nullable UIImage*)startScreenOfGameAt:(NSString*)directory pixels:(NSInteger)pixels {
    gp::Vfs vfs;
    if (vfs.mount_game(directory.UTF8String) == 0) return nil;
    const auto data = vfs.read(gp::compiled_texture_name("STARTSCREEN.TGA"));
    gp::Image image;
    if (data.empty() || !gp::decode_ztex(data, image) || image.width == 0 || image.height == 0) return nil;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGDataProviderRef provider = CGDataProviderCreateWithData(nullptr, image.rgba.data(), image.rgba.size(), nullptr);
    CGImageRef source = CGImageCreate(image.width, image.height, 8, 32, image.width * 4, space,
                                      static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipLast), provider, nullptr, true,
                                      kCGRenderingIntentDefault);
    UIImage* result = nil;
    if (source) {
        UIImage* full = [UIImage imageWithCGImage:source];
        UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat preferredFormat];
        format.scale = 1;
        format.opaque = YES;
        const CGSize size = CGSizeMake(pixels, pixels);
        UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
        result = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
            [full drawInRect:CGRectMake(0, 0, size.width, size.height)];
        }];
        CGImageRelease(source);
    }
    CGDataProviderRelease(provider);
    CGColorSpaceRelease(space);
    return result;
}

@end

namespace {

NSError* zip_error(const std::string& message) {
    return [NSError errorWithDomain:@"GothicPort.Zip"
                               code:1
                           userInfo:@{NSLocalizedDescriptionKey : @(message.c_str())}];
}

}

@implementation GameZip {
    std::string _path;
    std::vector<gp::ZipEntry> _entries;
}

- (nullable instancetype)initWithPath:(NSString*)path error:(NSError**)error {
    self = [super init];
    if (!self) return nil;
    _path = path.fileSystemRepresentation;
    std::string failure;
    if (!gp::read_zip_directory(_path, _entries, &failure)) {
        if (error) *error = zip_error(failure);
        return nil;
    }
    return self;
}

- (NSInteger)count {
    return NSInteger(_entries.size());
}

- (NSString*)nameAt:(NSInteger)index {
    NSString* name = [NSString stringWithUTF8String:_entries[size_t(index)].name.c_str()];
    return name ?: @"";
}

- (int64_t)sizeAt:(NSInteger)index {
    return int64_t(_entries[size_t(index)].size);
}

- (int64_t)compressedSizeAt:(NSInteger)index {
    return int64_t(_entries[size_t(index)].compressed_size);
}

- (BOOL)isDirectoryAt:(NSInteger)index {
    return _entries[size_t(index)].directory;
}

- (BOOL)extract:(NSInteger)index
             to:(NSString*)destination
       progress:(NS_NOESCAPE BOOL (^)(int64_t bytes))progress
          error:(NSError**)error {
    std::string failure;
    const bool done = gp::extract_zip_entry(_path, _entries[size_t(index)], destination.fileSystemRepresentation,
                                            [progress](uint64_t bytes) { return progress ? progress(int64_t(bytes)) : true; },
                                            &failure);
    if (!done && error) *error = zip_error(failure);
    return done;
}

@end
