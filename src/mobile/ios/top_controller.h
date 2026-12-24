#pragma once

#import <UIKit/UIKit.h>

// What is in front of the app's window: to show the system's sheets over.
inline UIViewController* topController()
{
    UIWindow* window = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes)
        if ([scene isKindOfClass:UIWindowScene.class])
            for (UIWindow* w in ((UIWindowScene*)scene).windows)
                if (w.rootViewController && (!window || w.isKeyWindow))
                    window = w;
    UIViewController* top = window.rootViewController;
    while (top.presentedViewController)
        top = top.presentedViewController;
    return top;
}
