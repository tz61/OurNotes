#include "mobile/setup.h"

#import <UIKit/UIKit.h>
#import <objc/runtime.h>

namespace on::mobile {

// iPhones show up to 120 pictures a second only to an app that asks for them, in its
// Info.plist and of the clock it draws by. Qt makes that clock (QIOSScreen) and does not ask:
// 60 a second, while it moves things as if they were 120 (QTBUG-117756). So the clock is
// asked here as it is made.
void askForScreenRate()
{
    const SEL name = @selector(displayLinkWithTarget:selector:);
    Method method = class_getInstanceMethod(UIScreen.class, name);
    if (!method)
        return;
    using Make = CADisplayLink* (*)(UIScreen*, SEL, id, SEL);
    static const auto make = reinterpret_cast<Make>(method_getImplementation(method));
    id asking = ^CADisplayLink*(UIScreen* screen, id target, SEL selector) {
        CADisplayLink* clock = make(screen, name, target, selector);
        const float most = screen.maximumFramesPerSecond;
        if (most > 60)
            clock.preferredFrameRateRange = CAFrameRateRangeMake(80, most, most);
        return clock;
    };
    method_setImplementation(method, imp_implementationWithBlock(asking));
}

} // namespace on::mobile
