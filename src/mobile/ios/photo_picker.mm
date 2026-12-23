#include "mobile/photo_picker.h"

#import <PhotosUI/PhotosUI.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <objc/runtime.h>

namespace {

constexpr CGFloat kMostPixels = 3000;

using Done = std::function<void(const QString&, const QString&)>;

NSData* uprightJpeg(UIImage* image)
{
    CGSize size = CGSizeMake(image.size.width * image.scale, image.size.height * image.scale);
    CGFloat by = MIN(1, kMostPixels / MAX(size.width, size.height));
    size = CGSizeMake(MAX(1, round(size.width * by)), MAX(1, round(size.height * by)));
    auto* format = [UIGraphicsImageRendererFormat preferredFormat];
    format.scale = 1;
    format.opaque = YES;
    format.preferredRange = UIGraphicsImageRendererFormatRangeStandard;
    auto* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
    return [renderer JPEGDataWithCompressionQuality:0.9 actions:^(UIGraphicsImageRendererContext* context) {
        [UIColor.whiteColor setFill];
        [context fillRect:CGRectMake(0, 0, size.width, size.height)];
        [image drawInRect:CGRectMake(0, 0, size.width, size.height)];
    }];
}

UIViewController* topController()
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

} // namespace

@interface OurNotesPhotoPicker : NSObject <PHPickerViewControllerDelegate>
@end

@implementation OurNotesPhotoPicker {
@public
    Done _done;
}

- (void)picker:(PHPickerViewController*)picker didFinishPicking:(NSArray<PHPickerResult*>*)results
{
    [picker dismissViewControllerAnimated:YES completion:nil];
    NSItemProvider* item = results.firstObject.itemProvider;
    if (!item)
        return;
    Done done = _done;
    NSString* name = item.suggestedName.lastPathComponent ?: @"picture";
    // (on a queue of the system's: the file is written there, `done` called in the main thread)
    auto finish = ^(NSData* data, NSString* extension, NSError* error) {
        NSURL* folder = [NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES];
        NSURL* file = [[folder URLByAppendingPathComponent:name] URLByAppendingPathExtension:extension];
        NSError* problem = error;
        BOOL written = data && [data writeToURL:file options:NSDataWritingAtomic error:&problem];
        QString path = written ? QString::fromNSString(file.path) : QString();
        QString why = written ? QString()
                              : QString::fromNSString(problem.localizedDescription ?: @"the photo library did not give it");
        dispatch_async(dispatch_get_main_queue(), ^{ done(path, why); });
    };
    if ([item hasItemConformingToTypeIdentifier:UTTypePNG.identifier]) {
        [item loadDataRepresentationForTypeIdentifier:UTTypePNG.identifier
                                    completionHandler:^(NSData* data, NSError* error) { finish(data, @"png", error); }];
    } else {
        [item loadObjectOfClass:UIImage.class
              completionHandler:^(id<NSItemProviderReading> image, NSError* error) {
                  finish(image ? uprightJpeg((UIImage*)image) : nil, @"jpg", error);
              }];
    }
}

@end

namespace on::mobile {

void pickPhoto(std::function<void(const QString&, const QString&)> done)
{
    auto* configuration = [[PHPickerConfiguration alloc] init];
    configuration.filter = PHPickerFilter.imagesFilter;
    configuration.selectionLimit = 1;
    auto* picker = [[PHPickerViewController alloc] initWithConfiguration:configuration];
    auto* delegate = [[OurNotesPhotoPicker alloc] init];
    delegate->_done = std::move(done);
    picker.delegate = delegate;
    static char key;  // (the picker does not keep its delegate)
    objc_setAssociatedObject(picker, &key, delegate, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [topController() presentViewController:picker animated:YES completion:nil];
}

bool clipboardHoldsPicture() { return UIPasteboard.generalPasteboard.hasImages; }

} // namespace on::mobile
