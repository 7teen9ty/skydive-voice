// Synthetic metadata and evidence only. No AppKit launch, window query, OCR or speech.
#define main readerEntry
#include "../Source/Reader.mm"
#undef main

static unsigned checked = 0, failed = 0;
static void verifyRule(bool ok, int line) {
    ++checked;
    if (!ok) {
        ++failed;
        fprintf(stderr, "OutputRules.mm:%d failed\n", line);
    }
}
#define CHECK_OUTPUT(...) verifyRule((__VA_ARGS__), __LINE__)

static NSString *const expectedBundle = @"com.openai.sky.dive";
static constexpr pid_t syntheticOwner = 1900000001;
static constexpr CGWindowID firstID = 0x71000001;
static const CGRect externalFrame = CGRectMake(-1440, 80, 1440, 900);

static CaptureTarget *mockOutput(CGWindowID wid, NSInteger layer) {
    CaptureTarget *t = [CaptureTarget new];
    t.windowID = wid;
    t.owner = syntheticOwner;
    t.bundle = expectedBundle;
    t.outputLayer = layer;
    t.lockedFrame = externalFrame;
    t.lockedDisplay = 0x62000001;
    return t;
}

static void checkEligibility() {
    CGRect f = externalFrame;
    pid_t own = NSProcessInfo.processInfo.processIdentifier;
    CHECK_OUTPUT(eligibleOutput(expectedBundle, syntheticOwner, firstID, true, f, f));
    for (NSString *other in @[@"", @"Skydive", @"com.openai.sky.dive.helper",
                              @"xcom.openai.sky.dive", @"com.openai.sky.Dive", @"com.openai.skydive"])
        CHECK_OUTPUT(!eligibleOutput(other, syntheticOwner, firstID, true, f, f));
    CHECK_OUTPUT(!eligibleOutput(nil, syntheticOwner, firstID, true, f, f));
    for (pid_t pid : {-1, 0, own})
        CHECK_OUTPUT(!eligibleOutput(expectedBundle, pid, firstID, true, f, f));
    CHECK_OUTPUT(!eligibleOutput(expectedBundle, syntheticOwner, 0, true, f, f));
    CHECK_OUTPUT(!eligibleOutput(expectedBundle, syntheticOwner, firstID, false, f, f));
    for (CGRect other : {CGRectOffset(f, 1, 0), CGRectOffset(f, 0, -1), CGRectMake(-1440, 80, 1439, 900),
                         CGRectMake(-1440, 80, 1440, 899), CGRectMake(-1440, 80, 420, 44), CGRectZero})
        CHECK_OUTPUT(!eligibleOutput(expectedBundle, syntheticOwner, firstID, true, other, f));
    for (CGRect empty : {CGRectZero, CGRectMake(5, 5, 0, 10), CGRectMake(5, 5, 10, 0)})
        CHECK_OUTPUT(!eligibleOutput(expectedBundle, syntheticOwner, firstID, true, empty, empty));
}

static void checkSnapshots() {
    CaptureTarget *a = mockOutput(firstID, 102);
    CaptureTarget *b = mockOutput(firstID+1, 106);
    NSArray<CaptureTarget *> *before = @[a, b];
    CaptureTarget *copy = mockOutput(firstID, 102);
    copy.label = @"Different UI label";
    CHECK_OUTPUT(sameOutputs(before, @[mockOutput(firstID+1, 106), copy]));
    CHECK_OUTPUT(!sameOutputs(before, @[a]));
    CHECK_OUTPUT(!sameOutputs(before, @[a, b, mockOutput(firstID+2, 102)]));
    CHECK_OUTPUT(!sameOutputs(before, @[a, copy]));
    CHECK_OUTPUT(!sameOutputs(@[a, copy], before));
    for (int field = 0; field < 7; ++field) {
        CaptureTarget *changed = mockOutput(firstID, 102);
        switch (field) {
            case 0: changed.windowID = firstID+2; break;
            case 1: changed.owner = syntheticOwner+1; break;
            case 2: changed.bundle = @"com.openai.sky.dive.helper"; break;
            case 3: changed.outputLayer = 106; break;
            case 4: changed.lockedFrame = CGRectOffset(externalFrame, 10, 0); break;
            case 5: changed.lockedFrame = CGRectInset(externalFrame, 0, 1); break;
            case 6: changed.lockedDisplay = 0x62000002; break;
        }
        CHECK_OUTPUT(!sameOutputs(before, @[b, changed]));
        CHECK_OUTPUT(!sameOutputs(@[b, changed], before));
    }
}

static void checkEvidenceRules() {
    struct Example { OutputEvidence value; bool complete, quiet, stable; };
    const Example examples[] = {
        {{},                false, false, false},
        {{{-1, 0}, false},  false, false, false},
        {{{ 0,-1}, false},  false, false, false},
        {{{ 6,-1}, true},   false, false, false},
        {{{ 0, 0}, false},  true,  true,  false},
        {{{ 1, 0}, false},  true,  true,  false},
        {{{ 0, 1}, false},  true,  true,  false},
        {{{ 1, 1}, true},   true,  true,  false},
        {{{ 1, 2}, false},  true,  false, false},
        {{{ 2, 1}, false},  true,  false, false},
        {{{ 5, 5}, true},   true,  false, false},
        {{{ 6, 6}, false},  true,  false, false},
        {{{ 7, 6}, true},   true,  false, false},
        {{{ 6, 6}, true},   true,  false, true},
        {{{20,20}, true},   true,  false, true}
    };
    CHECK_OUTPUT(uniqueOutput({}) == -1);
    for (const auto &a : examples) {
        CHECK_OUTPUT(a.value.complete() == a.complete);
        CHECK_OUTPUT(a.value.quiet() == a.quiet);
        CHECK_OUTPUT(a.value.stable() == a.stable);
        CHECK_OUTPUT(uniqueOutput({a.value}) == (a.stable ? 0 : -1));
        for (const auto &b : examples) {
            int expected = a.stable && b.quiet ? 0 : b.stable && a.quiet ? 1 : -1;
            CHECK_OUTPUT(uniqueOutput({a.value, b.value}) == expected);
        }
    }
}

static void checkRecommendations() {
    CaptureTarget *a = mockOutput(firstID, 102);
    CaptureTarget *b = mockOutput(firstID+1, 106);
    const OutputEvidence text{{12, 12}, true}, blank{{0, 0}, false}, noise{{1, 0}, false};
    CHECK_OUTPUT(recommendedOutput(@[a, b], {text, blank}) == 0);
    CHECK_OUTPUT(recommendedOutput(@[b, a], {noise, text}) == 1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {blank, text}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {text, text}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {blank, noise}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {text, OutputEvidence{}}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {text}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b], {text, blank, noise}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[], {}) == -1);
    CaptureTarget *third = mockOutput(firstID+2, 102);
    CHECK_OUTPUT(recommendedOutput(@[a, b, third], {text, blank, text}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[a, b, third], {text, blank, OutputEvidence{}}) == -1);
    third.owner = syntheticOwner+1;
    CHECK_OUTPUT(recommendedOutput(@[a, b, third], {text, blank, noise}) == -1);
    CHECK_OUTPUT(recommendedOutput(@[third, b, a], {blank, noise, text}) == -1);
    for (NSInteger layer : {0, 101, 103, 104, 105, 106, 207})
        CHECK_OUTPUT(recommendedOutput(@[mockOutput(firstID, layer), b], {text, blank}) == -1);
}

static void checkConfirmation() {
    CaptureTarget *a = mockOutput(firstID, 102);
    CaptureTarget *b = mockOutput(firstID+1, 106);
    OutputScan first;
    first.items = @[a, b];
    first.match = a;
    first.sample = @"Проверка окна";
    OutputScan next = first;
    next.items = @[b, mockOutput(firstID, 102)];
    next.match = next.items[1];
    CHECK_OUTPUT(stillConfirmed(first, next));
    next.sample = @"Проверка речи";
    CHECK_OUTPUT(!stillConfirmed(first, next));
    next = first;
    next.match = b;
    CHECK_OUTPUT(!stillConfirmed(first, next));
    next = first;
    next.match = nil;
    CHECK_OUTPUT(!stillConfirmed(first, next));
    next = first;
    next.items = @[a, mockOutput(firstID+2, 106)];
    CHECK_OUTPUT(!stillConfirmed(first, next));
    next = first;
    next.sample = nil;
    CHECK_OUTPUT(!stillConfirmed(first, next));
    CHECK_OUTPUT(!stillConfirmed(OutputScan{}, OutputScan{}));
}

int main() {
    @autoreleasepool {
        checkEligibility();
        checkSnapshots();
        checkEvidenceRules();
        checkRecommendations();
        checkConfirmation();
        printf("checks=%u failed=%u\n", checked, failed);
        return failed ? 1 : 0;
    }
}
