# ADR 0001: Architecture — modes, clock, processes, licence boundary

- **Status:** Accepted
- **Date:** 2026-12-04
- **Decided by:** repository maintainers
- **Records decisions for:** the implementation plan
  ([docs/implementation-plan.md](../implementation-plan.md), step **P0.4**).
  Later plan steps and issues link here instead of restating these decisions.

## Context

The emulator runs the real split-flap controller and module firmware against
a model of the display hardware: a physical model (motor, encoder, flap drum,
hall sensor, motor-current sense), an RS-485 bus model, and a scenario runner
that drives the display the way a user or host does and checks what the
virtual drums show.

Before any of that is built, four cross-cutting questions need settled
answers, because every later phase builds on them:

1. Does the emulator offer one mode of running firmware or several, and do
   those modes share anything?
2. Whose clock wins when firmware time, bus timing and the physical model's
   timeline disagree?
3. How is firmware structured as processes, and what happens to a running
   firmware when it resets?
4. Where does this repository's licence end, given that it must incorporate
   real firmware source and binaries that live in another repository?

The scenarios in which the emulator is used also constrain these answers:
fast iteration against a full wall of modules, and slower, higher-fidelity
runs of a few modules that can gate a release.

## Decisions

### 1. Two modes, one model, one scenario format

- **Native mode**: firmware source is compiled for the PC against hardware
  shims that stand in for real peripherals. Fast. Covers a full wall of
  modules. This is the mode used for everyday development and for scenario
  regression runs.
- **QEMU mode**: the released controller binary runs unchanged on an emulated
  ESP32 (`esp32dev`), attached to the same bus model and to native module
  processes. Slower. Covers a few modules. Serves as the release gate, so a
  released binary is exercised by the same scenarios its development used.

Both modes share one physical model, one bus model and one scenario format.
A scenario says what happens and what to check, not which mode runs it:
nothing about a scenario changes between modes, only its speed and coverage.

### 2. Clock authority

One virtual clock is shared by firmware time, bus timing and the model
timeline, so a scenario's timeline is one sequence of events rather than three
partially synchronized ones. Guest time continues across firmware resets — a
reset does not rewind the clock, because the hardware does not reset the
model.

- **Native mode**: the world hub owns the clock and hands every process its
  local time in lockstep.
- **QEMU mode**: the QEMU virtual clock (`-icount shift=3,sleep=off`) is the
  authority; the hub takes time from QEMU and drives everything else from it.

### 3. Process model: one process per module, reset by re-exec

Each module and each QEMU board runs as its own process.

- **Crash isolation**: a misbehaving firmware process cannot corrupt the
  model or the hub.
- **Reset by re-exec**: resetting firmware means exiting and re-execing its
  process with a clean address space. The hub keeps the physical state —
  drum position, calibration truth, fault state — and re-attaches the fresh
  process to it. This mirrors what a real reset does: electronics and
  mechanics persist, volatile firmware state does not.
- **Cost check**: this decision is validated by the lockstep-cost spike
  (plan step P2.4, many module processes) before the native runner settles
  around it (P5.4).

### 4. Hidden mechanics

The model owns the true mechanics: counts per revolution, hall offset,
backlash, direction, per-module variation. Firmware settings never rewrite
them. The firmware only reads what it can measure — hall pulses, encoder
counts, motor current — and must calibrate against the model as it must
against real hardware. This keeps the firmware honest: a setting that would
silently "fix" the model into agreeing does not exist, and calibration bugs
surface the way they do on real boards.

### 5. Licence boundary

This repository is GPL-2.0-only. The firmware is not part of this repository:

- A pinned ref of the firmware repository is fetched at build time
  (plan step P1.3). The fetched source is never patched; the emulator adapts
  to the firmware through shims and pin files, not the other way round.
- The firmware is never bundled into a distributed build: distributed
  artifacts contain no firmware source or binaries. Build identity — ref,
  dirty state, defines, shim digest — is recorded in `build-info.json`
  (plan step P1.4) so a run can always say exactly which firmware it used.
- The container image builds firmware at run time and never ships it inside
  the image (plan step P9.2), for the same reason.

### 6. Known fidelity limit in QEMU mode

In QEMU mode the emulated board's UART transmits its bytes effectively
instantly, because the guest's view of elapsed serial time does not match the
virtual clock's. To reproduce real bus behaviour, the bus model re-serialises
every byte itself, at 40 us per byte (250 kbps, 8N1: ten bit-times per byte).
This is a recorded limit, not a hidden workaround: QEMU-mode bus timing is
faithful because the model produces it, and parity checks against native mode
(plan step P8.5) treat the model's timing as the reference.

## Consequences

- **Positive.** Scenario files are written once and are meaningful in both
  modes; the release gate runs the same scenarios development ran; a reset
  exercises exactly the code paths a real reset does; the firmware cannot
  cheat calibration; and the licence scope stays clean enough that releases
  can be automated without redistributing third-party firmware.
- **Negative.** Process-per-module costs memory and lockstep plumbing, and
  needs the P2.4 spike to confirm 20+ modules are practical. The hub owning
  all physical state makes it the single correctness-critical component, and
  the one component whose death ends a run. The QEMU-mode instant UART means
  the bus model must always remain the timing authority in that mode, and
  guest-level byte timing observed by the firmware will not be independently
  meaningful.
- **Neutral but binding.** The clock cannot be sampled from the firmware side
  of the seam in native mode: the hub hands out time, and firmware requests it
  through its time shim. QEMU mode accepts the same arrangement with QEMU as
  the source, which keeps the shim contract identical in both modes.
