/* Harness self-check: proves the C test plumbing works before any core code
 * uses it. It exercises the vendored framework's assertions, per-check
 * messages, and case looping. Everything here passes by construction; the
 * point is that a broken registration, include path or build setting fails
 * loudly here instead of somewhere inside a real suite (implementation plan
 * P2.5).
 */

#include "acutest.h"

#include <stddef.h>

static int add_values(int first, int second) { return first + second; }

static void test_macro_checks(void) {
  TEST_CHECK(add_values(2, 2) == 4);
  TEST_MSG("integer arithmetic under the test binary behaves unexpectedly");

  TEST_CHECK_(add_values(-2, 2) == 0, "%d + %d == 0", -2, 2);
}

static void test_case_looping(void) {
  static const int pairs[][3] = {
      {0, 0, 0},
      {1, 2, 3},
      {-1, 1, 0},
      {500, -499, 1},
  };

  for (size_t i = 0; i < sizeof(pairs) / sizeof(pairs[0]); i++) {
    TEST_CASE("sample pair");
    TEST_CHECK(add_values(pairs[i][0], pairs[i][1]) == pairs[i][2]);
  }
}

TEST_LIST = {
    {"macro-checks", test_macro_checks}, {"case-looping", test_case_looping}, {NULL, NULL}};
