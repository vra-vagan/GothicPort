#pragma once

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface GameVideoPrepare : NSObject

+ (void)prepareGameAt:(NSString*)directory
             progress:(nullable void (^)(NSUInteger done, NSUInteger total))progress
           completion:(nullable void (^)(NSUInteger converted, NSUInteger failed))completion;
+ (NSUInteger)missingCountForGameAt:(NSString*)directory;
+ (void)cancel;

@end

NS_ASSUME_NONNULL_END
