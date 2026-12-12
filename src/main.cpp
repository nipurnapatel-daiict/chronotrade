#include <array>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#include "cpu_affinity.hpp"
#include "latency_histogram.hpp"
#include "memory_arena.hpp"
#include "order_book.hpp"
#include "spsc_ring_buffer.hpp"
#include "strategy_evaluator.hpp"
#include "tick.hpp"

int main(int argc, char* argv[]) {
    const std::string data_path = (argc > 1) ? argv[1] : "data/historical_ticks.bin";

    constexpr std::size_t CHUNK_BYTES = 64 * 1024; // 64 KB fixed I/O buffer
    constexpr std::size_t TICKS_PER_CHUNK = CHUNK_BYTES / sizeof(chronotrade::Tick); // 2,048 ticks

    chronotrade::SpscRingBuffer<chronotrade::Tick, 65'536> ring_buffer;
    std::atomic<bool> producer_done{false};
    std::atomic<bool> consumer_abort{false}; // prevents deadlock if consumer aborts early
    std::atomic<bool> io_error{false};
    uint64_t ticks_streamed = 0;

    // Core 0: Disk I/O Producer Thread (O(1) 64 KB chunk streaming)
    std::thread io_thread([&]() {
        chronotrade::pin_thread_to_core(0);

        std::ifstream in(data_path, std::ios::binary);
        if (!in) {
            io_error.store(true, std::memory_order_release);
            producer_done.store(true, std::memory_order_release);
            return;
        }

        std::array<chronotrade::Tick, TICKS_PER_CHUNK> chunk{};
        while (in) {
            in.read(reinterpret_cast<char*>(chunk.data()), CHUNK_BYTES);
            const std::size_t bytes_read = static_cast<std::size_t>(in.gcount());

            // catch truncated/corrupted binary files
            if (bytes_read % sizeof(chronotrade::Tick) != 0) {
                io_error.store(true, std::memory_order_release);
                producer_done.store(true, std::memory_order_release);
                return;
            }

            const std::size_t count = bytes_read / sizeof(chronotrade::Tick);

            for (std::size_t i = 0; i < count; ++i) {
                while (!ring_buffer.try_push(chunk[i])) {
                    // exit cleanly if consumer hit an error
                    if (consumer_abort.load(std::memory_order_acquire)) {
                        return;
                    }
                    std::this_thread::yield();
                }
                ++ticks_streamed;
            }
        }

        producer_done.store(true, std::memory_order_release);
    });

    // Core 1: Zero-Allocation Matching & Strategy Engine
    chronotrade::pin_thread_to_core(1);

    chronotrade::MemoryArena arena(chronotrade::DEFAULT_ARENA_CAPACITY);
    chronotrade::OrderBook book(arena, chronotrade::MAX_ORDER_ID);
    chronotrade::StrategyEvaluator strategy;
    chronotrade::LatencyHistogram histogram;

    chronotrade::Tick tick{};
    uint64_t ticks_processed = 0;

    // shared helper so main loop & final drain run identical logic (including strategy + histogram)
    auto process_tick = [&](const chronotrade::Tick& t) -> bool {
        const auto t0 = std::chrono::steady_clock::now();

        if (t.side == 'C') {
            book.cancel_order(t.order_id);
        } else {
            chronotrade::Order* order = arena.allocate();
            if (!order) [[unlikely]] {
                std::cerr << "Error: MemoryArena exhausted.\n";
                return false;
            }
            order->order_id  = t.order_id;
            order->timestamp = t.timestamp;
            order->price     = t.price;
            order->quantity  = t.quantity;
            order->side      = t.side;

            book.process_order(order);
        }

        const int64_t best_bid = book.get_best_bid();
        const int64_t best_ask = book.get_best_ask();
        const int64_t ref_price = (best_bid > 0 && best_ask <= chronotrade::MAX_BOOK_PRICE)
                                      ? (best_bid + best_ask) / 2
                                      : t.price;
        strategy.on_price_update(ref_price);

        const auto t1 = std::chrono::steady_clock::now();
        histogram.record(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
        ++ticks_processed;
        return true;
    };

    while (true) {
        if (ring_buffer.try_pop(tick)) {
            if (!process_tick(tick)) {
                consumer_abort.store(true, std::memory_order_release);
                break;
            }
        } else if (producer_done.load(std::memory_order_acquire)) {
            // Drain any final items pushed right before producer_done flag
            while (ring_buffer.try_pop(tick)) {
                if (!process_tick(tick)) {
                    break;
                }
            }
            break;
        }
    }

    io_thread.join();

    if (io_error.load(std::memory_order_acquire)) {
        std::cerr << "Error: Could not open or read valid ticks from " << data_path << "\n";
        return 1;
    }

    if (consumer_abort.load(std::memory_order_acquire)) {
        return 1;
    }

    std::cout << "=== ChronoTrade v2 (2-Core Lock-Free SPSC Engine) ===\n"
              << "Ticks Processed       : " << ticks_processed << "\n"
              << "Total Trades          : " << book.total_trades() << "\n"
              << "Matched Volume        : " << book.total_matched_volume() << "\n"
              << "Resting Orders        : " << book.active_order_count() << "\n"
              << "Arena Slots Used      : " << arena.in_use() << " / " << arena.capacity() << "\n"
              << "Rejected Passive      : " << book.rejected_passive_orders() << "\n"
              << "Strategy Signals      : " << strategy.signal_count() << "\n"
              << "Total PnL (cents)     : " << strategy.total_pnl() << "\n"
              << "Risk Kill-Switch      : " << (strategy.is_killed() ? "TRIPPED" : "OK") << "\n"
              << "State Checksum        : 0x" << std::hex << book.state_checksum() << std::dec << "\n"
              << "Latency P50/P99/P99.9 : " << histogram.percentile(0.50) << " ns / "
                                              << histogram.percentile(0.99) << " ns / "
                                              << histogram.percentile(0.999) << " ns\n";

    return 0;
}
