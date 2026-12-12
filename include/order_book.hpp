#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include "memory_arena.hpp"
#include "checksum.hpp"

namespace chronotrade {

constexpr int64_t MIN_BOOK_PRICE = 1;
constexpr int64_t MAX_BOOK_PRICE = 100'000;
constexpr std::size_t MAX_PRICE_LEVELS = static_cast<std::size_t>(MAX_BOOK_PRICE - MIN_BOOK_PRICE + 1);
constexpr std::size_t MAX_ORDER_ID = 2'000'000;
constexpr std::size_t ARENA_CIRCUIT_BREAKER_RESERVE = 1'000;

struct PriceLevel {
    Order* head{nullptr};
    Order* tail{nullptr};
    uint64_t total_volume{0};
};

class OrderBook {
public: 
    explicit OrderBook(MemoryArena& arena, std::size_t max_order_id = MAX_ORDER_ID);

    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;

    bool add_order(Order* order) noexcept;

    bool cancel_order(uint64_t order_id) noexcept;

    void process_order(Order* order) noexcept;

    [[nodiscard]] int64_t get_best_bid() const noexcept {return best_bid_; }
    [[nodiscard]] int64_t get_best_ask() const noexcept {return best_ask_; }
    [[nodiscard]] uint64_t get_bid_volume(int64_t price) const noexcept;
    [[nodiscard]] uint64_t get_ask_volume(int64_t price) const noexcept;
    [[nodiscard]] std::size_t active_order_count() const noexcept {return active_orders_; }
    [[nodiscard]] int64_t last_trade_price() const noexcept {return last_trade_price_; }
    [[nodiscard]] uint64_t total_matched_volume() const noexcept {return total_matched_volume_; }
    [[nodiscard]] uint64_t total_trades() const noexcept {return total_trades_; }
    [[nodiscard]] uint64_t state_checksum() const noexcept {return checksum_.value(); }
    [[nodiscard]] uint64_t rejected_passive_orders() const noexcept { return rejected_passive_orders_; }

private:
    [[nodiscard]] static constexpr bool is_valid_price(int64_t price) noexcept {
        return price >= MIN_BOOK_PRICE && price <= MAX_BOOK_PRICE;
    }

    [[nodiscard]] static constexpr std::size_t price_to_index(int64_t price) noexcept {
        return static_cast<std::size_t>(price - MIN_BOOK_PRICE);
    }

    void match_buy(Order* incoming) noexcept;
    void match_sell(Order* incoming) noexcept;
    void unlink_order(Order* order, PriceLevel& level) noexcept;
    void update_best_bid_after_removal() noexcept;
    void update_best_ask_after_removal() noexcept;

    MemoryArena& arena_;
    std::vector<PriceLevel> bids_;
    std::vector<PriceLevel> asks_;
    std::vector<Order*> order_lookup_;

    int64_t best_bid_{0};
    int64_t best_ask_{MAX_BOOK_PRICE + 1};
    std::size_t active_orders_{0};

    int64_t last_trade_price_{0};
    uint64_t total_matched_volume_{0};
    uint64_t total_trades_{0};

    Fnv1a64 checksum_;
    uint64_t rejected_passive_orders_{0};
};

}