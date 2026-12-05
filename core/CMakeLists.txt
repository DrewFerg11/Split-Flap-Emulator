# The C core: virtual clock, world hub, physical model, and bus model, plus
# their test suites (implementation plan, phases P2.1 onwards land them). Test
# suites register through the helper below so every suite shares the include
# paths and ctest registration.

# Shared C core objects: every suite links this, and later phases (hub, model,
# bus) append their sources to it.
add_library(sfemu_core STATIC vclock.c)
target_include_directories(sfemu_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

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
