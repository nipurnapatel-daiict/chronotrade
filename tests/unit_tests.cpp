#include <iostream>
#include <cassert>
#include "memory_arena.hpp"
#include "order_book.hpp"

namespace chronotrade::tests {

void test_memory_arena() {
    constexpr std::size_t TEST_OPS = 100'000;
    MemoryArena arena(TEST_OPS);
    std::vector<Order*> active;
    active.reserve(TEST_OPS);

    for (std::size_t i = 0; i < TEST_OPS; ++i) {
        Order* ord = arena.allocate();
        assert(ord != nullptr);
        assert(reinterpret_cast<std::uintptr_t>(ord) % CACHE_LINE_SIZE == 0);
        active.push_back(ord);
    }
    assert(arena.available() == 0);
    assert(arena.allocate() == nullptr);

    for (Order* ord : active) {
        arena.deallocate(ord);
    }
    assert(arena.available() == TEST_OPS);
    std::cout << "[PASS] test_memory_arena\n";
}

void test_order_book_resting_and_cancel() {
    MemoryArena arena(1'000);
    OrderBook book(arena);

    for (uint64_t i = 0; i < 25; ++i) {
        Order* bid = arena.allocate();
        bid->order_id = i + 1;
        bid->price    = 9975 + static_cast<int64_t>(i);
        bid->quantity = 100;
        bid->side     = 'B';
        assert(book.add_order(bid));

        Order* ask = arena.allocate();
        ask->order_id = 26 + i;
        ask->price    = 10001 + static_cast<int64_t>(i);
        ask->quantity = 200;
        ask->side     = 'S';
        assert(book.add_order(ask));
    }

    assert(book.get_best_bid() == 9999);
    assert(book.get_best_ask() == 10001);

    assert(book.cancel_order(25));
    assert(book.cancel_order(26));
    assert(book.get_best_bid() == 9998);
    assert(book.get_best_ask() == 10002);

    for (uint64_t id = 1; id <= 50; ++id) {
        if (id != 25 && id != 26) assert(book.cancel_order(id));
    }
    assert(arena.available() == 1'000);
    std::cout << "[PASS] test_order_book_resting_and_cancel\n";
}

} // namespace chronotrade::tests

int main() {
    chronotrade::tests::test_memory_arena();
    chronotrade::tests::test_order_book_resting_and_cancel();
    std::cout << "All unit tests passed!\n";
    return 0;
}
