#pragma once
#include <vector>

// Skydive currently puts its output on this layer. Treat a changed layout
// conservatively. Layer alone is never evidence that a window contains text.
static constexpr NSInteger observedOutputLayer = 102;

static bool eligibleOutput(NSString *bundle, pid_t pid, CGWindowID wid, bool onScreen,
                           CGRect frame, CGRect display) {
    return [bundle isEqualToString:skydiveBundle] && pid > 0 &&
           pid != NSProcessInfo.processInfo.processIdentifier && wid != 0 && onScreen &&
           !CGRectIsEmpty(frame) && CGRectEqualToRect(frame, display);
}

// Return nil for unverified metadata, [] for a valid list with no overlays.
static NSArray<CaptureTarget *> *outputWindows(SCShareableContent *content) {
    if (!content.displays.count) return nil;
    NSMutableArray<CaptureTarget *> *result = [NSMutableArray array];
    for (SCWindow *window in content.windows) {
        SCRunningApplication *app = window.owningApplication;
        if (![app.bundleIdentifier isEqualToString:skydiveBundle]) continue;
        bool matched = false;
        for (SCDisplay *display in content.displays) {
            if (!eligibleOutput(app.bundleIdentifier, app.processID, window.windowID,
                                window.onScreen, window.frame, display.frame)) continue;
            if (matched) return nil; // Mirrored displays with indistinguishable geometry.
            matched = true;
            NSRunningApplication *process =
                [NSRunningApplication runningApplicationWithProcessIdentifier:app.processID];
            if (!display.displayID || ![process.bundleIdentifier isEqualToString:skydiveBundle] ||
                process.terminated) return nil;
            CaptureTarget *item = [CaptureTarget new];
            item.owner = app.processID;
            item.windowID = window.windowID;
            item.bundle = app.bundleIdentifier;
            item.lockedDisplay = display.displayID;
            item.lockedFrame = window.frame;
            item.size = window.frame.size;
            item.outputLayer = window.windowLayer;
            item.label = [NSString stringWithFormat:@"Skydive · окно #%u · слой %ld · %.0f×%.0f · экран #%u",
                          item.windowID, (long)item.outputLayer, item.size.width, item.size.height,
                          item.lockedDisplay];
            [result addObject:item];
        }
    }
    return result;
}

static bool sameOutputs(NSArray<CaptureTarget *> *before, NSArray<CaptureTarget *> *after) {
    if (!before || !after || before.count != after.count) return false;
    NSMutableSet<NSNumber *> *ids = [NSMutableSet set];
    for (CaptureTarget *a in before) {
        if ([ids containsObject:@(a.windowID)]) return false;
        [ids addObject:@(a.windowID)];
        bool found = false;
        for (CaptureTarget *b in after) {
            if (a.windowID != b.windowID) continue;
            if (a.owner != b.owner || ![a.bundle isEqualToString:b.bundle] ||
                a.lockedDisplay != b.lockedDisplay || a.outputLayer != b.outputLayer ||
                !CGRectEqualToRect(a.lockedFrame,b.lockedFrame)) return false;
            found = true;
            break;
        }
        if (!found) return false;
    }
    return true;
}

struct OutputEvidence {
    int counts[2] = {-1, -1};
    bool repeated = false;
    bool complete() const { return counts[0] >= 0 && counts[1] >= 0; }
    bool quiet() const { return complete() && counts[0] <= 1 && counts[1] <= 1; }
    bool stable() const { return repeated && counts[0] >= 6 && counts[0] == counts[1]; }
};

// All observations count against "quiet", even low-confidence ones. Only
// identical text meeting the reader's OCR cutoff can establish a match.
static OutputEvidence inspectOutput(CaptureTarget *target, NSString *__strong *sample = nullptr) {
    OutputEvidence evidence;
    if (!target.windowID || target.displayID) return evidence;
    NSString *previous = nil;
    for (int i = 0; i < 2 && !stopped; ++i) {
        @autoreleasepool {
            if (i) waitFor(^bool{ return false; }, 0.25);
            if (stopped) return evidence;
            SCContentFilter *filter = liveFilter(target, currentContent());
            if (!filter) return evidence;
            id frame = captureFrame(filter);
            if (!frame) return evidence;
            VNRecognizeTextRequest *request = textRequest();
            NSString *text = request ? readOutputFrame(frame, request) : nil;
            if (!text) return evidence;
            NSMutableString *key = [NSMutableString string];
            bool confident = true;
            for (VNRecognizedTextObservation *item in request.results) {
                VNRecognizedText *best = [item topCandidates:1].firstObject;
                if (!best) return evidence;
                NSString *part = [[best.string.lowercaseString componentsSeparatedByCharactersInSet:
                    NSCharacterSet.alphanumericCharacterSet.invertedSet] componentsJoinedByString:@""];
                if (part.length && best.confidence < minReadableConfidence) confident = false;
                [key appendString:part];
            }
            evidence.counts[i] = (int)key.length;
            if (confident && i == 0) previous = [key copy];
            if (confident && i == 1) evidence.repeated = [previous isEqualToString:key];
            if (sample && evidence.stable()) *sample = text;
        }
    }
    return evidence;
}

static int uniqueOutput(const std::vector<OutputEvidence>& evidence) {
    int index = -1;
    for (size_t i = 0; i < evidence.size(); ++i) {
        if (evidence[i].quiet()) continue;
        if (index >= 0 || !evidence[i].stable()) return -1;
        index = (int)i;
    }
    return index;
}

static int recommendedOutput(NSArray<CaptureTarget *> *items,
                             const std::vector<OutputEvidence>& evidence) {
    if (items.count != evidence.size()) return -1;
    int index = uniqueOutput(evidence);
    if (index < 0 || items[index].outputLayer != observedOutputLayer) return -1;
    for (CaptureTarget *item in items)
        if (item.owner != items[index].owner) return -1;
    return index;
}

struct OutputScan {
    NSArray<CaptureTarget *> *items = nil;
    std::vector<OutputEvidence> evidence;
    CaptureTarget *match = nil;
    NSString *reason = nil;
    NSString *sample = nil; // Only for local confirmation. Never include in reports.
};

static OutputScan findOutput() {
    OutputScan scan;
    scan.items = outputWindows(currentContent());
    if (!scan.items) {
        scan.reason = @"Не удалось однозначно сопоставить окна, их владельца и мониторы.";
    } else if (!scan.items.count) {
        scan.reason = @"Нет видимого окна Skydive размером с монитор.";
    } else {
        NSString *sample = nil;
        for (CaptureTarget *target in scan.items) {
            if (stopped) break;
            scan.evidence.push_back(inspectOutput(target, &sample));
        }
        int index = recommendedOutput(scan.items,scan.evidence);
        if (stopped || !sameOutputs(scan.items,outputWindows(currentContent())))
            scan.reason = @"Во время проверки изменился список окон или мониторов.";
        else if (index >= 0) {
            scan.match = scan.items[index];
            scan.sample = sample; // A match requires exactly one stable result.
        } else if (uniqueOutput(scan.evidence) >= 0)
            scan.reason = @"Текст найден, но слой или процесс Skydive не удалось однозначно подтвердить.";
        else
            scan.reason = @"Нужен один источник с устойчивым текстом. Остальные окна должны быть пустыми.";
    }
    return scan;
}

// Refuse replacement, including a different line on an otherwise identical window.
static bool stillConfirmed(const OutputScan& first, const OutputScan& next) {
    return first.match && next.match && first.match.windowID == next.match.windowID &&
        sameOutputs(first.items, next.items) && first.sample.length &&
        [first.sample isEqualToString:next.sample];
}

static NSString *outputReport(const OutputScan& scan) {
    NSMutableArray<NSString *> *rows = [NSMutableArray array];
    if (scan.reason) [rows addObject:scan.reason];
    for (size_t i = 0; i < scan.evidence.size(); ++i) {
        const auto &e = scan.evidence[i];
        NSString *state = !e.complete() ? @"ошибка захвата или OCR" :
            e.stable() ? @"текст совпал" : e.quiet() ? @"нет строки" : @"текст не подтверждён";
        NSString *counts = e.complete() ? [NSString stringWithFormat:@" (%d, %d)",
                                           e.counts[0],e.counts[1]] : @"";
        [rows addObject:[NSString stringWithFormat:@"#%u · слой %ld · %@%@",
                         scan.items[i].windowID, (long)scan.items[i].outputLayer, state, counts]];
    }
    return [rows componentsJoinedByString:@"\n"];
}

static int diagnoseSkydive() {
    if (!CGPreflightScreenCaptureAccess()) return fail(@"Нет доступа к записи экрана.");
    double start = clockNow();
    OutputScan scan = findOutput();
    printf("%s\n", outputReport(scan).UTF8String);
    if (scan.match) printf("Подтверждено · %s\n", scan.match.label.UTF8String);
    else puts("Ничего не выбрано.");
    printf("Время поиска %.3f с\n",clockNow()-start);
    return scan.match ? 0 : 3;
}
