#pragma once

#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface GameHaptics : NSObject

@property(class, nonatomic, readonly) GameHaptics* shared;
@property(nonatomic) BOOL suspended;

- (void)heroHitpoints:(int)hitpoints maximum:(int)maximum;
- (void)heroCast;
- (void)heroShot;
- (void)barrierThunder;
- (void)heroSound:(NSString*)name;
- (void)update;

@end

NS_ASSUME_NONNULL_END
