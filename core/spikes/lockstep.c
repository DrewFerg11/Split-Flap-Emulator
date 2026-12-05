/* Lockstep cost spike (plan P2.4).
 *
 * Measures the world hub driving N dummy module processes that report
 * bus-rate events - one byte per 40 us of virtual time, as the RS-485 bus
 * delivers them - over lockstep advances, for module counts from one to a
 * hundred, in two pacing modes:
 *
 *   fine:    a grant every 400 us of virtual time (10 bus bytes per grant)
 *   batched: a grant every 4 ms (100 bus bytes per grant)
 *
 * For every (count, pacing) combination it processes one virtual second,
 * then reports wall time, hub-side CPU, module CPU (children, reaped), the
 * throughput of virtual time per real second, and the report count. stdout
 * is a markdown table consumable by docs/spikes/lockstep.md.
 *
 * Not a ctest suite: the spike runs on demand (it takes tens of seconds at
 * the largest sizes), never in CI.
 *
 * Build+run:  sfemu_add... (CMake: spike-lockstep) then
 *   tools/dev.sh ./build/asan-ubsan/core/spike-lockstep
 */

#define _POSIX_C_SOURCE 200809L

#include "hub.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>

#ifndef SFEMU_SPIKE_DUMMY_PATH
#define SFEMU_SPIKE_DUMMY_PATH "./dummy-module"
#endif

/* Bus bytes per 40 us, as the wire delivers (plan P4.1). */
#define BUS_RATE_US_PER_BYTE 40L
/* One virtual second per measurement. */
#define SPIKE_VIRTUAL_US 1000000L
/* Give up on a round after this many service slices. */
#define SPIKE_MAX_WAIT_SLICES 500

static double wall_seconds(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (double)now.tv_sec + (double)now.tv_nsec / 1e9;
}

/* One measurement: N modules, one virtual second at the given grant step. */
static int measure(int modules, long step_us, double *out_wall, double *out_hub_cpu,
                   double *out_module_cpu, long *out_grants, long *out_events) {
  vclock_t clock;
  vclock_init(&clock);
  sfemu_hub hub;
  sfemu_hub_init(&hub, &clock);

  char rate_text[16];
  snprintf(rate_text, sizeof(rate_text), "%lu", BUS_RATE_US_PER_BYTE);

  for (int i = 0; i < modules; i++) {
    char uid[16];
    snprintf(uid, sizeof(uid), "m%03d", i);
    char *argv[5] = {SFEMU_SPIKE_DUMMY_PATH, uid, "0", rate_text, NULL};
    if (sfemu_hub_add_program(&hub, uid, SFEMU_SPIKE_DUMMY_PATH, argv) < 0) {
      sfemu_hub_free(&hub);
      return -1;
    }
  }

  if (sfemu_hub_start(&hub) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }

  int waited = 0;
  for (;;) {
    sfemu_hub_service(&hub, 5);
    int greeted = 1;
    for (size_t i = 0; i < hub.count; i++) {
      if (hub.clients[i].alive && hub.clients[i].generations < 1) {
        greeted = 0;
      }
    }
    if (greeted) {
      break;
    }
    if (++waited > SPIKE_MAX_WAIT_SLICES) {
      sfemu_hub_shutdown(&hub, 2000);
      sfemu_hub_free(&hub);
      return -1;
    }
  }

  struct rusage hub_before;
  struct rusage children_before;
  getrusage(RUSAGE_SELF, &hub_before);
  getrusage(RUSAGE_CHILDREN, &children_before);

  long grants = SPIKE_VIRTUAL_US / step_us;
  long events = 0;
  double started = wall_seconds();

  for (long round = 1; round <= grants; round++) {
    if (sfemu_hub_deliver_advance(&hub, step_us * 1000L * round) != 0) {
      sfemu_hub_shutdown(&hub, 2000);
      sfemu_hub_free(&hub);
      return -1;
    }
    /* Every module reports the full burst this grant covers: one byte
     * event per BUS_RATE_US_PER_BYTE of granted local time. Draining the
     * whole burst each round is what keeps the socketpair backpressure
     * bounded - a module may only send the next grant's bytes after the
     * hub absorbed this one's. */
    size_t expected = (size_t)modules * (size_t)(step_us / BUS_RATE_US_PER_BYTE);
    long slices = 0;
    while (sfemu_equeue_count(&hub.events) < expected) {
      if (sfemu_hub_service(&hub, 2) < 0) {
        sfemu_hub_shutdown(&hub, 2000);
        sfemu_hub_free(&hub);
        return -1;
      }
      if (++slices > SPIKE_MAX_WAIT_SLICES) {
        fprintf(stderr, "spike: round %ld timed out waiting for %zu events\n", round, expected);
        sfemu_hub_shutdown(&hub, 2000);
        sfemu_hub_free(&hub);
        return -1;
      }
    }
    sfemu_event event;
    while (sfemu_hub_pop_event(&hub, &event) == 0) {
      events++;
      free(event.payload);
    }
    vclock_advance_to(&clock, step_us * 1000L * round);
  }

  *out_wall = wall_seconds() - started;

  if (sfemu_hub_shutdown(&hub, 5000) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }

  struct rusage hub_after;
  struct rusage children_after;
  getrusage(RUSAGE_SELF, &hub_after);
  getrusage(RUSAGE_CHILDREN, &children_after);

  double self_seconds = (hub_after.ru_utime.tv_sec + hub_after.ru_stime.tv_sec) -
                        (hub_before.ru_utime.tv_sec + hub_before.ru_stime.tv_sec) +
                        ((hub_after.ru_utime.tv_usec + hub_after.ru_stime.tv_usec) -
                         (hub_before.ru_utime.tv_usec + hub_before.ru_stime.tv_usec)) /
                            1e6;
  double children_seconds =
      (children_after.ru_utime.tv_sec + children_after.ru_stime.tv_sec) -
      (children_before.ru_utime.tv_sec + children_before.ru_stime.tv_sec) +
      ((children_after.ru_utime.tv_usec + children_after.ru_stime.tv_usec) -
       (children_before.ru_utime.tv_usec + children_before.ru_stime.tv_usec)) /
          1e6;

  *out_hub_cpu = self_seconds;
  *out_module_cpu = children_seconds;
  *out_grants = grants;
  *out_events = events;

  sfemu_hub_free(&hub);
  return 0;
}

int main() {
  static const int sizes[] = {1, 10, 25, 60, 100};
  static const struct {
    const char *name;
    long step_us;
  } pacings[] = {
      {"fine", 400},
      {"batched", 4000},
  };

  printf("| modules | pacing | grants | events | wall (ms) | hub CPU (ms) | module CPU (ms) | "
         "virtual s per wall s |\n");
  printf("|---:|---|---:|---:|---:|---:|---:|---:|\n");

  for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++) {
    for (size_t m = 0; m < sizeof(pacings) / sizeof(pacings[0]); m++) {
      double wall = 0;
      double hub_cpu = 0;
      double module_cpu = 0;
      long grants = 0;
      long events = 0;
      if (measure(sizes[s], pacings[m].step_us, &wall, &hub_cpu, &module_cpu, &grants, &events) !=
          0) {
        fprintf(stderr, "spike: measurement failed for %d modules, %s pacing\n", sizes[s],
                pacings[m].name);
        return 1;
      }
      printf("| %d | %s | %ld | %ld | %.0f | %.0f | %.0f | %.2f |\n", sizes[s], pacings[m].name,
             grants, events, wall * 1000.0, hub_cpu * 1000.0, module_cpu * 1000.0, 1.0 / wall);
      fflush(stdout);
    }
  }
  return 0;
}
