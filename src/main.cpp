#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cassert>
#include "tick.hpp"
#include "memory_arena.hpp"

int main(int argc, char* argv[]) {
    std::string data_path = (argc > 1) ? argv[1] : "data/historical_ticks.bin";

    std::ifstream in(data_path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "Error: Could not open " << data_path << "\n";
        return 1;
    }

    std::streamsize file_size = in.tellg();
    in.seekg(0, std::ios::beg);

    if (file_size % sizeof(chronotrade::Tick) != 0) {
        std::cerr << "Error: Corrupted binary file size.\n";
        return 1;
    }

    size_t num_ticks = static_cast<size_t>(file_size) / sizeof(chronotrade::Tick);
    std::vector<chronotrade::Tick> ticks(num_ticks);

    if (!in.read(reinterpret_cast<char*>(ticks.data()), file_size)) {
        std::cerr << "Error: Failed reading binary data.\n";
        return 1;
    }

    std::cout << "Loaded " << ticks.size() << " ticks (" << sizeof(chronotrade::Tick) << " bytes each).\n";

    // --- MemoryArena Stress Test (100,000 O(1) Alloc/Dealloc Cycles) ---
    constexpr std::size_t TEST_OPS = 100'000;
    chronotrade::MemoryArena arena(TEST_OPS);

    std::vector<chronotrade::Order*> active_orders;
    active_orders.reserve(TEST_OPS);

    // 1. Allocate all 100,000 cache-aligned Order slots
    for (std::size_t i = 0; i < TEST_OPS; ++i) {
        chronotrade::Order* ord = arena.allocate();
        assert(ord != nullptr);
        assert(reinterpret_cast<std::uintptr_t>(ord) % chronotrade::CACHE_LINE_SIZE == 0);

        ord->order_id  = ticks[i].order_id;
        ord->timestamp = ticks[i].timestamp;
        ord->price     = ticks[i].price;
        ord->quantity  = ticks[i].quantity;
        ord->side      = ticks[i].side;

        active_orders.push_back(ord);
    }

    assert(arena.available() == 0);
    assert(arena.allocate() == nullptr); // Must safely return nullptr when full

    // 2. Deallocate all 100,000 orders back to the free list
    for (chronotrade::Order* ord : active_orders) {
        arena.deallocate(ord);
    }
    active_orders.clear();

    assert(arena.available() == TEST_OPS);
    assert(arena.in_use() == 0);

    std::cout << "MemoryArena Stress Test PASSED: " << TEST_OPS
              << " 64-byte aligned slots recycled with 0 leaks.\n";

    return 0;
}
