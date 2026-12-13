#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "cpu_affinity.hpp"
#include "latency_histogram.hpp"
#include "memory_arena.hpp"
#include "order_book.hpp"
#include "spsc_ring_buffer.hpp"
#include "strategy_evaluator.hpp"
#include "tick.hpp"

namespace chronotrade::benchmark {

struct BenchResult {
    LatencyHistogram hist{};
    uint64_t checksum{0};
    uint64_t wall_time_us{0};
};

// version 1: single threaded in-memory loop (heap vs zero-allocation arena)
BenchResult run_single_threaded(const std::vector<Tick>& ticks, bool use_heap) {
    // warm up pass
    {
        MemoryArena warmup_arena(20'000, use_heap);
        OrderBook warmup_book(warmup_arena, 20'000);
        StrategyEvaluator warmup_start;
        for (std::size_t i = 0; i < 10'000 && i < ticks.size(); ++i) {
            if (ticks[i].side == 'C') {
                warmup_book.cancel_order(ticks[i].order_id);
            } else if (Order* o = warmup_arena.allocate()) {
                o->order_id = ticks[i].order_id;
                o->price = ticks[i].price;
                o->quantity = ticks[i].quantity;
                o->side = ticks[i].side;
                warmup_book.process_order(o);
            }
            warmup_start.on_price_update(ticks[i].price);
        }

        for (std::size_t i = 0; i < 10'000 && i < ticks.size(); ++i) {
            warmup_book.cancel_order(ticks[i].order_id);
        }
    }

    MemoryArena arena(DEFAULT_ARENA_CAPACITY, use_heap);
    OrderBook book(arena, ticks.size() + 1);
    StrategyEvaluator strategy;
    BenchResult res{};

    const auto wall_t0 = std::chrono::steady_clock::now();

    for (const auto& tick: ticks) {
        const auto t0 = std::chrono::steady_clock::now();

        if (tick.side == 'C'){
            book.cancel_order(tick.order_id);
        } else {
            Order* order = arena.allocate();
            order->order_id = tick.order_id;
            order->timestamp = tick.timestamp;
            order->price = tick.price;
            order->quantity = tick.quantity;
            order->side = tick.side;
            book.process_order(order);
        }

        const int64_t best_bid = book.get_best_bid();
        const int64_t best_ask = book.get_best_ask();
        const int64_t ref_price = (best_bid > 0 && best_ask <= MAX_BOOK_PRICE)
                                    ? (best_bid + best_ask) / 2
                                    : tick.price;
        strategy.on_price_update(ref_price);

        const auto t1 = std::chrono::steady_clock::now();
        res.hist.record(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());

        volatile int64_t sink = book.total_trades() + strategy.total_pnl();
        (void)sink;
    }

    const auto wall_t1 = std::chrono::steady_clock::now();
    res.wall_time_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(wall_t1 - wall_t0).count());
    res.checksum = book.state_checksum();

    for (const auto& tick: ticks) {
        book.cancel_order(tick.order_id);
    }

    return res;
}

// version 2: 2-core lock free SPSC + 64 KB streaming + CPU pinning
BenchResult run_v2_spsc_pipeline(const std::string& data_path, std::size_t max_order_id) {
    constexpr std::size_t CHUNK_BYTES = 64 * 1024;
    constexpr std::size_t TICKS_PER_CHUNK = CHUNK_BYTES / sizeof(Tick);

    SpscRingBuffer<Tick, 65'536> ring_buffer;
    std::atomic<bool> producer_done{false};

    const auto wall_t0 = std::chrono::steady_clock::now();

    std::thread io_thread([&]() {
        pin_thread_to_core(0);
        std::ifstream in(data_path, std::ios::binary);
        std::array<Tick, TICKS_PER_CHUNK> chunk{};
        while (in) {
            in.read(reinterpret_cast<char*>(chunk.data()), CHUNK_BYTES);
            const std::size_t count = static_cast<std::size_t>(in.gcount()) / sizeof(Tick);
            for (std::size_t i = 0; i < count; ++i) {
                while (!ring_buffer.try_push(chunk[i])) {
                    std::this_thread::yield();
                }
            }
        }
        producer_done.store(true, std::memory_order_release);
    });

    pin_thread_to_core(1);
    
    MemoryArena arena(DEFAULT_ARENA_CAPACITY, false);
    OrderBook book(arena, max_order_id + 1);
    StrategyEvaluator strategy;
    BenchResult res{};

    auto process_tick = [&](const Tick& tick) noexcept {
        const auto t0 = std::chrono::steady_clock::now();

        if (tick.side == 'C') {
            book.cancel_order(tick.order_id);
        } else {
            Order* order = arena.allocate();
            order->order_id = tick.order_id;
            order->timestamp = tick.timestamp;
            order->price = tick.price;
            order->quantity = tick.quantity;
            order->side = tick.side;
            book.process_order(order);
        }

        const int64_t best_bid = book.get_best_bid();
        const int64_t best_ask = book.get_best_ask();
        const int64_t ref_price = (best_bid > 0 && best_ask <= MAX_BOOK_PRICE)
                                    ? (best_bid + best_ask) / 2
                                    : tick.price;

        strategy.on_price_update(ref_price);

        const auto t1 = std::chrono::steady_clock::now();
        res.hist.record(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());

        volatile int64_t sink = book.total_trades() + strategy.total_pnl();
        (void)sink;
    };

    Tick tick{};
    while (true) {
        if (ring_buffer.try_pop(tick)) {
            process_tick(tick);
        } else if (producer_done.load(std::memory_order_acquire)) {
            while (ring_buffer.try_pop(tick)) {
                process_tick(tick);
            }
            break;
        }
    }

    io_thread.join();

    const auto wall_t1 = std::chrono::steady_clock::now();
    res.wall_time_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(wall_t1 - wall_t0).count());
    res.checksum = book.state_checksum();

    for (uint64_t id = 1; id <= max_order_id; ++id) {
        book.cancel_order(id);
    }

    return res;
} 

}

int main(int argc, char* argv[]) {
    const std::string data_path = (argc > 1) ? argv[1] : "data/historical_ticks.bin";

    std::ifstream in(data_path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "Error: Could not open " << data_path << "\n";
        return 1;
    }

    const std::streamsize file_size = in.tellg();
    in.seekg(0, std::ios::beg);
    const std::size_t num_ticks = static_cast<std::size_t>(file_size) / sizeof(chronotrade::Tick);

    std::vector<chronotrade::Tick> ticks(num_ticks);
    in.read(reinterpret_cast<char*>(ticks.data()), file_size);
    in.close();

    std::cout << "Running 3-Way A/B/C Benchmark (" << num_ticks << " ticks, -O3 -march=native)...\n\n";

    const auto heap_res = chronotrade::benchmark::run_single_threaded(ticks, /*use_heap=*/true);
    const auto v1_res   = chronotrade::benchmark::run_single_threaded(ticks, /*use_heap=*/false);
    const auto v2_res   = chronotrade::benchmark::run_v2_spsc_pipeline(data_path, num_ticks);

    if (heap_res.checksum != v1_res.checksum || v1_res.checksum != v2_res.checksum) {
        std::cerr << "CRITICAL: State checksum mismatch across runs!\n";
        return 1;
    }

    std::cout << "Deterministic FNV-1a Checksum: 0x" << std::hex << v2_res.checksum << std::dec << " [ALL 3 MATCH]\n\n";

    auto print_row = [](const std::string& label, const chronotrade::benchmark::BenchResult& r) {
        std::cout << std::left << std::setw(28) << label
                  << " | P50: "   << std::setw(4) << r.hist.percentile(0.50)  << " ns"
                  << " | P99: "   << std::setw(4) << r.hist.percentile(0.99)  << " ns"
                  << " | P99.9: " << std::setw(5) << r.hist.percentile(0.999) << " ns"
                  << " | Wall: "  << std::setw(6) << r.wall_time_us           << " us\n";
    };

    print_row("1. Standard Heap (new/del)",  heap_res);
    print_row("2. ChronoTrade v1 (Arena)",    v1_res);
    print_row("3. ChronoTrade v2 (2C SPSC)",  v2_res);

    // Export summary CSV for matplotlib chart
    std::ofstream csv("data/latency_v2_final.csv");
    csv << "metric,heap_ns,v1_arena_ns,v2_spsc_ns\n"
        << "P50,"   << heap_res.hist.percentile(0.50)  << "," << v1_res.hist.percentile(0.50)  << "," << v2_res.hist.percentile(0.50)  << "\n"
        << "P99,"   << heap_res.hist.percentile(0.99)  << "," << v1_res.hist.percentile(0.99)  << "," << v2_res.hist.percentile(0.99)  << "\n"
        << "P99.9," << heap_res.hist.percentile(0.999) << "," << v1_res.hist.percentile(0.999) << "," << v2_res.hist.percentile(0.999) << "\n";
    csv.close();

    std::cout << "\nExported summary telemetry to data/latency_v2_final.csv\n";
    return 0;
}
