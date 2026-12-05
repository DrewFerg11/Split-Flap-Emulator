/* Motor-current sense: what the firmware's ADC input sees (plan P3.3).
 *
 * The driver measures motor current with a 0.33 ohm shunt into a 12-bit ADC
 * with a 3.3 V full scale, and the sense window only spans the PWM on-time,
 * so the reading is about the calibrated current times the drive duty.
 *
 * The calibrated numbers come from the bench (defaults below; per-module
 * sizes select their table row in P3.4):
 *
 *     unramped start: about 0.44 A    (the firmware ramps normally; the
 *                                      unramped inrush appears only when a
 *                                      start skips the ramp)
 *     ramped move peak: about 45 mA
 *     full-duty move: about 89 mA (33 mm) or 130 mA (200 mm)
 *     stall: about 1.0 A              (the driver's current limit)
 *
 * The model reports the table current for the phase the motor is in, times
 * the duty, as raw ADC counts: coast and brake read zero (the current
 * recirculates inside the driver), turning reads the move table entry for
 * the duty, a shaft held at rest under drive reads the stall entry after the
 * stall timeout, and a fresh start reads the start entry for the
 * configurable inrush window. Stall and jam are reported separately so the
 * firmware's stall and overcurrent logic can feed off them: stall is a
 * shaft held at rest under drive, jam is a stall after movement.
 */

#ifndef SFEMU_CURRENT_SENSE_H
#define SFEMU_CURRENT_SENSE_H

#include <stdint.h>

#include "motor.h"
#include "vclock.h"

typedef struct sfemu_current_params {
  /* Sense hardware. */
  double shunt_ohms;       /* 0.33 */
  int32_t adc_bits;        /* 12 */
  double adc_full_scale_v; /* 3.3 */
  /* Bench table, in amps. */
  double unramped_start_amps;
  double ramped_move_peak_amps;
  double full_duty_move_amps;
  double stall_amps;
  /* How long a held shaft sits under drive before the stall is reported,
     in nanoseconds; the start inrush holds for the same window when a
     start skips its ramp. */
  vclock_time_t stall_timeout_ns;
  vclock_time_t start_inrush_ns;
} sfemu_current_params;

typedef struct sfemu_current_sense {
  sfemu_current_params params;
  /* Raw ADC reading of the last update. */
  uint16_t raw_counts;
  /* Timing state for stall, jam and the start window. */
  vclock_time_t held_ns;
  vclock_time_t fresh_start_ns;
  bool was_moving;
  bool stalled;
  bool jammed;
} sfemu_current_sense;

void sfemu_current_params_default(sfemu_current_params *params);
void sfemu_current_init(sfemu_current_sense *sense, const sfemu_current_params *params);

/* One sense update over dt_ns of virtual time, reading the motor. The ramped
   flag tells the sense whether the firmware's commanded start ramps (a move
   that began from rest on this update). Returns the raw ADC count. */
uint16_t sfemu_current_sense_update(sfemu_current_sense *sense, const sfemu_motor *motor,
                                    bool ramped_start, vclock_time_t dt_ns);

uint16_t sfemu_current_sense_raw(const sfemu_current_sense *sense);
bool sfemu_current_sense_is_stalled(const sfemu_current_sense *sense);
bool sfemu_current_sense_is_jammed(const sfemu_current_sense *sense);

#endif /* SFEMU_CURRENT_SENSE_H */
