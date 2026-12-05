/* The world hub: the process that owns the clock in native mode, the event
 * queue, and every module process (ADR 0001, sections 2 and 3).
 *
 * Clients are spawned programs (kept by process id from a registered argv
 * list, never looked up by image name) that keep one socketpair connection
 * alive across their re-exec resets. The hub grants lockstep advances,
 * converts client-local reports into the global timeline, and holds the
 * timeline the modules' re-exec resets leave untouched.
 *
 * Determinism comes from structure, not luck: sockets are served in client
 * index order, clients report only after being granted an advance (lockstep),
 * and the event queue's (timestamp, sequence) order makes one scenario run
 * one outcome.
 *
 * This module is POSIX-only; it runs in the development container and CI.
 */

#ifndef SFEMU_HUB_H
#define SFEMU_HUB_H

#include <signal.h>
#include <stddef.h>
#include <sys/types.h>

#include "equeue.h"
#include "protocol.h"
#include "vclock.h"

/* Per-client receive buffer for framing: one full message at a time. */
#define SFEMU_INBUF_SIZE (SFEMU_PROTOCOL_HEADER_SIZE + SFEMU_PROTOCOL_MAX_PAYLOAD)

/* One registered, spawned client. */
typedef struct sfemu_hub_client {
  /* Client identity, zero padded (diagnostics only; sockets are keyed). */
  char uid[SFEMU_PROTOCOL_UID_SIZE];
  /* Executable path and NULL-terminated argv, both hub-owned copies. */
  char *program;
  char **argv;
  /* Spawned process id for supervise/reap; never used to find the client. */
  pid_t pid;
  /* Hub end of the socketpair, or -1 once closed. */
  int socket;
  /* Receive framing buffer: partial frames wait here for the next read. */
  uint8_t inbuf[SFEMU_INBUF_SIZE];
  size_t inlen;
  /* How many times this client has GREETed; bumps on every (re)boot. */
  uint64_t generations;
  /* Global time the current (possibly re-exec'd) instance booted at. */
  vclock_time_t boot;
  /* Nonzero while the process (any incarnation) should be running. */
  int alive;
} sfemu_hub_client;

typedef struct sfemu_hub {
  /* The clock the hub owns in native mode. */
  vclock_t *clock;
  /* The deterministic event list reports enter and the hub delivers from. */
  sfemu_event_queue events;
  /* Registered clients, in the order given to sfemu_hub_add_program. */
  sfemu_hub_client *clients;
  size_t count;
  size_t capacity;
} sfemu_hub;

void sfemu_hub_init(sfemu_hub *hub, vclock_t *clock);
void sfemu_hub_free(sfemu_hub *hub);

/* Register a program: its executable path, argv (a NULL-terminated array of
 * strings, copied deep), and a diagnostic uid. Returns the client index, or
 * -1 on allocation failure. */
int sfemu_hub_add_program(sfemu_hub *hub, const char *uid, const char *program, char *const argv[]);

/* Spawn every registered program. Returns 0 on success, -1 on failure. */
int sfemu_hub_start(sfemu_hub *hub);

/* Non-blocking reap of exited processes; returns how many just stopped. */
int sfemu_hub_reap(sfemu_hub *hub);

/* Serve readable client sockets for up to timeout_ms (-1 waits indefinitely),
 * dispatching in client index order: GREET (re)boots a client at the hub's
 * current time, EVENT enters the queue at boot + its local time, and socket
 * close marks a client stopped. Returns the number of messages handled, -1
 * on error. */
int sfemu_hub_service(sfemu_hub *hub, int timeout_ms);

/* Send an ADVANCE grant to every living client, in index order; the header
 * time is the client's local deadline. Returns 0, or -1 on a write failure. */
int sfemu_hub_deliver_advance(sfemu_hub *hub, vclock_time_t local_deadline);

/* Send a SHUTDOWN to every living client. Returns 0, or -1 on write failure. */
int sfemu_hub_deliver_shutdown(sfemu_hub *hub);

/* Ask a client to reset by re-exec and wait for its fresh GREET. Returns 0
 * once that client has rebooted, -1 on timeout or error. */
int sfemu_hub_reset_client(sfemu_hub *hub, size_t index, int timeout_ms);

/* Deliver shutdowns, wait up to timeout_ms for every process to exit, then
 * SIGKILL stragglers and reap. Returns 0 when every client has exited. */
int sfemu_hub_shutdown(sfemu_hub *hub, int timeout_ms);

/* Pop the next event in deterministic order (returns -1 when empty). */
int sfemu_hub_pop_event(sfemu_hub *hub, sfemu_event *out);

#endif /* SFEMU_HUB_H */
