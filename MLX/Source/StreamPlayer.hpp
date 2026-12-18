#pragma once
#include <memory>
#include <ctime>

// The source node retains the buffer until the last render callback returns.
// Only the main thread touches Objective-C state or pumps AppKit events.
struct PlaybackState {
    StreamBuffer ring;
    std::atomic<uint64_t> firstRender{0};
    std::atomic<size_t> lastBlock{0}, callbacks{0};
    std::atomic<bool> badFormat{false};
};

static AVAudioSourceNode *audioSource(AVAudioFormat *format,
                                      std::shared_ptr<PlaybackState> state, bool muted) {
    return [[AVAudioSourceNode alloc] initWithFormat:format
        renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *, AVAudioFrameCount frames,
                              AudioBufferList *out) {
        if (!out || out->mNumberBuffers != 1 || out->mBuffers[0].mNumberChannels != 1 ||
            !out->mBuffers[0].mData || out->mBuffers[0].mDataByteSize < sizeof(float)*frames) {
            state->badFormat.store(true);
            if (silence) *silence = YES;
            return -50;
        }
        float *samples = static_cast<float *>(out->mBuffers[0].mData);
        size_t count = state->ring.render(samples, frames);
        if (count) {
            if (!state->firstRender.load(std::memory_order_relaxed))
                state->firstRender.store(clock_gettime_nsec_np(CLOCK_UPTIME_RAW));
            state->lastBlock.store(frames);
        }
        // The automated check exercises the real mixer without sending speech
        // to the speakers or changing any device's volume.
        if (muted) std::fill_n(samples, frames, 0.f);
        if (silence) *silence = muted || !count;
        state->callbacks.fetch_add(1, std::memory_order_relaxed);
        return noErr;
    }];
}

enum class SpeechMode { Reader, MutedCheck, Demo };

static NSString *playQwen(QwenEngine *engine, CaptureTarget *target, NSString *speaker,
                          NSArray<NSString *> *parts, const Observation &obs,
                          SpeechMode mode = SpeechMode::Reader) {
    if (!parts.count || stopped) return nil;
    if (mode == SpeechMode::Reader && !target) return lostSourceMessage();
    const bool check = mode != SpeechMode::Reader;
    if (![engine validate:target force:YES]) return engine.error;
    phase(@"Буферизация…");
    // Device preparation can take hundreds of milliseconds on a cold start.
    // Let the GPU work on the first packet while the mixer is being connected.
    const uint64_t submittedNanos = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    [engine submit:parts.firstObject speaker:speaker language:languageFor(parts.firstObject)];
    if (stopped || engine.error) return engine.error;
    const double start = engine.submitted;
    auto state = std::make_shared<PlaybackState>();
    auto &ring = state->ring;
    AVAudioEngine *audio = [AVAudioEngine new];
    AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:StreamBuffer::rate channels:1];
    AVAudioSourceNode *source = audioSource(format, state, mode == SpeechMode::MutedCheck);
    if (!source || !audio) return @"Не удалось создать поток звука.";
    @try {
        [audio attachNode:source];
        [audio connect:source to:audio.mainMixerNode format:format];
        [audio prepare];
        __block size_t lastCallbacks = 0;
        __block double lastProgress = 0;
        __block bool waiting = true;
        engine.monitor = ^NSString *{
            if (lastProgress == 0) return nil;
            if (!audio.isRunning || state->badFormat.load()) return @"Аудиовыход недоступен или изменился.";
            const size_t current = state->callbacks.load();
            if (lastCallbacks != current) {
                lastCallbacks = current;
                lastProgress = clockNow();
            } else if (clockNow() - lastProgress > 4) return @"Аудиоустройство перестало принимать звук.";
            bool buffering = state->ring.buffering();
            if (waiting != buffering) {
                waiting = buffering;
                phase(waiting ? @"Пополняю буфер…" : @"Говорит Qwen · MLX");
            }
            return nil;
        };
        double first = 0, synthesis = 0, filled = 0;
        size_t received = 0, chunks = 0, peak = 0;
        for (NSUInteger i=0; i<parts.count; ++i) {
            if (i) {
                if (![engine validate:target force:YES]) return engine.error;
                [engine submit:parts[i] speaker:speaker language:languageFor(parts[i])];
                if (stopped || engine.error) return engine.error;
            }
            while (engine.pendingSpeaker) {
                @autoreleasepool {
                    NSData *block = [engine takeBlockFor:target];
                    if (stopped || engine.error) return engine.error;
                    if (block) {
                        if (!chunks) first = clockNow()-start;
                        const size_t count = block.length/sizeof(int16_t);
                        // Reading pauses when the fixed-size ring is full. The
                        // worker then blocks on its pipe, never growing a queue.
                        while (ring.space() < count) {
                            waitFor(^bool{ return state->ring.space() >= count; }, 0.08);
                            if (![engine validate:target force:NO]) return engine.error;
                        }
                        if (!ring.push(static_cast<const int16_t *>(block.bytes), count))
                            return @"Не удалось заполнить звуковой буфер.";
                        received += count;
                        ++chunks;
                        peak = std::max(peak, ring.available());
                    } else {
                        if (engine.pendingSpeaker) return @"Поток Qwen не завершён.";
                        synthesis += engine.synthesis;
                        if (i+1 == parts.count) ring.finish();
                    }
                    // Short utterances can end below the initial watermark.
                    if (!lastProgress && (ring.available() >= StreamBuffer::initial ||
                                           (!block && i+1 == parts.count))) {
                        if (![engine validate:target force:YES]) return engine.error;
                        filled = double(ring.available()) / StreamBuffer::rate;
                        if (![audio startAndReturnError:nullptr]) return @"Не удалось запустить аудиовыход.";
                        lastProgress = clockNow();
                        if (check) printf("PLAY first_s=%.3f buffer_s=%.3f start_s=%.3f\n",
                                          first, filled, lastProgress-start);
                    }
                }
            }
        }
        while (!ring.drained()) {
            waitFor(^bool{ return state->ring.drained(); }, 0.08);
            if (![engine validate:target force:NO]) return engine.error;
        }
        // The last buffer may still be in the mixer or hardware output queue.
        const double tail = source.outputPresentationLatency + double(state->lastBlock.load())/StreamBuffer::rate + 0.08;
        const double end = clockNow() + tail;
        while (clockNow() < end) {
            waitFor(^bool{ return false; }, std::min(0.08, end-clockNow()));
            if (![engine validate:target force:NO]) return engine.error;
        }
        if (stopped) return nil;
        if (ring.played() != received || !state->firstRender.load()) return @"Проигран неполный ответ Qwen.";
        const double render = (state->firstRender.load()-submittedNanos)*1e-9;
        const double duration = double(received) / StreamBuffer::rate;
        if (verbose || (testWindow && graphical))
            logEvent([NSString stringWithFormat:@"%@ · старт %.2f с · звук %.2f с · пауз %zu",
                      speaker, render, duration, ring.underruns()]);
        if (check || (testWindow && !graphical)) {
            printf("CHECK engine=MLX voice=%s muted=%s parts=%lu ocr_frames=%u to_submit_s=%.3f "
                   "first_s=%.3f render_s=%.3f buffer_s=%.3f synthesis_s=%.3f duration_s=%.3f "
                   "rtf=%.3f chunks=%zu frames=%zu played=%zu peak_buffer_s=%.3f underruns=%zu elapsed_s=%.3f finished=YES\n",
                   speaker.UTF8String, mode == SpeechMode::MutedCheck ? "YES" : "NO",
                   (unsigned long)parts.count, obs.frames, start-obs.start, first, render, filled,
                   synthesis, duration, synthesis/duration, chunks, received, ring.played(),
                   double(peak)/StreamBuffer::rate, ring.underruns(), clockNow()-start);
        }
        return nil;
    } @catch (NSException *) {
        return @"Ошибка аудиосистемы. Проверьте устройство вывода macOS.";
    } @finally {
        engine.monitor = nil;
        ring.cancel();
        [audio stop];
    }
}

static int checkStream(SpeechMode mode, bool longText = false) {
    QwenEngine *engine = [QwenEngine new];
    NSString *failure = nil;
    if ([engine start]) {
        printf("READY engine=MLX load_s=%.3f\n",engine.startup);
        Observation obs{clockNow()};
        NSArray<NSString *> *parts = longText ?
            chunks(@"Встреча начнётся в 15:30 в кабинете 24. Пожалуйста, приходите за 10 минут до начала. "
                    "Сначала мы проверим звук и обсудим расписание на неделю. Затем у нас будет короткий перерыв. "
                    "Всего записалось 125 человек, а в зале осталось 12 свободных мест. До встречи в пятницу!", true) :
            @[@"Встреча в 15 часов 30 минут, кабинет 24.", @"Скидка 25 процентов."];
        failure = playQwen(engine, nil, defaultVoice(), parts, obs, mode);
    } else failure = engine.error;
    [engine finish];
    if (stopped) { puts("STOP"); return 130; }
    if (failure) { fprintf(stderr,"%s\n", failure.UTF8String); return 1; }
    return 0;
}
