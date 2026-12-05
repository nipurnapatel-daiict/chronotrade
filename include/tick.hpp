#pragma once
#include <cstdint>

namespace chronotrade {

struct Tick {
    uint64_t timestamp;
    uint64_t order_id;
    int64_t price;
    uint32_t quantity;
    char side; // ('B' for buy and 'S' for sell)
    char padding[3];
};

static_assert(sizeof(Tick) == 32, "Tick must be strictly 32 bytes");
    
}