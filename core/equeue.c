/* Deterministic event queue implementation: a binary min-heap on
 * (timestamp, sequence). See equeue.h for the contract. */

#include "equeue.h"

#include <stdlib.h>
#include <string.h>

void sfemu_equeue_init(sfemu_event_queue *queue) {
  queue->items = NULL;
  queue->count = 0;
  queue->capacity = 0;
  queue->next_sequence = 0;
}

void sfemu_equeue_free(sfemu_event_queue *queue) {
  for (size_t i = 0; i < queue->count; i++) {
    free(queue->items[i].payload);
  }
  free(queue->items);
  queue->items = NULL;
  queue->count = 0;
  queue->capacity = 0;
  queue->next_sequence = 0;
}

size_t sfemu_equeue_count(const sfemu_event_queue *queue) { return queue->count; }

/* True when a must come out before b: earlier time first, then earlier
 * submission order. */
static int event_precedes(const sfemu_event *a, const sfemu_event *b) {
  if (a->at != b->at) {
    return a->at < b->at;
  }
  return a->sequence < b->sequence;
}

static void heap_swap(sfemu_event *a, sfemu_event *b) {
  sfemu_event tmp = *a;
  *a = *b;
  *b = tmp;
}

static void heap_sift_up(sfemu_event *items, size_t index) {
  while (index > 0) {
    size_t parent = (index - 1) / 2;
    if (!event_precedes(&items[index], &items[parent])) {
      return;
    }
    heap_swap(&items[index], &items[parent]);
    index = parent;
  }
}

static void heap_sift_down(sfemu_event *items, size_t count, size_t index) {
  for (;;) {
    size_t left = 2 * index + 1;
    size_t best = index;
    if (left < count && event_precedes(&items[left], &items[best])) {
      best = left;
    }
    if (left + 1 < count && event_precedes(&items[left + 1], &items[best])) {
      best = left + 1;
    }
    if (best == index) {
      return;
    }
    heap_swap(&items[index], &items[best]);
    index = best;
  }
}

int sfemu_equeue_push(sfemu_event_queue *queue, vclock_time_t at, uint32_t type,
                      const uint8_t *payload, uint32_t size) {
  if (queue->count == queue->capacity) {
    size_t capacity = queue->capacity ? queue->capacity * 2 : 16;
    sfemu_event *items = realloc(queue->items, capacity * sizeof(*items));
    if (items == NULL) {
      return -1;
    }
    queue->items = items;
    queue->capacity = capacity;
  }

  uint8_t *copy = NULL;
  if (size > 0) {
    copy = malloc(size);
    if (copy == NULL) {
      return -1;
    }
    memcpy(copy, payload, size);
  }

  sfemu_event *slot = &queue->items[queue->count];
  slot->at = at;
  slot->sequence = queue->next_sequence++;
  slot->type = type;
  slot->size = size;
  slot->payload = copy;
  queue->count++;
  heap_sift_up(queue->items, queue->count - 1);
  return 0;
}

int sfemu_equeue_pop(sfemu_event_queue *queue, sfemu_event *out) {
  if (queue->count == 0) {
    return -1;
  }
  *out = queue->items[0];
  queue->items[0] = queue->items[queue->count - 1];
  queue->count--;
  heap_sift_down(queue->items, queue->count, 0);
  return 0;
}
