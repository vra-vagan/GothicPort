#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

@interface GameViewController : UIViewController

@property(nonatomic, copy, nullable) void (^closeHandler)(void);
@property(nonatomic, copy, nullable) void (^newGameHandler)(void);
@property(nonatomic) BOOL startsNewGame;
@property(nonatomic, strong, nullable) UIImage* loadingImage;
@property(nonatomic, copy, nullable) NSData* restoreData;
@property(nonatomic, copy, nullable) void (^restartHandler)(NSData* data);

- (instancetype)initWithGameDirectory:(NSString*)gameDirectory;
- (instancetype)initWithGameDirectory:(NSString*)gameDirectory
                                world:(nullable NSString*)world
                       cacheDirectory:(nullable NSString*)cacheDirectory NS_DESIGNATED_INITIALIZER;
- (instancetype)initWithNibName:(nullable NSString*)nibNameOrNil bundle:(nullable NSBundle*)nibBundleOrNil NS_UNAVAILABLE;
- (nullable instancetype)initWithCoder:(NSCoder*)coder NS_UNAVAILABLE;

@end

NS_ASSUME_NONNULL_END
