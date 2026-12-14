# Stage 1: Build & Verify in Release Mode
FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ \
    cmake \
    make \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY CMakeLists.txt ./
COPY include/ ./include/
COPY src/ ./src/
COPY tests/ ./tests/

RUN cmake -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build -j$(nproc) && \
    ./build/chronotrade_tests

# Stage 2: Minimal Runtime Image
FROM ubuntu:24.04

WORKDIR /app
RUN mkdir -p data

COPY --from=builder /app/build/chronotrade_server /usr/local/bin/
COPY --from=builder /app/build/tick_generator /usr/local/bin/
COPY --from=builder /app/build/latency_profiler /usr/local/bin/

# Pre-generate the 1,000,000-tick dataset inside the container
RUN tick_generator

CMD ["chronotrade_server", "data/historical_ticks.bin"]
