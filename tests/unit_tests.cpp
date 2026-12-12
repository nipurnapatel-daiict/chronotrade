#include <iostream>
#include <cstdlib>
#include <thread>
#include <cstdint>
#include <cassert>
#undef NDEBUG   

#include "memory_arena.hpp"
#include "order_book.hpp"
#include "strategy_evaluator.hpp"
#include "checksum.hpp"
#include "latency_histogram.hpp"
#include "spsc_ring_buffer.hpp"

// #define CHECK(expr)                                                                     \
//     do {                                                                                \
//         if (!(expr)) [[unlikely]] {                                                     \
//             std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " #expr "\n"; \
//             std::abort();                                                               \
//         }                                                                               \
//     } while (false)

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

void test_order_book_matching() {
    MemoryArena arena(100);
    OrderBook book(arena);

    // seed 3 Ask levels: 100 @ 10010, 150 @ 10020, 200 @ 10030
    int64_t ask_prices[3] = {10010, 10020, 10030};
    uint32_t ask_qtys[3]  = {100, 150, 200};
    for (int i = 0; i < 3; ++i) {
        Order* ask = arena.allocate();
        ask->order_id = static_cast<uint64_t>(i + 1);
        ask->price    = ask_prices[i];
        ask->quantity = ask_qtys[i];
        ask->side     = 'S';
        book.process_order(ask);
    }

    assert(book.get_best_ask() == 10010);
    assert(arena.in_use() == 3);

    // incoming Buy sweeps first 2 Ask levels (100 + 150 = 250) and rests 50 @ 10025
    Order* sweep_buy = arena.allocate();
    sweep_buy->order_id = 4;
    sweep_buy->price    = 10025;
    sweep_buy->quantity = 300;
    sweep_buy->side     = 'B';
    book.process_order(sweep_buy);

    assert(book.total_trades() == 2);
    assert(book.total_matched_volume() == 250);
    assert(book.last_trade_price() == 10020);
    assert(book.get_best_bid() == 10025);
    assert(book.get_best_ask() == 10030);
    assert(book.active_order_count() == 2); // Remaining 50 Bid + 200 Ask
    assert(arena.in_use() == 2);

    // incoming Sell clears resting Bid (50 @ 10025) completely
    Order* clear_sell = arena.allocate();
    clear_sell->order_id = 5;
    clear_sell->price    = 10025;
    clear_sell->quantity = 50;
    clear_sell->side     = 'S';
    book.process_order(clear_sell);

    assert(book.get_best_bid() == 0);
    assert(book.active_order_count() == 1);
    assert(arena.in_use() == 1);

    // Cancel final Ask (ID 3) -> 100% arena slots recovered
    assert(book.cancel_order(3));
    assert(arena.available() == 100);

    assert(book.state_checksum() != chronotrade::Fnv1a64::OFFSET_BASIS);

    std::cout << "[PASS] test_order_book_matching\n";
}

void test_strategy_ma_crossover() {
    chronotrade::StrategyEvaluator strategy;

    // Warm up both windows with 200 ticks at baseline price 10000
    // Fast MA (50) == Slow MA (200) == 10000 -> No crossover signal yet
    for (int i = 0; i < 200; ++i) {
        strategy.on_price_update(10000);
    }

    assert(strategy.position() == 0);
    assert(strategy.signal_count() == 0);

    // Push 50 higher ticks at 10500
    // Fast MA climbs above Slow MA -> Triggers Long (Buy) crossover signal
    for (int i = 0; i < 50; ++i) {
        strategy.on_price_update(10500);
    }

    assert(strategy.position() == 1);
    assert(strategy.signal_count() == 1);

    std::cout << "[PASS] test_strategy_ma_crossover\n";
}

void test_latency_histogram() {
    chronotrade::LatencyHistogram hist;
    
    for (int64_t ns = 1; ns <= 100; ++ns) {
        hist.record(ns);
    }

    assert(hist.count() == 100);
    assert(hist.min_ns() == 1);
    assert(hist.max_ns() == 100);
    assert(hist.percentile(0.50) == 51);
    assert(hist.percentile(0.99) == 100);

    std::cout << "[PASS] test_latency_histogram\n";
}

void test_spsc_ring_buffer() {
    // Part 1: Single-threaded wrap-around, full, and empty boundary checks
    chronotrade::SpscRingBuffer<int64_t, 4> small_ring; // Holds max 3 items (Capacity - 1)
    int64_t out = 0;

    assert(!small_ring.try_pop(out)); // Empty initially
    assert(small_ring.try_push(10));
    assert(small_ring.try_push(20));
    assert(small_ring.try_push(30));
    assert(!small_ring.try_push(40)); // Full! Must reject 4th item

    assert(small_ring.try_pop(out) && out == 10);
    assert(small_ring.try_push(40)); // Wraps around cleanly via & MASK
    assert(small_ring.try_pop(out) && out == 20);
    assert(small_ring.try_pop(out) && out == 30);
    assert(small_ring.try_pop(out) && out == 40);
    assert(!small_ring.try_pop(out)); // Empty again

    // Part 2: Multi-threaded producer -> consumer stress test (1,000,000 items)
    constexpr int64_t NUM_ITEMS = 1'000'000;
    chronotrade::SpscRingBuffer<int64_t, 1024> mt_ring;

    std::thread producer([&]() {
        for (int64_t i = 1; i <= NUM_ITEMS; ++i) {
            while (!mt_ring.try_push(i)) {
                std::this_thread::yield();
            }
        }
    });

    int64_t expected = 1;
    while (expected <= NUM_ITEMS) {
        int64_t val = 0;
        if (mt_ring.try_pop(val)) {
            assert(val == expected); // Verifies strict FIFO order & zero corruption
            ++expected;
        } else {
            std::this_thread::yield();
        }
    }

    producer.join();
    std::cout << "[PASS] test_spsc_ring_buffer\n";
}

} // namespace chronotrade::tests

int main() {
    chronotrade::tests::test_memory_arena();
    chronotrade::tests::test_order_book_resting_and_cancel();
    chronotrade::tests::test_order_book_matching();
    chronotrade::tests::test_strategy_ma_crossover();
    chronotrade::tests::test_latency_histogram();
    chronotrade::tests::test_spsc_ring_buffer();
    std::cout << "All unit tests passed!\n";
    return 0;
}
