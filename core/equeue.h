/* Deterministic timestamped event queue.
 *
 * The hub owns the single ordered sequence of things that happen to the
 * model: bus bytes, pin edges, model ticks. Ordering is by timestamp, and
 * events sharing a timestamp come out in submission order - a stable, total
 * order, which is what makes two runs of one scenario produce one outcome.
 * (Architecture decision record 0001, sections 1 and 2.)
 *
 * The queue is a binary min-heap over (timestamp, sequence) keyed records;
 * copies of payloads are owned by the queue, and pop hands the record out.
 */

#ifndef SFEMU_EVENT_QUEUE_H
#define SFEMU_EVENT_QUEUE_H

#include <stddef.h>
#include <stdint.h>

#include "vclock.h"

/* One event: a type tag, a payload, and the virtual time it happens at. */
typedef struct sfemu_event {
  /* Virtual time (global) the event happens at. */
  vclock_time_t at;
  /* Submission sequence; the tiebreaker for equal timestamps. */
  uint64_t sequence;
  /* Type tag; hub and models assign small constants. */
  uint32_t type;
  /* Payload length and bytes; queue-owned. */
  uint32_t size;
  uint8_t *payload;
} sfemu_event;

typedef struct sfemu_event_queue {
  sfemu_event *items;
  size_t count;
  size_t capacity;
  uint64_t next_sequence;
} sfemu_event_queue;

/* Start an empty queue. */
void sfemu_equeue_init(sfemu_event_queue *queue);

/* Release all queued events and the queue storage. */
void sfemu_equeue_free(sfemu_event_queue *queue);

/* The number of events waiting. */
size_t sfemu_equeue_count(const sfemu_event_queue *queue);

/* Push an event (payload copied) at the given global time. Returns 0 on
 * success, -1 on allocation failure. */
int sfemu_equeue_push(sfemu_event_queue *queue, vclock_time_t at, uint32_t type,
                      const uint8_t *payload, uint32_t size);

/* Pop the earliest event (timestamp, then submission order). Returns 0 and
 * fills *out (ownership of the payload moves to the caller, which frees it)
 * when an event was waiting, and -1 when the queue was empty. */
int sfemu_equeue_pop(sfemu_event_queue *queue, sfemu_event *out);

#endif /* SFEMU_EVENT_QUEUE_H */
