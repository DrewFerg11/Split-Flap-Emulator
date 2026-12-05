/* Hardware configuration loader tests: valid documents parse, unknown schema
 * versions are rejected, malformed input reports a position (plan P2.3). */

#include "acutest.h"
#include "hwconfig.h"

#include <stdio.h>
#include <string.h>

static const char *VALID_DOC =
    "{"
    "  \"schema\": 1,"
    "  \"rows\": 2,"
    "  \"modules\": ["
    "    {\"row\": 0, \"counts_per_revolution\": 24.0, \"hall_offset_degrees\": 1.5,"
    "     \"backlash_degrees\": 0.8},"
    "    {\"row\": 0, \"counts_per_revolution\": 24.5, \"hall_offset_degrees\": -0.25,"
    "     \"backlash_degrees\": 0.5},"
    "    {\"row\": 1, \"counts_per_revolution\": 25.0, \"hall_offset_degrees\": 0.0,"
    "     \"backlash_degrees\": 1.25}"
    "  ]"
    "}";

static void load_error(const char *text, char *error, size_t error_size) {
  sfemu_hw_config config;
  TEST_CHECK(sfemu_hw_load(&config, text, strlen(text), error, error_size) == -1);
}

static void test_valid_document_loads(void) {
  sfemu_hw_config config;
  char error[256];
  TEST_CHECK(sfemu_hw_load(&config, VALID_DOC, strlen(VALID_DOC), error, sizeof(error)) == 0);
  TEST_CHECK(config.schema == 1);
  TEST_CHECK(config.row_count == 2);
  TEST_CHECK(config.module_count == 3);

  TEST_CHECK(config.modules[0].row == 0);
  TEST_CHECK(config.modules[0].counts_per_revolution == 24.0);
  TEST_CHECK(config.modules[0].hall_offset_degrees == 1.5);
  TEST_CHECK(config.modules[0].backlash_degrees == 0.8);
  TEST_CHECK(config.modules[2].row == 1);
  TEST_CHECK(config.modules[2].counts_per_revolution == 25.0);
  sfemu_hw_config_free(&config);

  /* Unknown keys are ignored: a forward-compatible extra lands cleanly. */
  static const char *extra_keys = "{\"schema\": 1, \"rows\": 1, \"future_key\": {\"deep\": [1, 2]},"
                                  " \"modules\": [{\"row\": 0, \"counts_per_revolution\": 24,"
                                  " \"hall_offset_degrees\": 0, \"backlash_degrees\": 0}]}";
  char extra_error[256];
  TEST_CHECK(sfemu_hw_load(&config, extra_keys, strlen(extra_keys), extra_error,
                           sizeof(extra_error)) == 0);
  TEST_CHECK(config.module_count == 1);
  sfemu_hw_config_free(&config);
}

static void test_unknown_schema_version_is_rejected(void) {
  char error[256];
  load_error("{\"schema\": 2, \"rows\": 1, \"modules\": []}", error, sizeof(error));
  TEST_CHECK(strstr(error, "schema version 2") != NULL);

  load_error("{\"rows\": 1, \"modules\": []}", error, sizeof(error));
  TEST_CHECK(strstr(error, "schema") != NULL);
}

static void test_malformed_json_reports_position(void) {
  char error[256];
  load_error("{\"schema\": 1, \"rows\": 2, \"modules\": [", error, sizeof(error));
  TEST_CHECK(strstr(error, "malformed JSON at byte") != NULL);

  /* Trailing content after the value is not accepted either. */
  load_error("{\"schema\": 1, \"rows\": 1, \"modules\": []} extra", error, sizeof(error));
  TEST_CHECK(strstr(error, "malformed JSON") != NULL);
}

static void test_field_validation_rejects_bad_values(void) {
  char error[256];
  char with_bad_module[512];

  /* Zero counts per revolution is not a real drum. */
  snprintf(with_bad_module, sizeof(with_bad_module),
           "{\"schema\": 1, \"rows\": 1,"
           " \"modules\": [{\"row\": 0, \"counts_per_revolution\": 0,"
           " \"hall_offset_degrees\": 0, \"backlash_degrees\": 0}]}");
  load_error(with_bad_module, error, sizeof(error));
  TEST_CHECK(strstr(error, "counts_per_revolution") != NULL);

  /* A row outside 'rows' is rejected too. */
  snprintf(with_bad_module, sizeof(with_bad_module),
           "{\"schema\": 1, \"rows\": 1,"
           " \"modules\": [{\"row\": 5, \"counts_per_revolution\": 24,"
           " \"hall_offset_degrees\": 0, \"backlash_degrees\": 0}]}");
  load_error(with_bad_module, error, sizeof(error));
  TEST_CHECK(strstr(error, "outside") != NULL);

  /* Negative hall offsets are fine (offsets can sit either way). */
  snprintf(with_bad_module, sizeof(with_bad_module),
           "{\"schema\": 1, \"rows\": 1,"
           " \"modules\": [{\"row\": 0, \"counts_per_revolution\": 24,"
           " \"hall_offset_degrees\": -1.5, \"backlash_degrees\": 0}]}");
  sfemu_hw_config config;
  TEST_CHECK(
      sfemu_hw_load(&config, with_bad_module, strlen(with_bad_module), error, sizeof(error)) == 0);
  TEST_CHECK(config.modules[0].hall_offset_degrees == -1.5);
  sfemu_hw_config_free(&config);
}

static void test_empty_and_missing_containers_fail(void) {
  char error[256];
  load_error("{\"schema\": 1, \"rows\": 1, \"modules\": []}", error, sizeof(error));
  TEST_CHECK(strstr(error, "1 to") != NULL);

  load_error("{\"schema\": 1, \"rows\": 1}", error, sizeof(error));
  TEST_CHECK(strstr(error, "'modules'") != NULL);
}

TEST_LIST = {{"valid document loads", test_valid_document_loads},
             {"unknown schema version rejected", test_unknown_schema_version_is_rejected},
             {"malformed json reports position", test_malformed_json_reports_position},
             {"field validation rejects bad values", test_field_validation_rejects_bad_values},
             {"empty containers fail", test_empty_and_missing_containers_fail},
             {NULL, NULL}};
