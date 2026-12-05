# The C core: virtual clock, world hub, physical model, and bus model, plus
# their test suites (implementation plan, phases P2.3 to P2.5 land them). Test
# suites register through the helper below so every suite shares the include
# paths and ctest registration.

# Add a C test suite: one acutest executable per suite, one ctest test per
# executable. sfemu_add_c_test(<name> <sources...>)
function(sfemu_add_c_test target)
    add_executable(${target} ${ARGN})
    target_include_directories(${target}
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/vendor
    )
    add_test(NAME ${target} COMMAND ${target})
endfunction()

# Harness self-check: proves the vendored framework and this registration
# plumbing work before the first core suite lands (plan phase P2.1).
sfemu_add_c_test(harness-check tests/harness-check.c)
