#include "mobile/setup.h"

#import <UIKit/UIKit.h>
#import <objc/runtime.h>

namespace on::mobile {

// The line at the bottom that leads to the home screen lies over the page. The system puts it
// away while the screen is not touched, if the window's controller asks for it; Qt's own does
// not say, so it is given the answer here, before the first window.
void hideHomeLine()
{
    if (Class controller = NSClassFromString(@"QIOSViewController")) {
        const SEL name = @selector(prefersHomeIndicatorAutoHidden);
        class_addMethod(controller, name, imp_implementationWithBlock(^BOOL(id) { return YES; }),
                        method_getTypeEncoding(class_getInstanceMethod(UIViewController.class, name)));
    }
}

} // namespace on::mobile
