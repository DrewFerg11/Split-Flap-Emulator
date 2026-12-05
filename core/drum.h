/* Drum mechanics as the firmware sees them (plan P3.2).
 *
 * The firmware reads three things: a quadrature encoder count, a hall level,
 * and what the display window shows. Everything else - the true drum angle,
 * the backlash the gear train absorbs, the slip between motor and drum -
 * stays here, hidden behind those three reads.
 *
 * The encoder sits on the motor shaft, so its count tracks the shaft exactly
 * through quadrature with both edges counted (four counts per A/B state
 * change): counts_per_revolution of shaft rotation, signed by the configured
 * direction. The hall sensor and the flaps sit on the drum, coupled through
 * the gear train, so they follow the drum angle - the shaft angle minus the
 * backlash still to transfer, times the slip ratio. A re-exec or power cycle
 * does not touch any of this: physical state stays with the model.
 *
 * The hall reads LOW while its magnet is in front of it. The magnet passes
 * once per drum revolution, so the firmware sees two hall edges per
 * revolution, with the falling edge sitting hall_offset degrees before flap
 * zero's center.
 */

#ifndef SFEMU_DRUM_H
#define SFEMU_DRUM_H

#include <stdbool.h>
#include <stdint.h>

#include "motor.h"

typedef struct sfemu_drum_params {
  /* Encoder counts (both quadrature edges) per drum revolution. */
  int32_t counts_per_revolution;
  /* Flaps mounted on the drum. */
  int32_t flaps;
  /* Degrees of drum rotation from the magnet's falling (approaching) edge
   * to flap zero's center. */
  double hall_edge_to_flap0_deg;
  /* Width of the magnet window, in degrees of drum rotation. */
  double hall_magnet_width_deg;
  /* Gear-train backlash, in degrees of shaft rotation the drum ignores. */
  double backlash_deg;
  /* Drum rotation per shaft rotation (1.0 = nothing slips). */
  double slip_ratio;
  /* +1: counts increase in the normal running direction; -1: swapped
   * encoder wires. */
  int direction;
} sfemu_drum_params;

typedef struct sfemu_drum {
  sfemu_drum_params params;
  /* True mechanics, never exposed to the firmware. */
  double shaft_angle_rad; /* motor shaft, cumulative */
  double lash_center_rad; /* shaft angle drum contact started from */
  double drum_angle_rad;  /* drum angle after backlash and slip */
  /* Firmware-visible state. */
  int32_t encoder_count;
  bool hall_low; /* magnet currently in front of the sensor */
} sfemu_drum;

void sfemu_drum_params_default(sfemu_drum_params *params);
void sfemu_drum_init(sfemu_drum *drum, const sfemu_drum_params *params);

/* Follow the motor shaft to a new cumulative angle, updating every
 * firmware-visible state deterministically. */
void sfemu_drum_follow(sfemu_drum *drum, double shaft_angle_rad);

/* Cumulative encoder count, direction-signed. */
int32_t sfemu_drum_encoder_count(const sfemu_drum *drum);

/* The same count truncated to 16 bits, as the PY32 port's counter wraps. */
uint16_t sfemu_drum_encoder_count16(const sfemu_drum *drum);

/* Hall output: true when the sensor reads LOW (magnet present). */
bool sfemu_drum_hall_low(const sfemu_drum *drum);

/* The flap currently in the display window, 0 to flaps-1. */
int32_t sfemu_drum_flap_index(const sfemu_drum *drum);

/* The four quadrature states the encoder passes through per count quarter;
 * 0..3 in gray order (A/B bit pair). Derived, not stored. */
int sfemu_drum_quadrature_state(const sfemu_drum *drum);

#endif /* SFEMU_DRUM_H */
