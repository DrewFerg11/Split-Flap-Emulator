/* DC motor and H-bridge implementation: see motor.h for the model. */

#include "motor.h"

#include <math.h>
#include <string.h>

void sfemu_motor_params_default(sfemu_motor_params *params) {
  params->supply_volts = 12.0;
  params->winding_ohms = 6.0;
  params->back_emf_vs_rad = 0.011;
  params->rotor_inertia_kgm2 = 2.0e-6;
  params->drum_inertia_kgm2 = 5.0e-5;
  /* Break-away between the 5.5 mNm that a quarter duty can apply and the
   * 11 mNm of a half duty: 8 mNm sits in the middle of the bench window. */
  params->static_friction_nm = 0.008;
  params->kinetic_friction_nm = 0.006;
  params->viscous_nm_s_rad = 2.0e-6;
}

static double friction_torque(const sfemu_motor *motor, double speed) {
  const sfemu_motor_params *p = &motor->params;
  if (speed > 0.0) {
    return -(p->kinetic_friction_nm + p->viscous_nm_s_rad * speed);
  }
  if (speed < 0.0) {
    return p->kinetic_friction_nm - p->viscous_nm_s_rad * speed;
  }
  return 0.0;
}

void sfemu_motor_init(sfemu_motor *motor, const sfemu_motor_params *params) {
  memset(motor, 0, sizeof(*motor));
  motor->params = *params;
  motor->mode = SFEMU_MOTOR_COAST;
  motor->drive_duty = 0.0;
}

void sfemu_motor_set_drive(sfemu_motor *motor, double duty) {
  motor->mode = SFEMU_MOTOR_DRIVE;
  if (duty < 0.0) {
    duty = 0.0;
  }
  if (duty > 1.0) {
    duty = 1.0;
  }
  motor->drive_duty = duty;
}

void sfemu_motor_brake(sfemu_motor *motor) { motor->mode = SFEMU_MOTOR_BRAKE; }

void sfemu_motor_coast(sfemu_motor *motor) { motor->mode = SFEMU_MOTOR_COAST; }

double sfemu_motor_terminal_volts(const sfemu_motor *motor) {
  if (motor->mode == SFEMU_MOTOR_DRIVE) {
    return motor->drive_duty * motor->params.supply_volts;
  }
  return 0.0;
}

void sfemu_motor_step(sfemu_motor *motor, vclock_time_t dt_ns) {
  const sfemu_motor_params *p = &motor->params;
  const double dt = (double)dt_ns * 1e-9;
  if (dt <= 0.0) {
    return;
  }

  const double terminal = sfemu_motor_terminal_volts(motor);

  /* Quasi-static current and electromagnetic torque. Coast disconnects the
   * winding, so no current flows no matter what the back-EMF is. */
  if (motor->mode == SFEMU_MOTOR_COAST) {
    motor->current_amps = 0.0;
  } else {
    motor->current_amps = (terminal - p->back_emf_vs_rad * motor->speed_rad_s) / p->winding_ohms;
  }
  const double drive_torque = p->back_emf_vs_rad * motor->current_amps;

  /* Static friction holds the shaft at rest while the driving torque cannot
   * break away; the holding torque cancels the drive exactly. */
  double friction;
  if (motor->speed_rad_s == 0.0) {
    if (fabs(drive_torque) <= p->static_friction_nm) {
      friction = -drive_torque;
    } else {
      friction = drive_torque > 0.0 ? -p->static_friction_nm : p->static_friction_nm;
    }
  } else {
    friction = friction_torque(motor, motor->speed_rad_s);
  }

  const double total_inertia = p->rotor_inertia_kgm2 + p->drum_inertia_kgm2;
  const double angular_acceleration = (drive_torque + friction) / total_inertia;
  const double old_speed = motor->speed_rad_s;
  double new_speed = old_speed + angular_acceleration * dt;

  /* A braking torque that would cross zero leaves the shaft at rest unless
   * the drive torque points the new way with more than break-away torque. */
  if (old_speed > 0.0 && new_speed <= 0.0) {
    const double drive_now = motor->mode == SFEMU_MOTOR_COAST ? 0.0 : drive_torque;
    if (drive_now >= 0.0 && fabs(drive_now) <= p->static_friction_nm) {
      new_speed = 0.0;
    }
  } else if (old_speed < 0.0 && new_speed >= 0.0) {
    const double drive_now = motor->mode == SFEMU_MOTOR_COAST ? 0.0 : drive_torque;
    if (drive_now <= 0.0 && fabs(drive_now) <= p->static_friction_nm) {
      new_speed = 0.0;
    }
  }

  /* Trapezoidal angle integration over the step. */
  motor->angle_rad += 0.5 * (old_speed + new_speed) * dt;
  motor->speed_rad_s = new_speed;
}

double sfemu_motor_speed_rad_s(const sfemu_motor *motor) { return motor->speed_rad_s; }

double sfemu_motor_current_amps(const sfemu_motor *motor) { return motor->current_amps; }

double sfemu_motor_angle_rad(const sfemu_motor *motor) { return motor->angle_rad; }
