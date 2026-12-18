#pragma once

// In test mode only the application's own visible fixture is eligible.
// The input string is used for drawing and verification, never as speech input.
static NSString *const controlText = @"Проверка звука";
static NSWindow *fixture;

static CaptureTarget *makeControlWindow() {
    fixture = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,720,160)
        styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO];
    fixture.backgroundColor = NSColor.blackColor;
    fixture.opaque = YES;
    fixture.hasShadow = NO;
    fixture.level = NSFloatingWindowLevel;
    fixture.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace;
    NSTextField *label = [NSTextField labelWithString:controlText];
    label.font = [NSFont systemFontOfSize:48];
    label.textColor = NSColor.whiteColor;
    label.alignment = NSTextAlignmentCenter;
    label.frame = NSMakeRect(0,44,720,72);
    [fixture.contentView addSubview:label];
    [fixture center];
    [fixture orderFrontRegardless];
    [fixture display];
    if (panel) {
        NSPoint pos = NSMakePoint(NSMinX(fixture.frame)+100, NSMinY(fixture.frame)-20);
        [panel.window setFrameTopLeftPoint:pos];
    }
    waitFor(^bool{ return false; }, 0.85);
    if (stopped || !fixture.isVisible || !(fixture.occlusionState & NSWindowOcclusionStateVisible)) return nil;
    for (SCWindow *w in currentContent().windows) {
        if (!w.onScreen || !w.windowID || w.windowID != fixture.windowNumber ||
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
