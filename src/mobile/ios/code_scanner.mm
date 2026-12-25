#include "mobile/code_scanner.h"

#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>

#include "core/login_link.h"
#include "mobile/ios/top_controller.h"

namespace {
using Done = std::function<void(const QString&, const QString&)>;
}

// The camera's picture over the whole screen, a line that says what to do, and a button to close it
@interface OurNotesScanner : UIViewController <AVCaptureMetadataOutputObjectsDelegate>
@end

@implementation OurNotesScanner {
@public
    Done _done;
    AVCaptureSession* _session;
    AVCaptureVideoPreviewLayer* _picture;
    UILabel* _words;
    dispatch_queue_t _queue;
    BOOL _over;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    _picture = [AVCaptureVideoPreviewLayer layerWithSession:_session];
    _picture.videoGravity = AVLayerVideoGravityResizeAspectFill;
    [self.view.layer addSublayer:_picture];

    _words = [[UILabel alloc] init];
    _words.text = @"Point the camera at the code that OurNotes shows on the other device";
    _words.numberOfLines = 0;
    _words.textAlignment = NSTextAlignmentCenter;
    _words.textColor = UIColor.whiteColor;
    _words.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
    _words.shadowColor = [UIColor colorWithWhite:0 alpha:0.6];
    _words.shadowOffset = CGSizeMake(0, 1);
    auto* close = [UIButton buttonWithType:UIButtonTypeSystem];
    [close setTitle:@"Cancel" forState:UIControlStateNormal];
    close.titleLabel.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline];
    close.tintColor = UIColor.whiteColor;
    [close addTarget:self action:@selector(close) forControlEvents:UIControlEventTouchUpInside];
    for (UIView* v in @[ _words, close ]) {
        v.translatesAutoresizingMaskIntoConstraints = NO;
        [self.view addSubview:v];
    }
    auto* safe = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[
        [close.topAnchor constraintEqualToAnchor:safe.topAnchor constant:8],
        [close.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:16],
        [close.heightAnchor constraintGreaterThanOrEqualToConstant:44],
        [_words.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor constant:-32],
        [_words.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:32],
        [_words.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-32],
    ]];
}

- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    _picture.frame = self.view.bounds;
    AVCaptureConnection* connection = _picture.connection;
    CGFloat angle = 90;
    switch (self.view.window.windowScene.interfaceOrientation) {
    case UIInterfaceOrientationLandscapeRight: angle = 0; break;
    case UIInterfaceOrientationLandscapeLeft: angle = 180; break;
    case UIInterfaceOrientationPortraitUpsideDown: angle = 270; break;
    default: break;
    }
    if (@available(iOS 17.0, *)) {
        if ([connection isVideoRotationAngleSupported:angle])
            connection.videoRotationAngle = angle;
    }
}

- (void)viewWillAppear:(BOOL)animated
{
    [super viewWillAppear:animated];
    AVCaptureSession* session = _session;
    dispatch_async(_queue, ^{ [session startRunning]; });  // (it takes a while, and is not for the main thread)
}

- (void)viewDidDisappear:(BOOL)animated
{
    [super viewDidDisappear:animated];
    AVCaptureSession* session = _session;
    dispatch_async(_queue, ^{ [session stopRunning]; });
}

- (UIStatusBarStyle)preferredStatusBarStyle { return UIStatusBarStyleLightContent; }

- (void)close { [self endWith:nil]; }

- (void)endWith:(NSString*)link
{
    if (_over)
        return;
    _over = YES;
    Done done = _done;
    [self dismissViewControllerAnimated:YES completion:^{ done(link ? QString::fromNSString(link) : QString(), QString()); }];
}

- (void)captureOutput:(AVCaptureOutput*)output
    didOutputMetadataObjects:(NSArray<__kindof AVMetadataObject*>*)objects
              fromConnection:(AVCaptureConnection*)connection
{
    for (AVMetadataObject* object in objects) {
        if (![object isKindOfClass:AVMetadataMachineReadableCodeObject.class])
            continue;
        NSString* text = ((AVMetadataMachineReadableCodeObject*)object).stringValue;
        if (!text)
            continue;
        if (on::parseLoginLink(text.UTF8String)) {
            [[[UINotificationFeedbackGenerator alloc] init] notificationOccurred:UINotificationFeedbackTypeSuccess];
            [self endWith:text];
            return;
        }
        _words.text = @"This is another code. In OurNotes on the other device: Settings, Sign In Another Device";
    }
}

@end

namespace on::mobile {

bool hasCamera() { return [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo] != nil; }

static void showScanner(const Done& done)
{
    AVCaptureDevice* camera = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    NSError* problem = nil;
    AVCaptureDeviceInput* input = camera ? [AVCaptureDeviceInput deviceInputWithDevice:camera error:&problem] : nil;
    auto* session = [[AVCaptureSession alloc] init];
    auto* output = [[AVCaptureMetadataOutput alloc] init];
    UIViewController* top = topController();
    if (!input || !top || ![session canAddInput:input] || ![session canAddOutput:output]) {
        done({}, problem ? QString::fromNSString(problem.localizedDescription) : QString("The camera cannot be used now"));
        return;
    }
    [session addInput:input];
    [session addOutput:output];
    auto* scanner = [[OurNotesScanner alloc] init];
    scanner->_done = done;
    scanner->_session = session;
    scanner->_queue = dispatch_queue_create("org.ournotes.scanner", DISPATCH_QUEUE_SERIAL);
    [output setMetadataObjectsDelegate:scanner queue:dispatch_get_main_queue()];
    if (![output.availableMetadataObjectTypes containsObject:AVMetadataObjectTypeQRCode]) {
        done({}, QString("This camera reads no codes"));
        return;
    }
    output.metadataObjectTypes = @[ AVMetadataObjectTypeQRCode ];
    scanner.modalPresentationStyle = UIModalPresentationFullScreen;
    [top presentViewController:scanner animated:YES completion:nil];
}

void scanWithCamera(std::function<void(const QString&, const QString&)> done)
{
    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo]) {
    case AVAuthorizationStatusAuthorized: showScanner(done); break;
    case AVAuthorizationStatusNotDetermined: {
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                                 completionHandler:^(BOOL granted) {
                                     dispatch_async(dispatch_get_main_queue(), ^{
                                         if (granted)
                                             showScanner(done);
                                     });
                                 }];
        break;
    }
    default: done({}, QString("OurNotes may not use the camera: allow it in the system's settings, or paste the link instead"));
    }
}

} // namespace on::mobile
