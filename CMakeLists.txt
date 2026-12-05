# Top-level CMake entry for the emulator's C sources: the C core and its test
# suites live in core/, filled in by the implementation plan's phases (P2.1
# onwards). Configure through the presets in CMakePresets.json, so the
# sanitizer builds here, in the development container and in CI are one
# documented command each.
cmake_minimum_required(VERSION 3.28)
project(split_flap_emulator LANGUAGES C)

# Strict C11 with no extensions, across gcc and clang.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

enable_testing()
add_subdirectory(core)
