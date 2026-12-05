/* Virtual clock: the one timebase shared by firmware time, bus timing and the
 * model timeline (architecture decision record 0001, section 2).
 *
 * The clock is a pure arithmetic object: no operating-system time is read
 * inside this library, which is what keeps hosts, CI runs and scenario
 * replays deterministic. Its owner (the world hub in native mode, the QEMU
 * bridge in QEMU mode) feeds it either raw virtual time (as-fast-as-possible
 * and lockstep pacing) or host time to scale through the configured speed
 * (paced mode). A speed change affects deltas granted afterwards only.
 *
 * Times are signed 64-bit nanoseconds: about 292 years of range at ns
 * resolution, saturating instead of wrapping past INT64_MAX. Every entry
 * point is monotonic and every product saturates, so an over-eager grant can
 * never rewind or corrupt the timeline.
 *
 * A client (one module or controller process) tracks its own boot time: local
 * time restarts at a reset while guest time continues (ADR 0001, section 3).
 */

#ifndef SFEMU_VCLOCK_H
#define SFEMU_VCLOCK_H

#include <stdint.h>

/* Nanoseconds of virtual time. */
typedef int64_t vclock_time_t;

/* The supported speed band, inclusive at both ends: speed = num/den with
 * 1/4 <= speed <= 50. Values are stored reduced to this band on set. */
#define VCLOCK_SPEED_MIN_NUM 1
#define VCLOCK_SPEED_MIN_DEN 4
#define VCLOCK_SPEED_MAX_NUM 50
#define VCLOCK_SPEED_MAX_DEN 1

/* The speed a fresh clock runs at: unaccelerated. */
#define VCLOCK_SPEED_DEFAULT_NUM 1
#define VCLOCK_SPEED_DEFAULT_DEN 1

/* The shared virtual clock. */
typedef struct {
  /* Current global time; never decreases. */
  vclock_time_t now;
  /* Speed numerator and denominator, both positive, num/den in band. */
  int64_t speed_num;
  int64_t speed_den;
} vclock_t;

/* One client process's relation to the shared clock. */
typedef struct {
  /* Global time at which this client (re)booted. */
  vclock_time_t boot;
} vclock_client_t;

/* Start the clock at zero, at unaccelerated speed. */
void vclock_init(vclock_t *clock);

/* Set the speed to num/den. Returns 0 when accepted (num, den positive and
 * inside the band) and -1 leaving the state unchanged otherwise. */
int vclock_set_speed(vclock_t *clock, int64_t num, int64_t den);

/* Whether num/den is an acceptable speed for vclock_set_speed. */
int vclock_in_speed_range(int64_t num, int64_t den);

/* The current global time. */
vclock_time_t vclock_now(const vclock_t *clock);

/* Grant raw virtual time (as-fast-as-possible mode): a delta of nanoseconds
 * becomes virtual time one to one. Non-positive deltas leave the clock alone.
 * Returns the new now. */
vclock_time_t vclock_advance(vclock_t *clock, vclock_time_t delta_ns);

/* Lockstep "advance to T": grant time until the clock reaches target, a no-op
 * when it is already there. This is the operation the hub issues to every
 * client for an event deadline, and the model timeline keeps working after it
 * because every consumer holds its own offset into the same global line. */
vclock_time_t vclock_advance_to(vclock_t *clock, vclock_time_t target);

/* Paced mode: consume real_ns of host time, scaled by the current speed. The
 * rounding rule is exact and one-sided for determinism: scaled = (real * num
 * + den/2) / den, half-up, saturating. Non-positive real_ns is a no-op. */
vclock_time_t vclock_advance_real(vclock_t *clock, int64_t real_ns);

/* The scaled amount of virtual time real_ns of host time represents at
 * num/den, half-up and saturating; exposed for the hub's event scheduling. */
vclock_time_t vclock_scale_real(int64_t num, int64_t den, int64_t real_ns);

/* Start a client's local timeline: boot time is the global time now. */
void vclock_client_init(vclock_client_t *client, vclock_time_t now);

/* Reset a client: boot time restarts at now, while the shared clock and every
 * other timeline continue untouched. */
void vclock_client_reset(vclock_client_t *client, vclock_time_t now);

/* The client's local time at global time now: nanoseconds since boot, and
 * zero before the boot time (which cannot normally be reached). */
vclock_time_t vclock_client_local(const vclock_client_t *client, vclock_time_t now);

/* The global deadline whose client-local time is local_deadline. The hub
 * advances the clock to this value to answer a client's "advance to T"
 * message. Saturates. */
vclock_time_t vclock_client_target_global(const vclock_client_t *client,
                                          vclock_time_t local_deadline);

#endif /* SFEMU_VCLOCK_H */
