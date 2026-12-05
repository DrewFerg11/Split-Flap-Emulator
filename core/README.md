# core

C sources for the emulator's runtime: the virtual clock, the world hub, the
physical model and the RS-485 bus model, plus the C test suites that cover
them.

The build and test harness lives here now: top-level CMake presets (with
AddressSanitizer and UndefinedBehaviorSanitizer variants), the vendored test
framework under `tests/vendor/` (see its README), and the harness self-check
suite. Runtime sources arrive from plan phase P2.1 onward (clock, hub, seeded
randoms); the physical model and bus model follow in P3 and P4
(`docs/implementation-plan.md`).

Run the suites with `cmake --preset asan-ubsan`, `cmake --build --preset
asan-ubsan`, `ctest --preset asan-ubsan` (the container's one-command smoke
plus `tools/dev.sh bash` covers this too).
