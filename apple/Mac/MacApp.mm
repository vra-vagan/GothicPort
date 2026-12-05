#import <UIKit/UIKit.h>

static void gp_set_up_mac_scene(UIWindowScene* scene) {
    scene.sizeRestrictions.minimumSize = CGSizeMake(1024, 640);
    if (UITitlebar* titlebar = scene.titlebar) {
        titlebar.titleVisibility = UITitlebarTitleVisibilityHidden;
        titlebar.toolbar = nil;
    }
}

__attribute__((constructor)) static void gp_start_mac_app(void) {
    @autoreleasepool {
        [NSUserDefaults.standardUserDefaults registerDefaults:@{
            @"enhanced_graphics" : @YES,
            @"frame_rate" : @120,
        }];
        [NSNotificationCenter.defaultCenter addObserverForName:UISceneWillConnectNotification
                                                        object:nil
                                                         queue:nil
                                                    usingBlock:^(NSNotification* note) {
                                                        if ([note.object isKindOfClass:UIWindowScene.class]) {
                                                            gp_set_up_mac_scene(note.object);
                                                        }
                                                    }];
    }
}
