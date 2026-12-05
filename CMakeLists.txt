cmake_minimum_required(VERSION 3.16)
project(ChronoTrade CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Debug flags (to catch memory/alignment bugs)
add_compile_options(-Wall -Wextra -g -fsanitize=address,undefined)
add_link_options(-fsanitize=address,undefined)

include_directories(include)

add_executable(chronotrade src/main.cpp)
add_executable(generate_data tests/generate_data.cpp)