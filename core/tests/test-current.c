/* Current-sense tests: the bench table read back through the ADC, stall and
 * jam conditions (plan P3.3). */

#include "acutest.h"
#include "current.h"
#include "vclock.h"

#include <math.h>

/* Millisecond steps, matching the sense's stall cadence. */
#define MS_NS 1000000LL
/* A 33 mm row at full drive: 89 mA through the shunt at duty 1. */
#define FULL_33_COUNTS 36
/* 200 mm row: 130 mA. */
#define FULL_200_COUNTS 53
/* Unramped inrush 0.44 A. */
#define INRUSH_COUNTS 180
/* Ramped peak 45 mA. */
#define RAMPED_COUNTS 18
/* Driver stall limit 1.0 A. */
#define STALL_COUNTS 409

static void test_table_at_full_duty(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  /* A 33 mm move at full duty reads its table entry. */
  sfemu_motor_set_drive(&motor, 1.0);
  uint16_t raw = 0;
  for (long i = 0; i < 400; i++) {
    sfemu_motor_step(&motor, MS_NS);
    raw = sfemu_current_sense_update(&sense, &motor, true, MS_NS);
  }
  TEST_CHECK(labs((long)raw - FULL_33_COUNTS) < 5);

  /* A 200 mm row: the parameters carry the size's table entry. */
  sfemu_current_params big;
  sfemu_current_params_default(&big);
  big.full_duty_move_amps = 0.130;
  sfemu_current_sense big_sense;
  sfemu_current_init(&big_sense, &big);
  sfemu_motor_init(&motor, &motor_params);
  sfemu_motor_set_drive(&motor, 1.0);
  for (long i = 0; i < 400; i++) {
    sfemu_motor_step(&motor, MS_NS);
    raw = sfemu_current_sense_update(&big_sense, &motor, true, MS_NS);
  }
  TEST_CHECK(labs((long)raw - FULL_200_COUNTS) < 5);
}

static void test_partial_duty_scales_the_reading(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  sfemu_motor_set_drive(&motor, 0.5);
  uint16_t raw = 0;
  for (long i = 0; i < 400; i++) {
    sfemu_motor_step(&motor, MS_NS);
    raw = sfemu_current_sense_update(&sense, &motor, true, MS_NS);
  }
  /* Half the duty halves the reading: about 45 mA of window current at
     a 0.5 duty. */
  TEST_CHECK(labs((long)raw - RAMPED_COUNTS) < 40);
}

static void test_unramped_start_reads_the_inrush(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  sfemu_motor_set_drive(&motor, 1.0);
  sfemu_motor_step(&motor, MS_NS);
  const uint16_t first = sfemu_current_sense_update(&sense, &motor, false, MS_NS);
  TEST_CHECK(labs((long)first - INRUSH_COUNTS) < 20);

  /* After the inrush window the reading settles on the move table. */
  for (long i = 0; i < 120; i++) {
    sfemu_motor_step(&motor, MS_NS);
    sfemu_current_sense_update(&sense, &motor, false, MS_NS);
  }
  TEST_CHECK(labs((long)sfemu_current_sense_raw(&sense) - FULL_33_COUNTS) < 5);
}

static void test_ramped_start_reads_the_peak(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  sfemu_motor_set_drive(&motor, 1.0);
  sfemu_motor_step(&motor, MS_NS);
  const uint16_t first = sfemu_current_sense_update(&sense, &motor, true, MS_NS);
  TEST_CHECK(labs((long)first - RAMPED_COUNTS) < 5);
}

static void test_stall_reports_the_driver_limit(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  /* A quarter duty cannot break the stiction away, so the shaft stays at
     rest under drive; the sense reads the driver's stall limit times the
     duty and the stall condition arrives after the timeout. */
  sfemu_motor_set_drive(&motor, 0.25);
  uint16_t raw = 0;
  bool stalled = false;
  for (long i = 0; i < 150; i++) {
    sfemu_motor_step(&motor, MS_NS);
    raw = sfemu_current_sense_update(&sense, &motor, true, MS_NS);
    stalled = sfemu_current_sense_is_stalled(&sense) || stalled;
  }
  TEST_CHECK(labs((long)raw - STALL_COUNTS / 4) < 20);
  TEST_CHECK(stalled);
}

static void test_jam_is_a_stall_after_motion(void) {
  sfemu_current_params params;
  sfemu_current_params_default(&params);
  sfemu_motor_params motor_params;
  sfemu_motor_params_default(&motor_params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &motor_params);
  sfemu_current_sense sense;
  sfemu_current_init(&sense, &params);

  bool jammed = false;
  /* Move first, then drive at a duty that cannot keep the shaft turning
     against its own friction: the shaft stops under drive, which the
     firmware reads as a jam after motion. */
  sfemu_motor_set_drive(&motor, 1.0);
  for (long i = 0; i < 300; i++) {
    sfemu_motor_step(&motor, MS_NS);
    sfemu_current_sense_update(&sense, &motor, true, MS_NS);
  }
  TEST_CHECK(sfemu_motor_speed_rad_s(&motor) > 0.0);
  sfemu_motor_set_drive(&motor, 0.02);
  /* The coast-down to a stop runs for about the mechanical time constant
     (2.6 s at these parameters), then the stall clock and the jam latch. */
  for (long i = 0; i < 4000; i++) {
    sfemu_motor_step(&motor, MS_NS);
    sfemu_current_sense_update(&sense, &motor, true, MS_NS);
    jammed = sfemu_current_sense_is_jammed(&sense) || jammed;
  }
  TEST_CHECK(jammed);
}

TEST_LIST = {{"move table at full duty", test_table_at_full_duty},
             {"partial duty scales the reading", test_partial_duty_scales_the_reading},
             {"unramped start reads the inrush", test_unramped_start_reads_the_inrush},
             {"ramped start reads the peak", test_ramped_start_reads_the_peak},
             {"stall reports the driver limit", test_stall_reports_the_driver_limit},
             {"jam is a stall after motion", test_jam_is_a_stall_after_motion},
             {NULL, NULL}};
