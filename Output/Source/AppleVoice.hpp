#pragma once
#import <AppKit/AppKit.h>

// Match the legacy Skydive Voice default, including its system rate and volume.
// Never set the user's default and never choose a replacement voice by locale.
static NSSpeechSynthesizer *systemAppleVoice() {
    return [[NSSpeechSynthesizer alloc] initWithVoice:nil];
}

// OCR is untrusted text. Do not interpret embedded Apple speech commands.
static NSString *plainSpeech(NSString *phrase) {
    return [phrase stringByReplacingOccurrencesOfString:@"[" withString:@" "];
}

@interface AppleSpeech : NSObject <NSSpeechSynthesizerDelegate>
@property(nonatomic, strong) NSSpeechSynthesizer *synth;
@property(nonatomic, copy) NSString *name;
@property(nonatomic) double firstWord;
@property(nonatomic) BOOL done;
@property(nonatomic) BOOL success;
- (BOOL)start:(NSString *)phrase;
- (void)stop;
@end

@implementation AppleSpeech
- (instancetype)init {
    if ((self = [super init])) {
        _synth = systemAppleVoice();
        if (!_synth) return nil;
        _synth.delegate = self;
        NSString *voice = _synth.voice;
        _name = (voice ? [NSSpeechSynthesizer attributesForVoice:voice][NSVoiceName] : nil) ?: @"system";
    }
    return self;
}

- (BOOL)start:(NSString *)phrase {
    self.firstWord = 0;
    self.done = self.success = NO;
    return [self.synth startSpeakingString:plainSpeech(phrase)];
}

- (void)stop {
    self.synth.delegate = nil;
    [self.synth stopSpeaking];
}

- (void)speechSynthesizer:(NSSpeechSynthesizer *)sender
            willSpeakWord:(NSRange)range ofString:(NSString *)string {
    if (!self.firstWord) self.firstWord = clockNow();
}

- (void)speechSynthesizer:(NSSpeechSynthesizer *)sender
        didFinishSpeaking:(BOOL)finished {
    self.success = finished;
    self.done = YES;
}

- (void)speechSynthesizer:(NSSpeechSynthesizer *)sender
 didEncounterErrorAtIndex:(NSUInteger)index ofString:(NSString *)string message:(NSString *)message {
    self.success = NO;
    self.done = YES;
}
@end
