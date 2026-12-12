#pragma once

#include <atomic>
#include <cstddef>
#include <new>
#include <vector>
#include "memory_arena.hpp"

namespace chronotrade {

template <typename T, std::size_t Capacity = 65'536>
class SpscRingBuffer {
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be power of 2");
    static_assert(Capacity >=2, "Capacity must be at least 2");

public:
    SpscRingBuffer() : buffer_(Capacity) {}

    SpscRingBuffer(const SpscRingBuffer&) = delete;
    SpscRingBuffer& operator=(const SpscRingBuffer&) = delete;

    // producer (core 0) : push single item without locks
    [[nodiscard]] bool try_push(const T& item) noexcept {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        const std::size_t next_head = (head + 1) & MASK;

        if (next_head == cached_tail_) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (next_head == cached_tail_) {
                return false; // ring buffer full
            }
        }

        buffer_[head] = item;
        head_.store(next_head, std::memory_order_release);
        return true;
    }

    // consumer (core 1) : pop single item without locks
    [[nodiscard]] bool try_pop(T& out_item) noexcept {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);

        if (tail == cached_head_) {
            cached_head_ = head_.load(std::memory_order_acquire);
            if (tail == cached_head_) {
                return false; // ring buffer empty
            }
        }

        out_item = buffer_[tail];
        tail_.store((tail + 1) & MASK, std::memory_order_release);
        return true;
    }

private:
    static constexpr std::size_t MASK = Capacity - 1;

    std::vector<T> buffer_;

    alignas(CACHE_LINE_SIZE) std::atomic<std::size_t> head_{0};
    std::size_t cached_tail_{0};

    alignas(CACHE_LINE_SIZE) std::atomic<std::size_t> tail_{0};
    std::size_t cached_head_{0};
};

}