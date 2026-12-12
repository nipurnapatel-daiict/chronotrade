#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace chronotrade {

constexpr int64_t MAX_HISTOGRAM_NS = 10'000; // 1 to 10000 ns (10 us)

class LatencyHistogram {
public:
    LatencyHistogram() noexcept = default;

    void record(int64_t latency_ns) noexcept {
        if (latency_ns < 0) [[unlikely]] {
            latency_ns = 0;
        }

        if (latency_ns < min_ns_) min_ns_ = latency_ns;
        if (latency_ns > max_ns_) max_ns_ = latency_ns;
        
        const std::size_t idx = static_cast<std::size_t>(
            std::min<int64_t>(latency_ns, MAX_HISTOGRAM_NS));
        
        ++buckets_[idx];
        ++total_samples_;
        sum_ns_ += static_cast<uint64_t>(latency_ns);
    }

    [[nodiscard]] int64_t percentile(double p) const noexcept {
        if (total_samples_ == 0) return 0;

        const uint64_t target = static_cast<uint64_t>(p * static_cast<double>(total_samples_));
        uint64_t cumulative = 0;

        for (std::size_t i=0; i<=MAX_HISTOGRAM_NS; ++i) {
            cumulative += buckets_[i];
            if (cumulative > target) {
                return static_cast<int64_t>(i);
            }
        }

        return MAX_HISTOGRAM_NS;
    }

    [[nodiscard]] int64_t min_ns() const noexcept { return total_samples_ ? min_ns_ : 0; }
    [[nodiscard]] int64_t max_ns() const noexcept { return max_ns_; }
    [[nodiscard]] double mean_ns() const noexcept {
        return total_samples_ ? static_cast<double>(sum_ns_) / static_cast<double>(total_samples_) : 0.0;
    }
    [[nodiscard]] uint64_t count() const noexcept { return total_samples_; }
    [[nodiscard]] uint64_t bucket_count(std::size_t ns) const noexcept {
        return (ns <= MAX_HISTOGRAM_NS) ? buckets_[ns] : 0;
    }

private:
    std::array<uint64_t, MAX_HISTOGRAM_NS + 1> buckets_{};
    int64_t min_ns_{std::numeric_limits<int64_t>::max()};
    int64_t max_ns_{0};
    uint64_t sum_ns_{0};
    uint64_t total_samples_{0};
};

} 