/* Virtual clock tests: monotonicity, speed scaling accuracy, lockstep
 * deadlines, and the reset semantics from the architecture decision record
 * (guest time continues, boot time restarts). Everything runs under the
 * sanitizer presets (plan P2.1/P2.5). */

#include "acutest.h"
#include "vclock.h"

#include <stdint.h>

static void test_starts_at_zero_and_one_to_one(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_now(&clock) == 0);
  TEST_CHECK(clock.speed_num == 1 && clock.speed_den == 1);
}

static void test_speed_band_is_inclusive_and_rejecting(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_set_speed(&clock, 1, 4) == 0);   /* 0.25x, inclusive */
  TEST_CHECK(vclock_set_speed(&clock, 50, 1) == 0);  /* 50x, inclusive */
  TEST_CHECK(vclock_set_speed(&clock, 1, 5) == -1);  /* slower than 0.25x */
  TEST_CHECK(vclock_set_speed(&clock, 51, 1) == -1); /* faster than 50x */
  TEST_CHECK(vclock_set_speed(&clock, 0, 1) == -1);
  TEST_CHECK(vclock_set_speed(&clock, 1, 0) == -1);
  TEST_CHECK(vclock_set_speed(&clock, -2, 1) == -1);

  /* A rejected set leaves the previous speed in place. */
  TEST_CHECK(vclock_set_speed(&clock, 10, 1) == 0);
  TEST_CHECK(vclock_set_speed(&clock, 60, 1) == -1);
  TEST_CHECK(clock.speed_num == 10 && clock.speed_den == 1);
}

static void test_unpaced_advance_is_raw_and_monotonic(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_advance(&clock, 1250) == 1250);
  TEST_CHECK(vclock_advance(&clock, 0) == 1250);
  /* Backwards grants are ignored, not applied. */
  TEST_CHECK(vclock_advance(&clock, -900) == 1250);
  TEST_CHECK(vclock_advance(&clock, 750) == 2000);
}

static void test_paced_scaling_matches_speed(void) {
  vclock_t clock;
  vclock_init(&clock);

  /* 1:1 scales one to one. */
  TEST_CHECK(vclock_advance_real(&clock, 1000000) == 1000000);

  /* 1:4 halved-andquartered: 1 ms of host time is 250 us of model time. */
  TEST_CHECK(vclock_set_speed(&clock, 1, 4) == 0);
  TEST_CHECK(vclock_advance_real(&clock, 1000000) == 1250000);
  TEST_CHECK(vclock_advance_real(&clock, 500000) == 1375000);

  /* 50x: 1 ms more of host time is 50 ms more of model time. */
  TEST_CHECK(vclock_set_speed(&clock, 50, 1) == 0);
  TEST_CHECK(vclock_advance_real(&clock, 1000) == 1425000);
  TEST_CHECK(vclock_now(&clock) == 1425000);
}

static void test_rounding_is_half_up_and_deterministic(void) {
  TEST_CHECK(vclock_scale_real(1, 4, 0) == 0);
  TEST_CHECK(vclock_scale_real(1, 4, 1) == 0); /* (1 + 2) / 4 = 0 */
  TEST_CHECK(vclock_scale_real(1, 4, 2) == 1); /* (2 + 2) / 4 = 1 */
  TEST_CHECK(vclock_scale_real(1, 4, 3) == 1);
  TEST_CHECK(vclock_scale_real(1, 4, 6) == 2);
  TEST_CHECK(vclock_scale_real(3, 4, 1) == 1); /* (1 * 3 + 2) / 4 = 1 */
}

static void test_lockstep_advance_to(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_advance_to(&clock, 100000) == 100000);
  /* The same deadline again is a no-op, as is an earlier one. */
  TEST_CHECK(vclock_advance_to(&clock, 100000) == 100000);
  TEST_CHECK(vclock_advance_to(&clock, 99999) == 100000);
  TEST_CHECK(vclock_advance_to(&clock, 150000) == 150000);
}

static void test_client_local_time_and_reset(void) {
  vclock_t clock;
  vclock_client_t client;
  vclock_init(&clock);
  vclock_advance_to(&clock, 1000);
  vclock_client_init(&client, vclock_now(&clock));

  TEST_CHECK(vclock_client_local(&client, 1000) == 0);
  TEST_CHECK(vclock_client_local(&client, 1250) == 250);

  /* A reset restarts the local timeline; the clock itself advances on. */
  TEST_CHECK(vclock_advance_to(&clock, 5000) == 5000);
  vclock_client_reset(&client, vclock_now(&clock));
  TEST_CHECK(vclock_client_local(&client, 5000) == 0);
  TEST_CHECK(vclock_client_local(&client, 6000) == 1000);
  TEST_CHECK(vclock_advance_to(&clock, 6000) == 6000);
  TEST_CHECK(vclock_now(&clock) == 6000);
}

static void test_client_target_global_uses_saturation(void) {
  vclock_client_t client;

  vclock_client_init(&client, 700);
  TEST_CHECK(vclock_client_target_global(&client, 300) == 1000);
  TEST_CHECK(vclock_client_target_global(&client, 0) == 700);
  TEST_CHECK(vclock_client_target_global(&client, -50) == 700);
  TEST_CHECK(vclock_client_target_global(&client, INT64_MAX) == INT64_MAX);
}

static void test_saturation_keeps_the_clock_monotonic(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_advance(&clock, INT64_MAX) == INT64_MAX);
  TEST_CHECK(vclock_advance(&clock, INT64_MAX) == INT64_MAX);
  TEST_CHECK(vclock_advance(&clock, 1) == INT64_MAX);
  TEST_CHECK(vclock_advance_to(&clock, 5) == INT64_MAX);

  /* A paced grant with an overflowing product saturates too. */
  vclock_t fast;
  vclock_init(&fast);
  TEST_CHECK(vclock_set_speed(&fast, 50, 1) == 0);
  TEST_CHECK(vclock_scale_real(50, 1, INT64_MAX / 25) >= INT64_MAX / 2);
  TEST_CHECK(vclock_advance_real(&fast, INT64_MAX) == INT64_MAX);
  TEST_CHECK(vclock_advance_real(&fast, 1) == INT64_MAX);
}

static void test_speed_change_affects_only_future_deltas(void) {
  vclock_t clock;
  vclock_init(&clock);

  TEST_CHECK(vclock_advance_real(&clock, 1000) == 1000);
  TEST_CHECK(vclock_set_speed(&clock, 10, 1) == 0);
  /* The already-granted 1000 ns is not rescaled. */
  TEST_CHECK(vclock_advance_real(&clock, 1000) == 11000);
}

static void test_guest_time_continues_across_module_resets(void) {
  vclock_t clock;
  vclock_client_t module;
  vclock_init(&clock);

  vclock_client_init(&module, 0);
  vclock_advance_real(&clock, 1000);
  TEST_CHECK(vclock_client_local(&module, vclock_now(&clock)) == 1000);

  /* Re-execing the module at t=2000 keeps guest time running. */
  TEST_CHECK(vclock_advance_to(&clock, 2000) == 2000);
  vclock_client_reset(&module, vclock_now(&clock));
  TEST_CHECK(vclock_now(&clock) == 2000);
  TEST_CHECK(vclock_client_local(&module, vclock_now(&clock)) == 0);

  TEST_CHECK(vclock_advance_real(&clock, 5000) == 7000);
  TEST_CHECK(vclock_client_local(&module, vclock_now(&clock)) == 5000);
}

TEST_LIST = {{"starts at zero and one-to-one", test_starts_at_zero_and_one_to_one},
             {"speed band inclusive and rejecting", test_speed_band_is_inclusive_and_rejecting},
             {"unpaced advance raw and monotonic", test_unpaced_advance_is_raw_and_monotonic},
             {"paced scaling matches speed", test_paced_scaling_matches_speed},
             {"rounding half up deterministic", test_rounding_is_half_up_and_deterministic},
             {"lockstep advance to", test_lockstep_advance_to},
             {"client local time and reset", test_client_local_time_and_reset},
             {"client target global saturation", test_client_target_global_uses_saturation},
             {"saturation keeps monotonic", test_saturation_keeps_the_clock_monotonic},
             {"speed change future only", test_speed_change_affects_only_future_deltas},
             {"guest time across resets", test_guest_time_continues_across_module_resets},
             {NULL, NULL}};
