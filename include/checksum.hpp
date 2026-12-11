#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>

namespace chronotrade {

class Fnv1a64 {
public:
    static constexpr uint64_t OFFSET_BASIS = 14695981039346656037ULL;
    static constexpr uint64_t PRIME = 1099511628211ULL;

    constexpr Fnv1a64() noexcept = default;

    template<typename T>
    requires std::is_trivially_copyable_v<T>
    void update(const T& value) noexcept {
        uint8_t bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        for (std::size_t i = 0; i < sizeof(T); ++i) {
            hash_ ^= static_cast<uint64_t>(bytes[i]);
            hash_ *= PRIME;
        }
    }

    [[nodiscard]] constexpr uint64_t value() const noexcept {return hash_; }

private:
    uint64_t hash_{OFFSET_BASIS};
};

}