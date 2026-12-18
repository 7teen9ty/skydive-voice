#pragma once
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <cmath>
#include "../../Gate.hpp"

// Remember identifiers, never a list index. A title can change mid-answer.
@interface CaptureTarget : NSObject
@property(nonatomic) CGWindowID windowID;
@property(nonatomic) pid_t owner;
@property(nonatomic, copy) NSString *bundle;
@property(nonatomic) CGDirectDisplayID displayID;
@property(nonatomic) CGSize size;
@property(nonatomic, copy) NSString *label;
// Nonzero only for the output locator. A window is never a display capture.
@property(nonatomic) CGDirectDisplayID lockedDisplay;
@property(nonatomic) CGRect lockedFrame;
@property(nonatomic) NSInteger outputLayer;
@end
@implementation CaptureTarget
@end

static SCShareableContent *currentContent() {
    __block SCShareableContent *result = nil;
    __block bool done = false;
    auto handle = ^(SCShareableContent *content, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!error) result = content;
                done = true;
            });
        };
    if (testWindow) {
        [SCShareableContent getCurrentProcessShareableContentWithCompletionHandler:handle];
    } else {
        [SCShareableContent getShareableContentExcludingDesktopWindows:YES
            onScreenWindowsOnly:YES completionHandler:handle];
    }
    return waitFor(^bool{ return done; }, 12) ? result : nil;
}

static NSString *shortLabel(NSString *value) {
    if (!value.length) return @"—";
    NSString *clean = [[value componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet]
                       componentsJoinedByString:@" "];
    if (clean.length <= 44) return clean;
    NSRange range = [clean rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,44)];
    return [[clean substringWithRange:range] stringByAppendingString:@"…"];
}

static NSString *const skydiveBundle = @"com.openai.sky.dive";

static NSArray<CaptureTarget *> *candidates(SCShareableContent *content, bool display) {
    NSMutableArray<CaptureTarget *> *choices = [NSMutableArray array];
    if (display) {
        for (SCDisplay *d in content.displays) {
            if (!d.displayID || CGRectIsEmpty(d.frame)) continue;
            CaptureTarget *item = [CaptureTarget new];
            item.displayID = d.displayID;
            item.size = d.frame.size;
            item.label = [NSString stringWithFormat:@"Экран #%u%@ · %.0f×%.0f · (%.0f, %.0f)",
                d.displayID, d.displayID == CGMainDisplayID() ? @" (основной)" : @"",
                item.size.width, item.size.height, d.frame.origin.x, d.frame.origin.y];
            [choices addObject:item];
        }
        return choices;
    }

    NSMutableArray<CaptureTarget *> *others = [NSMutableArray array];
    for (SCWindow *w in content.windows) {
        SCRunningApplication *app = w.owningApplication;
        if (!w.windowID || !w.onScreen || !app || app.processID <= 0 ||
            app.processID == NSProcessInfo.processInfo.processIdentifier || CGRectIsEmpty(w.frame)) continue;
        bool likely = [app.bundleIdentifier isEqualToString:skydiveBundle];
        CaptureTarget *item = [CaptureTarget new];
        item.owner = app.processID;
        item.bundle = app.bundleIdentifier ?: @"";
        item.windowID = w.windowID;
        item.size = w.frame.size;
        // Do not print private window titles into Terminal scrollback.
        NSString *title = graphical && w.title.length
            ? [@" · " stringByAppendingString:shortLabel(w.title)] : @"";
        item.label = [NSString stringWithFormat:@"%@%@ · #%u PID %d · %.0f×%.0f (%.0f, %.0f)%@",
            likely ? [NSString stringWithFormat:@"[Skydive · слой %ld] ", (long)w.windowLayer] : @"", shortLabel(app.applicationName), item.windowID, item.owner,
            item.size.width, item.size.height, w.frame.origin.x, w.frame.origin.y, title];
        [(likely ? choices : others) addObject:item];
    }
    [choices addObjectsFromArray:others];
    return choices;
}

// liveFilter and its callers run on the main thread. Never retain a window
// title or any OCR text in a diagnostic.
static NSString *sourceProblem = nil;

static NSString *lostSourceMessage() {
    return sourceProblem ?: @"Не удалось подтвердить выбранный источник.";
}

static SCContentFilter *unavailableSource(NSString *problem) {
    sourceProblem = problem;
    return nil;
}

// Match the same display, window and layer for the whole session.
static NSString *lockedOutputProblem(CaptureTarget *target, SCWindow *w, SCShareableContent *content) {
    if (!target.lockedDisplay) return nil;
    if (![target.bundle isEqual:skydiveBundle])
        return @"Не удалось подтвердить, что окно вывода принадлежит Skydive.";
    if (w.windowLayer != target.outputLayer)
        return [NSString stringWithFormat:@"Слой окна Skydive изменился с %ld на %ld.",
                (long)target.outputLayer, (long)w.windowLayer];
    for (SCDisplay *display in content.displays) {
        if (display.displayID != target.lockedDisplay) continue;
        if (!CGRectEqualToRect(display.frame, target.lockedFrame))
            return @"Изменились границы монитора, на котором был выбран вывод Skydive.";
        if (!CGRectEqualToRect(w.frame, target.lockedFrame))
            return @"Изменилось положение окна Skydive относительно выбранного монитора.";
        return nil;
    }
    return @"Монитора с выбранным окном Skydive больше нет в списке экранов macOS.";
}

static SCContentFilter *liveFilter(CaptureTarget *target, SCShareableContent *content,
                                   bool *missing = nullptr) {
    if (missing) *missing = !content;
    sourceProblem = nil;
    if (!content) return unavailableSource(@"Не удалось получить от macOS список источников для захвата.");
    if (!target) return nil;
    if (target.displayID) {
        for (SCDisplay *d in content.displays) {
            if (d.displayID != target.displayID) continue;
            if (!CGSizeEqualToSize(d.frame.size, target.size))
                return unavailableSource(@"Изменился размер выбранного экрана.");
            NSMutableArray<SCWindow *> *own = [NSMutableArray array];
            for (SCWindow *w in content.windows)
                if (w.owningApplication.processID == NSProcessInfo.processInfo.processIdentifier)
                    [own addObject:w];
            return [[SCContentFilter alloc] initWithDisplay:d excludingWindows:own];
        }
        return unavailableSource(@"Выбранного монитора больше нет в списке экранов macOS.");
    }
    for (SCWindow *w in content.windows) {
        if (w.windowID != target.windowID) continue;
        if (!w.onScreen) {
            if (missing) *missing = true;
            return unavailableSource(@"По данным macOS выбранное окно не отображается на экране.");
        }
        SCRunningApplication *app = w.owningApplication;
        if (!app || app.processID <= 0 || target.owner <= 0)
            return unavailableSource(@"macOS не подтвердила владельца выбранного окна.");
        if (testWindow && app.processID != NSProcessInfo.processInfo.processIdentifier)
            return unavailableSource(@"Найденное окно не принадлежит этой тестовой сессии.");
        if (![(app.bundleIdentifier ?: @"") isEqualToString:target.bundle])
            return unavailableSource(app.bundleIdentifier.length && target.bundle.length
                ? @"Теперь окно с этим номером принадлежит другому приложению."
                : @"Не удалось подтвердить идентификатор приложения выбранного окна.");
        bool sameSize = CGSizeEqualToSize(w.frame.size, target.size);
        if (!matchesWindow(w.windowID, app.processID, sameSize, target.windowID, target.owner)) {
            if (app.processID != target.owner)
                return unavailableSource(@"Окно с этим номером принадлежит другому процессу.");
            if (!sameSize)
                return unavailableSource([NSString stringWithFormat:@"Размер окна изменился с %g×%g до %g×%g.",
                    target.size.width, target.size.height, w.frame.size.width, w.frame.size.height]);
            return nil;
        }
        if (NSString *problem = lockedOutputProblem(target, w, content)) return unavailableSource(problem);
        return [[SCContentFilter alloc] initWithDesktopIndependentWindow:w];
    }
    // The on-screen list cannot distinguish minimization, closure and other causes.
    if (missing) *missing = true;
    return unavailableSource(@"Выбранного окна нет в списке видимых окон macOS.");
}

// During a reading session only, allow two brief retries for an absent
// window. No frame is captured while missing. Never retry identity changes.
static SCContentFilter *sessionFilter(CaptureTarget *target) {
    for (int attempt=0; attempt<3 && !stopped; ++attempt) {
        if (attempt) waitFor(^bool{ return false; }, 0.30);
        if (stopped) return nil;
        bool missing = false;
        SCContentFilter *filter = liveFilter(target,currentContent(),&missing);
        if (filter || !missing || ![target.bundle isEqual:skydiveBundle]) return filter;
    }
    return nil;
}

// Full native-resolution frame. Transfer a retain to ARC before leaving the
// screenshot callback, including when a timeout races with a late result.
static id captureFrame(SCContentFilter *filter) {
    SCStreamConfiguration *config = [SCStreamConfiguration new];
    config.showsCursor = NO;
    config.ignoreShadowsSingleWindow = YES;
    CGSize points = filter.contentRect.size;
    CGFloat scale = filter.pointPixelScale;
    if (!(points.width > 0 && points.height > 0 && scale > 0)) return nil;
    config.width = (size_t)std::ceil(points.width * scale);
    config.height = (size_t)std::ceil(points.height * scale);
    __block id frame = nil;
    __block bool done = false;
    [SCScreenshotManager captureImageWithFilter:filter configuration:config
        completionHandler:^(CGImageRef image, NSError *error) {
            id retained = image && !error ? CFBridgingRelease(CGImageRetain(image)) : nil;
            dispatch_async(dispatch_get_main_queue(), ^{ frame = retained; done = true; });
        }];
    return waitFor(^bool{ return done; }, 10) ? frame : nil;
}
