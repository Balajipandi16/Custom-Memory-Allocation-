cmake_minimum_required(VERSION 3.12)
project(custom_allocator LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(allocator STATIC src/allocator.cpp)
target_include_directories(allocator PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_executable(demo examples/main.cpp)
target_link_libraries(demo PRIVATE allocator)

add_executable(test_basic tests/test_basic.cpp)
target_link_libraries(test_basic PRIVATE allocator)

option(ASAN "Enable AddressSanitizer for debug builds" OFF)
if(ASAN)
    target_compile_options(test_basic PRIVATE -fsanitize=address -g)
    target_link_options(test_basic PRIVATE -fsanitize=address)
endif()
