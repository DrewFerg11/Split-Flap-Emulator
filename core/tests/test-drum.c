/* Drum, encoder, hall and flap tests: one revolution of counts, two hall
 * edges, flap positions following the true (slipped, lashed) drum angle, and
 * the 16-bit wrap (plan P3.2). */

#include "acutest.h"
#include "drum.h"
#include "motor.h"

#include <math.h>
#include <stdio.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define TWO_PI 6.283185307179586
#define DEG(x) ((x) * M_PI / 180.0)

static void test_one_revolution_of_counts(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  sfemu_drum_follow(&drum, 0.0);
  sfemu_drum_follow(&drum, TWO_PI);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == params.counts_per_revolution);
  sfemu_drum_follow(&drum, 2.0 * TWO_PI);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == 2 * params.counts_per_revolution);

  /* Swapped wiring mirrors the count. */
  sfemu_drum_params reversed;
  sfemu_drum_params_default(&reversed);
  reversed.direction = -1;
  sfemu_drum_init(&drum, &reversed);
  sfemu_drum_follow(&drum, TWO_PI);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == -params.counts_per_revolution);
}

static void test_quadrature_gray_states(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  const double one_count_angle = TWO_PI / (double)params.counts_per_revolution;
  static const int expected_gray[4] = {0, 1, 3, 2};
  for (int quarter = 0; quarter < 4; quarter++) {
    sfemu_drum_follow(&drum, (double)(quarter + 1) * one_count_angle);
    TEST_CHECK(sfemu_drum_quadrature_state(&drum) == expected_gray[(quarter + 1) & 3]);
  }
  /* One further count wraps the two-bit state back to 00. */
  sfemu_drum_follow(&drum, 4.0 * one_count_angle);
  TEST_CHECK(sfemu_drum_quadrature_state(&drum) == expected_gray[0]);
}

static void test_hall_low_with_magnet_and_two_edges_per_turn(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  int changes = 0;
  bool previous = sfemu_drum_hall_low(&drum);
  bool saw_low = previous;
  const double per_flap = TWO_PI / (double)params.flaps;
  for (int step = 1; step <= 2000; step++) {
    sfemu_drum_follow(&drum, TWO_PI * (double)step / 2000.0);
    bool level = sfemu_drum_hall_low(&drum);
    if (level != previous) {
      changes++;
      previous = level;
    }
    saw_low = saw_low || level;
  }
  TEST_CHECK(changes == 2);
  TEST_CHECK(saw_low);

  /* The magnet window is only hall_magnet_width_deg wide, so the sensor is
   * high (magnet absent) across most of the turn. */
  bool mostly_high = true;
  for (int step = 500; step <= 1500; step++) {
    sfemu_drum_follow(&drum, TWO_PI * (double)step / 2000.0);
    if (sfemu_drum_hall_low(&drum) && step != 500) {
      mostly_high = false;
    }
  }
  TEST_CHECK(mostly_high);
  (void)per_flap;
}

static void test_flap_follows_true_angle(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  /* Advancing one flap width steps the shown flap by exactly one: the
     hall edge sits 2 degrees before flap zero's center, so the flap shown
     at drum angle (n * per_flap) is n for these first flaps after zero. */
  const double per_flap = DEG(360.0 / (double)params.flaps);
  double angle = 0.0;
  sfemu_drum_follow(&drum, angle);
  for (int flaps = 1; flaps <= 3; flaps++) {
    angle += per_flap;
    sfemu_drum_follow(&drum, angle);
    const int32_t shown = sfemu_drum_flap_index(&drum);
    const int32_t expected = flaps % params.flaps;
    TEST_CHECK(shown == expected);
  }
}

static void test_backlash_hides_reversal_from_the_drum(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  const double lash = DEG(params.backlash_deg);
  sfemu_drum_follow(&drum, 0.0);
  sfemu_drum_follow(&drum, DEG(30.0));
  const bool hall_out = sfemu_drum_hall_low(&drum);
  const int32_t flap_before = sfemu_drum_flap_index(&drum);
  const int32_t count_at_turnaround = sfemu_drum_encoder_count(&drum);

  /* Reverse by less than the lash: the encoder sees it, the drum does not
     move at all - the firmware-visible hall and flap stay put while the
     count rewinds, which is the hidden mechanics working as designed. */
  sfemu_drum_follow(&drum, DEG(30.0) - lash * 0.5);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) < count_at_turnaround);
  TEST_CHECK(sfemu_drum_hall_low(&drum) == hall_out);
  TEST_CHECK(sfemu_drum_flap_index(&drum) == flap_before);

  /* Reversing well past the lash drags the drum back: flap 4's window at
     30 degrees gives way to the flap at 5 degrees. */
  sfemu_drum_follow(&drum, DEG(5.0));
  TEST_CHECK(sfemu_drum_encoder_count(&drum) < count_at_turnaround);
  TEST_CHECK(sfemu_drum_flap_index(&drum) != flap_before);
}

static void test_slip_scales_drum_rotation(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  params.slip_ratio = 0.5;
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  int changes = 0;
  bool previous = sfemu_drum_hall_low(&drum);
  for (int step = 1; step <= 2000; step++) {
    sfemu_drum_follow(&drum, TWO_PI * (double)step / 1000.0);
    bool level = sfemu_drum_hall_low(&drum);
    if (level != previous) {
      changes++;
      previous = level;
    }
  }
  /* The drum turns at half the shaft rate, so it takes two shaft turns per
   * drum revolution: two hall edges over the two turns. */
  TEST_CHECK(changes == 2);
  /* The encoder, on the shaft, still counts every turn of the shaft. */
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == 2 * params.counts_per_revolution);
}

static void test_counter16_wraps(void) {
  sfemu_drum_params params;
  sfemu_drum_params_default(&params);
  sfemu_drum drum;
  sfemu_drum_init(&drum, &params);

  const double target = 70000.0 * TWO_PI / (double)params.counts_per_revolution;
  sfemu_drum_follow(&drum, target);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == 70000);
  TEST_CHECK(sfemu_drum_encoder_count16(&drum) == 70000 - 65536);

  sfemu_drum_init(&drum, &params);
  sfemu_drum_follow(&drum, -1000.0 * TWO_PI / (double)params.counts_per_revolution);
  TEST_CHECK(sfemu_drum_encoder_count(&drum) == -1000);
  TEST_CHECK(sfemu_drum_encoder_count16(&drum) == (uint16_t)(65536u - 1000u));
}

TEST_LIST = {{"one revolution of counts", test_one_revolution_of_counts},
             {"quadrature gray states", test_quadrature_gray_states},
             {"hall low with magnet, two edges", test_hall_low_with_magnet_and_two_edges_per_turn},
             {"flap follows true angle", test_flap_follows_true_angle},
             {"backlash hides reversal from the drum", test_backlash_hides_reversal_from_the_drum},
             {"slip scales drum rotation", test_slip_scales_drum_rotation},
             {"counter16 wraps", test_counter16_wraps},
             {NULL, NULL}};
