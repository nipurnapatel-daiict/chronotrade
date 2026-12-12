#include "order_book.hpp"
#include <cassert>
#include <cassert>

namespace chronotrade {

OrderBook::OrderBook(MemoryArena& arena, std::size_t max_order_id) 
    : arena_(arena),
    bids_(MAX_PRICE_LEVELS), 
    asks_(MAX_PRICE_LEVELS), 
    order_lookup_(max_order_id + 1, nullptr) {}

bool OrderBook::add_order(Order* order) noexcept {
    if (!order || order->quantity == 0 || !is_valid_price(order->price) || (order->side != 'B' && order->side != 'S')) [[unlikely]] {
        return false;
    }

    if (order->order_id >= order_lookup_.size() || order_lookup_[order->order_id] != nullptr) [[unlikely]] {
        return false;
    }

    const std::size_t idx = price_to_index(order->price);
    PriceLevel& level = (order->side == 'B') ? bids_[idx] : asks_[idx];

    order->next = nullptr;
    order->prev = level.tail;

    if (level.tail != nullptr) {
        level.tail->next = order;
    } else {
        level.head = order;
    }

    level.tail = order;
    level.total_volume += order->quantity;

    order_lookup_[order->order_id] = order;
    ++active_orders_;

    if (order->side == 'B') {
        if (order->price > best_bid_){
            best_bid_ = order->price;
        }
    } else {
        if (order->price < best_ask_) {
            best_ask_ = order->price;
        }
    }
    
    return true;
}

bool OrderBook::cancel_order(uint64_t order_id) noexcept {
    if (order_id >= order_lookup_.size()) [[unlikely]] {
        return false;
    }

    Order* order = order_lookup_[order_id];
    if (order == nullptr) {
        return false;
    }

    const std::size_t idx = price_to_index(order->price);
    PriceLevel& level = (order->side == 'B') ? bids_[idx] : asks_[idx];

    unlink_order(order, level);

    order_lookup_[order_id] = nullptr;
    --active_orders_;

    checksum_.update(order_id);
    checksum_.update(order->price);

    if (order->side == 'B' && order->price == best_bid_ && level.head == nullptr) {
        update_best_bid_after_removal();
    } else if (order->side == 'S' && order->price == best_ask_ && level.head == nullptr) {
        update_best_ask_after_removal();
    }

    arena_.deallocate(order);
    return true;
}

void OrderBook::process_order(Order* order) noexcept {
    // add_order(order);
    if (!order || order->quantity == 0 || !is_valid_price(order->price)) [[unlikely]] {
        if (order) arena_.deallocate(order);
        return;
    }

    if (order->side == 'B') {
        match_buy(order);
    } else if (order->side == 'S') {
        match_sell(order);
    } else {
        arena_.deallocate(order);
        return;
    }

    if (order->quantity > 0) {
        if (arena_.available() < ARENA_CIRCUIT_BREAKER_RESERVE) [[unlikely]] {
            ++rejected_passive_orders_;
            arena_.deallocate(order);
            return;
        }

        if (!add_order(order)) {
            arena_.deallocate(order);
        }
    } else {
        arena_.deallocate(order);
    }
}

void OrderBook::match_buy(Order* incoming) noexcept {
    while (incoming->quantity > 0 && best_ask_ <= incoming->price && best_ask_ <= MAX_BOOK_PRICE) {
        PriceLevel& level = asks_[price_to_index(best_ask_)];
        Order* resting = level.head;

        if (!resting) [[unlikely]] {
            update_best_ask_after_removal();
            continue;
        }

        const uint32_t trade_qty = std::min(incoming->quantity, resting->quantity);
        incoming->quantity -= trade_qty;
        resting->quantity -= trade_qty;
        level.total_volume -= trade_qty;

        last_trade_price_ = resting->price;
        total_matched_volume_ += trade_qty;
        ++total_trades_;

        checksum_.update(incoming->order_id);
        checksum_.update(resting->order_id);
        checksum_.update(resting->price);
        checksum_.update(trade_qty);

        if (resting->quantity == 0) {
            const uint64_t filled_id = resting->order_id;
            unlink_order(resting, level);
            order_lookup_[filled_id] = nullptr;
            --active_orders_;
            arena_.deallocate(resting);

            if (level.head == nullptr) {
                update_best_ask_after_removal();
            }
        }
    }
}

void OrderBook::match_sell(Order* incoming) noexcept {
    while (incoming->quantity > 0 && best_bid_ >= incoming->price && best_bid_ >= MIN_BOOK_PRICE) {
        PriceLevel& level = bids_[price_to_index(best_bid_)];
        Order* resting = level.head;

        if (!resting) [[unlikely]] {
            update_best_ask_after_removal();
            continue;
        }

        const uint32_t trade_qty = std::min(incoming->quantity, resting->quantity);
        incoming->quantity -= trade_qty;
        resting->quantity -= trade_qty;
        level.total_volume -= trade_qty;

        last_trade_price_ = resting->price;
        total_matched_volume_ += trade_qty;
        ++total_trades_;

        checksum_.update(incoming->order_id);
        checksum_.update(resting->order_id);
        checksum_.update(resting->price);
        checksum_.update(trade_qty);

        if (resting->quantity == 0) {
            const uint64_t filled_id = resting->order_id;
            unlink_order(resting, level);
            order_lookup_[filled_id] = nullptr;
            --active_orders_;
            arena_.deallocate(resting);

            if (level.head == nullptr) {
                update_best_bid_after_removal();
            }
        }
    }
}


uint64_t OrderBook::get_bid_volume(int64_t price) const noexcept {
    if (!is_valid_price(price)) return 0;
    return bids_[price_to_index(price)].total_volume;
}

uint64_t OrderBook::get_ask_volume(int64_t price) const noexcept {
    if (!is_valid_price(price)) return 0;
    return asks_[price_to_index(price)].total_volume;
}

void OrderBook::unlink_order(Order* order, PriceLevel& level) noexcept {
    if (order->prev != nullptr) {
        order->prev->next = order->next;
    } else {
        level.head = order->next;
    }

    if (order->next != nullptr) {
        order->next->prev = order->prev;
    } else {
        level.tail = order->prev;
    }

    level.total_volume -= order->quantity;
    order->next = nullptr;
    order->prev = nullptr;
}

void OrderBook::update_best_bid_after_removal() noexcept {
    while (best_bid_ >= MIN_BOOK_PRICE && bids_[price_to_index(best_bid_)].head == nullptr) {
        --best_bid_;
    }
    if (best_bid_ < MIN_BOOK_PRICE) {
        best_bid_ = 0;
    }
}

void OrderBook::update_best_ask_after_removal() noexcept {
    while (best_ask_ <= MAX_BOOK_PRICE && asks_[price_to_index(best_ask_)].head == nullptr) {
        ++best_ask_;
    }
}


}