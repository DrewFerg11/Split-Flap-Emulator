/* World hub tests: one scripted exchange with dummy module clients must run
 * identically on every run (plan P2.2's acceptance), the event queue must be
 * deterministic under equal timestamps, and the re-exec reset must keep the
 * hub's timeline while the client's local time restarts. */

#include "acutest.h"
#include "hub.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The scenario runs against a handful of dummy modules. */
#define CLIENT_COUNT 3

typedef struct {
  char text[65536];
  size_t len;
} trace_t;

static void trace_append(trace_t *trace, const char *format, ...) {
  va_list args;
  va_start(args, format);
  size_t room = sizeof(trace->text) - trace->len;
  int added = vsnprintf(trace->text + trace->len, room, format, args);
  va_end(args);
  if (added > 0 && (size_t)added < room) {
    trace->len += (size_t)added;
  }
}

/* Wait until every living client has greeted at least `generations` times. */
static int wait_for_generations(sfemu_hub *hub, uint64_t generations, int timeout_ms) {
  int waited = 0;
  for (;;) {
    sfemu_hub_service(hub, 5);
    int ready = 1;
    for (size_t i = 0; i < hub->count; i++) {
      if (hub->clients[i].alive && hub->clients[i].generations < generations) {
        ready = 0;
        break;
      }
    }
    if (ready && hub->count > 0) {
      return 0;
    }
    if (waited >= timeout_ms) {
      return -1;
    }
    sfemu_hub_reap(hub);
    waited += 5;
  }
}

static void record_events(sfemu_hub *hub, trace_t *trace) {
  sfemu_event event;
  while (sfemu_hub_pop_event(hub, &event) == 0) {
    trace_append(trace, "event at=%lld type=%u size=%u payload=%.*s\n", (long long)event.at,
                 event.type, event.size, (int)event.size, (const char *)event.payload);
    free(event.payload);
  }
}

static int run_scenario(trace_t *trace) {
  vclock_t clock;
  vclock_init(&clock);
  sfemu_hub hub;
  sfemu_hub_init(&hub, &clock);

  char *argv0[3] = {SFEMU_TEST_DUMMY_PATH, "m0", NULL};
  char *argv1[3] = {SFEMU_TEST_DUMMY_PATH, "m1", NULL};
  char *argv2[3] = {SFEMU_TEST_DUMMY_PATH, "m2", NULL};
  if (sfemu_hub_add_program(&hub, "m0", SFEMU_TEST_DUMMY_PATH, argv0) < 0 ||
      sfemu_hub_add_program(&hub, "m1", SFEMU_TEST_DUMMY_PATH, argv1) < 0 ||
      sfemu_hub_add_program(&hub, "m2", SFEMU_TEST_DUMMY_PATH, argv2) < 0 ||
      sfemu_hub_start(&hub) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }

  if (wait_for_generations(&hub, 1, 5000) != 0) {
    sfemu_hub_shutdown(&hub, 5000);
    sfemu_hub_free(&hub);
    return -1;
  }

  /* Round one: every module reports at its granted local deadline. */
  if (sfemu_hub_deliver_advance(&hub, 1000) != 0) {
    sfemu_hub_shutdown(&hub, 5000);
    sfemu_hub_free(&hub);
    return -1;
  }
  while (sfemu_equeue_count(&hub.events) < CLIENT_COUNT * 1) {
    if (sfemu_hub_service(&hub, 5) < 0) {
      sfemu_hub_free(&hub);
      return -1;
    }
  }

  /* The hub clock follows its grants: at least the granted local time. */
  vclock_advance_to(&clock, 1000);

  /* Reset module 1 by re-exec; physical state stays with the hub. */
  if (sfemu_hub_reset_client(&hub, 1, 5000) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }

  /* Round two: the fresh module incarnation reports in lockstep too. */
  if (sfemu_hub_deliver_advance(&hub, 2000) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }
  while (sfemu_equeue_count(&hub.events) < CLIENT_COUNT * 2) {
    if (sfemu_hub_service(&hub, 5) < 0) {
      sfemu_hub_free(&hub);
      return -1;
    }
  }
  vclock_advance_to(&clock, 2000);

  record_events(&hub, trace);
  trace_append(trace, "clock-at=%lld\n", (long long)vclock_now(&clock));

  if (sfemu_hub_shutdown(&hub, 5000) != 0) {
    sfemu_hub_free(&hub);
    return -1;
  }
  sfemu_hub_free(&hub);
  return 0;
}

static void test_scenario_is_identical_across_runs(void) {
  trace_t first = {{0}, 0};
  trace_t second = {{0}, 0};

  TEST_CHECK(run_scenario(&first) == 0);
  TEST_CHECK(run_scenario(&second) == 0);

  /* Same script, same hub, same result, both times. */
  TEST_CHECK(first.len == second.len);
  TEST_CHECK(memcmp(first.text, second.text, first.len) == 0);

  /* Six reports in deterministic order: the round-one events land at the
   * granted local deadline (all boots were at clock 0), and the round-two
   * events land at deadline plus each boot - the reset module re-booted at
   * 1000, so its report falls at 3000 while the others land at 2000. */
  if (!TEST_CHECK(strstr(first.text, "event at=1000 type=3 size") == first.text)) {
    TEST_MSG("trace was:\n%s", first.text);
  }
  TEST_CHECK(strstr(first.text, ":m0:0:0") != NULL);
  TEST_CHECK(strstr(first.text, ":m1:1:0") != NULL);
  TEST_CHECK(strstr(first.text, "event at=2000 type=3") != NULL);
  TEST_CHECK(strstr(first.text, "event at=3000 type=3") != NULL);
  TEST_CHECK(strstr(first.text, "clock-at=2000\n") != NULL);
}

static void test_event_queue_orders_by_time_then_submission(void) {
  sfemu_event_queue queue;
  sfemu_equeue_init(&queue);

  TEST_CHECK(sfemu_equeue_push(&queue, 30, 1, (const uint8_t *)"late", 4) == 0);
  TEST_CHECK(sfemu_equeue_push(&queue, 10, 1, (const uint8_t *)"one", 3) == 0);
  TEST_CHECK(sfemu_equeue_push(&queue, 20, 2, (const uint8_t *)"two", 3) == 0);
  TEST_CHECK(sfemu_equeue_push(&queue, 10, 1, (const uint8_t *)"three", 5) == 0);

  sfemu_event event;
  TEST_CHECK(sfemu_equeue_pop(&queue, &event) == 0);
  TEST_CHECK(event.at == 10 && memcmp(event.payload, "one", 3) == 0);
  free(event.payload);
  TEST_CHECK(sfemu_equeue_pop(&queue, &event) == 0);
  /* The equal-timestamp tiebreak is submission order. */
  TEST_CHECK(event.at == 10 && memcmp(event.payload, "three", 5) == 0);
  free(event.payload);
  TEST_CHECK(sfemu_equeue_pop(&queue, &event) == 0);
  TEST_CHECK(event.type == 2 && event.at == 20);
  free(event.payload);
  TEST_CHECK(sfemu_equeue_pop(&queue, &event) == 0);
  TEST_CHECK(event.at == 30);
  free(event.payload);
  TEST_CHECK(sfemu_equeue_pop(&queue, &event) == -1);

  sfemu_equeue_free(&queue);
}

TEST_LIST = {{"scenario identical across runs", test_scenario_is_identical_across_runs},
             {"event queue time then submission", test_event_queue_orders_by_time_then_submission},
             {NULL, NULL}};
