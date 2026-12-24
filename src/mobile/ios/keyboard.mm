#include "mobile/keyboard.h"

#import "top_controller.h"

namespace on::mobile {

void Keyboard::watch()
{
    static bool on = false;
    if (on)
        return;
    on = true;
    Keyboard::get().setHeight(0);
    auto look = ^(NSNotification* n) {
        qreal height = 0;
        UIWindow* window = topController().view.window;
        if (window && ![n.name isEqualToString:UIKeyboardWillHideNotification]) {
            CGRect screen = window.screen.bounds;
            CGRect end = [n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
            // (one that floats, on an iPad, covers nothing for good)
            if (!CGRectIsEmpty(end) && CGRectGetMaxY(end) >= CGRectGetMaxY(screen) - 1) {
                CGRect here = [window convertRect:end fromCoordinateSpace:window.screen.coordinateSpace];
                height = MAX(0, CGRectGetMaxY(window.bounds) - CGRectGetMinY(here));
            }
        }
        Keyboard::get().setHeight(height);
    };
    for (NSNotificationName name in @[ UIKeyboardWillChangeFrameNotification, UIKeyboardWillShowNotification,
                                       UIKeyboardWillHideNotification ])
        [NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil usingBlock:look];
}

} // namespace on::mobile
