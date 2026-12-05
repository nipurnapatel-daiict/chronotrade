#include <iostream>
#include <fstream>
#include <random>
#include <cstdint>
#include "tick.hpp"

int main() {
    constexpr size_t NUM_TICKS = 1'000'000;
    const std::string output_path = "data/historical_ticks.bin";

    std::ofstream out(output_path, std::ios::binary);
    if (!out) {
        std::cerr << "Error: Could not open " << output_path << " for writing.\n";
        return 1;
    }

    std::mt19937 rng(42);
    std::uniform_int_distribution<int64_t> price_step(-5, 5);
    std::uniform_int_distribution<uint32_t> qty_dist(1, 500);
    std::bernoulli_distribution side_dist(0.5);

    int64_t current_price = 10000;
    uint64_t current_ts = 1700000000000000000ULL;

    for (size_t i=0; i < NUM_TICKS; i++) {
        current_price += price_step(rng);
        if (current_price < 100) current_price = 100;

        current_ts += 1000;

        chronotrade::Tick tick{};
        tick.timestamp = current_ts;
        tick.order_id = i + 1;
        tick.price = current_price;
        tick.quantity = qty_dist(rng);
        tick.side = side_dist(rng) ? 'B' : 'S';

        out.write(reinterpret_cast<const char*>(&tick), sizeof(chronotrade::Tick));
    }

    out.close();
    std::cout << "Successfully generated " << NUM_TICKS << " ticks ("
              << (NUM_TICKS * sizeof(chronotrade::Tick)) / (1024 * 1024) << " MB) to "
              << output_path << "\n";
    return 0;
}