// Silent integration check. Only this process's three fixtures are eligible.
#define main readerEntry
#include "../Source/Reader.mm"
#undef main

static NSWindow *sampleWindow(int row, NSString *text) {
    NSRect screen = NSScreen.mainScreen.visibleFrame;
    NSRect rect = NSMakeRect(NSMidX(screen)-255, NSMidY(screen)-55+(1-row)*122, 510, 110);
    NSWindow *window = [[NSWindow alloc] initWithContentRect:rect styleMask:NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
    window.title = @"Контроль";
    window.releasedWhenClosed = NO;
    window.ignoresMouseEvents = YES;
    window.backgroundColor = row == 1 ? NSColor.whiteColor : NSColor.blackColor;
    window.opaque = YES;
    window.hasShadow = NO;
    window.level = NSFloatingWindowLevel;
    window.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace;
    NSTextField *label = [NSTextField labelWithString:text];
    label.font = [NSFont systemFontOfSize:40];
    label.textColor = row == 1 ? NSColor.blackColor : NSColor.whiteColor;
    label.alignment = NSTextAlignmentCenter;
    label.frame = NSMakeRect(0, 24, 510, 60);
    [window.contentView addSubview:label];
    [window orderFrontRegardless];
    [window display];
    return window;
}

static void replaceText(NSWindow *window, NSString *text) {
    NSTextField *label = (NSTextField *)window.contentView.subviews.firstObject;
    label.stringValue = text;
    [window display];
}

static CaptureTarget *ownTarget(NSWindow *window, SCShareableContent *content) {
    if (!testWindow || !window.isVisible || !(window.occlusionState & NSWindowOcclusionStateVisible)) return nil;
    for (SCWindow *w in content.windows) {
        if (!w.onScreen || !w.windowID || w.windowID != window.windowNumber ||
            w.owningApplication.processID != NSProcessInfo.processInfo.processIdentifier) continue;
        CaptureTarget *item = [CaptureTarget new];
        item.windowID = w.windowID;
        item.owner = w.owningApplication.processID;
        item.bundle = w.owningApplication.bundleIdentifier ?: @"";
        item.size = w.frame.size;
        return item;
    }
    return nil;
}

static bool checkRows(NSArray<NSWindow *> *windows, unsigned stableMask, int expected) {
    waitFor(^bool{ return false; }, 0.55);
    SCShareableContent *content = currentContent();
    std::vector<OutputEvidence> results;
    unsigned stable = 0, quiet = 0, complete = 0;
    bool pass = windows.count == 3;
    for (NSWindow *window in windows) {
        @autoreleasepool {
            CaptureTarget *target = ownTarget(window, content);
            if (!target) return false;
            bool positive = (stableMask & (1u << results.size())) != 0;
            NSString *sample = nil;
            results.push_back(inspectOutput(target, &sample));
            NSString *control = ((NSTextField *)window.contentView.subviews.firstObject).stringValue;
            pass &= positive ? [control isEqualToString:sample] : sample == nil;
            const auto &result = results.back();
            complete += result.complete();
            stable += result.stable();
            quiet += result.quiet();
            pass &= result.complete() && result.stable() == positive && result.quiet() != positive;
        }
    }
    pass &= uniqueOutput(results) == expected;
    std::reverse(results.begin(), results.end());
    pass &= uniqueOutput(results) == (expected < 0 ? -1 : 2-expected);
    printf("complete=%u stable=%u quiet=%u exact_and_selection_ok=%d\n", complete, stable, quiet, int(pass));
    return pass;
}

static bool exerciseRows(NSMutableArray<NSWindow *> *windows) {
    if (!checkRows(windows, 1, 0)) return false;
    replaceText(windows[1], @"Вторая строка");
    if (!checkRows(windows, 3, -1)) return false;
    for (NSWindow *window in windows) replaceText(window, @"");
    if (!checkRows(windows, 0, -1)) return false;

    CaptureTarget *old = ownTarget(windows[0], currentContent());
    if (!old) return false;
    bool missing = false;
    if (liveFilter(old, nil, &missing) || !missing ||
        ![lostSourceMessage() containsString:@"список источников"]) return false;
    SCShareableContent *same = currentContent();
    if (!same || !liveFilter(old, same, &missing) || missing) return false;
    ++old.owner;
    if (liveFilter(old, same, &missing) || missing ||
        ![lostSourceMessage() containsString:@"другому процессу"]) return false;
    --old.owner;
    [windows[0] setContentSize:NSMakeSize(504,108)];
    waitFor(^bool{ return false; }, 0.35);
    if (liveFilter(old, currentContent(), &missing) || missing ||
        ![lostSourceMessage() containsString:@"Размер окна изменился"]) return false;
    [windows[0] close];
    waitFor(^bool{ return false; }, 0.35);
    SCShareableContent *afterClose = currentContent();
    if (!afterClose || liveFilter(old, afterClose, &missing) || !missing) return false;
    puts("no_list=ok changed_owner=ok resized=ok closed=ok");
    windows[0] = sampleWindow(0, @"Проверка окна");
    if (!checkRows(windows, 1, 0)) return false;
    SCShareableContent *afterReopen = currentContent();
    return afterReopen && !liveFilter(old, afterReopen);
}

int main() {
    @autoreleasepool {
        testWindow = true;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        NSMutableArray<NSWindow *> *windows = [NSMutableArray array];
        [windows addObject:sampleWindow(0, @"Проверка окна")];
        [windows addObject:sampleWindow(1, @"")];
        [windows addObject:sampleWindow(2, @"А")];
        bool pass = exerciseRows(windows);
        for (NSWindow *window in windows) [window orderOut:nil];
        printf("windows=%lu pass=%d\n", (unsigned long)windows.count, int(pass));
        return pass ? 0 : 1;
    }
}
