/* A minimal JSON reader for the core's configuration loaders.
 *
 * The core receives the hardware description as JSON (the Python side
 * validates the full schema - plan P6.1 - before this code ever sees it), so
 * the reader covers exactly the JSON the schema produces: objects, arrays,
 * strings with escapes, finite numbers, true/false/null. Unknown keys are
 * ignored by design; malformed input is rejected with a position; the parse
 * depth and input size are bounded so hostile input cannot recurse.
 *
 * Pure C11, allocation through malloc, no third-party dependency.
 */

#ifndef SFEMU_JSON_H
#define SFEMU_JSON_H

#include <stddef.h>

typedef enum sfemu_json_type {
  SFEMU_JSON_NULL,
  SFEMU_JSON_BOOL,
  SFEMU_JSON_NUMBER,
  SFEMU_JSON_STRING,
  SFEMU_JSON_ARRAY,
  SFEMU_JSON_OBJECT,
} sfemu_json_type;

typedef struct sfemu_json_value {
  sfemu_json_type type;
  /* SFEMU_JSON_BOOL */
  int boolean;
  /* SFEMU_JSON_NUMBER (finite only; NaN/Infinity are parse errors) */
  double number;
  /* SFEMU_JSON_STRING; malloc-owned */
  char *string;
  /* SFEMU_JSON_ARRAY / SFEMU_JSON_OBJECT */
  struct sfemu_json_value **items;
  /* SFEMU_JSON_OBJECT: parallel key list for items, malloc-owned */
  char **keys;
  size_t count;
} sfemu_json_value;

/* Parse len bytes; on success returns a tree the caller frees with
 * sfemu_json_free and sets *error_pos to the one-past-end position. On
 * failure returns NULL and sets *error_pos to the failure offset. */
sfemu_json_value *sfemu_json_parse(const char *text, size_t len, size_t *error_pos);

/* Free a parse tree. NULL is allowed. */
void sfemu_json_free(sfemu_json_value *value);

/* Object lookup by key; NULL when absent or not an object. */
const sfemu_json_value *sfemu_json_get(const sfemu_json_value *object, const char *key);

#endif /* SFEMU_JSON_H */
