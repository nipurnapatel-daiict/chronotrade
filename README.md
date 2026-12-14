[![Docker Verification](https://github.com/nipurnapatel-daiict/chronotrade/actions/workflows/docker.yml/badge.svg)](https://github.com/nipurnapatel-daiict/chronotrade/actions/workflows/docker.yml)

# ChronoTrade

**A fast stock market simulator and trading engine built from scratch in C++20.**

ChronoTrade replays historical stock market orders and matches buyers with sellers in tens of nanoseconds. Instead of asking the computer for new memory or using slow thread locks during trading, it reserves all its memory upfront and splits reading and matching across two dedicated CPU cores so every market update finishes at a steady, predictable speed.

![Latency Benchmark](docs/latency_benchmark.png)

---

## 📊 Performance Benchmarks

Measured across multiple runs of `1,000,000` saved market updates (`563,281` executed trades, `70,624,415` matched shares, `2,509` strategy signals) on a 2-core Linux machine with compiler speed optimizations enabled (`-O3 -march=native`):

| Engine Version | Memory Used | Typical Speed (P50) | Slowest 1% (P99) | Slowest 0.1% (P99.9) |
| :--- | :--- | :---: | :---: | :---: |
| **1. Standard Memory (`new`/`delete`)** | Grows with file | 90–140 ns | 360–411 ns | 8,515–10,000+ ns |
| **2. ChronoTrade v1 (Single-Core Pool)** | Holds file in RAM | **50 ns** | **190–191 ns** | **251–301 ns** |
| **3. ChronoTrade v2 (2-Core Streaming)** | **Fixed small RAM** | **70 ns** | **240–260 ns** | **341–441 ns** |

| System Metric | Result | What It Proves |
| :--- | :--- | :--- |
| **Tail Spike Reduction (P99.9)** | **~23×–34× faster** (`10,000 ns` → `251–441 ns`) | Pre-reserved memory eliminates sudden OS pauses |
| **Streaming Memory Footprint** | **Fixed ~2.06 MB buffer** | Streams huge files in `64 KB` chunks instead of filling RAM |
| **Speed Tracker Footprint** | **80.04 KB** (`10,001` counting boxes) | Fits inside fast CPU cache with zero memory growth |
| **Exact Match Fingerprint** | `0xbd7d5b1e36025345` | **100% identical trades** across Standard, v1, and v2 runs |

> **Why v2 is 20 ns slower per update than v1:** Version 1 loads the entire data file into RAM before the timer starts. Version 2 streams live data from the hard drive across two CPU cores using a fixed amount of memory—costing ~20 nanoseconds to hand off data between cores, while still running **23×–33× faster** at the slowest 0.1% tail than standard memory allocation.

### Case Study: Eliminating Sudden Latency Spikes & Cross-Core Slowdowns
When testing with standard C++ memory requests (`new` / `delete`), typical speed looked fine at **90–140 ns**, but the slowest 0.1% of orders spiked to **8,515–10,000+ ns** because the operating system occasionally paused the program to find and clean up memory. Moving to a pre-reserved memory pool dropped typical speed to **50 ns** and worst-case spikes to **251–301 ns**, but still required loading the entire file into RAM upfront.

**How v2 solved both speed and memory limits:**
1. **Separated Reading & Matching Across 2 Cores:** Core 0 reads small `64 KB` chunks from disk while Core 1 stays locked onto its own CPU core (`pthread_setaffinity_np`) to match orders uninterrupted.
2. **Separated Shared Counters (`alignas(64)`):** Placed Core 0's write position (`head_`) and Core 1's read position (`tail_`) on separate 64-byte CPU memory blocks so the two cores never overwrite each other's local cache.
3. **Local Position Caching:** Each core keeps a private copy of the other core's last known position and only checks the shared counter when the waiting line looks full or empty—cutting cross-core checks by over 99%.
4. **Fast Wrap-Around Math (`& 65535`):** Sized the waiting line to a power of 2 (`65,536` slots) so wrapping around to the start takes 1 CPU instruction instead of slow division.

---

## System Architecture

```text
┌───────────────────────────┐      ┌────────────────────────────────────┐
│  historical_ticks.bin     │      │       CPU Core 0 (File Reader)     │
│ (Saved market data file)  │ ───► │ Reads file in small 64 KB chunks   │
└───────────────────────────┘      └─────────────────┬──────────────────┘
                                                     │
                                         Lock-Free Waiting Line
                                  (65,536 slots | 64-byte aligned)
                                                     │
                                                     ▼
┌───────────────────────────────────────────────────────────────────────┐
│                CPU Core 1 (Order Matching & Strategy)                 │
│                                                                       │
│  ┌────────────────────────┐      ┌─────────────────────────────────┐  │
│  │      Memory Pool       │      │           Order Book            │  │
│  │ • 1M pre-reserved slots│ ───► │ • Matches buyers & sellers      │  │
│  │ • 64-byte aligned      │      │ • Cancels orders in 1 step      │  │
│  └────────────────────────┘      └────────────────┬────────────────┘  │
│                                                   │                   │
│  ┌────────────────────────┐      ┌────────────────▼────────────────┐  │
│  │     Speed Tracker      │      │        Trading Strategy         │  │
│  │ • Fixed 80 KB memory   │ ◄─── │ • Tracks 50 vs 200 price avg    │  │
│  │ • Exact result hash    │      │ • Stops trading if losses grow  │  │
│  └────────────────────────┘      └─────────────────────────────────┘  │
└───────────────────────────────────────────────────────────────────────┘
```

---

## Key Parts of the System

1. **Pre-Reserved Memory Pool (`include/memory_arena.hpp`)**
   * Instead of asking the computer for memory during a trade, ChronoTrade creates **1,000,000 empty order slots** when the program starts.
   * Borrowing a slot and returning it after a trade takes a single step with zero memory waste.
2. **Matching CPU Memory Lines (`alignas(64)`)**
   * Modern CPUs read memory in 64-byte blocks. Every order in ChronoTrade is sized to **exactly 64 bytes** so the CPU can load an entire order in one read without fetching extra data.
   * Shared counters between Core 0 and Core 1 are also separated by 64 bytes so the two cores never slow each other down when updating their positions.
3. **Instant Order Book (`include/order_book.hpp`)**
   * Uses a flat array indexed directly by price to match buyers and sellers immediately.
   * Orders at the same price link directly to each other (`prev` and `next` pointers), allowing the engine to cancel any order in one step without shifting data around.
4. **Two-Core Streaming Pipeline (`include/spsc_ring_buffer.hpp` & `include/cpu_affinity.hpp`)**
   * Core 0 reads the market data file in small **64 KB chunks** and places updates into a lock-free waiting line. Because it streams small chunks instead of loading the whole file at once, ChronoTrade can replay huge files using a tiny, fixed amount of RAM.
   * Core 1 is pinned to its own CPU core, picks up updates without waiting on locks, matches trades, and updates the trading strategy.
5. **Fixed-Size Speed Tracker (`include/latency_histogram.hpp`)**
   * Uses `10,001` counting boxes (`0` to `10,000` ns) taking just **80 KB** of RAM so recording every trade's speed never triggers memory allocations.

---

## Built-In Safety Checks

* **Exact Match Proof (`include/checksum.hpp`):** Every single trade and cancellation is combined into a 64-bit fingerprint (`0xbd7d5b1e36025345`). All versions of the engine must produce this exact same code, proving that speed optimizations never change trading results.
* **Memory Full Protection (`src/order_book.cpp`):** If the memory pool ever reaches **99.9% full** (fewer than `1,000` free slots left), the order book automatically blocks new waiting orders while still allowing incoming trades and cancellations to clear out space.
* **Loss Limit Stop-Switch (`src/strategy_evaluator.cpp`):** If the simulated trading strategy loses more than a set dollar limit from its peak profit, it immediately closes its open position and halts further trades.

---

## Project Structure

```text
chronotrade/
├── CMakeLists.txt                   # Build configuration (-std=c++20 -O3 -march=native)
├── docs/
│   └── latency_benchmark.png        # 3-way A/B/C latency comparison chart
├── include/
│   ├── checksum.hpp                 # 64-bit FNV-1a deterministic state fingerprint
│   ├── cpu_affinity.hpp             # POSIX thread-to-core pinning (pthread_setaffinity_np)
│   ├── latency_histogram.hpp        # Fixed 80 KB L2-resident telemetry (P50, P99, P99.9)
│   ├── memory_arena.hpp             # Pre-allocated 64-byte aligned order pool
│   ├── order_book.hpp               # Price-indexed matching engine & circuit breaker
│   ├── spsc_ring_buffer.hpp         # Lock-free 2-core circular buffer with shadow indices
│   ├── strategy_evaluator.hpp       # MA crossover strategy & O(1) drawdown kill switch
│   └── tick.hpp                     # Packed 32-byte binary market event struct
├── src/
│   ├── main.cpp                     # 2-core streaming server & live telemetry summary
│   ├── memory_arena.cpp             # Arena slot allocation & LIFO recycling
│   ├── order_book.cpp               # Price-time matching, O(1) cancel & reserve guard
│   └── strategy_evaluator.cpp       # Rolling MA windows, PnL tracking & kill switch
└── tests/
    ├── generate_data.cpp            # Deterministic binary tick stream generator
    ├── latency_profiler.cpp         # 3-way A/B/C benchmark & CSV exporter
    ├── plot_benchmark.py            # Matplotlib chart generator
    └── unit_tests.cpp               # 8 automated unit & multi-threaded stress tests
```
---

## Quick Start

### Option A: Native Build (CMake)

```bash
# 1. Build the project with full speed optimizations
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 2. Generate 1,000,000 sample market updates (creates data/historical_ticks.bin)
./build/tick_generator

# 3. Run all 8 automated safety and logic tests
./build/chronotrade_tests

# 4. Run the 2-core market replay engine
./build/chronotrade_server data/historical_ticks.bin

# 5. Run the 3-way speed benchmark and update the chart
./build/latency_profiler data/historical_ticks.bin
python3 tests/plot_benchmark.py
```

### Option B: Docker (Zero Local Setup)

The multi-stage `Dockerfile` automatically compiles in `Release` mode, executes all 8 unit tests during the build, and pre-generates `data/historical_ticks.bin`.

```bash
# 1. Build the image (runs unit tests & generates 1,000,000 ticks)
docker build -t chronotrade:latest .

# 2. Run the 2-core market replay engine
docker run --rm chronotrade:latest

# 3. Run the 3-way speed benchmark inside the container
docker run --rm chronotrade:latest latency_profiler data/historical_ticks.bin
```

### Sample Output (`chronotrade_server`)

```text
=== ChronoTrade v2 (2-Core Lock-Free SPSC Engine) ===
Ticks Processed       : 1000000
Total Trades          : 563281
Matched Volume        : 70624415
Resting Orders        : 10863
Arena Slots Used      : 10863 / 1000000
Rejected Passive      : 0
Strategy Signals      : 2509
Total PnL (cents)     : 24076
Risk Kill-Switch      : OK
State Checksum        : 0xbd7d5b1e36025345
Latency P50/P99/P99.9 : 70 ns / 251 ns / 411 ns
```
---

---

## Design Trade-offs & Future Roadmap

* **Portable Clock vs. Hardware Cycle Counter (`steady_clock` vs. `rdtsc`):** ChronoTrade currently uses C++'s built-in monotonic `steady_clock` (~15–20 ns read overhead) so it compiles and runs reliably across any Linux machine or cloud VM. Switching to calibrated hardware CPU cycle counters (`rdtscp`) would eliminate that ~15–20 ns timer overhead for true sub-30 ns precision.
* **Single-Queue vs. Multi-Stock Routing (`SPSC` vs. `MPMC`):** Using a 1-writer, 1-reader circular waiting line avoids expensive multi-core locking instructions (`CAS`) on the trading path. Scaling to multiple stocks or exchange feeds at once would work best by giving each stock its own dedicated `SPSC` waiting line and CPU core rather than sharing one slow multi-writer queue.
* **Saved Replay File vs. Live Network Feed:** Core 0 currently streams `64 KB` chunks from a saved binary file (`historical_ticks.bin`) to guarantee repeatable backtesting. Replacing the file reader with a non-blocking Linux UDP network listener would transition ChronoTrade from historical replay to live exchange market-data handling without changing Core 1's matching engine.