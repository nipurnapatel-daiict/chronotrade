#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <string>
#include <vector>
#include <iostream>
#include <cassert>

#include "memory_arena.hpp"
#include "order_book.hpp"
#include "strategy_evaluator.hpp"
#include "tick.hpp"

namespace chronotrade::benchmark {

struct LatencyStats {
    int64_t min_ns{0};
    int64_t p50_ns{0};
    int64_t p99_ns{0};
    int64_t p999_ns{0};
    int64_t max_ns{0};
    double mean_ns{0.0};
};

LatencyStats compute_stats(std::vector<int64_t>& samples) {
    if (samples.empty()) return LatencyStats{};

    std::sort(samples.begin(), samples.end());
    const std::size_t n = samples.size();
    const double sum = std::accumulate(samples.begin(), samples.end(), 0.0);

    return LatencyStats{
        .min_ns = samples.front(),
        .p50_ns = samples[static_cast<std::size_t>(.50 * n)],
        .p99_ns = samples[static_cast<std::size_t>(0.99 * n)],
        .p999_ns = samples[static_cast<std::size_t>(0.999 * n)],
        .max_ns = samples.back(), 
        .mean_ns = sum / static_cast<double>(n)
    };
}

std::vector<int64_t> run_benchmark(const std::vector<Tick>& ticks, bool use_heap, uint64_t& out_checksum) {
    std::vector<int64_t> latencies;
    latencies.reserve(ticks.size());

    // Warm-up pass to prime CPU caches & branch predictors
    {
        MemoryArena warmup_arena(20'000, use_heap);
        OrderBook warmup_book(warmup_arena, 20'000);
        StrategyEvaluator warmup_strat;
        for (std::size_t i = 0; i < 10'000 && i < ticks.size(); ++i) {
            if (ticks[i].side == 'C') {
                warmup_book.cancel_order(ticks[i].order_id);
            } else {
                Order* o = warmup_arena.allocate();
                o->order_id = ticks[i].order_id;
                o->price    = ticks[i].price;
                o->quantity = ticks[i].quantity;
                o->side     = ticks[i].side;
                warmup_book.process_order(o);
            }
            warmup_strat.on_price_update(ticks[i].price);
        }
    
        // Drain resting orders so heap warm-up doesn't leak
        for (std::size_t i = 0; i < 10'000 && i < ticks.size(); ++i) {
            warmup_book.cancel_order(ticks[i].order_id);
        }
    }

    MemoryArena arena(DEFAULT_ARENA_CAPACITY, use_heap);
    OrderBook book(arena, ticks.size() + 1);
    StrategyEvaluator strategy;

    for (const auto& tick : ticks) {
        const auto t0 = std::chrono::steady_clock::now();

        if (tick.side == 'C') {
            book.cancel_order(tick.order_id);
        } else {    
            Order* order = arena.allocate();
            order->order_id  = tick.order_id;
            order->timestamp = tick.timestamp;
            order->price     = tick.price;
            order->quantity  = tick.quantity;
            order->side      = tick.side;
    
            book.process_order(order);
        }

        const int64_t best_bid = book.get_best_bid();
        const int64_t best_ask = book.get_best_ask();
        const int64_t ref_price = (best_bid > 0 && best_ask <= MAX_BOOK_PRICE)
                                      ? (best_bid + best_ask) / 2
                                      : tick.price;
        strategy.on_price_update(ref_price);

        const auto t1 = std::chrono::steady_clock::now();
        latencies.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());

        volatile int64_t sink = book.total_trades() + strategy.total_pnl();
        (void)sink;
    }

    out_checksum = book.state_checksum();

    // Drain resting orders cleanly at shutdown
    for (const auto& tick : ticks) {
        book.cancel_order(tick.order_id);
    }

    return latencies;
}

} // namespace chronotrade::benchmark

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

    std::cout << "Benchmarking " << num_ticks << " ticks in Release mode (-O3)...\n\n";

    uint64_t heap_checksum  = 0;
    uint64_t arena_checksum = 0;

    auto heap_raw  = chronotrade::benchmark::run_benchmark(ticks, /*use_heap=*/true, heap_checksum);
    auto arena_raw = chronotrade::benchmark::run_benchmark(ticks, /*use_heap=*/false, arena_checksum);
    
    assert(heap_checksum == arena_checksum);
    if (heap_checksum != arena_checksum) {
        std::cerr << "[FAIL] Determinism mismatch! Heap checksum (" << heap_checksum
                  << ") != Arena checksum (" << arena_checksum << ")\n";
        return 1;
    }

    std::cout << "State Checksum (FNV-1a): 0x" << std::hex << arena_checksum << std::dec << " [VERIFIED]\n";

    // Export raw & sorted CSV for plotting
    std::ofstream csv("data/latency_v1_mvp.csv");
    csv << "tick_index,heap_ns,arena_ns\n";
    for (std::size_t i = 0; i < num_ticks; ++i) {
        csv << i << "," << heap_raw[i] << "," << arena_raw[i] << "\n";
    }
    csv.close();

    const auto heap_stats  = chronotrade::benchmark::compute_stats(heap_raw);
    const auto arena_stats = chronotrade::benchmark::compute_stats(arena_raw);

    auto print_row = [](const std::string& label, const chronotrade::benchmark::LatencyStats& s) {
        std::cout << std::left << std::setw(24) << label
                  << " | Min: "   << std::setw(5) << s.min_ns  << " ns"
                  << " | P50: "   << std::setw(5) << s.p50_ns  << " ns"
                  << " | P99: "   << std::setw(6) << s.p99_ns  << " ns"
                  << " | P99.9: " << std::setw(7) << s.p999_ns << " ns"
                  << " | Max: "   << std::setw(8) << s.max_ns  << " ns\n";
    };

    print_row("Standard Heap (new/del)", heap_stats);
    print_row("ChronoTrade v1 (Arena)",  arena_stats);
    std::cout << "\nSaved raw per-tick telemetry to data/latency_v1_mvp.csv\n";

    return 0;
}