// Silent comparison on one full-size transparent window owned by this process.
#define main readerEntry
#include "../Source/Reader.mm"
#undef main

static NSString *const fixturePhrase = @"Проверка окна";
static constexpr CGFloat fixtureFontSize = 11.4;

@interface SmallTextView : NSView
@property(nonatomic, strong) NSAttributedString *line;
@property(nonatomic, strong) NSColor *paper;
@property(nonatomic) NSRect box;
@end

@implementation SmallTextView
- (BOOL)isOpaque { return NO; }
- (void)drawRect:(NSRect)dirtyRect {
    NSRectFillUsingOperation(dirtyRect, NSCompositingOperationClear);
    [self.paper setFill];
    NSRectFill(NSInsetRect(self.box, -6, -4));
    [self.line drawAtPoint:self.box.origin];
}
@end

static NSPanel *fixturePanel(NSRect screen, NSPoint topLeft, bool dark) {
    SmallTextView *view = [[SmallTextView alloc] initWithFrame:NSMakeRect(0, 0, NSWidth(screen), NSHeight(screen))];
    view.paper = dark ? NSColor.blackColor : NSColor.whiteColor;
    view.line = [[NSAttributedString alloc] initWithString:fixturePhrase attributes:@{
        NSFontAttributeName: [NSFont systemFontOfSize:fixtureFontSize],
        NSForegroundColorAttributeName: (dark ? NSColor.whiteColor : NSColor.blackColor)
    }];
    NSSize size = view.line.size;
    // Convert from top-left points to AppKit's bottom-left view coordinates.
    view.box = NSMakeRect(topLeft.x, NSHeight(screen) - topLeft.y - std::ceil(size.height),
                          std::ceil(size.width), std::ceil(size.height));
    if (NSIsEmptyRect(view.box) || !NSContainsRect(view.bounds, NSInsetRect(view.box, -6, -4)))
        return nil; // Never move, shrink or crop a fixture to make it fit.

    NSPanel *panel = [[NSPanel alloc] initWithContentRect:screen
        styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
        backing:NSBackingStoreBuffered defer:NO];
    panel.releasedWhenClosed = NO;
    panel.hidesOnDeactivate = NO;
    panel.ignoresMouseEvents = YES;
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.hasShadow = NO;
    panel.level = NSFloatingWindowLevel;
    panel.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace;
    panel.contentView = view;
    [panel orderFrontRegardless];
    [panel display];
    return panel;
}

static CaptureTarget *fixtureTarget(NSPanel *panel, NSRect screen, SCShareableContent *content) {
    if (!testWindow || !panel.isVisible || !(panel.occlusionState & NSWindowOcclusionStateVisible)
        || !NSEqualRects(panel.frame, screen)) return nil;
    for (SCWindow *window in content.windows) {
        if (!window.onScreen || !window.windowID || window.windowID != panel.windowNumber ||
            window.owningApplication.processID != NSProcessInfo.processInfo.processIdentifier ||
            !CGSizeEqualToSize(window.frame.size, screen.size)) continue;
        CaptureTarget *target = [CaptureTarget new];
        target.owner = window.owningApplication.processID;
        target.windowID = window.windowID;
        target.bundle = window.owningApplication.bundleIdentifier ?: @"";
        target.size = window.frame.size;
        return target;
    }
    return nil;
}

static bool compareFixture(NSPanel *panel, NSRect screen) {
    if (!panel) { puts("fixture_fits=0 output_pass=0"); return false; }
    waitFor(^bool{ return false; }, 0.55);
    SCShareableContent *content = currentContent();
    CaptureTarget *target = fixtureTarget(panel, screen, content);
    SCContentFilter *filter = target ? liveFilter(target, content) : nil;
    id frame __attribute__((objc_precise_lifetime)) = filter ? captureFrame(filter) : nil;
    VNRecognizeTextRequest *plain = textRequest(), *improved = textRequest();
    if (!frame || !plain || !improved) { puts("frame_or_ocr_unavailable=1 output_pass=0"); return false; }

    // Identical input for both OCR paths. The production check captures twice more.
    NSString *original = readFrame(frame, plain);
    NSString *enhanced = readOutputFrame(frame, improved);
    NSString *sample = nil;
    OutputEvidence evidence = inspectOutput(target, &sample);
    bool baseline = [original isEqualToString:fixturePhrase];
    bool full = [enhanced isEqualToString:fixturePhrase];
    bool exact = [sample isEqualToString:fixturePhrase];
    bool pass = full && exact && evidence.complete() && evidence.stable() &&
                evidence.counts[0] > 0 && evidence.counts[1] > 0;
    CGImageRef image = (__bridge CGImageRef)frame;
    printf("pixels=%zux%zu original_exact=%d original_len=%lu enhanced_exact=%d enhanced_len=%lu "
           "inspect_counts=%d,%d inspect_stable=%d inspect_exact=%d inspect_len=%lu output_pass=%d\n",
           CGImageGetWidth(image), CGImageGetHeight(image), int(baseline), (unsigned long)original.length,
           int(full), (unsigned long)enhanced.length, evidence.counts[0], evidence.counts[1],
           int(evidence.stable()), int(exact), (unsigned long)sample.length, int(pass));
    return pass;
}

int main() {
    @autoreleasepool {
        testWindow = true; // currentContent() enumerates this process only.
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        NSRect screen = NSScreen.mainScreen.frame;
        int passed = 0;
        for (NSPoint point : {NSMakePoint(70, 568), NSMakePoint(720, 120)}) {
            for (bool dark : {true, false}) {
                @autoreleasepool {
                    printf("palette=%s x=%.0f y=%.0f font_pt=%.1f window_pt=%.0fx%.0f ",
                           dark ? "white-black" : "black-white", point.x, point.y,
                           fixtureFontSize, NSWidth(screen), NSHeight(screen));
                    NSPanel *panel = fixturePanel(screen, point, dark);
                    passed += compareFixture(panel, screen);
                    [panel orderOut:nil];
                    [panel close];
                }
            }
        }
        printf("output_passed=%d/4\n", passed);
        return passed == 4 ? 0 : 1;
    }
}
