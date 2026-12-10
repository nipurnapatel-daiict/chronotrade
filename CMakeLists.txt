cmake_minimum_required(VERSION 3.16)
project(ChronoTrade CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Debug flags (to catch memory/alignment bugs)
add_compile_options(-Wall -Wextra -g -fsanitize=address,undefined)
add_link_options(-fsanitize=address,undefined)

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

