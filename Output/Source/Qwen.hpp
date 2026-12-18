#pragma once
#import <AVFoundation/AVFoundation.h>
#include <unistd.h>
#include <cerrno>

// One process per session. Only text selected by Gate goes to the local pipe.
// The worker receives no window handle or image. Its profile blocks IP traffic.
static bool readAll(int fd, void *out, size_t count) {
    auto *bytes = static_cast<unsigned char *>(out);
    while (count) {
        ssize_t n = read(fd, bytes, count);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        bytes += n;
        count -= size_t(n);
    }
    return true;
}

static NSDictionary *readMessage(NSFileHandle *handle) {
    uint32_t header = 0;
    if (!readAll(handle.fileDescriptor, &header, sizeof header)) return nil;
    uint32_t count = CFSwapInt32BigToHost(header);
    if (!count || count > 16*1024*1024) return nil;
    NSMutableData *bytes = [NSMutableData dataWithLength:count];
    if (!readAll(handle.fileDescriptor, bytes.mutableBytes, count)) return nil;
    id object = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nullptr];
    return [object isKindOfClass:NSDictionary.class] ? object : nil;
}

@interface QwenEngine : NSObject
@property(nonatomic, strong) NSTask *task;
@property(nonatomic, strong) NSFileHandle *input;
@property(nonatomic, strong) NSFileHandle *output;
@property(nonatomic, copy) NSString *error;
@property(nonatomic) double startup;
- (BOOL)start;
- (NSDictionary *)synthesize:(NSString *)phrase speaker:(NSString *)speaker
                   language:(NSString *)language target:(CaptureTarget *)target;
- (void)finish;
@end

@implementation QwenEngine
- (NSDictionary *)receive:(double)timeout target:(CaptureTarget *)target {
    __block NSDictionary *reply = nil;
    __block bool done = false;
    NSFileHandle *out = self.output;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSDictionary *message = readMessage(out);
            dispatch_async(dispatch_get_main_queue(), ^{ reply = message; done = true; });
        }
    });
    double end = clockNow() + timeout;
    while (!stopped && !done && clockNow() < end) {
        @autoreleasepool {
            waitFor(^bool{ return done; }, 1.0);
            if (target && !done && !stopped && !sessionFilter(target)) {
                self.error = lostSourceMessage();
                return nil;
            }
        }
    }
    if (stopped) return nil;
    if (!done) self.error = @"Превышено время ожидания локальной Qwen.";
    else if (!reply) self.error = @"Локальная Qwen завершилась без ответа. Проверьте окружение и модель.";
    else if ([reply[@"event"] isEqual:@"error"]) {
        self.error = [NSString stringWithFormat:@"Ошибка локальной Qwen (%@).", reply[@"code"] ?: @"worker"];
    }
    return self.error ? nil : reply;
}

- (BOOL)start {
    double begin = clockNow();
    NSString *base = qwenHome();
    NSString *python = [base stringByAppendingPathComponent:@".venv/bin/python"];
    NSString *res = NSBundle.mainBundle.resourcePath;
    NSString *worker = [res stringByAppendingPathComponent:@"worker.py"];
    NSString *rules = [res stringByAppendingPathComponent:@"offline.sb"];
    NSFileManager *fs = NSFileManager.defaultManager;
    if (!qwenAvailable() || ![fs isReadableFileAtPath:worker] || ![fs isReadableFileAtPath:rules]) {
        self.error = @"Проверьте ресурсы приложения, .venv и model. См. Output/README.md.";
        return NO;
    }
    self.task = [NSTask new];
    self.task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/sandbox-exec"];
    self.task.arguments = @[@"-f", rules, python, @"-I", @"-B", @"-u", worker, base];
    self.task.currentDirectoryURL = [NSURL fileURLWithPath:base isDirectory:YES];
    NSPipe *inPipe = [NSPipe pipe], *outPipe = [NSPipe pipe];
    self.input = inPipe.fileHandleForWriting;
    self.output = outPipe.fileHandleForReading;
    self.task.standardInput = inPipe;
    self.task.standardOutput = outPipe;
    self.task.standardError = NSFileHandle.fileHandleWithNullDevice;
    if (![self.task launchAndReturnError:nullptr]) {
        self.error = @"Не удалось запустить изолированный процесс Qwen.";
        return NO;
    }
    NSDictionary *reply = [self receive:150 target:nil];
    self.startup = clockNow()-begin;
    if (!reply) return NO;
    if (![reply[@"event"] isEqual:@"ready"] || ![reply[@"voices"] isEqual:voiceNames()]) {
        self.error = @"Нужна локальная модель Qwen3-TTS 0.6B CustomVoice с четырьмя голосами.";
        return NO;
    }
    return YES;
}

- (NSDictionary *)synthesize:(NSString *)phrase speaker:(NSString *)speaker
                   language:(NSString *)language target:(CaptureTarget *)target {
    if (![voiceNames() containsObject:speaker] || !phrase.length || phrase.length > 400) {
        self.error = @"Неверный голос или размер фразы.";
        return nil;
    }
    NSData *request = [NSJSONSerialization dataWithJSONObject:
        @{@"text":phrase, @"speaker":speaker, @"language":language} options:0 error:nullptr];
    NSMutableData *line = [request mutableCopy];
    [line appendBytes:"\n" length:1];
    if (!line || ![self.input writeData:line error:nullptr]) {
        self.error = @"Не удалось передать фразу локальной Qwen.";
        return nil;
    }
    NSDictionary *reply = [self receive:240 target:target];
    if (reply && (![reply[@"event"] isEqual:@"audio"] || ![speaker isEqual:reply[@"speaker"]] ||
                  ![reply[@"wav"] isKindOfClass:NSString.class])) {
        self.error = @"Локальная Qwen вернула неверный ответ.";
        return nil;
    }
    return reply;
}

- (void)finish {
    [self.input closeFile];
    if (self.task.isRunning) [self.task terminate];
}
@end

@interface Playback : NSObject <AVAudioPlayerDelegate>
@property(nonatomic) BOOL done;
@property(nonatomic) BOOL success;
@end
@implementation Playback
- (void)audioPlayerDidFinishPlaying:(AVAudioPlayer *)player successfully:(BOOL)flag {
    self.success = flag;
    self.done = YES;
}
- (void)audioPlayerDecodeErrorDidOccur:(AVAudioPlayer *)player error:(NSError *)error {
    self.success = NO;
    self.done = YES;
}
@end
