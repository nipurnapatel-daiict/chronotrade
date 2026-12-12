#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <chrono>
#include "tick.hpp"
#include "memory_arena.hpp"
#include "order_book.hpp"
#include "strategy_evaluator.hpp"
#include "latency_histogram.hpp"

int main(int argc, char* argv[]) {
    const std::string data_path = (argc > 1) ? argv[1] : "data/historical_ticks.bin";

    std::ifstream in(data_path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "Error: Could not open " << data_path << "\n";
        return 1;
    }

    const std::streamsize file_size = in.tellg();
    in.seekg(0, std::ios::beg);

    if (file_size <= 0 || file_size % sizeof(chronotrade::Tick) != 0) {
        std::cerr << "Error: Invalid or corrupted binary file.\n";
        return 1;
    }

    const std::size_t num_ticks = static_cast<std::size_t>(file_size) / sizeof(chronotrade::Tick);
    std::vector<chronotrade::Tick> ticks(num_ticks);

    if (!in.read(reinterpret_cast<char*>(ticks.data()), file_size)) {
        std::cerr << "Error: Failed reading binary data.\n";
        return 1;
    }

    // Pre-allocate all engine structures before hot loop starts
    chronotrade::MemoryArena arena(chronotrade::DEFAULT_ARENA_CAPACITY);
    chronotrade::OrderBook book(arena, num_ticks + 1);
    chronotrade::StrategyEvaluator strategy;
    chronotrade::LatencyHistogram histogram;

    // Hot Execution Loop: Zero heap allocations
    for (const auto& tick : ticks) {
        const auto t0 = std::chrono::steady_clock::now();

        if (tick.side == 'C'){
            book.cancel_order(tick.order_id);
        } else {
            chronotrade::Order* order = arena.allocate();
            if (!order) [[unlikely]] {
                std::cerr << "Error: MemoryArena exhausted.\n";
                return 1;
            }
    
            order->order_id  = tick.order_id;
            order->timestamp = tick.timestamp;
            order->price     = tick.price;
            order->quantity  = tick.quantity;
            order->side      = tick.side;
    
            book.process_order(order);
        }

        // Compute mid-price if both sides active, else fall back to tick price
        const int64_t best_bid = book.get_best_bid();
        const int64_t best_ask = book.get_best_ask();
        const int64_t ref_price = (best_bid > 0 && best_ask <= chronotrade::MAX_BOOK_PRICE)
                                      ? (best_bid + best_ask) / 2
                                      : tick.price;

        strategy.on_price_update(ref_price);

        const auto t1 = std::chrono::steady_clock::now();
        histogram.record(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    }

    std::cout << "=== ChronoTrade Simulation Complete ===\n"
              << "Ticks Processed  : " << ticks.size() << "\n"
              << "Total Trades     : " << book.total_trades() << "\n"
              << "Matched Volume   : " << book.total_matched_volume() << "\n"
              << "Resting Orders   : " << book.active_order_count() << "\n"
              << "Arena Slots Used : " << arena.in_use() << " / " << arena.capacity() << "\n"
              << "Strategy Signals : " << strategy.signal_count() << "\n"
              << "Total PnL (cents): " << strategy.total_pnl() << "\n"
              << "State Checksum   : 0x" << std::hex << book.state_checksum() << std::dec << "\n"
              << "Latency (P50/P99/P99.9): " << histogram.percentile(0.50) << " ns / "
                         << histogram.percentile(0.99) << " ns / "
                         << histogram.percentile(0.999) << "ns\n";

    return 0;
}
