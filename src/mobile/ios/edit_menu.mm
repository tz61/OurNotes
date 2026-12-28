#include "mobile/setup.h"

#import <UIKit/UIKit.h>
#import <objc/runtime.h>

namespace on::mobile {

// A tap where the cursor stands opens the menu with Paste. Qt decides so as the finger is lifted
// and does it a moment later, in the view the text had by then. If that same tap ends the typing
// (Done, Back, or a sheet's button over the text), there is no such view any more and the app
// ended there (Qt 6.11, QIOSTapRecognizer). So with its recognizer turned off, the menu is not
// due any more either.
void guardEditMenu()
{
    Class taps = NSClassFromString(@"QIOSTapRecognizer");
    if (!taps)
        return;
    const SEL name = @selector(setEnabled:);
    Method method = class_getInstanceMethod(taps, name);
    Ivar due = class_getInstanceVariable(taps, "_menuShouldBeVisible");
    if (!method || !due || method == class_getInstanceMethod(class_getSuperclass(taps), name))
        return;  // (another Qt)
    using Set = void (*)(id, SEL, BOOL);
    static const auto set = reinterpret_cast<Set>(method_getImplementation(method));
    const ptrdiff_t at = ivar_getOffset(due);
    id turned = ^(UIGestureRecognizer* recognizer, BOOL on) {
        set(recognizer, name, on);
        if (!on)
            *reinterpret_cast<BOOL*>(static_cast<char*>((__bridge void*)recognizer) + at) = NO;
    };
    method_setImplementation(method, imp_implementationWithBlock(turned));
}

} // namespace on::mobile
