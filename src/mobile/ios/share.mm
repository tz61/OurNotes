#include "mobile/share.h"

#import <UIKit/UIKit.h>

#include "mobile/ios/top_controller.h"

namespace on::mobile {

bool shareFile(const QString& file)
{
    UIViewController* top = topController();
    if (!top)
        return false;
    auto* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[ [NSURL fileURLWithPath:file.toNSString()] ]
                                                    applicationActivities:nil];
    // (an iPad shows it beside what it came from: the menu at the top right)
    UIPopoverPresentationController* beside = sheet.popoverPresentationController;
    beside.sourceView = top.view;
    beside.sourceRect = CGRectMake(CGRectGetMaxX(top.view.bounds) - 40, top.view.safeAreaInsets.top + 40, 1, 1);
    [top presentViewController:sheet animated:YES completion:nil];
    return true;
}

} // namespace on::mobile
