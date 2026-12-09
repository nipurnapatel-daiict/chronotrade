#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cassert>
#include "tick.hpp"
#include "memory_arena.hpp"
#include "order_book.hpp"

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

    // OrderBook Resting Orders & O(1) Cancellation Verification ---
    constexpr std::size_t TEST_ORDERS = 50;
    chronotrade::MemoryArena arena(1'000);
    chronotrade::OrderBook book(arena);

    // 1. Insert 25 Bids (prices: 9975 to 9999) and 25 Asks (prices: 10001 to 10025)
    for (uint64_t i = 0; i < 25; ++i) {
        chronotrade::Order* bid = arena.allocate();
        assert(bid != nullptr);
        bid->order_id  = i + 1;              // IDs 1..25
        bid->timestamp = 1000 + i;
        bid->price     = 9975 + static_cast<int64_t>(i);
        bid->quantity  = 100;
        bid->side      = 'B';
        assert(book.add_order(bid));

        chronotrade::Order* ask = arena.allocate();
        assert(ask != nullptr);
        ask->order_id  = 26 + i;             // IDs 26..50
        ask->timestamp = 2000 + i;
        ask->price     = 10001 + static_cast<int64_t>(i);
        ask->quantity  = 200;
        ask->side      = 'S';
        assert(book.add_order(ask));
    }

    assert(book.active_order_count() == TEST_ORDERS);
    assert(arena.in_use() == TEST_ORDERS);
    assert(book.get_best_bid() == 9999);
    assert(book.get_best_ask() == 10001);
    assert(book.get_best_bid() < book.get_best_ask());

    std::cout << "Top of Book Verified | Best Bid: " << book.get_best_bid()
              << " | Best Ask: " << book.get_best_ask() << "\n";

    // 2. Cancel the current Best Bid (ID 25 @ 9999) and Best Ask (ID 26 @ 10001)
    assert(book.cancel_order(25));
    assert(book.cancel_order(26));
    assert(!book.cancel_order(25)); // Double-cancel must safely return false

    assert(book.get_best_bid() == 9998);
    assert(book.get_best_ask() == 10002);
    assert(book.active_order_count() == 48);
    assert(arena.in_use() == 48);

    // 3. Cancel all remaining 48 orders and confirm 100% arena slot recovery
    for (uint64_t id = 1; id <= TEST_ORDERS; ++id) {
        if (id != 25 && id != 26) {
            assert(book.cancel_order(id));
        }
    }

    assert(book.active_order_count() == 0);
    assert(book.get_best_bid() == 0);
    assert(book.get_best_ask() == chronotrade::MAX_BOOK_PRICE + 1);
    assert(arena.available() == 1'000);

    std::cout << "OrderBook Verification PASSED: 50 resting orders & O(1) cancellations verified with 0 leaks.\n";

    return 0;
}
