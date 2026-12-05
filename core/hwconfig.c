/* Hardware configuration loader: see hwconfig.h for the schema. */

#include "hwconfig.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_error(char *error, size_t error_size, const char *format, ...) {
  if (error == NULL || error_size == 0) {
    return;
  }
  va_list args;
  va_start(args, format);
  vsnprintf(error, error_size, format, args);
  va_end(args);
}

static int module_entry(const sfemu_json_value *object, sfemu_hw_module *module, char *error,
                        size_t error_size) {
  const sfemu_json_value *row = sfemu_json_get(object, "row");
  if (row == NULL || row->type != SFEMU_JSON_NUMBER || row->number < 0.0 ||
      row->number >= (double)SFEMU_HW_MAX_ROWS || row->number != floor(row->number)) {
    set_error(error, error_size, "module entry needs an in-range integer 'row'");
    return -1;
  }
  module->row = (uint32_t)row->number;

  /* A runtime-built table: field addresses are only known here. */
  struct {
    const char *key;
    double *target;
    double minimum;
  } numbers[] = {
      {"counts_per_revolution", &module->counts_per_revolution, 1.0},
      {"hall_offset_degrees", &module->hall_offset_degrees, 0.0},
      {"backlash_degrees", &module->backlash_degrees, 0.0},
  };

  for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
    const sfemu_json_value *value = sfemu_json_get(object, numbers[i].key);
    if (value == NULL || value->type != SFEMU_JSON_NUMBER || !isfinite(value->number) ||
        (numbers[i].minimum > 0.0 && value->number < numbers[i].minimum)) {
      set_error(error, error_size, "module entry needs a finite '%s' >= %g", numbers[i].key,
                numbers[i].minimum);
      return -1;
    }
    *(numbers[i].target) = value->number;
  }
  return 0;
}

int sfemu_hw_load(sfemu_hw_config *out, const char *text, size_t length, char *error,
                  size_t error_size) {
  memset(out, 0, sizeof(*out));
  set_error(error, error_size, "not attempted");

  size_t error_position = 0;
  sfemu_json_value *root = sfemu_json_parse(text, length, &error_position);
  if (root == NULL) {
    set_error(error, error_size, "malformed JSON at byte %zu", error_position);
    return -1;
  }
  if (root->type != SFEMU_JSON_OBJECT) {
    set_error(error, error_size, "hardware description must be an object");
    sfemu_json_free(root);
    return -1;
  }

  const sfemu_json_value *schema = sfemu_json_get(root, "schema");
  if (schema == NULL || schema->type != SFEMU_JSON_NUMBER ||
      schema->number != (double)SFEMU_HW_SCHEMA_VERSION) {
    double found = schema != NULL && schema->type == SFEMU_JSON_NUMBER ? schema->number : -1.0;
    set_error(error, error_size, "unsupported hardware schema version %g; this build reads %d",
              found, SFEMU_HW_SCHEMA_VERSION);
    sfemu_json_free(root);
    return -1;
  }
  out->schema = SFEMU_HW_SCHEMA_VERSION;

  const sfemu_json_value *rows = sfemu_json_get(root, "rows");
  if (rows == NULL || rows->type != SFEMU_JSON_NUMBER || rows->number < 1.0 ||
      rows->number > (double)SFEMU_HW_MAX_ROWS || rows->number != floor(rows->number)) {
    set_error(error, error_size, "'rows' must be an integer in [1, %d]", SFEMU_HW_MAX_ROWS);
    sfemu_json_free(root);
    return -1;
  }
  out->row_count = (uint32_t)rows->number;

  const sfemu_json_value *modules = sfemu_json_get(root, "modules");
  if (modules == NULL || modules->type != SFEMU_JSON_ARRAY) {
    set_error(error, error_size, "'modules' must be an array");
    sfemu_json_free(root);
    return -1;
  }
  if (modules->count == 0 || modules->count > SFEMU_HW_MAX_MODULES) {
    set_error(error, error_size, "'modules' needs 1 to %d entries", SFEMU_HW_MAX_MODULES);
    sfemu_json_free(root);
    return -1;
  }

  out->modules = calloc(modules->count, sizeof(*out->modules));
  if (out->modules == NULL) {
    set_error(error, error_size, "out of memory loading module list");
    sfemu_json_free(root);
    return -1;
  }

  for (size_t i = 0; i < modules->count; i++) {
    const sfemu_json_value *entry = modules->items[i];
    if (entry == NULL || entry->type != SFEMU_JSON_OBJECT) {
      set_error(error, error_size, "module %zu must be an object", i);
      sfemu_hw_config_free(out);
      sfemu_json_free(root);
      return -1;
    }
    if (module_entry(entry, &out->modules[out->module_count], error, error_size) != 0) {
      set_error(error, error_size, "module %zu: %s", i, error);
      sfemu_hw_config_free(out);
      sfemu_json_free(root);
      return -1;
    }
    if (out->modules[out->module_count].row >= out->row_count) {
      set_error(error, error_size, "module %zu names row outside 'rows'", i);
      sfemu_hw_config_free(out);
      sfemu_json_free(root);
      return -1;
    }
    out->module_count++;
  }

  sfemu_json_free(root);
  set_error(error, error_size, "");
  return 0;
}

void sfemu_hw_config_free(sfemu_hw_config *config) {
  free(config->modules);
  config->modules = NULL;
  config->module_count = 0;
}
