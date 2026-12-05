/* Seeded random streams: see rng.h for the contract. */

#include "rng.h"

/* xorshift32 (Marsaglia): the period is 2^32-1 for nonzero states, so a zero
 * state must be remapped to keep the stream alive. */
static uint32_t xorshift32(uint32_t *state) {
  uint32_t x = *state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  *state = x;
  return x;
}

void sfemu_rng_init(sfemu_rng *rng, uint32_t seed) { rng->state = seed != 0 ? seed : 0xa5a5a5a5u; }

uint32_t sfemu_rng_next(sfemu_rng *rng) { return xorshift32(&rng->state); }

uint32_t sfemu_rng_seed_for(uint32_t scenario_seed, uint32_t module_index, uint32_t purpose) {
  /* Fixed bit mixing (golden-ratio and bit-multiply constants); no
   * floating point, so the split cannot vary by host. */
  uint32_t mixed = scenario_seed ^ (module_index * 0x9e3779b9u) ^ (purpose * 0x85ebca6bu);
  mixed ^= mixed >> 16;
  mixed *= 0x7feb352du;
  mixed ^= mixed >> 15;
  mixed *= 0x846ca68bu;
  mixed ^= mixed >> 16;
  return mixed != 0 ? mixed : 1u;
}

uint32_t sfemu_rng_below(sfemu_rng *rng, uint32_t bound) {
  /* Rejection sampling: no modulo bias, bounded retries only by the
   * stream's own distribution (expected ~2 draws). */
  uint32_t threshold = (uint32_t)(0 - bound) % bound;
  for (;;) {
    uint32_t value = sfemu_rng_next(rng);
    if (value >= threshold) {
      return value % bound;
    }
  }
}
