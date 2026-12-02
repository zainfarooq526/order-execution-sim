cmake_minimum_required(VERSION 3.20)
project(order_execution_sim CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz)
FetchContent_Declare(json URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest json)

add_library(order_book src/order_book.cpp)
target_include_directories(order_book PUBLIC include)
target_compile_options(order_book PRIVATE -Wall -Wextra -Werror)

add_executable(engine src/server.cpp)
target_link_libraries(engine PRIVATE order_book nlohmann_json::nlohmann_json)
target_compile_options(engine PRIVATE -Wall -Wextra -Werror)

add_executable(bench_order_book bench/bench_order_book.cpp)
target_link_libraries(bench_order_book PRIVATE order_book)
target_compile_options(bench_order_book PRIVATE -Wall -Wextra -Werror)

enable_testing()
add_executable(test_order_book tests/test_order_book.cpp)
target_link_libraries(test_order_book PRIVATE order_book GTest::gtest_main)
target_compile_options(test_order_book PRIVATE -Wall -Wextra -Werror)
include(GoogleTest)
gtest_discover_tests(test_order_book)
