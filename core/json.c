/* Minimal JSON reader: see json.h for the contract. */

#include "json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SFEMU_JSON_MAX_DEPTH 16

typedef struct sfemu_json_parser {
  const char *text;
  size_t length;
  size_t position;
} sfemu_json_parser;

static sfemu_json_value *parse_value(sfemu_json_parser *parser, int depth);

static sfemu_json_value *alloc_value(sfemu_json_type type) {
  sfemu_json_value *value = calloc(1, sizeof(*value));
  if (value != NULL) {
    value->type = type;
  }
  return value;
}

void sfemu_json_free(sfemu_json_value *value) {
  if (value == NULL) {
    return;
  }
  free(value->string);
  for (size_t i = 0; i < value->count; i++) {
    sfemu_json_free(value->items[i]);
    if (value->keys != NULL) {
      free(value->keys[i]);
    }
  }
  free(value->items);
  free(value->keys);
  free(value);
}

const sfemu_json_value *sfemu_json_get(const sfemu_json_value *object, const char *key) {
  if (object == NULL || object->type != SFEMU_JSON_OBJECT) {
    return NULL;
  }
  for (size_t i = 0; i < object->count; i++) {
    if (strcmp(object->keys[i], key) == 0) {
      return object->items[i];
    }
  }
  return NULL;
}

static void skip_space(sfemu_json_parser *parser) {
  while (parser->position < parser->length) {
    char c = parser->text[parser->position];
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
      parser->position++;
    } else {
      break;
    }
  }
}

static int peek(sfemu_json_parser *parser) {
  if (parser->position >= parser->length) {
    return -1;
  }
  return (unsigned char)parser->text[parser->position];
}

/* The opening quote is already consumed. Decodes the escapes the schema
 * uses; other escapes pass through literally so nothing is silently lost. */
static sfemu_json_value *parse_string_body(sfemu_json_parser *parser) {
  size_t start = parser->position;
  while (parser->position < parser->length) {
    unsigned char c = (unsigned char)parser->text[parser->position];
    if (c == '"') {
      break;
    }
    if (c == '\\') {
      parser->position++;
      if (parser->position >= parser->length) {
        return NULL;
      }
    }
    parser->position++;
  }
  if (parser->position >= parser->length) {
    return NULL;
  }
  size_t raw_length = parser->position - start;
  parser->position++; /* closing quote */

  sfemu_json_value *value = alloc_value(SFEMU_JSON_STRING);
  if (value == NULL) {
    return NULL;
  }
  value->string = malloc(raw_length + 1);
  if (value->string == NULL) {
    sfemu_json_free(value);
    return NULL;
  }
  size_t out = 0;
  for (size_t i = 0; i < raw_length; i++) {
    char c = parser->text[start + i];
    if (c == '\\' && i + 1 < raw_length) {
      char next = parser->text[start + i + 1];
      i++;
      switch (next) {
      case '"':
        value->string[out++] = '"';
        break;
      case '\\':
        value->string[out++] = '\\';
        break;
      case '/':
        value->string[out++] = '/';
        break;
      case 'n':
        value->string[out++] = '\n';
        break;
      case 't':
        value->string[out++] = '\t';
        break;
      case 'r':
        value->string[out++] = '\r';
        break;
      default:
        value->string[out++] = '\\';
        value->string[out++] = next;
        break;
      }
    } else {
      value->string[out++] = c;
    }
  }
  value->string[out] = '\0';
  return value;
}

/* The first number character is already consumed. */
static sfemu_json_value *parse_number_body(sfemu_json_parser *parser) {
  size_t start = parser->position;
  parser->position++;
  while (parser->position < parser->length) {
    char c = parser->text[parser->position];
    if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '+') {
      parser->position++;
    } else {
      break;
    }
  }
  if (parser->position - start >= 64) {
    parser->position = start;
    return NULL;
  }
  char buffer[64];
  size_t digits = parser->position - start;
  memcpy(buffer, parser->text + start, digits);
  buffer[digits] = '\0';

  char *end = NULL;
  double number = strtod(buffer, &end);
  if (end != buffer + digits || !isfinite(number)) {
    parser->position = start;
    return NULL;
  }
  sfemu_json_value *value = alloc_value(SFEMU_JSON_NUMBER);
  if (value == NULL) {
    return NULL;
  }
  value->number = number;
  return value;
}

/* Returns 0 on success; the value and key become queue-owned. */
static int append_child(sfemu_json_value *parent, sfemu_json_value *child, char *key) {
  size_t count = parent->count;
  sfemu_json_value **items = realloc(parent->items, (count + 1) * sizeof(*items));
  if (items == NULL) {
    return -1;
  }
  parent->items = items;
  if (parent->type == SFEMU_JSON_OBJECT) {
    char **keys = realloc(parent->keys, (count + 1) * sizeof(*keys));
    if (keys == NULL) {
      return -1;
    }
    parent->keys = keys;
    parent->keys[count] = key;
  }
  parent->items[count] = child;
  parent->count++;
  return 0;
}

/* The opening bracket is already consumed. */
static sfemu_json_value *parse_container(sfemu_json_parser *parser, sfemu_json_type type,
                                         int depth) {
  char closer = type == SFEMU_JSON_ARRAY ? ']' : '}';
  sfemu_json_value *container = alloc_value(type);
  if (container == NULL) {
    return NULL;
  }

  skip_space(parser);
  if (peek(parser) == closer) {
    parser->position++;
    return container;
  }

  for (;;) {
    skip_space(parser);
    if (type == SFEMU_JSON_OBJECT) {
      if (peek(parser) != '"') {
        sfemu_json_free(container);
        return NULL;
      }
      parser->position++;
      sfemu_json_value *key_value = parse_string_body(parser);
      if (key_value == NULL) {
        sfemu_json_free(container);
        return NULL;
      }
      char *key = key_value->string;
      key_value->string = NULL;
      sfemu_json_free(key_value);

      skip_space(parser);
      if (peek(parser) != ':') {
        free(key);
        sfemu_json_free(container);
        return NULL;
      }
      parser->position++;

      sfemu_json_value *child = parse_value(parser, depth + 1);
      if (child == NULL || append_child(container, child, key) != 0) {
        sfemu_json_free(child);
        free(key);
        sfemu_json_free(container);
        return NULL;
      }
    } else {
      sfemu_json_value *child = parse_value(parser, depth + 1);
      if (child == NULL || append_child(container, child, NULL) != 0) {
        sfemu_json_free(child);
        sfemu_json_free(container);
        return NULL;
      }
    }

    skip_space(parser);
    int c = peek(parser);
    if (c == ',') {
      parser->position++;
      skip_space(parser);
      /* No trailing commas: strict JSON. */
      if (peek(parser) == closer) {
        sfemu_json_free(container);
        return NULL;
      }
      continue;
    }
    if (c == closer) {
      parser->position++;
      return container;
    }
    sfemu_json_free(container);
    return NULL;
  }
}

static sfemu_json_value *parse_value(sfemu_json_parser *parser, int depth) {
  skip_space(parser);
  if (depth > SFEMU_JSON_MAX_DEPTH || parser->position >= parser->length) {
    return NULL;
  }

  int c = peek(parser);
  switch (c) {
  case '{':
    parser->position++;
    return parse_container(parser, SFEMU_JSON_OBJECT, depth);
  case '[':
    parser->position++;
    return parse_container(parser, SFEMU_JSON_ARRAY, depth);
  case '"': {
    parser->position++;
    return parse_string_body(parser);
  }
  case '-':
  case '0':
  case '1':
  case '2':
  case '3':
  case '4':
  case '5':
  case '6':
  case '7':
  case '8':
  case '9':
    return parse_number_body(parser);
  case 't': {
    if (parser->length - parser->position >= 4 &&
        memcmp(parser->text + parser->position, "true", 4) == 0) {
      parser->position += 4;
      sfemu_json_value *value = alloc_value(SFEMU_JSON_BOOL);
      if (value != NULL) {
        value->boolean = 1;
      }
      return value;
    }
    return NULL;
  }
  case 'f': {
    if (parser->length - parser->position >= 5 &&
        memcmp(parser->text + parser->position, "false", 5) == 0) {
      parser->position += 5;
      sfemu_json_value *value = alloc_value(SFEMU_JSON_BOOL);
      if (value != NULL) {
        value->boolean = 0;
      }
      return value;
    }
    return NULL;
  }
  case 'n': {
    if (parser->length - parser->position >= 4 &&
        memcmp(parser->text + parser->position, "null", 4) == 0) {
      parser->position += 4;
      return alloc_value(SFEMU_JSON_NULL);
    }
    return NULL;
  }
  default:
    return NULL;
  }
}

sfemu_json_value *sfemu_json_parse(const char *text, size_t len, size_t *error_pos) {
  sfemu_json_parser parser = {text, len, 0};
  sfemu_json_value *value = parse_value(&parser, 1);
  if (value != NULL) {
    skip_space(&parser);
    if (parser.position != parser.length) {
      /* Trailing content after the top-level value. */
      sfemu_json_free(value);
      value = NULL;
    }
  }
  if (error_pos != NULL) {
    *error_pos = parser.position;
  }
  return value;
}
