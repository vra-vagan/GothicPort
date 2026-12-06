#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, GameDataCheck) {
    GameDataCheckComplete,
    GameDataCheckNoArchives,
    GameDataCheckNoWorld,
    GameDataCheckNoAddon,
    GameDataCheckNoScripts,
};

@interface GameData : NSObject

+ (GameDataCheck)checkGameAt:(NSString*)directory world:(nullable NSString*)world addon:(BOOL)addon;
+ (nullable UIImage*)startScreenOfGameAt:(NSString*)directory pixels:(NSInteger)pixels;
+ (NSArray<NSString*>*)unusedArchivesOfGameAt:(NSString*)directory excluding:(NSArray<NSString*>*)names;

@end

@interface GameZip : NSObject

@property(nonatomic, readonly) NSInteger count;

- (nullable instancetype)initWithPath:(NSString*)path error:(NSError**)error;
- (instancetype)init NS_UNAVAILABLE;
- (NSString*)nameAt:(NSInteger)index;
- (int64_t)sizeAt:(NSInteger)index;
- (int64_t)compressedSizeAt:(NSInteger)index;
- (BOOL)isDirectoryAt:(NSInteger)index;
- (BOOL)extract:(NSInteger)index
             to:(NSString*)destination
       progress:(NS_NOESCAPE BOOL (^)(int64_t bytes))progress
          error:(NSError**)error;

@end

NS_ASSUME_NONNULL_END
