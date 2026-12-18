#pragma once
#import <AVFoundation/AVFoundation.h>
#include <unistd.h>
#include <cerrno>

// One process per session. Only text selected by Gate goes to the local pipe.
// The worker never gets a window handle, screen image or a network connection.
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
    if (!count || count > 96*1024) return nil;
    NSMutableData *bytes = [NSMutableData dataWithLength:count];
    if (!readAll(handle.fileDescriptor, bytes.mutableBytes, count)) return nil;
    id object = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nullptr];
    return [object isKindOfClass:NSDictionary.class] ? object : nil;
}

#include "StreamBuffer.hpp"

static bool integerEquals(id value, NSUInteger expected) {
    return [value isKindOfClass:NSNumber.class] &&
        CFGetTypeID((__bridge CFTypeRef)value) == CFNumberGetTypeID() &&
        !CFNumberIsFloatType((__bridge CFNumberRef)value) &&
        [value isEqualToNumber:@(expected)];
}

@interface QwenEngine : NSObject
@property(nonatomic, strong) NSTask *task;
@property(nonatomic, strong) NSFileHandle *input;
@property(nonatomic, strong) NSFileHandle *output;
@property(nonatomic, copy) NSString *error;
@property(nonatomic, copy) NSString *pendingSpeaker;
@property(nonatomic, copy) NSString *(^monitor)(void);
@property(nonatomic) double startup, submitted, nextCheck, synthesis;
@property(nonatomic) NSUInteger requestID, chunks, frames;
- (BOOL)start;
- (BOOL)validate:(CaptureTarget *)target force:(BOOL)force;
- (void)submit:(NSString *)phrase speaker:(NSString *)speaker language:(NSString *)language;
- (NSData *)takeBlockFor:(CaptureTarget *)target;
- (void)finish;
@end

@implementation QwenEngine
// Run this even when fast replies keep arriving and during the playback tail.
- (BOOL)validate:(CaptureTarget *)target force:(BOOL)force {
    if (stopped || self.error) return NO;
    if (target && (force || clockNow() >= self.nextCheck)) {
        if (!sessionFilter(target)) {
            if (!stopped) self.error = lostSourceMessage();
            return NO;
        }
        self.nextCheck = clockNow() + 0.65;
    }
    if (!stopped && self.monitor) self.error = self.monitor();
    return !stopped && !self.error;
}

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
    do {
        @autoreleasepool {
            waitFor(^bool{ return done; }, 0.10);
            if (![self validate:target force:NO]) return nil;
        }
    } while (!done && clockNow() < end);
    if (!done) self.error = @"Превышено время ожидания локальной Qwen.";
    else if (!reply) self.error = @"Поток Qwen прерван. Проверьте окружение MLX и модель.";
    else if ([reply[@"event"] isEqual:@"error"]) {
        if ([reply[@"code"] isEqual:@"load"]) self.error = @"Не удалось загрузить Qwen. Проверьте локальную модель и доступ к Metal.";
        else self.error = @"Не удалось синтезировать речь в MLX Audio.";
    }
    return self.error ? nil : reply;
}

- (BOOL)start {
    double begin = clockNow();
    NSString *base = qwenHome();
    NSString *mlx = mlxHome();
    if (!qwenAvailable()) {
        self.error = @"Для Qwen нужны локальная модель, окружение MLX и sandbox-exec. См. MLX/README.md. Для чтения без модели выберите Apple Voice.";
        return NO;
    }
    NSString *python = [mlx stringByAppendingPathComponent:@".venv/bin/python"];
    NSString *res = NSBundle.mainBundle.resourcePath;
    NSString *worker = [res stringByAppendingPathComponent:@"worker.py"];
    NSString *rules = [res stringByAppendingPathComponent:@"offline.sb"];
    NSFileManager *fs = NSFileManager.defaultManager;
    if (![fs isReadableFileAtPath:worker] || ![fs isReadableFileAtPath:rules] ||
        ![fs isReadableFileAtPath:[res stringByAppendingPathComponent:@"number_words.py"]]) {
        self.error = @"В пакете не хватает файлов. Запустите MLX/Build.command заново.";
        return NO;
    }
    self.task = [NSTask new];
    self.task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/sandbox-exec"];
    self.task.arguments = @[@"-D", [@"SOURCE=" stringByAppendingString:base],
                           @"-D", [@"MLX=" stringByAppendingString:mlx],
                           @"-f", rules, python, @"-I", @"-B", @"-u", worker, base];
    self.task.currentDirectoryURL = [NSURL fileURLWithPath:NSTemporaryDirectory() isDirectory:YES];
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
    if (![reply[@"event"] isEqual:@"ready"] || ![reply[@"voices"] isEqual:voiceNames()] ||
        !integerEquals(reply[@"protocol"],2) || !integerEquals(reply[@"rate"],StreamBuffer::rate)) {
        self.error = @"Нужна локальная модель Qwen3-TTS 0.6B CustomVoice и потоковый обработчик MLX.";
        return NO;
    }
    return YES;
}

- (void)submit:(NSString *)phrase speaker:(NSString *)speaker language:(NSString *)language {
    if (stopped || self.error) return;
    if (self.pendingSpeaker) {
        self.error = @"Не получен предыдущий ответ Qwen.";
        return;
    }
    if (![voiceNames() containsObject:speaker] || !phrase.length || phrase.length > 400 ||
        !([language isEqual:@"Russian"] || [language isEqual:@"English"])) {
        self.error = @"Неверный голос, язык или размер фразы.";
        return;
    }
    self.requestID++;
    self.frames = self.chunks = 0;
    self.submitted = clockNow();
    NSData *request = [NSJSONSerialization dataWithJSONObject:
        @{@"id":@(self.requestID), @"text":phrase, @"speaker":speaker, @"language":language} options:0 error:nullptr];
    NSMutableData *line = [request mutableCopy];
    [line appendBytes:"\n" length:1];
    if (!line || ![self.input writeData:line error:nullptr]) {
        self.error = @"Не удалось передать фразу локальной Qwen.";
        return;
    }
    self.pendingSpeaker = speaker;
}

// nil and no pending speaker marks a verified end, including the exact frame total.
- (NSData *)takeBlockFor:(CaptureTarget *)target {
    if (stopped || self.error || !self.pendingSpeaker) return nil;
    NSDictionary *packet = [self receive:60 target:target];
    if (!packet) return nil;
    if (integerEquals(packet[@"id"],self.requestID) && [self.pendingSpeaker isEqual:packet[@"speaker"]]) {
        if ([packet[@"event"] isEqual:@"chunk"] && integerEquals(packet[@"seq"],self.chunks) &&
            [packet[@"pcm"] isKindOfClass:NSString.class]) {
            NSData *pcm = [[NSData alloc] initWithBase64EncodedString:packet[@"pcm"] options:0];
            NSUInteger count = pcm.length / sizeof(int16_t);
            if (count && count <= StreamBuffer::rate && !(pcm.length % 2) &&
                self.frames + count <= 180*StreamBuffer::rate) {
                self.frames += count;
                self.chunks++;
                return pcm;
            }
        } else if ([packet[@"event"] isEqual:@"end"] && self.frames &&
                   integerEquals(packet[@"chunks"],self.chunks) && integerEquals(packet[@"frames"],self.frames) &&
                   [packet[@"synthesis_s"] isKindOfClass:NSNumber.class] &&
                   CFGetTypeID((__bridge CFTypeRef)packet[@"synthesis_s"]) == CFNumberGetTypeID()) {
            self.synthesis = [packet[@"synthesis_s"] doubleValue];
            if (std::isfinite(self.synthesis) && self.synthesis >= 0) {
                self.pendingSpeaker = nil;
                return nil;
            }
        }
    }
    self.error = @"Нарушен порядок или формат звука Qwen. Чтение остановлено.";
    return nil;
}

- (void)finish {
    [self.input closeFile];
    if (!self.task.isRunning) return;
    [self.task terminate];
    double deadline = clockNow()+1;
    while (self.task.isRunning && clockNow() < deadline)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    if (self.task.isRunning) kill(self.task.processIdentifier, SIGKILL);
}
@end
