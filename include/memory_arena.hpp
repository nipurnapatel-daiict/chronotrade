#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace chronotrade {

constexpr std::size_t CACHE_LINE_SIZE = 64;
constexpr std::size_t DEFAULT_ARENA_CAPACITY = 1'000'000;

struct alignas(CACHE_LINE_SIZE) Order {
    uint64_t order_id{0};
    uint64_t timestamp{0};
    int64_t price{0};
    Order* next{nullptr};
    Order* prev{nullptr};
    uint32_t quantity{0};
    char side{'\0'};
};

static_assert(sizeof(Order) == CACHE_LINE_SIZE, "Order must fit strictly in 64-byte cache line");

class MemoryArena {
public:
    explicit MemoryArena(std::size_t capacity = DEFAULT_ARENA_CAPACITY, bool use_heap = false);

    MemoryArena(const MemoryArena&) = delete;
    MemoryArena& operator=(const MemoryArena&) = delete;

    [[nodiscard]] Order* allocate() noexcept;

    void deallocate(Order* ptr) noexcept;

    [[nodiscard]] std::size_t capacity() const noexcept {return pool_.size(); }
    [[nodiscard]] std::size_t in_use() const noexcept {return pool_.size() - free_indices_.size(); }
    [[nodiscard]] std::size_t available() const noexcept {
        return use_heap_ ? DEFAULT_ARENA_CAPACITY : free_indices_.size(); // <-- REPLACE THIS LINE
    }

private:
    std::vector<Order> pool_;
    std::vector<uint32_t> free_indices_;   
    bool use_heap_{false};
};

} 