#pragma once
#import <AppKit/AppKit.h>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static bool graphical = false;
static bool verbose = false;
static bool testWindow = false;

static NSAlert *dialog(NSString *title, NSString *detail) {
    NSAlert *alert = [NSAlert new];
    alert.messageText = title;
    alert.informativeText = detail;
    return alert;
}

static int fail(NSString *message) {
    if (!stopped) {
        if (graphical) [dialog(@"Skydive Voice", message) runModal];
        else fprintf(stderr, "%s\n", message.UTF8String);
    }
    return stopped ? 0 : 1;
}

// A blank line is a deliberate default only where the prompt offers one.
enum { cancelChoice = -1, refreshChoice = -2, invalidChoice = -3 };
static int readNumber(int maximum, int fallback = invalidChoice, bool refresh = false) {
    char buf[64];
    if (stopped || !fgets(buf, sizeof buf, stdin)) return cancelChoice;
    char *newline = strchr(buf, '\n');
    if (!newline) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {}
        return invalidChoice;
    }
    *newline = 0;
    if (!buf[0]) return fallback;
    if (!strcmp(buf, "q")) return cancelChoice;
    if (refresh && !strcmp(buf, "r")) return refreshChoice;
    char *end = nullptr;
    errno = 0;
    long n = strtol(buf, &end, 10);
    return errno || *end || n < 1 || n > maximum ? invalidChoice : int(n-1);
}

// Two explicit actions and Cancel, shared by source and logging prompts.
static int ask(NSString *title, NSString *detail, NSString *first, NSString *second,
               bool secondDefault = false) {
    if (graphical) {
        NSAlert *alert = dialog(title, detail);
        [alert addButtonWithTitle:first];
        [alert addButtonWithTitle:second];
        [[alert addButtonWithTitle:@"Отмена"] setKeyEquivalent:@"\033"];
        NSModalResponse response = [alert runModal];
        if (response == NSAlertFirstButtonReturn) return 0;
        if (response == NSAlertSecondButtonReturn) return 1;
        return cancelChoice;
    }
    printf("%s\n%s\n1. %s\n2. %s\n", title.UTF8String, detail.UTF8String,
           first.UTF8String, second.UTF8String);
    for (;;) {
        printf("Выбор (Enter — %d, q — отмена) > ", secondDefault ? 2 : 1);
        int n = readNumber(2, secondDefault ? 1 : 0);
        if (n != invalidChoice) return n;
    }
}

static int pick(NSString *title, NSString *detail, NSArray<NSString *> *labels,
                bool refresh) {
    if (!graphical) {
        printf("%s\n%s\n", title.UTF8String, detail.UTF8String);
        for (NSUInteger i=0; i<labels.count; ++i)
            printf("%lu. %s\n", (unsigned long)(i+1), labels[i].UTF8String);
        for (;;) {
            printf("Номер (%sq — отмена) > ", refresh ? "r — обновить, " : "");
            int n = readNumber((int)labels.count, invalidChoice, refresh);
            if (n != invalidChoice) return n;
            puts("Выберите номер из списка.");
        }
    }

    NSAlert *alert = dialog(title, detail);
    NSPopUpButton *popup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0,0,560,28) pullsDown:NO];
    [popup addItemWithTitle:labels.count ? @"Выберите из списка…" : @"Список пуст"];
    for (NSUInteger i=0; i<labels.count; ++i)
        [popup addItemWithTitle:[NSString stringWithFormat:@"%lu. %@", (unsigned long)(i+1), labels[i]]];
    [popup selectItemAtIndex:0];
    alert.accessoryView = popup;
    [alert addButtonWithTitle:(refresh ? @"Далее" : @"Начать чтение")].enabled = labels.count > 0;
    if (refresh) [alert addButtonWithTitle:@"Обновить"];
    [[alert addButtonWithTitle:@"Отмена"] setKeyEquivalent:@"\033"];
    for (;;) {
        NSModalResponse response = [alert runModal];
        if (refresh && response == NSAlertSecondButtonReturn) return refreshChoice;
        if (response != NSAlertFirstButtonReturn) return cancelChoice;
        if (popup.indexOfSelectedItem > 0) return int(popup.indexOfSelectedItem-1);
        alert.informativeText = @"Сначала выберите строку в списке.";
    }
}

@interface ReadingPanel : NSObject <NSWindowDelegate>
@property(nonatomic, strong) NSWindow *window;
@property(nonatomic, strong) NSTextField *details;
@property(nonatomic, strong) NSTextField *state;
@property(nonatomic, strong) NSMutableArray<NSString *> *rows;
- (void)showForDisplay:(BOOL)display;
@end

@implementation ReadingPanel
- (void)stopReading:(id)sender { stopped = 1; }
- (void)windowWillClose:(NSNotification *)note { stopped = 1; }
- (void)toggle:(NSButton *)button {
    verbose = button.state == NSControlStateValueOn;
    [self.rows removeAllObjects];
    self.details.stringValue = @"";
    self.details.hidden = !verbose;
    NSRect frame = self.window.frame;
    CGFloat change = (verbose ? 178 : 66) - self.window.contentView.bounds.size.height;
    frame.origin.y -= change;
    frame.size.height += change;
    [self.window setFrame:frame display:YES];
}
- (void)showForDisplay:(BOOL)display {
    self.rows = [NSMutableArray array];
    self.window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,520,178)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    self.window.releasedWhenClosed = NO;
    self.window.title = display ? @"Skydive Voice · весь экран" : @"Skydive Voice · окно";
    self.window.delegate = self;
    NSView *view = self.window.contentView;
    NSTextField *label = [NSTextField labelWithString:@"Подготовка…"];
    self.state = label;
    label.frame = NSMakeRect(18,134,195,24);
    NSButton *logs = [NSButton checkboxWithTitle:@"Показывать логи" target:self action:@selector(toggle:)];
    logs.state = verbose ? NSControlStateValueOn : NSControlStateValueOff;
    logs.frame = NSMakeRect(210,133,170,26);
    NSButton *stop = [NSButton buttonWithTitle:@"Стоп" target:self action:@selector(stopReading:)];
    stop.frame = NSMakeRect(390,129,112,34);
    for (NSView *control in @[label, logs, stop]) {
        control.autoresizingMask = NSViewMinYMargin;
        [view addSubview:control];
    }
    self.details = [NSTextField wrappingLabelWithString:@""];
    self.details.font = [NSFont monospacedSystemFontOfSize:11 weight:NSFontWeightRegular];
    self.details.frame = NSMakeRect(18,8,484,106);
    [view addSubview:self.details];
    [self toggle:logs];
    [self.window center];
    [self.window makeKeyAndOrderFront:nil];
}
@end

static ReadingPanel *panel;
static void phase(NSString *label) {
    if (panel) panel.state.stringValue = label;
}
static void logEvent(NSString *message) {
    if (!verbose || stopped) return;
    if (!graphical) {
        fprintf(stderr, "%s\n", message.UTF8String);
        return;
    }
    if (panel.rows.count >= 5) [panel.rows removeObjectAtIndex:0];
    [panel.rows addObject:message];
    panel.details.stringValue = [panel.rows componentsJoinedByString:@"\n"];
}

// The capture loop is synchronous. Keep AppKit controls live while waiting for
// main-queue callbacks and OCR. NSRunLoop alone does not deliver window clicks.
static void serviceEvents() {
    if (!graphical && !testWindow) return;
    for (int i=0; !stopped && i<32; ++i) {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:NSDate.distantPast
                                              inMode:NSDefaultRunLoopMode dequeue:YES];
        if (!event) break;
        [NSApp sendEvent:event];
    }
    [NSApp updateWindows];
}
