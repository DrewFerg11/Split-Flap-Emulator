/* Drum mechanics implementation: see drum.h for the model. */

#include "drum.h"

#include <math.h>
#include <string.h>

#include "vclock.h"

/* SFEMU_DRUM_PI is not in strict C11; a local constant keeps the build clean. */
#define SFEMU_DRUM_PI 3.14159265358979323846
#define SFEMU_DRUM_TURNS_2PI 6.28318530717958647692
#define SFEMU_DRUM_DEG_2PI 360.0

void sfemu_drum_params_default(sfemu_drum_params *params) {
  params->counts_per_revolution = 10856;
  params->flaps = 52;
  /* The magnet's approaching edge lands 2 degrees of drum rotation before
   * flap zero's center: calibrating to the hall puts the flaps on their
   * nominal positions. */
  params->hall_edge_to_flap0_deg = -2.0;
  params->hall_magnet_width_deg = 3.0;
  params->backlash_deg = 0.5;
  params->slip_ratio = 1.0;
  params->direction = 1;
}

void sfemu_drum_init(sfemu_drum *drum, const sfemu_drum_params *params) {
  memset(drum, 0, sizeof(*drum));
  drum->params = *params;
}

/* Drum angle in degrees; wraps at 360 so magnet and flap position stay
 * periodic. */
static double drum_deg_mod(const sfemu_drum *drum) {
  double deg = drum->drum_angle_rad * 180.0 / SFEMU_DRUM_PI;
  deg = fmod(deg, SFEMU_DRUM_DEG_2PI);
  if (deg < 0.0) {
    deg += SFEMU_DRUM_DEG_2PI;
  }
  return deg;
}

static bool drum_hall(const sfemu_drum *drum) {
  double position = drum_deg_mod(drum) - drum->params.hall_edge_to_flap0_deg;
  position = fmod(position, SFEMU_DRUM_DEG_2PI);
  if (position < 0.0) {
    position += SFEMU_DRUM_DEG_2PI;
  }
  return position < drum->params.hall_magnet_width_deg;
}

void sfemu_drum_follow(sfemu_drum *drum, double shaft_angle_rad) {
  drum->shaft_angle_rad = shaft_angle_rad;

  /* The encoder rides the shaft: both quadrature edges per count quarter,
   * which is exactly counts_per_revolution counts per full revolution.
   * Cumulative, signed by the wiring direction; rounded half away from zero
   * so a full revolution lands on the exact count either way. */
  const double unrounded = (double)drum->params.direction * shaft_angle_rad *
                           (double)drum->params.counts_per_revolution / SFEMU_DRUM_TURNS_2PI;
  drum->encoder_count = (int32_t)(unrounded >= 0.0 ? unrounded + 0.5 : unrounded - 0.5);

  /* Backlash: the drum stays put while the shaft travels within the lash
   * window around the contact point, and resumes following once the shaft
   * has taken up the slack. Slip then scales the whole drum rotation. */
  const double slack = drum->params.backlash_deg * SFEMU_DRUM_PI / 180.0;
  double excess = shaft_angle_rad - drum->lash_center_rad;
  if (excess > slack) {
    drum->lash_center_rad = shaft_angle_rad - slack;
    excess = slack;
  } else if (excess < -slack) {
    drum->lash_center_rad = shaft_angle_rad + slack;
    excess = -slack;
  }
  const double contact_angle = drum->lash_center_rad + excess;
  drum->drum_angle_rad = contact_angle * drum->params.slip_ratio;
}

int32_t sfemu_drum_encoder_count(const sfemu_drum *drum) { return drum->encoder_count; }

uint16_t sfemu_drum_encoder_count16(const sfemu_drum *drum) {
  return (uint16_t)(uint32_t)drum->encoder_count;
}

bool sfemu_drum_hall_low(const sfemu_drum *drum) { return drum_hall(drum); }

int32_t sfemu_drum_flap_index(const sfemu_drum *drum) {
  double position = drum_deg_mod(drum) - drum->params.hall_edge_to_flap0_deg;
  position = fmod(position, SFEMU_DRUM_DEG_2PI);
  if (position < 0.0) {
    position += SFEMU_DRUM_DEG_2PI;
  }
  const double per_flap = SFEMU_DRUM_DEG_2PI / (double)drum->params.flaps;
  int32_t flap = (int32_t)floor(position / per_flap);
  if (flap < 0) {
    flap += drum->params.flaps;
  }
  return flap % drum->params.flaps;
}

int sfemu_drum_quadrature_state(const sfemu_drum *drum) {
  /* Per count quarter the gray code advances 00 -> 01 -> 11 -> 10. */
  const int32_t quarter = drum->encoder_count & 0x3;
  static const int gray_by_quarter[4] = {0, 1, 3, 2};
  return gray_by_quarter[quarter];
}
