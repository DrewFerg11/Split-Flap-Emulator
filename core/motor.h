/* DC gear motor with an H-bridge in slow-decay PWM (plan P3.1).
 *
 * The model uses the average-voltage approximation the 20 kHz PWM admits:
 * a drive at duty d applies an average terminal voltage of d times the
 * supply for the whole PWM period, and brake means the winding is shorted
 * (zero average terminal voltage), so back-EMF drives a braking current.
 * Coast disconnects the winding: current is zero and only friction slows
 * the rotor, which coasts farther than a brake.
 *
 * Current is quasi-static (no winding inductance in the model): at rest or
 * turning slowly, the current is the terminal voltage minus back-EMF, over
 * the winding resistance. Torque is back-EMF constant times current.
 *
 * Static friction makes the start-up threshold emerge: below the break-away
 * torque the motor stays at rest, which reproduces the bench behaviour
 * (about a quarter duty did not start from rest, half duty did). Kinetic
 * friction acts while turning. A braking speed that crosses zero clamps to
 * rest - a small drive below break-away leaves it there; a strong one
 * continues in the new direction on the next step.
 *
 * Everything is deterministic: fixed inputs, one step function, no hidden
 * state beyond speed and angle.
 */

#ifndef SFEMU_MOTOR_H
#define SFEMU_MOTOR_H

#include <stdbool.h>

#include "vclock.h"

/** Drive mode for the H-bridge. */
typedef enum sfemu_motor_mode {
  SFEMU_MOTOR_COAST = 0, /* winding disconnected */
  SFEMU_MOTOR_DRIVE = 1, /* slow-decay PWM at the set duty */
  SFEMU_MOTOR_BRAKE = 2, /* winding shorted */
} sfemu_motor_mode;

typedef struct sfemu_motor_params {
  /* Supply rail, in volts. */
  double supply_volts;
  /* Winding resistance, in ohms. */
  double winding_ohms;
  /* Back-EMF constant, in V*s per radian (equal to the torque constant). */
  double back_emf_vs_rad;
  /* Rotor and drum inertia, in kg*m^2 (summed by the integrator). */
  double rotor_inertia_kgm2;
  double drum_inertia_kgm2;
  /* Break-away (static) and running (kinetic) friction torque, in N*m. */
  double static_friction_nm;
  double kinetic_friction_nm;
  /* Viscous friction, in N*m*s/rad. */
  double viscous_nm_s_rad;
} sfemu_motor_params;

typedef struct sfemu_motor {
  sfemu_motor_mode mode;
  double drive_duty;
  /* Immutable parameters (a copy of what init was given). */
  sfemu_motor_params params;
  /* State: shaft angle and angular speed, in radians and rad/s. */
  double angle_rad;
  double speed_rad_s;
  /* Last computed current, in amps (zero while coasting). */
  double current_amps;
} sfemu_motor;

/* The bench defaults: 12 V rail, and a break-away friction tuned so that a
 * quarter duty does not start from rest while half duty does. */
void sfemu_motor_params_default(sfemu_motor_params *params);

void sfemu_motor_init(sfemu_motor *motor, const sfemu_motor_params *params);

/* Set slow-decay PWM drive with a duty in [0, 1] (values clamp). */
void sfemu_motor_set_drive(sfemu_motor *motor, double duty);

/* Short the winding (dynamic brake). */
void sfemu_motor_brake(sfemu_motor *motor);

/* Disconnect the winding (coast). */
void sfemu_motor_coast(sfemu_motor *motor);

/* Advance one fixed step of dt_ns of virtual time. */
void sfemu_motor_step(sfemu_motor *motor, vclock_time_t dt_ns);

double sfemu_motor_speed_rad_s(const sfemu_motor *motor);
double sfemu_motor_current_amps(const sfemu_motor *motor);
double sfemu_motor_angle_rad(const sfemu_motor *motor);

/* The terminal voltage the average-voltage model applies right now:
 * duty times supply when driving, zero when braking or coasting. */
double sfemu_motor_terminal_volts(const sfemu_motor *motor);

#endif /* SFEMU_MOTOR_H */
