#include <iostream>
#include <fstream>
#include <random>
#include <cstdint>
#include <vector>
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
    std::uniform_int_distribution<int> action_dist(0, 99);

    int64_t current_price = 10000;
    uint64_t current_ts = 1700000000000000000ULL;

    std::vector<uint64_t> recent_ids;
    recent_ids.reserve(NUM_TICKS);

    for (size_t i=0; i < NUM_TICKS; i++) {
        current_ts += 1000;
        const uint64_t id = i + 1;
        const int action = action_dist(rng);
        
        chronotrade::Tick tick{};
        tick.timestamp = current_ts;

        if (action >= 60 && !recent_ids.empty()) {
            // 40% cancel existing order ids 
            std::uniform_int_distribution<std::size_t> pick_dist(0, recent_ids.size() - 1);
            const std::size_t idx = pick_dist(rng);
            tick.order_id = recent_ids[idx];
            tick.side = 'C';

            // swap and pop in O(1)
            recent_ids[idx] = recent_ids.back();
            recent_ids.pop_back();
        } else {
            current_price += price_step(rng);
            if (current_price < 100) current_price = 100;

            tick.order_id = id;
            tick.price = current_price;
            tick.quantity = qty_dist(rng);
            tick.side = (action < 30) ? 'B' : 'S';
            recent_ids.push_back(id);
        }

        out.write(reinterpret_cast<const char*>(&tick), sizeof(chronotrade::Tick));
    }

    out.close();
    std::cout << "Successfully generated " << NUM_TICKS << " realistic ticks (60% New / 40% Cancel) to "
              << output_path << "\n";
    return 0;
}