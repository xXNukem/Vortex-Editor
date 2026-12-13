cmake_minimum_required(VERSION 3.21)
project(VortexEditor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SDL3 CONFIG REQUIRED)

add_executable(VortexEditor src/main.cpp)
target_link_libraries(VortexEditor PRIVATE SDL3::SDL3)
