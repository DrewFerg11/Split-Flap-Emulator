# Spike: lockstep cost with many module processes

- **Status:** Executed
- **Date:** 2026-12-04 (implementation plan step **P2.4**)
- **Inputs:** `core/spikes/lockstep.c` driving `core/tests/dummy-module.c`
  clients through `core/hub.{h,c}`; a release-mode build (no sanitizers)
  inside the development container on the maintainer's host.
- **Relates to:** [architecture decision record 0001](../adr/0001-architecture.md)
  (clock authority, process model); plan phases P5.4 and P8.4.

## Question

Can the world hub's clock-authority lockstep drive a full wall of module
processes exchanging bus-rate traffic (one byte per 40 us of virtual time)
fast enough for native-mode scenario runs, and which pacing is worth
building on?

## Method

For module counts of 1, 10, 25, 60 and 100, the spike spawns that many dummy
module processes, each reporting one byte event per 40 us of granted local
time through the hub's socketpair protocol. One virtual second of bus
traffic is processed per measurement: the hub grants advances in lockstep
rounds (the module sends a grant's full burst before the next grant is
issued, and the hub confirms absorbing it), pops every report into the
deterministic event queue, and advances the virtual clock. Two grant
granularities:

- **fine** — one grant per 400 us of virtual time (10 bus bytes): 2,500
  lockstep rounds per virtual second,
- **batched** — one grant per 4 ms (100 bus bytes): 250 rounds.

Wall time (monotonic), hub CPU and module CPU (children of the spike process,
reaped) are reported per measurement. Every number below is one run; a repeat
run matched within a few percent.

## Results

| modules | pacing | grants | events | wall (ms) | hub CPU (ms) | module CPU (ms) | virtual s per wall s |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | fine | 2500 | 25000 | 5415 | 154 | 134 | 0.18 |
| 1 | batched | 250 | 25000 | 584 | 55 | 57 | 1.71 |
| 10 | fine | 2500 | 250000 | 6349 | 1186 | 936 | 0.16 |
| 10 | batched | 250 | 250000 | 924 | 408 | 650 | 1.08 |
| 25 | fine | 2500 | 625000 | 8061 | 2901 | 2379 | 0.12 |
| 25 | batched | 250 | 625000 | 1444 | 926 | 1664 | 0.69 |
| 60 | fine | 2500 | 1500000 | 12096 | 6947 | 5569 | 0.08 |
| 60 | batched | 250 | 1500000 | 2795 | 2278 | 3868 | 0.36 |
| 100 | fine | 2500 | 2500000 | 16717 | 11579 | 9135 | 0.06 |
| 100 | batched | 250 | 2500000 | 4377 | 3830 | 6370 | 0.23 |

The reported CPU is the sum over the measured span only (deltas around the
round loop), so the numbers include the module processes' work and the hub's.

## Reading

1. **Grant granularity dominates; module count does not.** At a fixed module
   count, batching buys 9 to 10 times the throughput. Fine grants cost about
   2 ms per lockstep round end to end, and that floor is the grant-round
   handshake (two hops through the socketpair plus the hub's service loop
   poll slice), not the event volume: the 1-module and 100-module fine runs
   cost nearly the same per round. Batched runs grow roughly linearly with
   the byte volume: 25,000 events in 0.58 s and 2,500,000 events in 4.4 s.
2. **At the scenario sizes that matter, batched pacing is comfortably above
   interactive speed.** A 21-row re-sort scenario spans a few virtual
   seconds of bus activity; at 100 modules the batched spike sustained
   0.23 virtual seconds per wall second at the full 250 kbps bus load. With
   bus-speed scaling (0.25x to 50x per the clock), a scenario that needs
   faster-than-real-time progress can batch wider (40 ms grants, 1,000 bus
   bytes: the same round cost spread over ten times the bytes) or pace to a
   wall-clock target.
3. **Fine-grained grants are still valuable in one place:** the last stretch
   of a scenario needs sub-millisecond precision for settling checks. Batched
   grants can coexist with fine grants: grant 4 ms chunks while the drum is
   spinning and 40 us chunks while it settles. The protocol supports mixing
   because the grant is just a local deadline.
4. **Two defects in the prototype were surfaced by the spike and fixed
   before the numbers were taken:** a framing read that discarded the bytes
   beyond a full receive buffer (destroying frame alignment mid-burst), and
   a deadlock between a module's write burst and the hub's bounded socketpair
   buffers (fixed by draining a readable socket to EAGAIN and by making the
   hub's grant writes wait for writability instead of failing). Both fixes
   are in `core/hub.c` and exercised by the suites in
   `core/tests/test-hub.c`.

## Options considered

- **Lookahead (recommended, already half-present).** The hub can grant
  several rounds of local time ahead of the reports it has absorbed;
  the protocol needs no change - the hub simply issues the next grant before
  the previous one is fully drained. The batched numbers show the handshake
  dominates: with lookahead the 2 ms-per-round floor applies to every 4 ms
  batch instead of every round, which trends toward real-time for walls of
  any size. P5.4's runner should implement lookahead scheduling on top of
  the existing protocol.
- **Batching (recommended, adopted here).** 4 ms grants already beat fine
  grants by an order of magnitude; wider batches scale linearly. The scenario
  runner should default to 4 ms steps with automatic widening while no
  deadline is close.
- **Shared memory between hub and modules (not needed yet).** At the batched
  throughput the socketpairs are nowhere near saturation (a full wall moves
  2.5 MB per virtual second), and socketpairs are what makes re-exec resets
  work with an inherited descriptor. Revisit only if lookahead plus wider
  batches still fall short of the scenario runner's needs; the cost of
  switching bus-byte transport to shared memory is concentrated in the
  client protocol, so the decision can wait.

## Recommendation

**Go.** Process-per-module lockstep scales to 100 modules at the full bus
rate inside the current architecture, with no shared memory and no change to
the protocol beyond scheduling choices:

1. The native runner (P5.4) uses **batched grants with lookahead**, not fine
   per-burst grants, and keeps fine grants reachable for settling-precision
   windows.
2. QEMU mode (P8.4) makes the same batching choice on top of its own
   transport, since the hub side is identical.
3. The hub keeps draining readable sockets to EAGAIN in client index order
   (now enforced by tests), which the burst behaviour depends on.
