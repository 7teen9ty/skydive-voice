#import <AppKit/AppKit.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <Vision/Vision.h>
#include <csignal>
#include <cstdio>
#include <cmath>
#include "../../Gate.hpp"
#include <cstdlib>
#include <algorithm>

static volatile sig_atomic_t stopped = 0;
static void interrupt(int) { stopped = 1; }
static double clockNow() { return NSProcessInfo.processInfo.systemUptime; }
#include "Interface.hpp"

// Keep the system voice API used by Skydive Voice.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#include "AppleVoice.hpp"
#include "Voices.hpp"
#pragma clang diagnostic pop

static bool waitFor(bool (^ready)(void), double timeout) {
    double end = clockNow() + timeout;
    while (!stopped && !ready() && clockNow() < end) {
        @autoreleasepool {
            serviceEvents();
            if (stopped) break;
            [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:std::min(0.04, end-clockNow())]];
        }
    }
    serviceEvents();
    return !stopped && ready();
}

#include "Capture.hpp"

#include "Qwen.hpp"
#include "ControlWindow.hpp"

static constexpr float minReadableConfidence = 0.4f;

static NSString *recognize(CGImageRef image, VNRecognizeTextRequest *request) {
    VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCGImage:image options:@{}];
    if (![handler performRequests:@[request] error:nullptr] || !request.results) return nil;
    NSMutableArray<NSString *> *lines = [NSMutableArray array];
    for (VNRecognizedTextObservation *item in request.results) {
        VNRecognizedText *best = [item topCandidates:1].firstObject;
        if (best.confidence >= minReadableConfidence) [lines addObject:best.string];
    }
    return [lines componentsJoinedByString:@"\n"];
}

#include "Overlay.hpp"

static NSString *readFrame(id frame, VNRecognizeTextRequest *request, bool overlay = false) {
    // Don't block the Stop button during Vision's synchronous full-frame OCR.
    __block NSString *result = nil;
    __block bool done = false;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            id input = overlay ? preparedOverlay(frame) : frame;
            NSString *text = recognize((__bridge CGImageRef)input, request);
            dispatch_async(dispatch_get_main_queue(), ^{ result = text; done = true; });
        }
    });
    return waitFor(^bool{ return done; }, 30) ? result : nil;
}

static NSString *readOutputFrame(id frame, VNRecognizeTextRequest *request) {
    return readFrame(frame,request,true);
}

static VNRecognizeTextRequest *textRequest() {
    VNRecognizeTextRequest *request = [VNRecognizeTextRequest new];
    request.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
    request.usesLanguageCorrection = YES;
    request.automaticallyDetectsLanguage = NO;
    NSArray *available = [request supportedRecognitionLanguagesAndReturnError:nullptr];
    if (![available containsObject:@"ru-RU"]) return nil;
    request.recognitionLanguages = [available containsObject:@"en-US"] ? @[@"ru-RU", @"en-US"] : @[@"ru-RU"];
    return request;
}

#include "Output.hpp"
#include "Selection.hpp"

// Keep a single speaker for both languages. For mixed lines prefer the Russian
// pronunciation. Preserve Vision line order and let Gate normalize whitespace.
static NSString *languageFor(NSString *text) {
    for (NSUInteger i = 0; i < text.length; ++i) {
        unichar c = [text characterAtIndex:i];
        if (c >= 0x0400 && c <= 0x04ff) return @"Russian";
    }
    NSCharacterSet *latin = [NSCharacterSet characterSetWithCharactersInString:
        @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"];
    return [text rangeOfCharacterFromSet:latin].location == NSNotFound ? @"Russian" : @"English";
}

// Send short complete groups to the model, without discarding the rest of a
// stable window. No frames are queued while a group is spoken.
static NSArray<NSString *> *chunks(NSString *text) {
    NSMutableArray<NSString *> *result = [NSMutableArray array];
    NSCharacterSet *ends = [NSCharacterSet characterSetWithCharactersInString:@".!?…"];
    NSCharacterSet *spaces = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    while (text.length > 170) {
        NSRange range = NSMakeRange(0, 170);
        NSRange end = [text rangeOfCharacterFromSet:ends options:NSBackwardsSearch range:range];
        if (end.location == NSNotFound || end.location < 40)
            end = [text rangeOfCharacterFromSet:spaces options:NSBackwardsSearch range:range];
        NSUInteger length = end.location == NSNotFound ? 170 : NSMaxRange(end);
        NSRange part = [text rangeOfComposedCharacterSequencesForRange:NSMakeRange(0,length)];
        NSString *piece = [[text substringWithRange:part] stringByTrimmingCharactersInSet:spaces];
        if (piece.length) [result addObject:piece];
        text = [[text substringFromIndex:NSMaxRange(part)] stringByTrimmingCharactersInSet:spaces];
    }
    if (text.length) [result addObject:text];
    return result;
}

struct Observation {
    double start = 0, capture = 0, ocr = 0;
    unsigned frames = 0;
};

static NSString *playApple(AppleSpeech *voice, CaptureTarget *target, NSString *phrase,
                           const Observation &obs) {
    if (!sessionFilter(target)) return lostSourceMessage();
    if (stopped) return nil;
    phase(@"Говорит Apple Voice");
    double call = clockNow();
    if (![voice start:phrase]) return @"Не удалось запустить системный голос Apple.";
    double accepted = clockNow();
    double deadline = call + 120;
    while (!stopped && !voice.done && clockNow() < deadline) {
        @autoreleasepool {
            waitFor(^bool{ return voice.done; }, 0.75);
            if (!stopped && !voice.done && !sessionFilter(target)) {
                [voice stop];
                return lostSourceMessage();
            }
        }
    }
    if (stopped || !voice.done || !voice.success) {
        [voice stop];
        return stopped ? nil : @"Системное чтение не завершилось.";
    }
    double finished = clockNow();
    if (verbose) logEvent([NSString stringWithFormat:@"Apple Voice · %@ · %.2f с", voice.name, finished-call]);
    if (testWindow && !graphical) {
        printf("CHECK engine=Apple voice=%s exact=YES frames=%u capture_total_s=%.3f ocr_total_s=%.3f "
               "to_speech_call_s=%.3f to_speech_return_s=%.3f ",
               voice.name.UTF8String, obs.frames, obs.capture, obs.ocr, call-obs.start, accepted-obs.start);
        if (voice.firstWord > 0) printf("to_first_word_callback_s=%.3f ", voice.firstWord-obs.start);
        else printf("to_first_word_callback_s=unavailable ");
        printf("to_finish_s=%.3f finished=YES\n", finished-obs.start);
    }
    return nil;
}

static NSString *playQwen(QwenEngine *engine, CaptureTarget *target, NSString *speaker,
                           NSString *phrase, const Observation &obs) {
    phase(@"Синтезирую речь…");
    double submitted = clockNow();
    NSDictionary *reply = [engine synthesize:phrase speaker:speaker language:languageFor(phrase) target:target];
    if (stopped) return nil;
    if (!reply) return engine.error ?: @"Qwen не вернула аудио.";
    NSData *wav = [[NSData alloc] initWithBase64EncodedString:reply[@"wav"] options:0];
    AVAudioPlayer *audio = wav ? [[AVAudioPlayer alloc] initWithData:wav error:nullptr] : nil;
    Playback *playback = [Playback new];
    audio.delegate = playback;
    if (![audio prepareToPlay] || !(audio.duration > 0)) return @"Не удалось декодировать запись Qwen.";
    if (!sessionFilter(target)) return lostSourceMessage();
    if (stopped) return nil;
    phase(@"Воспроизвожу…");
    double call = clockNow();
    if (![audio play]) return @"Не удалось начать воспроизведение Qwen.";
    double started = clockNow();
    double synthesis = [reply[@"synthesis_s"] doubleValue];
    if (verbose) logEvent([NSString stringWithFormat:@"%@ · синтез %.2f с · аудио %.2f с",
                           speaker, synthesis, audio.duration]);
    double deadline = started + audio.duration + 6;
    while (!stopped && !playback.done && clockNow() < deadline) {
        @autoreleasepool {
            waitFor(^bool{ return playback.done; }, 0.75);
            if (!stopped && !playback.done && !sessionFilter(target)) {
                [audio stop];
                return lostSourceMessage();
            }
        }
    }
    if (stopped) { [audio stop]; return nil; }
    if (!playback.done || !playback.success) { [audio stop]; return @"Воспроизведение не завершилось."; }
    if (testWindow) {
        double elapsed = started - obs.start;
        if (graphical) {
            logEvent([NSString stringWithFormat:@"От первого кадра до старта %.2f с", elapsed]);
        } else {
            printf("CHECK engine=Qwen voice=%s exact=YES frames=%u capture_total_s=%.3f ocr_total_s=%.3f "
                   "to_submit_s=%.3f synthesis_s=%.3f to_play_call_s=%.3f to_play_return_s=%.3f "
                   "duration_s=%.3f play_elapsed_s=%.3f to_finish_s=%.3f finished=YES\n",
                   speaker.UTF8String, obs.frames, obs.capture, obs.ocr, submitted-obs.start, synthesis,
                   call-obs.start, elapsed, audio.duration, clockNow()-started, clockNow()-obs.start);
        }
    }
    return nil;
}

static NSString *readSource(QwenEngine *engine, CaptureTarget *target,
                            NSString *speaker, VNRecognizeTextRequest *request) {
    AppleSpeech *apple = nil;
    if (isApple(speaker)) {
        double begin = clockNow();
        apple = [AppleSpeech new];
        if (!apple) return @"Стандартный системный голос Apple недоступен.";
        if (testWindow && !graphical)
            printf("READY engine=Apple init_s=%.3f\n", clockNow()-begin);
    } else if (!engine || ![voiceNames() containsObject:speaker]) {
        return @"Не выбран доступный голос.";
    }
    Gate gate;
    Observation obs;
    double began = clockNow();
    while (!stopped) {
        @autoreleasepool {
            phase(testWindow ? @"Проверяю окно…" : target.displayID ? @"Читаю экран" : @"Читаю окно");
            double start = clockNow();
            if (!obs.frames) obs.start = start;
            if (testWindow && (start-began > 20 || obs.frames >= 6))
                return @"Не удалось получить два одинаковых результата OCR.";
            SCContentFilter *filter = sessionFilter(target);
            if (!filter) return lostSourceMessage();
            id frame = captureFrame(filter);
            if (!frame || stopped) return @"Не удалось получить кадр выбранного источника.";
            double captured = clockNow();
            NSString *text = [target.bundle isEqual:skydiveBundle]
                ? readOutputFrame(frame, request) : readFrame(frame, request);
            double recognized = clockNow();
            if (stopped) break;
            if (!text) return @"Ошибка или тайм-аут Vision.";
            if (testWindow && ![text isEqualToString:controlText])
                return @"Текст контрольного окна распознан неточно. Синтез не запущен.";
            obs.capture += captured-start;
            obs.ocr += recognized-captured;
            ++obs.frames;
            if (verbose) logEvent([NSString stringWithFormat:@"Захват %.0f мс · OCR %.0f мс",
                                   1000*(captured-start),1000*(recognized-captured)]);
            std::string delta = gate.poll(text.UTF8String ?: "", recognized);
            if (!delta.empty()) {
                NSString *fresh = [NSString stringWithUTF8String:delta.c_str()];
                for (NSString *phrase in chunks(fresh)) {
                    if (stopped) break;
                    @autoreleasepool {
                        if (testWindow && ![phrase isEqualToString:controlText])
                            return @"Проверка остановлена. Результат OCR отличается от контрольной фразы.";
                        NSString *failure = apple ? playApple(apple, target, phrase, obs)
                                                  : playQwen(engine, target, speaker, phrase, obs);
                        if (failure) return failure;
                    }
                }
                if (testWindow) return nil;
                obs = {};
            }
            waitFor(^bool{ return false; }, restSeconds(clockNow()-start));
        }
    }
    return nil;
}

static NSString *runSession(QwenEngine *engine, CaptureTarget *target, NSString *speaker, bool checkAll) {
    VNRecognizeTextRequest *request = textRequest();
    if (!request) return @"Vision не сообщает о поддержке русского языка.";

    NSString *label = isApple(speaker) ? speaker : [@"Qwen · " stringByAppendingString:speaker];
    if (graphical) {
        panel = [ReadingPanel new];
        [panel showForDisplay:target.displayID != 0];
        panel.window.title = [NSString stringWithFormat:@"%@ · %@", label,
            testWindow ? @"Тестовое окно" : target.displayID ? @"Весь экран" : @"Всё окно"];
    } else {
        printf("%s. Для остановки нажмите Ctrl+C.\n", label.UTF8String);
        if (target.displayID) {
            puts("Сверните Terminal до начала захвата экрана.");
            waitFor(^bool{ return false; }, 4);
        }
    }
    if (engine) {
        phase(@"Загружаю Qwen…");
        if (!graphical) puts("Загружаю модель Qwen на CPU.");
        if (![engine start]) return engine.error;
        if (testWindow && !graphical) printf("READY engine=Qwen load_s=%.3f\n", engine.startup);
        if (verbose) logEvent([NSString stringWithFormat:@"Qwen готова за %.2f с", engine.startup]);
    }
    if (stopped) return nil;
    if (testWindow) {
        target = makeControlWindow();
        if (stopped) return nil;
        if (!target) return @"Собственное тестовое окно не найдено. Чужие окна не захватывались.";
    }
    if (checkAll) {
        VoicePicker *picker = [VoicePicker new];
        NSView *view __attribute__((objc_precise_lifetime)) = [picker makeView];
        if (!view || ![picker.selection isEqual:@"Sohee"]) return @"Неверный голос по умолчанию.";
        for (NSInteger index = -1; index < (NSInteger)picker.choices.count; ++index) {
            if (stopped) break;
            if (index >= 0) {
                NSButton *button = picker.choices[index];
                [button sendAction:button.action to:button.target];
                if (![picker.selection isEqual:allVoiceNames()[index]]) return @"Ошибка выбора голоса.";
            }
            NSString *failure = readSource(isApple(picker.selection) ? nil : engine, target, picker.selection, request);
            if (failure) return failure;
        }
        return nil;
    }
    return readSource(engine, target, speaker, request);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setbuf(stdout, nullptr);
        struct sigaction action{};
        action.sa_handler = interrupt;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT,&action,nullptr);
        sigaction(SIGTERM,&action,nullptr);
        signal(SIGPIPE, SIG_IGN);
        std::string mode = argc>1 ? argv[1] : "--gui";
        if (mode.rfind("-psn_", 0)==0) mode = "--gui";
        if (mode=="--detect-skydive") {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            return diagnoseSkydive();
        }
        graphical = mode=="--gui";
        bool checkAll = mode=="--check-all";
        bool checkControls = mode=="--check-voices";
        if (!graphical && mode!="--cli" && !checkAll && !checkControls) return 2;
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:graphical ? NSApplicationActivationPolicyRegular :
                                                NSApplicationActivationPolicyAccessory];
        [NSApp finishLaunching];
        if (graphical) [NSApp activate];
        if (checkControls) return checkVoices() ? 0 : 1;
        testWindow = checkAll;
        NSString *speaker = checkAll ? @"Sohee" : chooseVoice(testWindow);
        if (!speaker || stopped) return 0;
        if (!isApple(speaker) && !qwenAvailable())
            return fail(@"Qwen не настроена. Проверьте папки .venv и model по инструкции в Output/README.md "
                         "или выберите Apple Voice.");
        CaptureTarget *target = nil;
        if (!testWindow) {
            int status = selectTarget(&target);
            if (!target || stopped) return status;
        }
        QwenEngine *engine = isApple(speaker) ? nil : [QwenEngine new];
        NSString *failure = runSession(engine, target, speaker, checkAll);
        [engine finish];
        [fixture orderOut:nil];
        [panel.window orderOut:nil];
        if (stopped) return 0;
        if (failure) return fail(failure);
        if (testWindow && graphical) {
            NSString *summary = [NSString stringWithFormat:
                @"Vision дважды распознал текст «%@». Локальный синтез и воспроизведение завершены.", controlText];
            [dialog([NSString stringWithFormat:@"Голос %@ проверен", speaker], summary) runModal];
        }
        return 0;
    }
}
