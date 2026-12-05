/* Seeded random stream tests: same seed, same stream; independent streams
 * per module and purpose; unbiased bounded draws (plan P2.3). */

#include "acutest.h"
#include "rng.h"

static void collect(sfemu_rng *rng, uint32_t *out, size_t count) {
  for (size_t i = 0; i < count; i++) {
    out[i] = sfemu_rng_next(rng);
  }
}

static void test_same_seed_same_stream(void) {
  sfemu_rng first;
  sfemu_rng second;
  sfemu_rng_init(&first, 123456789u);
  sfemu_rng_init(&second, 123456789u);

  uint32_t a[16];
  uint32_t b[16];
  collect(&first, a, sizeof(a) / sizeof(a[0]));
  collect(&second, b, sizeof(b) / sizeof(b[0]));

  TEST_CHECK(memcmp(a, b, sizeof(a)) == 0);

  /* The zero seed is a stream like any other, not a degenerate one. */
  sfemu_rng zero;
  sfemu_rng_init(&zero, 0u);
  uint32_t sequence[4];
  collect(&zero, sequence, 4);
  TEST_CHECK(sequence[0] != sequence[1] || sequence[1] != sequence[2]);
}

static void test_streams_split_by_module_and_purpose(void) {
  uint32_t scenario = 0x5eed0001u;

  sfemu_rng module_a_noise;
  sfemu_rng_init(&module_a_noise, sfemu_rng_seed_for(scenario, 0, SFEMU_RNG_PURPOSE_SENSOR_NOISE));
  sfemu_rng module_b_noise;
  sfemu_rng_init(&module_b_noise, sfemu_rng_seed_for(scenario, 1, SFEMU_RNG_PURPOSE_SENSOR_NOISE));
  sfemu_rng module_a_mechanics;
  sfemu_rng_init(&module_a_mechanics,
                 sfemu_rng_seed_for(scenario, 0, SFEMU_RNG_PURPOSE_MECHANICS_VARIATION));

  /* The split is pure: equal inputs, equal seeds. */
  TEST_CHECK(sfemu_rng_seed_for(scenario, 3, 7) == sfemu_rng_seed_for(scenario, 3, 7));
  TEST_CHECK(sfemu_rng_seed_for(scenario, 0, 1) != sfemu_rng_seed_for(scenario, 1, 0));

  uint32_t a[8];
  uint32_t b[8];
  uint32_t m[8];
  collect(&module_a_noise, a, 8);
  collect(&module_b_noise, b, 8);
  collect(&module_a_mechanics, m, 8);

  TEST_CHECK(memcmp(a, b, sizeof(a)) != 0);
  TEST_CHECK(memcmp(a, m, sizeof(a)) != 0);

  /* And rerunning the split reproduces the exact streams again. */
  sfemu_rng replay;
  sfemu_rng_init(&replay, sfemu_rng_seed_for(scenario, 0, SFEMU_RNG_PURPOSE_SENSOR_NOISE));
  uint32_t replayed[8];
  collect(&replay, replayed, 8);
  TEST_CHECK(memcmp(a, replayed, sizeof(a)) == 0);
}

static void test_bounded_draws_stay_in_bounds(void) {
  sfemu_rng rng;
  sfemu_rng_init(&rng, 42u);

  for (int i = 0; i < 1000; i++) {
    uint32_t value = sfemu_rng_below(&rng, 100);
    TEST_CHECK(value < 100);
    if (!TEST_CHECK(value < 100)) {
      return;
    }
  }

  /* bound 1 is constant zero; bound 2 is a coin. */
  sfemu_rng coin;
  sfemu_rng_init(&coin, 7u);
  TEST_CHECK(sfemu_rng_below(&coin, 1) == 0);
  uint32_t heads = 0;
  for (int i = 0; i < 64; i++) {
    heads += sfemu_rng_below(&coin, 2);
  }
  TEST_CHECK(heads > 8 && heads < 56);
}

TEST_LIST = {{"same seed same stream", test_same_seed_same_stream},
             {"streams split by module and purpose", test_streams_split_by_module_and_purpose},
             {"bounded draws stay in bounds", test_bounded_draws_stay_in_bounds},
             {NULL, NULL}};
