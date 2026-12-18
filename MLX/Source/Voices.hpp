#pragma once
#import <AVFoundation/AVFoundation.h>
#include <poll.h>
#include <unistd.h>

static NSArray<NSString *> *voiceNames() {
    return @[@"Vivian", @"Serena", @"Ono_Anna", @"Sohee"];
}

// The local Qwen worker accepts only the four names above.
static NSArray<NSString *> *allVoiceNames() {
    return [voiceNames() arrayByAddingObject:@"Apple Voice"];
}

static bool isApple(NSString *speaker) { return [speaker isEqualToString:@"Apple Voice"]; }

// Finder uses Application Support. CLI users can point at their own trusted
// Python environment and model without storing machine paths in the app.
static NSString *speechDirectory(NSString *key, NSString *folder) {
    NSString *custom = NSProcessInfo.processInfo.environment[key];
    if (custom.length) return custom.isAbsolutePath ? custom : nil;
    NSURL *root = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                       inDomains:NSUserDomainMask].firstObject;
    return [root.path stringByAppendingPathComponent:folder];
}

static NSString *qwenHome() {
    return speechDirectory(@"SKYDIVE_QWEN_HOME", @"Skydive Voice/Qwen");
}

static NSString *mlxHome() {
    return speechDirectory(@"SKYDIVE_MLX_HOME", @"Skydive Voice/MLX");
}

static bool qwenAvailable() {
    NSString *base = qwenHome();
    NSFileManager *fs = NSFileManager.defaultManager;
    return base && mlxHome() && [fs isExecutableFileAtPath:@"/usr/bin/sandbox-exec"] &&
        [fs isExecutableFileAtPath:[mlxHome() stringByAppendingPathComponent:@".venv/bin/python"]] &&
        [fs isReadableFileAtPath:[base stringByAppendingPathComponent:@"model/model.safetensors"]] &&
        [fs isReadableFileAtPath:[base stringByAppendingPathComponent:@"model/speech_tokenizer/model.safetensors"]];
}

// A configured model starts on Sohee. A fresh Apple-only installation has
// an explicit usable selection, with no substitution after a user choice.
static NSString *defaultVoice() { return qwenAvailable() ? @"Sohee" : @"Apple Voice"; }

static NSURL *previewURL(NSUInteger index) {
    NSString *file = [NSString stringWithFormat:@"Previews/%02lu-%@.wav",
                       (unsigned long)(index+1), voiceNames()[index]];
    NSString *path = [NSBundle.mainBundle.bundlePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:file];
    return path && [NSFileManager.defaultManager isReadableFileAtPath:path]
        ? [NSURL fileURLWithPath:path] : nil;
}

static NSString *voiceLabel(NSUInteger index) {
    if (isApple(allVoiceNames()[index])) return @"Apple Voice — системный голос macOS";
    NSArray<NSString *> *languages = @[@"китайский", @"китайский", @"японский", @"корейский"];
    return [NSString stringWithFormat:@"Qwen · %@ — %@", voiceNames()[index], languages[index]];
}

@interface VoicePicker : NSObject <AVAudioPlayerDelegate, NSSpeechSynthesizerDelegate>
@property(nonatomic, strong) NSMutableArray<NSButton *> *choices;
@property(nonatomic, strong) NSMutableArray<NSButton *> *previews;
@property(nonatomic, strong) NSButton *stopButton;
@property(nonatomic, strong) NSTextField *status;
@property(nonatomic, strong) AVAudioPlayer *player;
@property(nonatomic, strong) NSSpeechSynthesizer *applePreview;
- (NSView *)makeView;
- (NSString *)selection;
- (void)stopPreview:(id)sender;
- (void)playIndex:(NSUInteger)index;
@end

@implementation VoicePicker
- (void)stopPreview:(id)sender {
    self.applePreview.delegate = nil;
    [self.applePreview stopSpeaking];
    self.applePreview = nil;
    self.player.delegate = nil;
    [self.player stop];
    self.player = nil;
    self.stopButton.enabled = NO;
    self.status.stringValue = @"";
}

- (void)speechSynthesizer:(NSSpeechSynthesizer *)sender didFinishSpeaking:(BOOL)finished {
    if (sender != self.applePreview) return;
    sender.delegate = nil;
    self.applePreview = nil;
    self.stopButton.enabled = NO;
    self.status.stringValue = finished ? @"" : @"Пример Apple Voice прерван.";
}

- (void)audioPlayerDidFinishPlaying:(AVAudioPlayer *)player successfully:(BOOL)ok {
    if (self.player != player) return;
    [self stopPreview:nil];
    if (!ok) self.status.stringValue = @"Ошибка воспроизведения.";
}

- (void)playIndex:(NSUInteger)index {
    [self stopPreview:nil];
    NSString *name = allVoiceNames()[index];
    BOOL started;
    if (isApple(name)) {
        self.applePreview = systemAppleVoice();
        self.applePreview.delegate = self;
        started = [self.applePreview startSpeakingString:@"Здравствуйте! Это пример системного голоса Apple. Как вам звучание?"];
    } else {
        NSURL *url = previewURL(index);
        if (url) self.player = [[AVAudioPlayer alloc] initWithContentsOfURL:url error:nullptr];
        self.player.delegate = self;
        started = [self.player play];
    }
    if (!started) {
        [self stopPreview:nil];
        NSString *message = isApple(name) ? @"Не удалось проиграть Apple Voice." :
            @"Нет примера Qwen. См. bash voice previews-mlx.";
        if (self.status) self.status.stringValue = message;
        else fprintf(stderr, "%s\n", message.UTF8String);
        return;
    }
    self.status.stringValue = [NSString stringWithFormat:@"Сейчас звучит %@", name];
    self.stopButton.enabled = YES;
}

- (void)preview:(NSButton *)sender { [self playIndex:sender.tag]; }

- (void)selectVoice:(NSButton *)sender {
    [self stopPreview:nil];
    for (NSButton *button in self.choices)
        button.state = button == sender ? NSControlStateValueOn : NSControlStateValueOff;
}

- (NSString *)selection {
    for (NSButton *button in self.choices)
        if (button.state == NSControlStateValueOn) return allVoiceNames()[button.tag];
    return nil;
}

- (NSView *)makeView {
    NSArray<NSString *> *names = allVoiceNames();
    NSView *view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 480, 42 + 37*names.count)];
    self.choices = [NSMutableArray array];
    self.previews = [NSMutableArray array];
    for (NSUInteger i=0; i<names.count; ++i) {
        CGFloat y = 41 + 37*(names.count-1-i);
        NSButton *choice = [NSButton radioButtonWithTitle:voiceLabel(i) target:self action:@selector(selectVoice:)];
        choice.frame = NSMakeRect(0, y+5, 320, 24);
        choice.tag = i;
        choice.state = [names[i] isEqualToString:defaultVoice()] ? NSControlStateValueOn : NSControlStateValueOff;
        [self.choices addObject:choice];
        [view addSubview:choice];
        NSButton *preview = [NSButton buttonWithTitle:@"Прослушать" target:self action:@selector(preview:)];
        preview.frame = NSMakeRect(330, y, 150, 32);
        preview.tag = i;
        if (!isApple(names[i]) && !previewURL(i)) {
            preview.enabled = NO;
            preview.toolTip = @"Создайте примеры командой bash voice previews-mlx. Для чтения они не нужны.";
        }
        preview.accessibilityLabel = [@"Прослушать " stringByAppendingString:names[i]];
        [self.previews addObject:preview];
        [view addSubview:preview];
    }
    self.status = [NSTextField labelWithString:@""];
    self.status.frame = NSMakeRect(0, 5, 325, 22);
    [view addSubview:self.status];
    self.stopButton = [NSButton buttonWithTitle:@"Остановить" target:self action:@selector(stopPreview:)];
    self.stopButton.frame = NSMakeRect(330, 0, 150, 32);
    self.stopButton.enabled = NO;
    [view addSubview:self.stopButton];
    return view;
}
@end

static NSString *chooseVoice(bool &demo) {
    demo = false;
    VoicePicker *picker = [VoicePicker new];
    if (graphical) {
        NSAlert *alert = dialog(@"Выберите голос · MLX",
            qwenAvailable() ? @"Qwen читает числа словами и воспроизводит речь по мере синтеза. Указан родной язык голоса. "
                             "Прослушивание не меняет выбор." :
                              @"Apple Voice использует голос macOS. Для Qwen нужны MLX Audio и "
                               "локальная модель. См. MLX/README.md.");
        alert.accessoryView = [picker makeView];
        [alert addButtonWithTitle:@"Выбрать источник…"];
        [alert addButtonWithTitle:@"Тестовое окно"];
        [[alert addButtonWithTitle:@"Отмена"] setKeyEquivalent:@"\033"];
        NSModalResponse result = [alert runModal];
        [picker stopPreview:nil];
        if (stopped || (result != NSAlertFirstButtonReturn && result != NSAlertSecondButtonReturn)) return nil;
        demo = result == NSAlertSecondButtonReturn;
        return picker.selection;
    }

    NSArray<NSString *> *names = allVoiceNames();
    puts("Голоса Qwen · MLX и системный голос Apple");
    for (NSUInteger i=0; i<names.count; ++i)
        printf("%lu. %s\n", (unsigned long)(i+1), voiceLabel(i).UTF8String);
    if (!qwenAvailable()) puts("Qwen не настроена. Доступен Apple Voice. См. MLX/README.md.");
    puts("p1…p5 — прослушать, s — остановить. Пример не меняет выбор.\n"
         "t — тестовое окно с голосом по умолчанию, t1…t5 — с указанным голосом.");
    while (!stopped) {
        printf("Выбор источника — Enter (%s) или 1…5, q — выход > ", defaultVoice().UTF8String);
        fflush(stdout);
        // Keep preview callbacks running while the Terminal user can still type s or q.
        struct pollfd inputFD = {STDIN_FILENO, POLLIN, 0};
        if (isatty(inputFD.fd)) {
            while (!stopped && (picker.applePreview || picker.player) && poll(&inputFD, 1, 0) == 0) {
                @autoreleasepool {
                    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.04]];
                }
            }
        }
        char input[64];
        if (stopped || !fgets(input, sizeof input, stdin)) break;
        [picker stopPreview:nil];
        char *end = strchr(input, '\n');
        if (!end) {
            int c;
            while ((c = getchar()) != '\n' && c != EOF) {}
            continue;
        }
        *end = 0;
        if (stopped || !strcmp(input, "q")) break;
        if (!strcmp(input, "s")) continue;
        if (!input[0] || !strcmp(input, "t")) {
            demo = input[0] == 't';
            return defaultVoice();
        }
        bool preview = input[0] == 'p', test = input[0] == 't';
        const char *digit = input + (preview || test);
        if (*digit < '1' || *digit > '5' || digit[1]) continue;
        NSUInteger index = *digit - '1';
        if (preview) { [picker playIndex:index]; continue; }
        demo = test;
        return names[index];
    }
    [picker stopPreview:nil];
    return nil;
}

// Exercise the actual controls without showing a modal dialog or driving other apps.
static bool checkVoices() {
    if (!qwenAvailable()) return false;
    VoicePicker *picker = [VoicePicker new];
    NSView *view __attribute__((objc_precise_lifetime)) = [picker makeView];
    NSArray<NSString *> *files = @[@"01-Vivian.wav", @"02-Serena.wav", @"03-Ono_Anna.wav", @"04-Sohee.wav"];
    if (!view || ![picker.selection isEqualToString:@"Sohee"] || voiceNames().count != files.count ||
        picker.choices.count != files.count + 1 || picker.previews.count != picker.choices.count) return false;
    NSButton *apple = picker.choices.lastObject;
    [apple sendAction:apple.action to:apple.target];
    if (!isApple(picker.selection) || picker.applePreview || picker.player) return false;
    NSButton *sohee = picker.choices[3];
    [sohee sendAction:sohee.action to:sohee.target];
    if (![picker.selection isEqualToString:@"Sohee"] || picker.applePreview || picker.player) return false;
    puts("Apple Voice ↔ Qwen Sohee OK");
    NSButton *systemPreview = picker.previews.lastObject;
    [systemPreview sendAction:systemPreview.action to:systemPreview.target];
    if (!picker.applePreview || !picker.stopButton.enabled || ![picker.selection isEqual:defaultVoice()])
        return false;
    double deadline = clockNow() + 15;
    while (picker.applePreview && !stopped && clockNow() < deadline) {
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.04]];
    }
    if (picker.applePreview || picker.stopButton.enabled || picker.status.stringValue.length || stopped) {
        [picker stopPreview:nil];
        return false;
    }
    puts("Apple Voice live preview OK");
    for (NSUInteger i=0; i<files.count && !stopped; ++i) {
        NSString *before = picker.selection;
        NSButton *preview = picker.previews[i];
        [preview sendAction:preview.action to:preview.target];
        AVAudioPlayer *player = picker.player;
        bool ok = [picker.selection isEqualToString:before] && player.isPlaying &&
                  [player.url.lastPathComponent isEqualToString:files[i]] && picker.stopButton.enabled;
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.15]];
        ok = ok && player.isPlaying && player.currentTime > 0;
        NSButton *choice = picker.choices[i];
        if (i % 2 == 0) [picker.stopButton sendAction:picker.stopButton.action to:picker.stopButton.target];
        bool stoppedByButton = i % 2 != 0 || !player.isPlaying;
        [choice sendAction:choice.action to:choice.target];
        ok = ok && stoppedByButton && !player.isPlaying && !picker.player && !picker.stopButton.enabled &&
             [picker.selection isEqualToString:[files[i].stringByDeletingPathExtension substringFromIndex:3]];
        [picker stopPreview:nil];
        printf("Qwen %s %s\n", files[i].UTF8String, ok ? "OK" : "FAIL");
        if (!ok) return false;
    }
    return !stopped;
}
