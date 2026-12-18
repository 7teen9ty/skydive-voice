#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <Vision/Vision.h>
#include <csignal>
#include <cstdio>
#include <cmath>
#include "Gate.hpp"
#include "Languages.hpp"
#include <cstdlib>

static volatile sig_atomic_t stopped = 0;
static void interrupt(int) { stopped = 1; }
static double clockNow() { return NSProcessInfo.processInfo.systemUptime; }
// Only fixed labels and elapsed times go to stderr. Never retain the utterance.
@interface VoiceTiming : NSObject <NSSpeechSynthesizerDelegate>
@property(atomic) double submitted;
@end
@implementation VoiceTiming
- (void)speechSynthesizer:(NSSpeechSynthesizer *)sender
            willSpeakWord:(NSRange)range ofString:(NSString *)string {
    double t = self.submitted;
    if (t > 0) {
        self.submitted = 0;
        fprintf(stderr, "timing tts_first_word_ms=%.1f\n", 1000*(clockNow()-t));
    }
}
@end

static bool waitFor(bool (^ready)(void), double timeout) {
    double end = clockNow() + timeout;
    while (!stopped && !ready() && clockNow() < end) {
        @autoreleasepool {
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:std::min(0.04, end-clockNow())]];
        }
    }
    return !stopped && ready();
}

static NSArray<SCWindow *> *windows() {
    __block NSArray<SCWindow *> *result = nil;
    __block bool done = false;
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:YES
        completionHandler:^(SCShareableContent *content, NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                if (!error) result = content.windows;
                done = true;
            });
        }];
    return waitFor(^bool{ return done; }, 12) ? result : nil;
}

// Only the selected window enters the process. Keep only its crop for Vision.
static CGImageRef copyCrop(SCWindow *window, CGRect area) {
    SCContentFilter *filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:window];
    SCStreamConfiguration *config = [SCStreamConfiguration new];
    config.showsCursor = NO;
    config.ignoreShadowsSingleWindow = YES;
    config.width = (size_t)round(window.frame.size.width * 2);
    config.height = (size_t)round(window.frame.size.height * 2);
    __block id crop = nil;
    __block bool done = false;
    [SCScreenshotManager captureImageWithFilter:filter configuration:config
        completionHandler:^(CGImageRef image, NSError *error) {
            id part = nil;
            if (image && !error) {
                CGFloat sx = CGImageGetWidth(image)/window.frame.size.width;
                CGFloat sy = CGImageGetHeight(image)/window.frame.size.height;
                CGRect rect = CGRectApplyAffineTransform(area, CGAffineTransformMakeScale(sx,sy));
                part = CFBridgingRelease(CGImageCreateWithImageInRect(image, rect));
            }
            dispatch_async(dispatch_get_main_queue(), ^{ crop = part; done = true; });
        }];
    if (!waitFor(^bool{ return done; }, 10) || !crop) return nullptr;
    return CGImageRetain((__bridge CGImageRef)crop);
}

using Menu = std::vector<lang::Pair>;
static NSString *ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()]; }
static std::string utf(NSString *s) { return s.UTF8String ?: ""; }

static Menu catalog(VNRecognizeTextRequest *request) {
    Menu menu;
    NSArray<NSString *> *tags = [request supportedRecognitionLanguagesAndReturnError:nullptr];
    printf("Vision accurate, revision %lu\n",(unsigned long)request.revision);
    if (lang::state(tags!=nil,tags.count)!=lang::State::ready) {
        puts(tags ? "Vision не вернул языков." : "Ошибка запроса языков Vision.");
        return menu;
    }
    NSArray<NSString *> *ids = [[NSSpeechSynthesizer availableVoices]
        sortedArrayUsingSelector:@selector(compare:)];
    printf("Голосов AppKit: %lu. OCR → локаль голоса → идентификатор\n",(unsigned long)ids.count);
    NSMutableDictionary<NSString *, NSString *> *locales=[NSMutableDictionary dictionary];
    for (NSString *identifier in ids) {
        NSString *value=[NSSpeechSynthesizer attributesForVoice:identifier][NSVoiceLocaleIdentifier];
        if (value.length) locales[identifier]=value;
    }
    for (NSString *tag in tags) {
        size_t before = menu.size();
        for (NSString *identifier in ids) {
            NSString *locale = locales[identifier];
            if (!identifier.length || !lang::compatible(utf(tag),utf(locale))) continue;
            menu.push_back({utf(tag),utf(locale),utf(identifier)});
            printf("%zu. %s → %s → %s\n",menu.size(),tag.UTF8String,locale.UTF8String,identifier.UTF8String);
        }
        if (menu.size()==before) printf("— %s: нет подходящего голоса\n",tag.UTF8String);
    }
    return menu;
}

static NSSpeechSynthesizer *openVoice(const lang::Pair& pair) {
    NSString *identifier = ns(pair.id);
    if (![[NSSpeechSynthesizer availableVoices] containsObject:identifier]) return nil;
    NSSpeechSynthesizer *synth = [[NSSpeechSynthesizer alloc] initWithVoice:identifier];
    NSString *actual = [synth voice];
    if (!actual) return nil;
    NSString *locale = [NSSpeechSynthesizer attributesForVoice:actual][NSVoiceLocaleIdentifier];
    return lang::verified(pair,utf(actual),utf(locale)) ? synth : nil;
}

static NSArray<NSSpeechSynthesizer *> *selectVoices(VNRecognizeTextRequest *request, const Menu& menu) {
    int a=lang::first(menu,"ru-RU"), b=lang::first(menu,"en-US");
    if (a>=0 && b>=0) printf("Enter — ru/en (%d и %d), либо номер одной пары > ",a+1,b+1);
    else printf("Для ru/en не хватает OCR или голоса. Выберите номер одной пары > ");
    char buf[32];
    if (!fgets(buf,sizeof buf,stdin)) return nil;
    if (buf[0]!='\n') {
        char *end=nullptr;
        long index=strtol(buf,&end,10);
        if (*end!='\n' || index<1 || (size_t)index>menu.size()) return nil;
        a=int(index-1);
        b=-1;
    } else if (a<0 || b<0) return nil;
    NSMutableArray *voices=[NSMutableArray array];
    NSMutableArray *languages=[NSMutableArray array];
    for (int i : {a,b}) {
        if (i<0) continue;
        NSSpeechSynthesizer *synth=openVoice(menu[i]);
        if (!synth) { puts("Выбранный голос недоступен. Перезапустите и выберите другой."); return nil; }
        [voices addObject:synth];
        [languages addObject:ns(menu[i].ocr)];
        printf("OCR %s → %s\n",menu[i].ocr.c_str(),menu[i].id.c_str());
    }
    request.recognitionLanguages=languages;
    return voices;
}

static lang::Route routeText(NSString *phrase, bool dual) {
    std::u16string units(phrase.length,0);
    for (NSUInteger i=0; i<phrase.length; ++i) units[i]=[phrase characterAtIndex:i];
    return lang::choose(units,dual);
}

static NSString *recognize(CGImageRef image, VNRecognizeTextRequest *request) {
    VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
    if (![handler performRequests:@[request] error:nullptr] || !request.results) return nil;
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (VNRecognizedTextObservation *item in request.results) {
        VNRecognizedText *best = [item topCandidates:1].firstObject;
        if (best.confidence >= 0.4) [lines addObject:best.string];
    }
    return [lines componentsJoinedByString:@" "];
}

static CGPoint corner(const char *label) {
    printf("%s — наведите мышь без щелчка. Через 5 секунд точка будет выбрана.\n", label);
    waitFor(^bool{ return false; }, 5);
    NSPoint p = NSEvent.mouseLocation;
    return CGPointMake(p.x, NSMaxY(NSScreen.screens.firstObject.frame) - p.y);
}

static int run(NSArray<NSSpeechSynthesizer *> *voices, VoiceTiming *timing, VNRecognizeTextRequest *request) {
    if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) {
        puts("Разрешите запись экрана терминалу или reader в настройках конфиденциальности и перезапустите терминал.");
        return 1;
    }
    NSMutableArray<SCWindow *> *choices = [NSMutableArray array];
    puts("Выберите окно по приложению, размеру и координатам верхнего левого угла.");
    for (SCWindow *w in windows()) {
        CGRect f = w.frame;
        if (!w.owningApplication || f.size.width < 40 || f.size.height < 20) continue;
        [choices addObject:w];
        printf("%lu. %s  %.0fx%.0f  (%.0f, %.0f)\n", (unsigned long)choices.count,
            w.owningApplication.applicationName.UTF8String ?: "?", f.size.width, f.size.height,
            f.origin.x, f.origin.y);
    }
    if (!choices.count) { puts("Нет доступных окон. Проверьте разрешение записи экрана."); return 1; }
    printf("Номер окна > ");
    char buf[48], extra;
    int index;
    if (!fgets(buf,sizeof buf,stdin) || sscanf(buf,"%d %c",&index,&extra)!=1 ||
        index < 1 || (NSUInteger)index > choices.count) return 1;
    SCWindow *target = choices[index-1];
    CGRect frame = target.frame;
    CGPoint a = corner("Верхний левый угол текста");
    if (stopped) return 0;
    CGPoint b = corner("Нижний правый угол текста");
    if (stopped) return 0;
    CGRect selection = CGRectMake(a.x,a.y,b.x-a.x,b.y-a.y);
    if (b.x-a.x < 16 || b.y-a.y < 10 || !CGRectContainsRect(frame,selection)) {
        puts("Область должна быть внутри выбранного окна. Повторите запуск."); return 1;
    }
    CGRect area = CGRectOffset(selection,-frame.origin.x,-frame.origin.y);
    printf("Область внутри окна (%.0f, %.0f), %.0fx%.0f. Начать? [y/N] ",
        area.origin.x,area.origin.y,area.size.width,area.size.height);
    if (!fgets(buf,sizeof buf,stdin) || buf[0]!='y') return 0;
    puts("Читаю. Для остановки нажмите Ctrl+C в этом терминале.");
    Gate gate;
    double previousStart = 0;
    bool detected = false;
    while (!stopped) {
        @autoreleasepool {
            double start = clockNow();
            SCWindow *live = nil;
            for (SCWindow *w in windows()) {
                if (matchesWindow(w.windowID, w.owningApplication.processID,
                                  CGSizeEqualToSize(w.frame.size,frame.size),
                                  target.windowID, target.owningApplication.processID)) { live = w; break; }
            }
            if (stopped) break;
            if (!live) { puts("Окно недоступно или изменило размер. Повторите запуск."); return 1; }
            double found = clockNow();
            CGImageRef image = copyCrop(live,area);
            if (stopped) { if (image) CGImageRelease(image); break; }
            if (!image) { puts("Захват недоступен. Проверьте разрешение и окно."); return 1; }
            double captured = clockNow();
            NSString *line = recognize(image,request);
            double recognized = clockNow();
            CGImageRelease(image);
            if (lang::state(line!=nil,line.length)==lang::State::failure) { puts("Ошибка Vision. Остановлено. Попробуйте одну пару."); return 1; }
            if (line.length && !detected) { puts("Vision обнаружил текст."); detected = true; }
            bool busy = false;
            for (NSSpeechSynthesizer *synth in voices) busy |= synth.isSpeaking;
            std::string delta = gate.poll(line.UTF8String,recognized,busy);
            if (timing) {
                fprintf(stderr, "timing period_ms=%.1f lookup_ms=%.1f capture_ms=%.1f ocr_ms=%.1f busy=%d\n",
                        previousStart ? 1000*(start-previousStart) : 0,
                        1000*(found-start),1000*(captured-found),1000*(recognized-captured),int(busy));
                previousStart = start;
            }
            if (!stopped && !delta.empty()) {
                NSString *phrase = [NSString stringWithUTF8String:delta.c_str()];
                auto route = routeText(phrase,voices.count==2);
                if (route==lang::Route::skip) {
                    puts("Фрагмент пропущен. Для смешанного текста выберите одну пару.");
                    waitFor(^bool{ return false; },restSeconds(clockNow()-start));
                    continue;
                }
                NSSpeechSynthesizer *voice = voices[route==lang::Route::secondary ? 1 : 0];
                // Keep OCR from issuing embedded speech commands.
                phrase = [phrase stringByReplacingOccurrencesOfString:@"[" withString:@" "];
                double submitted = clockNow();
                timing.submitted = submitted;
                if (![voice startSpeakingString:phrase]) {
                    puts("Не удалось запустить системное чтение."); return 1;
                }
                if (timing) fprintf(stderr, "timing stable_ms=%.1f busy_wait_ms=%.1f tts_call_ms=%.1f\n",
                                    1000*gate.stableWait,1000*gate.voiceWait,1000*(clockNow()-submitted));
            }
            waitFor(^bool{ return false; },restSeconds(clockNow()-start));
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setbuf(stdout,nullptr);
        struct sigaction action{};
        action.sa_handler = interrupt;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT,&action,nullptr);
        sigaction(SIGTERM,&action,nullptr);
        [NSApplication sharedApplication];
        VNRecognizeTextRequest *request=[VNRecognizeTextRequest new];
        request.recognitionLevel=VNRequestTextRecognitionLevelAccurate;
        request.usesLanguageCorrection=YES;
        request.automaticallyDetectsLanguage=NO;
        Menu menu=catalog(request);
        if (menu.empty()) { puts("Нет доступных пар. Захват не начат."); return 1; }
        std::string mode=argc>1 ? argv[1] : "start";
        if (mode=="list") return 0;
        NSArray<NSSpeechSynthesizer *> *voices=selectVoices(request,menu);
        if (!voices.count || stopped) { puts("Выбор отменён."); return 1; }
        int status=0;
        if (mode=="demo") {
            for (NSSpeechSynthesizer *synth in voices) {
                if (stopped || ![synth startSpeakingString:@"1, 2, 3."] ||
                    !waitFor(^bool{ return !synth.isSpeaking; },30)) { status=1; break; }
            }
        } else {
            VoiceTiming *timing __attribute__((objc_precise_lifetime)) = nil;
            if (mode=="timing") timing=[VoiceTiming new];
            for (NSSpeechSynthesizer *synth in voices) synth.delegate=timing;
            status=run(voices,timing,request);
        }
        for (NSSpeechSynthesizer *synth in voices) {
            synth.delegate=nil;
            [synth stopSpeaking];
        }
        return stopped ? 0 : status;
    }
}
