# The C core: virtual clock, world hub, physical model, and bus model, plus
# their test suites (implementation plan, phases P2.1 onwards land them). Test
# suites register through the helper below so every suite shares the include
# paths and ctest registration.

# Shared C core objects: every suite links this, and later phases append their
# sources to it. The hub (and its wire protocol) is the POSIX-only part.
add_library(sfemu_core STATIC
    vclock.c
    protocol.c
    json.c
    hwconfig.c
    rng.c
    equeue.c
    hub.c
    motor.c
    drum.c
    current.c
)
target_include_directories(sfemu_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The loaders use libm (floor, isfinite); consumers inherit the dependency.
if(UNIX)
    target_link_libraries(sfemu_core PUBLIC m)
endif()

# Add a C test suite: one acutest executable per suite, one ctest test per
# executable. sfemu_add_c_test(<name> <sources...>)
function(sfemu_add_c_test target)
    add_executable(${target} ${ARGN})
    target_include_directories(${target}
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/vendor
    )
    target_link_libraries(${target} PRIVATE sfemu_core)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

# Harness self-check: proves the vendored framework and this registration
# plumbing work before any real suite (plan phase P2.5).
sfemu_add_c_test(harness-check tests/harness-check.c)

# Virtual clock: band-checked scaling, lockstep deadlines, reset semantics
# (plan phase P2.1).
sfemu_add_c_test(test-vclock tests/test-vclock.c)

# World hub: deterministic event ordering, lockstep exchange across dummy
# module processes, and the re-exec reset (plan phase P2.2).
add_executable(dummy-module tests/dummy-module.c)
target_include_directories(dummy-module PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(dummy-module PRIVATE sfemu_core)
sfemu_add_c_test(test-hub tests/test-hub.c)
target_compile_definitions(test-hub PRIVATE
    SFEMU_TEST_DUMMY_PATH="$<TARGET_FILE:dummy-module>"
)

# Seeded streams and the hardware-config loader, including its versioned
# schema (plan phase P2.3).
sfemu_add_c_test(test-rng tests/test-rng.c)
sfemu_add_c_test(test-hwconfig tests/test-hwconfig.c)

# Physical model: the DC motor and H-bridge (plan phase P3.1).
sfemu_add_c_test(test-motor tests/test-motor.c)

# Drum mechanics: encoder, hall, flaps, backlash and slip (plan phase P3.2).
sfemu_add_c_test(test-drum tests/test-drum.c)

# Current sense: bench table, stall and jam (plan phase P3.3).
sfemu_add_c_test(test-current tests/test-current.c)

# The lockstep cost spike (plan phase P2.4): an on-demand measurement
# executable, deliberately not a ctest suite - it runs tens of seconds at the
# large sizes and never belongs in CI.
add_executable(spike-lockstep spikes/lockstep.c)
target_include_directories(spike-lockstep PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(spike-lockstep PRIVATE sfemu_core)
target_compile_definitions(spike-lockstep PRIVATE
    SFEMU_SPIKE_DUMMY_PATH="$<TARGET_FILE:dummy-module>"
)
