cmake_minimum_required(VERSION 3.16)
project(ChronoTrade CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Debug flags (to catch memory/alignment bugs)
# add_compile_options(-Wall -Wextra -g -fsanitize=address,undefined)
# add_link_options(-fsanitize=address,undefined)

# default to release if not specified
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)
set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -fsanitize=address,undefined")
set(CMAKE_EXE_LINKER_FLAGS_DEBUG "-fsanitize=address,undefined")
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -DNDEBUG")

include_directories(include)

add_executable(chronotrade_server
    src/main.cpp
    src/memory_arena.cpp
    src/order_book.cpp
    src/strategy_evaluator.cpp
)
target_include_directories(chronotrade_server PRIVATE include)

# Data Generator Harness (run via: ./build/generate_data)
add_executable(tick_generator
    tests/generate_data.cpp
)
target_include_directories(tick_generator PRIVATE include)

add_executable(chronotrade_tests
    tests/unit_tests.cpp
    src/memory_arena.cpp
    src/order_book.cpp
    src/strategy_evaluator.cpp
)
target_include_directories(chronotrade_tests PRIVATE include)

add_executable(latency_profiler
    tests/latency_profiler.cpp
    src/memory_arena.cpp 
    src/order_book.cpp 
    src/strategy_evaluator.cpp 
)
target_include_directories(latency_profiler PRIVATE include)

find_package(Threads REQUIRED)
target_link_libraries(chronotrade_server PRIVATE Threads::Threads)
target_link_libraries(chronotrade_tests PRIVATE Threads::Threads)
target_link_libraries(latency_profiler PRIVATE Threads::Threads)
