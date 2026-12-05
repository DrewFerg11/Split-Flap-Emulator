/* Current-sense implementation: see current.h for the calibration table. */

#include "current.h"

#include <string.h>

void sfemu_current_params_default(sfemu_current_params *params) {
  params->shunt_ohms = 0.33;
  params->adc_bits = 12;
  params->adc_full_scale_v = 3.3;
  params->unramped_start_amps = 0.44;
  params->ramped_move_peak_amps = 0.045;
  params->full_duty_move_amps = 0.089; /* 33 mm row; P3.4 rows vary */
  params->stall_amps = 1.0;
  params->stall_timeout_ns = 100000000LL; /* 100 ms */
  params->start_inrush_ns = 20000000LL;   /* 20 ms */
}

void sfemu_current_init(sfemu_current_sense *sense, const sfemu_current_params *params) {
  memset(sense, 0, sizeof(*sense));
  sense->params = *params;
}

/* The ADC count for a bench-table current at the drive duty: the sense
 * window only spans the PWM on-time, so the reading is current times duty
 * through the shunt, over the full-scale voltage. */
static uint16_t counts_for(const sfemu_current_sense *sense, double amps, double duty) {
  const sfemu_current_params *p = &sense->params;
  const double ceiling = (double)((1 << p->adc_bits) - 1);
  double raw = amps * duty * p->shunt_ohms / p->adc_full_scale_v * ceiling;
  if (raw < 0.0) {
    raw = 0.0;
  }
  if (raw > ceiling) {
    raw = ceiling;
  }
  return (uint16_t)(raw + 0.5);
}

uint16_t sfemu_current_sense_update(sfemu_current_sense *sense, const sfemu_motor *motor,
                                    bool ramped_start, vclock_time_t dt_ns) {
  const sfemu_current_params *p = &sense->params;
  const bool driven = motor->mode == SFEMU_MOTOR_DRIVE && motor->drive_duty > 0.0;

  if (!driven) {
    /* Coast or brake: the current recirculates inside the driver and the
     * sense window sees none of it. A released driver clears the clock, a
     * moving phase, and the stall state it had; a jam stays latched until
     * then, which is what the firmware's overcurrent logic watches between
     * reports. */
    sense->raw_counts = 0;
    sense->held_ns = 0;
    sense->fresh_start_ns = 0;
    sense->stalled = false;
    sense->was_moving = false;
    return sense->raw_counts;
  }

  if (motor->speed_rad_s != 0.0) {
    /* Turning: the move table at the commanded duty. A fresh start peaks at
     * its entry (ramped peak, or the unramped inrush) for the inrush
     * window, then settles on the move table. */
    sense->held_ns = 0;
    sense->stalled = false;
    if (sense->fresh_start_ns == 0 && !sense->was_moving) {
      sense->fresh_start_ns = p->start_inrush_ns;
      const double entry = ramped_start ? p->ramped_move_peak_amps : p->unramped_start_amps;
      sense->raw_counts = counts_for(sense, entry, motor->drive_duty);
    } else {
      if (sense->fresh_start_ns > 0) {
        sense->fresh_start_ns -= dt_ns;
      }
      sense->raw_counts = counts_for(sense, p->full_duty_move_amps, motor->drive_duty);
    }
    sense->was_moving = true;
    return sense->raw_counts;
  }

  /* Commanded to drive with the shaft held at rest: the current sits at the
   * driver's stall limit and the stall clock runs toward its timeout. */
  sense->fresh_start_ns = 0;
  sense->held_ns += dt_ns;
  sense->stalled = sense->held_ns >= p->stall_timeout_ns;
  if (sense->stalled && sense->was_moving) {
    sense->jammed = true;
  }
  sense->raw_counts = counts_for(sense, p->stall_amps, motor->drive_duty);
  return sense->raw_counts;
}

uint16_t sfemu_current_sense_raw(const sfemu_current_sense *sense) { return sense->raw_counts; }

bool sfemu_current_sense_is_stalled(const sfemu_current_sense *sense) { return sense->stalled; }

bool sfemu_current_sense_is_jammed(const sfemu_current_sense *sense) { return sense->jammed; }