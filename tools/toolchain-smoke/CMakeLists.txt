# Toolchain smoke target: the smallest C program that proves the container's
# compiler and generators can configure, build and run an executable. It is
# replaced by the real C core once that lands (implementation plan P2).
cmake_minimum_required(VERSION 3.28)
project(toolchain_smoke LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(hello hello.c)
