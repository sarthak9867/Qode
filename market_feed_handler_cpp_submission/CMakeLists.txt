
cmake_minimum_required(VERSION 3.16)
project(market_feed_handler_cpp CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_definitions(_DEFAULT_SOURCE _GNU_SOURCE _POSIX_C_SOURCE=200809L)
add_compile_options(-O3 -march=native -Wall -Wextra -Wno-unused-parameter)

include_directories(${CMAKE_SOURCE_DIR}/src/common)

add_executable(exchange_simulator
  src/server/exchange_simulator.cpp
  src/common/parser.cpp
)

add_executable(feed_handler
  src/client/feed_handler.cpp
  src/common/parser.cpp
)

target_link_libraries(exchange_simulator pthread)
target_link_libraries(feed_handler pthread)
