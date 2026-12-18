// Real framing, request serialization and run loop, with pipes in place of the worker.
// No app launch, screen capture, model or audio device.
#define main readerEntry
#include "../Source/Reader.mm"
#undef main

static unsigned checked = 0, failed = 0;
static void checkPacket(bool ok, int line, const char *expression) {
    ++checked;
    if (!ok) {
        ++failed;
        fprintf(stderr, "Packets.mm:%d failed: %s\n", line, expression);
    }
}
#define CHECK_PACKET(...) checkPacket((__VA_ARGS__), __LINE__, #__VA_ARGS__)

struct PipeSession {
    QwenEngine *engine = [QwenEngine new];
    NSPipe *requests = [NSPipe pipe], *responses = [NSPipe pipe];

    PipeSession() {
        engine.input = requests.fileHandleForWriting;
        engine.output = responses.fileHandleForReading;
    }

    void submit(NSUInteger number) {
        NSString *phrase = number == 1 ? @"Кабинет 24." : @"Вторая строка.";
        [engine submit:phrase speaker:@"Sohee" language:@"Russian"];
        CHECK_PACKET(!engine.error && [engine.pendingSpeaker isEqual:@"Sohee"]);
        CHECK_PACKET(engine.requestID == number && !engine.chunks && !engine.frames);
        NSFileHandle *reader = requests.fileHandleForReading;
        struct pollfd fd = {reader.fileDescriptor, POLLIN, 0};
        CHECK_PACKET(poll(&fd, 1, 0) == 1 && (fd.revents & POLLIN));
        if (!(fd.revents & POLLIN)) return;
        NSData *line = reader.availableData;
        CHECK_PACKET(line.length && ((const char *)line.bytes)[line.length-1] == '\n');
        NSDictionary *request = [NSJSONSerialization JSONObjectWithData:line options:0 error:nullptr];
        CHECK_PACKET([request isEqual:@{@"id":@(number), @"text":phrase, @"speaker":@"Sohee",
                                        @"language":@"Russian"}] && integerEquals(request[@"id"], number));
    }

    NSData *receive(NSDictionary *fields) {
        NSMutableDictionary *packet = [@{@"id":@(engine.requestID), @"speaker":@"Sohee"} mutableCopy];
        [packet addEntriesFromDictionary:fields];
        NSData *body = [NSJSONSerialization dataWithJSONObject:packet options:0 error:nullptr];
        uint32_t size = CFSwapInt32HostToBig((uint32_t)body.length);
        NSFileHandle *writer = responses.fileHandleForWriting;
        [writer writeData:[NSData dataWithBytes:&size length:sizeof size]];
        [writer writeData:body];
        return [engine takeBlockFor:nil];
    }

    void chunk(NSUInteger seq) {
        NSData *audio = receive(@{@"event":@"chunk", @"seq":@(seq), @"pcm":@"AQD+/w=="});
        CHECK_PACKET([audio isEqualToData:[NSData dataWithBytes:"\x01\x00\xfe\xff" length:4]]);
        CHECK_PACKET(!engine.error && engine.pendingSpeaker && engine.chunks == seq + 1 &&
                     engine.frames == 2 * (seq + 1));
    }

    void end(NSUInteger count) {
        CHECK_PACKET(!receive(@{@"event":@"end", @"chunks":@(count), @"frames":@(2 * count),
                                @"synthesis_s":@0.25}));
        CHECK_PACKET(!engine.error && !engine.pendingSpeaker && engine.synthesis == 0.25);
    }
};

static void consecutiveRequests() {
    PipeSession session;
    session.submit(1);
    session.chunk(0);
    session.chunk(1);
    session.end(2);
    session.submit(2);
    session.chunk(0);
    session.end(1);
    session.submit(3);
    CHECK_PACKET(!session.receive(@{@"event":@"chunk", @"id":@2, @"seq":@0, @"pcm":@"AAA="}));
    CHECK_PACKET(session.engine.error.length && !session.engine.frames);

    PipeSession busy;
    busy.submit(1);
    [busy.engine submit:@"Ещё." speaker:@"Sohee" language:@"Russian"];
    CHECK_PACKET(busy.engine.error.length && busy.engine.requestID == 1);
}

static void malformedPackets() {
    for (NSDictionary *bad in @[@{@"id":@YES}, @{@"speaker":@"Vivian"}, @{@"seq":@2},
                                @{@"pcm":@"AQID"}, @{@"pcm":@""}, @{@"pcm":@"****"}]) {
        PipeSession session;
        session.submit(1);
        NSMutableDictionary *chunk = [@{@"event":@"chunk", @"seq":@0, @"pcm":@"AAA="} mutableCopy];
        [chunk addEntriesFromDictionary:bad];
        CHECK_PACKET(!session.receive(chunk));
        CHECK_PACKET(session.engine.error.length && !session.engine.frames && !session.engine.chunks);
    }
    for (NSDictionary *bad in @[@{@"chunks":@2}, @{@"frames":@1}, @{@"chunks":@YES},
                                @{@"synthesis_s":@YES}, @{@"synthesis_s":@(-1)}]) {
        PipeSession session;
        session.submit(1);
        session.chunk(0);
        NSMutableDictionary *end = [@{@"event":@"end", @"chunks":@1, @"frames":@2,
                                       @"synthesis_s":@0.25} mutableCopy];
        [end addEntriesFromDictionary:bad];
        CHECK_PACKET(!session.receive(end));
        CHECK_PACKET(session.engine.error.length && session.engine.pendingSpeaker);
    }
    PipeSession empty;
    empty.submit(1);
    CHECK_PACKET(!empty.receive(@{@"event":@"end", @"chunks":@0, @"frames":@0, @"synthesis_s":@0}));
    CHECK_PACKET(empty.engine.error.length);
}

static void brokenPipes() {
    PipeSession input;
    [input.requests.fileHandleForReading closeFile];
    [input.engine submit:@"Тест." speaker:@"Sohee" language:@"Russian"];
    CHECK_PACKET(input.engine.error.length && !input.engine.pendingSpeaker);

    PipeSession output;
    output.submit(1);
    [output.responses.fileHandleForWriting closeFile];
    CHECK_PACKET(![output.engine takeBlockFor:nil] && output.engine.error.length);
}

static void boundaries() {
    for (NSString *number in @[@"3.14", @"1 002 003", @"24 %", @"1 минуту", @"в 22:01",
                               @"№ 24", @"https://example.org/42", @"0.33.0"]) {
        for (NSUInteger length = 146; length <= 170; ++length) {
            NSString *prefix = [@"Это " stringByPaddingToLength:length withString:@"текст " startingAtIndex:0];
            prefix = [prefix stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
            NSString *text = [NSString stringWithFormat:@"%@ %@ и продолжаем читать сообщение до конца.", prefix, number];
            NSArray<NSString *> *parts = chunks(text, true);
            CHECK_PACKET([[parts componentsJoinedByString:@" "] isEqual:text]);
            CHECK_PACKET([[parts componentsJoinedByString:@"|"] containsString:number]);
        }
    }
    NSString *dense = [@"123 456 " stringByPaddingToLength:810 withString:@"123 456 " startingAtIndex:0];
    for (NSString *chunk in chunks(dense, true)) CHECK_PACKET(chunk.length && chunk.length <= 400);
    CHECK_PACKET([languageFor(@"Кабинет 24") isEqual:@"Russian"]);
    CHECK_PACKET([languageFor(@"Room 42") isEqual:@"English"]);
    CHECK_PACKET([languageFor(@"123") isEqual:@"Russian"]);
    Gate gate;
    CHECK_PACKET(gate.poll("Кабинет 24",0).empty());
    CHECK_PACKET(gate.poll("Кабинет 24",0.25) == "Кабинет 24");
    CHECK_PACKET(gate.poll("Кабинет 24",0.5).empty());
}

static void cancelWhileWaiting() {
    PipeSession session;
    session.submit(1);
    double start = clockNow();
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 50 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        stopped = 1;
    });
    NSData *block = [session.engine takeBlockFor:nil];
    double elapsed = clockNow() - start;
    [session.responses.fileHandleForWriting closeFile]; // release the blocked background read
    CHECK_PACKET(stopped && !block && !session.engine.error && !session.engine.frames);
    CHECK_PACKET(elapsed < 1.0);
    printf("cancel_wait_s=%.3f\n", elapsed);
}

int main() {
    @autoreleasepool {
        signal(SIGPIPE, SIG_IGN);
        alarm(15); // bound the test if a silent pipe or a missing callback regresses
        consecutiveRequests();
        malformedPackets();
        brokenPipes();
        boundaries();
        cancelWhileWaiting();
        alarm(0);
        printf("checks=%u failed=%u\n", checked, failed);
        return failed ? 1 : 0;
    }
}
