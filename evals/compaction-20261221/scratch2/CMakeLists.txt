cmake_minimum_required(VERSION 3.16)
project(puzzle_solver CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_executable(solver src/puzzle_solver.cpp)
target_compile_options(solver PRIVATE -Wall -Wextra -Wpedantic)