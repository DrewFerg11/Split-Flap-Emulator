/* Motor model tests: analytic speed and current, the start-up threshold from
 * static friction, brake versus coast overshoot (plan P3.1). */

#include "acutest.h"
#include "motor.h"
#include "vclock.h"

#include <math.h>

/* One millisecond of virtual time per step; the mechanical time constant
 * (J*R/ke^2 ~ 2.6 s with zero friction) dwarfs it, so the integration error
 * stays below a percent at any step the tests use. */
#define DT_NS 1000000LL

static void step_for(sfemu_motor *motor, long steps) {
  for (long i = 0; i < steps; i++) {
    sfemu_motor_step(motor, DT_NS);
  }
}

/* A frictionless parameter set for the analytic closed forms. */
static void frictionless_params(sfemu_motor_params *params) {
  sfemu_motor_params_default(params);
  params->static_friction_nm = 0.0;
  params->kinetic_friction_nm = 0.0;
  params->viscous_nm_s_rad = 0.0;
}

static void test_stall_current_and_rest_with_stiction(void) {
  sfemu_motor_params params;
  sfemu_motor_params_default(&params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &params);

  sfemu_motor_set_drive(&motor, 0.25);
  sfemu_motor_step(&motor, DT_NS);
  /* Locked-rotor current is terminal voltage over winding resistance. */
  TEST_CHECK(fabs(sfemu_motor_current_amps(&motor) - (0.25 * 12.0 / 6.0)) < 0.01);
  /* Break-away torque at a quarter duty is 5.5 mNm: below 8 mNm. */
  step_for(&motor, 2000);
  TEST_CHECK(sfemu_motor_speed_rad_s(&motor) == 0.0);
  TEST_CHECK(sfemu_motor_angle_rad(&motor) == 0.0);
}

static void test_half_duty_starts_from_rest(void) {
  sfemu_motor_params params;
  sfemu_motor_params_default(&params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &params);

  sfemu_motor_set_drive(&motor, 0.5);
  step_for(&motor, 500);
  TEST_CHECK(sfemu_motor_speed_rad_s(&motor) > 0.0);
}

static void test_no_load_speed_matches_analytic(void) {
  sfemu_motor_params params;
  frictionless_params(&params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &params);

  sfemu_motor_set_drive(&motor, 1.0);
  /* Mechanical time constant J*R/ke^2 with zero friction; speed climbs as
   * omega_inf * (1 - exp(-t/tau)). */
  const double tau = (params.rotor_inertia_kgm2 + params.drum_inertia_kgm2) * params.winding_ohms /
                     (params.back_emf_vs_rad * params.back_emf_vs_rad);
  const double seconds = 0.5;
  const double expected =
      params.supply_volts / params.back_emf_vs_rad * (1.0 - exp(-seconds / tau));
  step_for(&motor, (long)(seconds / (DT_NS * 1e-9)));
  TEST_CHECK(fabs(sfemu_motor_speed_rad_s(&motor) - expected) < 0.01 * expected);
}

static void test_duty_maps_to_terminal_voltage(void) {
  sfemu_motor_params params;
  frictionless_params(&params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &params);

  sfemu_motor_set_drive(&motor, 0.1);
  TEST_CHECK(fabs(sfemu_motor_terminal_volts(&motor) - 1.2) < 1e-9);
  /* At steady state the back-EMF equals the terminal voltage, so the speed
   * is duty times the no-load speed; a 0.1 duty run against a 1.0 run
   * agrees with that ratio. */
  step_for(&motor, 400000);
  const double slow = sfemu_motor_speed_rad_s(&motor);
  TEST_CHECK(fabs(sfemu_motor_current_amps(&motor)) < 0.02);

  sfemu_motor_init(&motor, &params);
  sfemu_motor_set_drive(&motor, 1.0);
  step_for(&motor, 400000);
  const double fast = sfemu_motor_speed_rad_s(&motor);
  TEST_CHECK(fabs(slow / fast - 0.1) < 0.02);
}

static void test_brake_shorts_and_decays_analytically(void) {
  sfemu_motor_params params;
  frictionless_params(&params);
  sfemu_motor motor;
  sfemu_motor_init(&motor, &params);

  sfemu_motor_set_drive(&motor, 1.0);
  step_for(&motor, 400000);
  const double spun_up = sfemu_motor_speed_rad_s(&motor);

  sfemu_motor_brake(&motor);
  sfemu_motor_step(&motor, DT_NS);
  /* A shorted winding sees terminal voltage zero, so the current is
   * -ke*omega/R and the torque brakes with the same time constant. */
  const double expected_current = -params.back_emf_vs_rad * spun_up / params.winding_ohms;
  TEST_CHECK(fabs(sfemu_motor_current_amps(&motor) - expected_current) <
             0.01 * fabs(expected_current));

  const double tau = (params.rotor_inertia_kgm2 + params.drum_inertia_kgm2) * params.winding_ohms /
                     (params.back_emf_vs_rad * params.back_emf_vs_rad);
  const double after = 0.25;
  const long steps = (long)(after / (DT_NS * 1e-9));
  /* Run up first, then brake for 'after' seconds. */
  sfemu_motor_init(&motor, &params);
  sfemu_motor_set_drive(&motor, 1.0);
  step_for(&motor, 400000);
  sfemu_motor_brake(&motor);
  step_for(&motor, steps);
  const double expected = spun_up * exp(-after / tau);
  TEST_CHECK(fabs(sfemu_motor_speed_rad_s(&motor) - expected) < 0.02 * fabs(expected));
}

static void test_coast_overshoots_brake(void) {
  sfemu_motor_params params;
  frictionless_params(&params);
  sfemu_motor motor;

  sfemu_motor_init(&motor, &params);
  sfemu_motor_set_drive(&motor, 1.0);
  step_for(&motor, 400000);
  const double spun_up = sfemu_motor_speed_rad_s(&motor);
  const double stopped_speed = spun_up * 0.01;

  /* From the same speed: brake until the dynamic braking has done its work
   * (speed under 1% of the spin-up), and coast the same number of steps
   * with the winding disconnected. The kept speed is the overshoot: the
   * coasting shaft never loses torque to the shorted winding, so it
   * travels several times farther. */
  sfemu_motor_brake(&motor);
  const double angle_at_brake = sfemu_motor_angle_rad(&motor);
  long steps = 0;
  while (steps < 40000 && sfemu_motor_speed_rad_s(&motor) > stopped_speed) {
    sfemu_motor_step(&motor, DT_NS);
    steps++;
  }
  TEST_CHECK(sfemu_motor_speed_rad_s(&motor) <= stopped_speed);
  const double braked_distance = sfemu_motor_angle_rad(&motor) - angle_at_brake;

  sfemu_motor_init(&motor, &params);
  sfemu_motor_set_drive(&motor, 1.0);
  step_for(&motor, 400000);
  const double angle_at_coast = sfemu_motor_angle_rad(&motor);
  sfemu_motor_coast(&motor);
  for (long i = 0; i < steps; i++) {
    sfemu_motor_step(&motor, DT_NS);
  }
  const double coasted_distance = sfemu_motor_angle_rad(&motor) - angle_at_coast;

  TEST_CHECK(steps > 1000);
  if (!TEST_CHECK(coasted_distance > 2.0 * braked_distance)) {
    TEST_MSG("steps=%ld braked_distance=%.6f coasted_distance=%.6f", steps, braked_distance,
             coasted_distance);
  }
}

TEST_LIST = {{"stall current and rest with stiction", test_stall_current_and_rest_with_stiction},
             {"half duty starts from rest", test_half_duty_starts_from_rest},
             {"no-load speed matches analytic", test_no_load_speed_matches_analytic},
             {"duty maps to terminal voltage", test_duty_maps_to_terminal_voltage},
             {"brake shorts and decays analytically", test_brake_shorts_and_decays_analytically},
             {"coast overshoots brake", test_coast_overshoots_brake},
             {NULL, NULL}};
