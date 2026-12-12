#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace chronotrade {

constexpr std::size_t FAST_MA_WINDOW = 50;
constexpr std::size_t SLOW_MA_WINDOW = 200;

template <std::size_t WindowSize>
class RollingWindow {
public:
    void push(int64_t value) noexcept {
        if (count_ == WindowSize) {
            sum_ -= buffer_[head_];
        } else {
            ++count_;
        }
        buffer_[head_] = value;
        sum_ += value;
        head_ = (head_ + 1) % WindowSize;
    }

    [[nodiscard]] bool is_ready() const noexcept {return count_ == WindowSize; }
    [[nodiscard]] int64_t sum() const noexcept {return sum_; }

private:
    std::array<int64_t, WindowSize> buffer_{};
    std::size_t head_{0};
    std::size_t count_{0};
    int64_t sum_{0};
};

class StrategyEvaluator {
public: 
    explicit StrategyEvaluator(int64_t max_drawdown_cents = 50'000) noexcept
        : max_drawdown_limit_(max_drawdown_cents) {}
    
    void on_price_update(int64_t price) noexcept;

    [[nodiscard]] int64_t position() const noexcept {return position_; }
    [[nodiscard]] int64_t realized_pnl() const noexcept {return realized_pnl_; }
    [[nodiscard]] int64_t unrealized_pnl() const noexcept {
        return position_ * (last_price_  - entry_price_);
    }

    [[nodiscard]] int64_t total_pnl() const noexcept {
        return realized_pnl_ + unrealized_pnl();
    }

    [[nodiscard]] uint64_t signal_count() const noexcept { return signals_; }
    [[nodiscard]] bool is_killed() const noexcept {return kill_switch_tripped_; }

private: 
    RollingWindow<FAST_MA_WINDOW> fast_window_;
    RollingWindow<SLOW_MA_WINDOW> slow_window_;

    int64_t last_price_{0};
    int64_t entry_price_{0};
    int64_t position_{0}; // flat = 0, +1 = long 1 unit, -1 = short 1 unit
    int64_t realized_pnl_{0};
    int64_t signals_{0};
    int64_t max_drawdown_limit_{50'000};
    int64_t peak_pnl_{0};
    bool kill_switch_tripped_{false};
};

}