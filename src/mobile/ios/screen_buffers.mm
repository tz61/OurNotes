#include "mobile/setup.h"

#include <QWindow>

#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>

namespace on::mobile {

// A window has three pictures of the screen, 37 MB on a phone, and keeps them behind other apps. A
// layer whose size is another lets them go, but only when it is asked for a new one, and the one that is
// seen only when another takes its place. Qt gives it the right size with the first picture it draws. Not
// at once: the system still takes a picture of the app, for the list of those that are open. (It would
// stop the app before that time without the task.)
void dropScreenBuffers(QWindow* window, std::function<bool()> stillAway)
{
    UIView* view = (__bridge UIView*)reinterpret_cast<void*>(window->winId());
    UIApplication* app = UIApplication.sharedApplication;
    __block UIBackgroundTaskIdentifier task = [app beginBackgroundTaskWithExpirationHandler:^{
      [app endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    }];
    __weak UIView* seen = view;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      if (stillAway() && [seen.layer isKindOfClass:CAMetalLayer.class]) {
          [CATransaction begin];
          [CATransaction setDisableActions:YES];
          CAMetalLayer* layer = (CAMetalLayer*)seen.layer;
          layer.drawableSize = CGSizeMake(1, 1);
          layer.contents = nil;
          [CATransaction commit];
          [CATransaction flush];
          for (int i = 0; i < 3; ++i) {
              @autoreleasepool {
                  [[layer nextDrawable] present];
              }
          }
      }
      if (task != UIBackgroundTaskInvalid)
          [app endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    });
}

} // namespace on::mobile
