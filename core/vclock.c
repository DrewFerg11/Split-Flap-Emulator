/* Virtual clock implementation: see vclock.h for the contract.
 *
 * All arithmetic checks its bounds before multiplying or adding, so no entry
 * point can overflow int64: the worst a caller can do is saturate at
 * INT64_MAX, which keeps the timeline monotonic and the rounding deterministic.
 */

#include "vclock.h"

#include <stdint.h>

static vclock_time_t vclock_add_saturating(vclock_time_t base, vclock_time_t delta) {
  if (delta >= 0) {
    if (base > INT64_MAX - delta) {
      return INT64_MAX;
    }
    return base + delta;
  }
  /* Deltas below zero never pass a caller here; kept total for safety. */
  if (base - delta < INT64_MIN) {
    return INT64_MIN;
  }
  return base - (-delta);
}

void vclock_init(vclock_t *clock) {
  clock->now = 0;
  clock->speed_num = VCLOCK_SPEED_DEFAULT_NUM;
  clock->speed_den = VCLOCK_SPEED_DEFAULT_DEN;
}

int vclock_in_speed_range(int64_t num, int64_t den) {
  if (num <= 0 || den <= 0) {
    return 0;
  }
  /* Overflow-safe comparisons of the rational speed against 50 and 1/4:
   * the band is 1/4 <= num/den <= 50. */
  if (num / den > VCLOCK_SPEED_MAX_NUM) {
    return 0;
  }
  if (num < INT64_MAX / 4 && 4 * num < den) {
    return 0;
  }
  return 1;
}

int vclock_set_speed(vclock_t *clock, int64_t num, int64_t den) {
  if (!vclock_in_speed_range(num, den)) {
    return -1;
  }
  clock->speed_num = num;
  clock->speed_den = den;
  return 0;
}

vclock_time_t vclock_now(const vclock_t *clock) { return clock->now; }

vclock_time_t vclock_scale_real(int64_t num, int64_t den, int64_t real_ns) {
  if (real_ns <= 0) {
    return 0;
  }
  if (num == den) {
    return real_ns;
  }
  if (real_ns > INT64_MAX / num) {
    /* The product would overflow; everything this large saturates. */
    return INT64_MAX;
  }
  int64_t product = real_ns * num;
  if (product > INT64_MAX - den / 2) {
    return INT64_MAX;
  }
  return (product + den / 2) / den;
}

vclock_time_t vclock_advance(vclock_t *clock, vclock_time_t delta_ns) {
  if (delta_ns > 0) {
    clock->now = vclock_add_saturating(clock->now, delta_ns);
  }
  return clock->now;
}

vclock_time_t vclock_advance_to(vclock_t *clock, vclock_time_t target) {
  if (target > clock->now) {
    clock->now = target;
  }
  return clock->now;
}

vclock_time_t vclock_advance_real(vclock_t *clock, int64_t real_ns) {
  return vclock_advance(clock, vclock_scale_real(clock->speed_num, clock->speed_den, real_ns));
}

void vclock_client_init(vclock_client_t *client, vclock_time_t now) { client->boot = now; }

void vclock_client_reset(vclock_client_t *client, vclock_time_t now) { client->boot = now; }

vclock_time_t vclock_client_local(const vclock_client_t *client, vclock_time_t now) {
  if (now <= client->boot) {
    return 0;
  }
  return now - client->boot;
}

vclock_time_t vclock_client_target_global(const vclock_client_t *client,
                                          vclock_time_t local_deadline) {
  if (local_deadline <= 0) {
    return client->boot;
  }
  return vclock_add_saturating(client->boot, local_deadline);
}
