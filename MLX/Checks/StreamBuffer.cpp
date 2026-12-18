// Standalone C++17 checks. No audio device, model, or macOS UI required.
#include "../Source/StreamBuffer.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "StreamBuffer.cpp:%d: %s\n", __LINE__, #expr); \
    std::exit(1); \
} } while (false)

using B = StreamBuffer;
static_assert(B::rate == 24000 && B::initial == 34560 && B::capacity == 192000);

// Prefill with non-silence to check both the unused tail and the write bounds.
static std::vector<float> pull(B &b, size_t frames, size_t expected) {
    std::vector<float> out(frames + 2, 9.0f);
    CHECK(b.render(out.data() + 1, frames) == expected);
    CHECK(out.front() == 9.0f && out.back() == 9.0f);
    for (size_t i = expected; i < frames; ++i) CHECK(out[i + 1] == 0);
    return {out.begin() + 1, out.begin() + 1 + expected};
}

static void shortPhrase() {
    B b;
    const int16_t pcm[] = {-32768, -1, 0, 1, 32767};
    CHECK(b.available() == 0 && b.space() == B::capacity && !b.drained());
    CHECK(!b.push(nullptr, 1) && !b.push(pcm, 0));
    CHECK(b.push(pcm, 5));
    pull(b, 127, 0);
    CHECK(b.buffering() && b.played() == 0 && b.available() == 5);
    b.finish();
    CHECK(!b.drained() && !b.push(pcm, 5));
    const auto out = pull(b, 511, 5);
    for (size_t i = 0; i < 5; ++i) CHECK(out[i] == pcm[i] / 32768.0f);
    CHECK(b.drained() && b.played() == 5);
    pull(b, 127, 0);
    CHECK(b.underruns() == 0 && b.played() == 5);
}

static void starvation() {
    B b;
    constexpr size_t restart = B::initial + 23040;
    std::vector<int16_t> pcm(restart, 16384);
    CHECK(b.push(pcm.data(), B::initial - 1));
    pull(b, 127, 0);
    CHECK(b.push(pcm.data(), 1));
    for (float f : pull(b, B::initial - 257, B::initial - 257)) CHECK(f == 0.5f);
    CHECK(!b.buffering() && !b.underruns());
    const auto tail = pull(b, 511, 257);
    for (size_t i = 0; i < 257 - 96; ++i) CHECK(tail[i] == 0.5f);
    CHECK(std::is_sorted(tail.rbegin(), tail.rend()));
    CHECK(tail[257 - 48] > 0.2f && tail[257 - 48] < 0.3f);
    CHECK(tail.back() >= 0 && tail.back() < 0.01f);
    CHECK(b.buffering() && b.underruns() == 1 && b.played() == B::initial);
    pull(b, 127, 0);
    CHECK(b.push(pcm.data(), restart - 1));
    pull(b, 511, 0);
    CHECK(b.buffering() && b.underruns() == 1);
    CHECK(b.push(pcm.data(), 1));
    const auto head = pull(b, 127, 127);
    CHECK(!b.buffering() && std::is_sorted(head.begin(), head.end()));
    CHECK(head.front() >= 0 && head.front() < 0.01f);
    CHECK(head[48] > 0.2f && head[48] < 0.3f && head[96] == 0.5f);
    b.finish();
    for (float f : pull(b, restart, restart - 127)) CHECK(f == 0.5f);
    CHECK(b.drained() && b.played() == B::initial + restart && b.underruns() == 1);
}

static void finishDuringRebuffer() {
    B b;
    std::vector<int16_t> pcm(B::initial, 16384);
    CHECK(b.push(pcm.data(), pcm.size()));
    pull(b, B::initial, B::initial);
    CHECK(!b.underruns());
    pull(b, 127, 0);
    CHECK(b.buffering() && b.underruns() == 1);
    CHECK(b.push(pcm.data(), 157));
    pull(b, 127, 0);
    b.finish();
    // A short final block must not wait for the new threshold. The ramp
    // crosses a callback boundary, without restarting at the second pull.
    const auto a = pull(b, 31, 31);
    const auto z = pull(b, 511, 126);
    CHECK(a.back() > 0 && a.back() < z.front() && z.back() == 0.5f);
    CHECK(b.drained() && b.played() == B::initial + 157 && b.underruns() == 1);
}

static void cancelPlayback() {
    std::vector<int16_t> pcm(B::initial, -16384);
    for (size_t played : {0u, 511u}) {
        B b;
        CHECK(b.push(pcm.data(), pcm.size()));
        if (played) pull(b, played, played);
        b.cancel();
        CHECK(!b.push(pcm.data(), 1));
        pull(b, 127, 0);
        CHECK(b.played() == played && b.underruns() == 0);
    }
}

// Keep enough data ready for each pull, independent of thread scheduling.
// Vary both chunk sizes to cross the ends of the ring at different offsets.
static void concurrentWraps() {
    B b;
    std::vector<int16_t> pcm(12 * B::capacity + 73);
    for (size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = int((i * 40503 + i / 65536) % 65536) - 32768;
    CHECK(b.push(pcm.data(), B::capacity));
    CHECK(b.space() == 0 && !b.push(pcm.data(), 1));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    auto retry = [&] {
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::yield();
    };
    std::thread producer([&] {
        size_t pos = B::capacity;
        while (pos < pcm.size()) {
            size_t n = std::min(pcm.size() - pos, 1 + (pos * 17) % B::rate);
            while (b.space() < n) retry();
            CHECK(b.push(pcm.data() + pos, n));
            pos += n;
        }
        b.finish();
    });
    size_t pos = 0;
    while (pos < pcm.size()) {
        size_t n = std::min(pcm.size() - pos, 127 + (pos * 31) % 1920);
        while (b.available() < n) retry();
        for (float f : pull(b, n, n)) {
            CHECK(f == pcm[pos] / 32768.0f);
            ++pos;
        }
    }
    producer.join();
    pull(b, 127, 0);
    CHECK(b.drained() && b.played() == pcm.size() && b.underruns() == 0);
    CHECK(b.space() == B::capacity && b.available() == 0);
}

int main() {
    shortPhrase();
    starvation();
    finishDuringRebuffer();
    cancelPlayback();
    concurrentWraps();
    std::puts("StreamBuffer OK: short EOF, rebuffer and ramps, cancel, concurrent SPSC (12 wraps)");
}
