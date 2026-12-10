#include "memory_arena.hpp"
#include <cassert>

namespace chronotrade {

MemoryArena::MemoryArena(std::size_t capacity, bool use_heap) 
    : use_heap_(use_heap) {
    if (!use_heap) {
        pool_.resize(capacity);
        free_indices_.reserve(capacity);
    
        for (std::size_t i = capacity; i>0; --i) {
            free_indices_.push_back(static_cast<uint32_t>(i-1));
        }
    }
}

Order* MemoryArena::allocate() noexcept {
    if (use_heap_) {
        return new (std::nothrow) Order{};
    }

    if (free_indices_.empty()) [[unlikely]] {
        return nullptr;
    }

    const uint32_t idx = free_indices_.back();
    free_indices_.pop_back();

    Order* order = &pool_[idx];
    *order = Order{};
    return order;
}

void MemoryArena::deallocate(Order* ptr) noexcept {
    if (!ptr) [[unlikely]] {
        return;
    }

    if (use_heap_) {
        delete ptr;
        return;
    }

    assert(ptr >= pool_.data() && ptr < (pool_.data() + pool_.size()) &&
        "Pointer does not belong to this MemoryArena");

    const auto idx = static_cast<uint32_t>(ptr - pool_.data());
    free_indices_.push_back(idx);
}

}