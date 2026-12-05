/* Per-module seeded random streams (plan P2.3).
 *
 * One scenario seed fans out into independent streams: one per module and
 * per purpose (sensor noise, mechanics variation, fault injection later).
 * The split is a fixed integer mixing of (seed, module index, purpose), and
 * the generator is xorshift32 - both fully deterministic, so a scenario runs
 * identically everywhere and a fault replay can re-derive the exact pattern.
 */

#ifndef SFEMU_RNG_H
#define SFEMU_RNG_H

#include <stdint.h>

typedef struct sfemu_rng {
  uint32_t state;
} sfemu_rng;

/* Seed a stream for one module and purpose out of the scenario seed. Pure
 * and deterministic: equal inputs give equal stream seeds. */
uint32_t sfemu_rng_seed_for(uint32_t scenario_seed, uint32_t module_index, uint32_t purpose);

/* Start a stream from any 32-bit seed (zero is a valid state too). */
void sfemu_rng_init(sfemu_rng *rng, uint32_t seed);

/* Next raw 32-bit value in the stream. */
uint32_t sfemu_rng_next(sfemu_rng *rng);

/* Next value below bound, for bound > 0, without modulo skew: rejection
 * sampling on the raw stream. */
uint32_t sfemu_rng_below(sfemu_rng *rng, uint32_t bound);

/* Purpose tags the core uses now; more arrive with later phases. */
typedef enum {
  SFEMU_RNG_PURPOSE_MECHANICS_VARIATION = 1,
  SFEMU_RNG_PURPOSE_SENSOR_NOISE = 2,
  SFEMU_RNG_PURPOSE_FAULT_INJECTION = 3,
} sfemu_rng_purpose;

#endif /* SFEMU_RNG_H */
