#include "strategy_evaluator.hpp"

namespace chronotrade {

void StrategyEvaluator::on_price_update(int64_t price) noexcept {
    if (price <= 0) [[unlikely]] {
        return;
    }

    last_price_ = price;
    fast_window_.push(price);
    slow_window_.push(price);

    if (!slow_window_.is_ready()) {
        return;
    }

    const int64_t scaled_fast = fast_window_.sum() * static_cast<int64_t>(SLOW_MA_WINDOW);
    const int64_t scaled_slow = slow_window_.sum() * static_cast<int64_t>(FAST_MA_WINDOW);

    if (scaled_fast > scaled_slow && position_ <= 0) {
        if (position_ == -1) {
            realized_pnl_ += (entry_price_ - price);
        }
        position_ = 1;
        entry_price_ = price;
        ++signals_;
    } else if (scaled_fast < scaled_slow && position_ >= 0) {
        if (position_ == 1) {
            realized_pnl_ += (price - entry_price_);
        }
        position_ = -1;
        entry_price_ = price;
        ++signals_;
    }
}

}