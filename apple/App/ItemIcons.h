#pragma once

#import <UIKit/UIKit.h>

#include "gp/ui_state.h"
#include "gp/vfs.h"

#include <memory>

@interface GameUiItemIcons : NSObject

+ (instancetype)iconsWithVfs:(std::shared_ptr<gp::Vfs>)vfs;

@property(nonatomic, copy) void (^iconsReady)(void);
@property(nonatomic) BOOL animating;

- (UIImage*)iconForItem:(const gp::UiItem&)item;
- (void)clear;

@end
