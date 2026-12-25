#include "mobile/setup.h"

#include <QGuiApplication>
#include <QWindow>

#import <IOSurface/IOSurfaceRef.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>
#import <objc/runtime.h>
#include <os/lock.h>

namespace on::mobile {

namespace {

// The memory of the pictures of the screen that the layer has handed out, as long as it is there
struct Screens {
    os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
    __weak id seen[8];

    void add(id surface)
    {
        os_unfair_lock_lock(&lock);
        int room = 0;
        for (int i = 0; i < 8; ++i) {
            id known = seen[i];
            if (known == surface) {
                room = -1;
                break;
            }
            if (!known)
                room = i;
        }
        if (room >= 0)
            seen[room] = surface;
        os_unfair_lock_unlock(&lock);
    }
    // To be had back by the system when it is short of memory, before it ends an app for it: it does
    // not count as the app's until then
    void mayGo(bool on)
    {
        os_unfair_lock_lock(&lock);
        for (auto& weak : seen)
            if (id surface = weak)
                IOSurfaceSetPurgeable((__bridge IOSurfaceRef)surface, on ? kIOSurfacePurgeableVolatile : kIOSurfacePurgeableNonVolatile, nullptr);
        os_unfair_lock_unlock(&lock);
    }
};

Screens& screens()
{
    static Screens s;
    return s;
}

} // namespace

void watchScreenBuffers()
{
    const SEL name = @selector(nextDrawable);
    Method method = class_getInstanceMethod(CAMetalLayer.class, name);
    if (!method)
        return;
    using Next = id<CAMetalDrawable> (*)(CAMetalLayer*, SEL);
    static const auto next = reinterpret_cast<Next>(method_getImplementation(method));
    id watching = ^id<CAMetalDrawable>(CAMetalLayer* layer) {
        id<CAMetalDrawable> drawable = next(layer, name);
        if (IOSurfaceRef surface = drawable.texture.iosurface)
            screens().add((__bridge id)surface);
        return drawable;
    };
    method_setImplementation(method, imp_implementationWithBlock(watching));
}

// A window has three pictures of the screen, 37 MB on a phone, and keeps them behind other apps. A
// layer whose size is another lets go of them when it is asked for a new one: all but the one seen last,
// which is what the screen shows when the app is back, until Qt has drawn (it gives the layer its size
// again). Nothing may take that one's place, it would be black; but the system may have it when it is
// short of memory. Not at once: the system still takes a picture of the app, for the list of those that
// are open. (It would stop the app before that time without the task.)
void dropScreenBuffers(QWindow* window, std::function<bool()> stillAway)
{
    static const bool heard = [] {
        QObject::connect(qApp, &QGuiApplication::applicationStateChanged, qApp, [](Qt::ApplicationState state) {
            if (state != Qt::ApplicationSuspended)
                screens().mayGo(false);
        });
        return true;
    }();
    (void)heard;
    UIView* view = (__bridge UIView*)reinterpret_cast<void*>(window->winId());
    UIApplication* app = UIApplication.sharedApplication;
    static int left = 0;  // (left again at once: only the last time counts, or that picture would be empty)
    const int now = ++left;
    __block UIBackgroundTaskIdentifier task = [app beginBackgroundTaskWithExpirationHandler:^{
      [app endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    }];
    __weak UIView* seen = view;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(1.5 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
      if (stillAway() && now == left && [seen.layer isKindOfClass:CAMetalLayer.class]) {
          [CATransaction begin];
          [CATransaction setDisableActions:YES];
          CAMetalLayer* layer = (CAMetalLayer*)seen.layer;
          layer.drawableSize = CGSizeMake(1, 1);
          [CATransaction commit];
          [CATransaction flush];
          @autoreleasepool {
              (void)[layer nextDrawable];
          }
          screens().mayGo(true);
      }
      if (task != UIBackgroundTaskInvalid)
          [app endBackgroundTask:task];
      task = UIBackgroundTaskInvalid;
    });
}

} // namespace on::mobile
