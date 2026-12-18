// Test harness for the real picker. Interacts solely with our own NSAlert.
#define main readerEntry
#include "../Source/Reader.mm"
#undef main
#include <cassert>

static NSButton *buttonIn(NSView *view, NSString *title) {
    if ([view isKindOfClass:NSButton.class] && [((NSButton *)view).title isEqual:title])
        return (NSButton *)view;
    for (NSView *child in view.subviews) {
        NSButton *found = buttonIn(child,title);
        if (found) return found;
    }
    return nil;
}

static bool checkDialog(NSInteger index) {
    __block bool verified = false;
    NSTimer *click = [NSTimer timerWithTimeInterval:0.35 repeats:NO block:^(NSTimer *) {
        NSView *root = NSApp.modalWindow.contentView;
        NSButton *radio = buttonIn(root, voiceLabel(index));
        NSButton *initial = buttonIn(root, voiceLabel([allVoiceNames() indexOfObject:defaultVoice()]));
        NSButton *next = buttonIn(root, @"Тестовое окно");
        if (!radio || !initial || !next || ![root.window isVisible] || !initial.state ||
            !buttonIn(root, @"Прослушать") || !buttonIn(root, @"Выбрать источник…")) {
            [NSApp abortModal]; return;
        }
        if (radio != initial) [radio performClick:nil];
        verified = radio.state == NSControlStateValueOn;
        [next performClick:nil];
    }];
    [NSRunLoop.currentRunLoop addTimer:click forMode:NSModalPanelRunLoopMode];
    bool demo = false;
    NSString *name = chooseVoice(demo);
    [click invalidate];
    if (!verified || !demo || ![name isEqual:allVoiceNames()[index]]) return false;
    printf("GUI %s -> test window OK\n", name.UTF8String);
    return true;
}

int main() {
    @autoreleasepool {
        graphical = true;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        for (NSInteger i : {3, 4, 0, 1, 2}) if (!checkDialog(i)) return 1;
        assert([defaultVoice() isEqual:(qwenAvailable() ? @"Sohee" : @"Apple Voice")]);
        assert(isApple(allVoiceNames()[4]) && !isApple(@"Sohee"));
        assert([plainSpeech(@"[[rate 600]]") rangeOfString:@"["].location == NSNotFound);
        assert([languageFor(@"Проверка звука") isEqual:@"Russian"]);
        assert([languageFor(@"Тест Qwen") isEqual:@"Russian"]);
        assert([languageFor(@"Hello") isEqual:@"English"]);
        NSString *longText = [@"Один два три " stringByPaddingToLength:520 withString:@"Один два три " startingAtIndex:0];
        NSString *original = [longText stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
        NSArray<NSString *> *groups = chunks(original);
        assert(groups.count > 1 && [[groups componentsJoinedByString:@" "] isEqual:original]);
        for (NSString *chunk in groups) assert(chunk.length > 0 && chunk.length <= 170);
        Gate gate;
        assert(gate.poll("Проверка звука",0).empty());
        assert(gate.poll("Проверка звука",0.25)=="Проверка звука");
        assert(gate.poll("Проверка звука",0.50).empty());
        assert(gate.poll("Проверка звука окончена",0.75).empty());
        assert(gate.poll("Проверка звука окончена",1)=="окончена");
        assert(matchesWindow(12,21,true,12,21));
        assert(!matchesWindow(12,22,true,12,21));
        assert(!matchesWindow(13,21,true,12,21));
        assert(!matchesWindow(12,21,false,12,21));
        puts("Language selection, splitting, duplicate suppression and source matching OK");
    }
}
