#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// The main thread publishes complete blocks. One audio callback consumes them.
// No heap allocations, locks, logging or AppKit calls on the render thread.
class StreamBuffer {
public:
    static constexpr size_t rate = 24000;
    static constexpr size_t packet = 11520;
    static constexpr size_t initial = 3 * packet;
    static constexpr size_t capacity = 8 * rate;
    static_assert(std::atomic<size_t>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

    size_t played() const { return readPos.load(std::memory_order_acquire); }
    size_t available() const {
        const auto head = played();
        return writePos.load(std::memory_order_acquire) - head;
    }
    size_t space() const { return capacity - available(); }
    size_t underruns() const { return gaps.load(std::memory_order_relaxed); }
    bool buffering() const { return waiting.load(std::memory_order_relaxed); }
    bool drained() const { return ended.load(std::memory_order_acquire) && !available(); }
    bool push(const int16_t *pcm, size_t count) {
        if (!pcm || !count || ended || cancelled || count > space()) return false;
        auto tail = writePos.load(std::memory_order_relaxed);
        for (size_t i=0; i<count; ++i) data[(tail+i) % capacity] = pcm[i] / 32768.f;
        writePos.store(tail + count, std::memory_order_release);
        return true;
    }
    void finish() { ended.store(true, std::memory_order_release); }
    void cancel() { cancelled.store(true, std::memory_order_release); }

    size_t render(float *out, size_t n) {
        std::fill_n(out, n, 0.f);
        if (cancelled.load(std::memory_order_acquire) || !n) return 0;
        const bool eof = ended.load(std::memory_order_acquire);
        const auto head = readPos.load(std::memory_order_relaxed);
        const auto count = writePos.load(std::memory_order_acquire) - head;
        if (waiting.load(std::memory_order_relaxed)) {
            if (!eof && count < threshold) return 0;
            waiting.store(false, std::memory_order_relaxed);
        }
        const auto take = std::min(n, count);
        const auto first = std::min(take, capacity - head % capacity);
        std::copy_n(data.data() + head % capacity, first, out);
        std::copy_n(data.data(), take - first, out + first);
        for (size_t i=0; i<take && fadeIn; ++i)
            out[i] *= float(fade - --fadeIn) / fade;
        if (take < n && !eof) {
            // An underrun costs silence, never frames. Only taper at a real gap.
            const auto span = std::min(fade, take);
            for (size_t i=0; i<span; ++i) out[take-1-i] *= float(i) / span;
            fadeIn = fade;
            threshold = std::min(threshold + 2 * packet, 8 * packet);
            gaps.fetch_add(1, std::memory_order_relaxed);
            waiting.store(true, std::memory_order_relaxed);
        }
        readPos.store(head + take, std::memory_order_release);
        return take;
    }

private:
    std::array<float,capacity> data{};
    std::atomic<size_t> readPos{0}, writePos{0}, gaps{0};
    std::atomic<bool> ended{false}, cancelled{false}, waiting{true};
    // Render thread only.
    static constexpr size_t fade = 96;
    size_t threshold = initial, fadeIn = 0;
};
