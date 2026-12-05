#pragma once

#import <Foundation/Foundation.h>

#include "gp/vfs.h"

#include <memory>

NS_ASSUME_NONNULL_BEGIN

@interface GameVideo : NSObject

@property(class, nonatomic, readonly) GameVideo* shared;
@property(nonatomic, readonly) BOOL playing;

- (void)setGameDirectory:(NSString*)directory vfs:(std::shared_ptr<const gp::Vfs>)vfs;
- (void)play:(NSString*)name
    screenBlend:(BOOL)screenBlend
    exitSession:(BOOL)exitSession
     completion:(nullable void (^)(BOOL played))completion;
- (void)play:(NSString*)name
    screenBlend:(BOOL)screenBlend
    exitSession:(BOOL)exitSession
        started:(nullable void (^)(void))started
     completion:(nullable void (^)(BOOL played))completion;
- (void)prepareAllWithProgress:(nullable void (^)(NSUInteger done, NSUInteger total))progress
                    completion:(nullable void (^)(NSUInteger converted, NSUInteger failed))completion;
- (void)cancelPreparing;
- (void)skip;
- (void)togglePause;
- (void)prepareDirectory:(NSString*)directory
                progress:(nullable void (^)(NSUInteger done, NSUInteger total))progress
              completion:(nullable void (^)(NSUInteger converted, NSUInteger failed))completion;

@end

NS_ASSUME_NONNULL_END
