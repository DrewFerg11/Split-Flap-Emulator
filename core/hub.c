/* World hub implementation: see hub.h for the contract. POSIX-only. */

/* POSIX interfaces (strdup, fork, sockets) live behind the feature-test
 * macro because the build keeps strict C11, no extensions. */
#define _POSIX_C_SOURCE 200809L

#include "hub.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

/* Reports dispatched per readable client per service round. Draining a
 * readable socket matters for more than fairness: a module that reports a
 * burst per grant (bus-rate pacing) keeps making progress only while the hub
 * drains its reports, so stopping early turns backpressure into a deadlock
 * against the bounded socketpair buffer. Per-socket drains still run in
 * client index order, which keeps arrival order deterministic. */
#define SFEMU_MAX_DRAIN_PER_ROUND 1024
/* Slice, in milliseconds, for bounded waits. */
#define SFEMU_WAIT_SLICE_MS 5

static void msleep(int milliseconds) {
  struct timespec ts = {milliseconds / 1000, (long)(milliseconds % 1000) * 1000000L};
  nanosleep(&ts, NULL);
}

void sfemu_hub_init(sfemu_hub *hub, vclock_t *clock) {
  hub->clock = clock;
  sfemu_equeue_init(&hub->events);
  hub->clients = NULL;
  hub->count = 0;
  hub->capacity = 0;
}

static void client_free_argv(sfemu_hub_client *client) {
  if (client->argv != NULL) {
    for (char **arg = client->argv; *arg != NULL; arg++) {
      free(*arg);
    }
    free(client->argv);
    client->argv = NULL;
  }
  free(client->program);
  client->program = NULL;
}

static void client_close_socket(sfemu_hub_client *client) {
  if (client->socket >= 0) {
    close(client->socket);
    client->socket = -1;
  }
}

void sfemu_hub_free(sfemu_hub *hub) {
  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    if (client->alive && client->pid > 0) {
      kill(client->pid, SIGKILL);
    }
    client_close_socket(client);
    client_free_argv(client);
  }
  free(hub->clients);
  hub->clients = NULL;
  hub->count = 0;
  hub->capacity = 0;
  sfemu_equeue_free(&hub->events);
}

int sfemu_hub_add_program(sfemu_hub *hub, const char *uid, const char *program,
                          char *const argv[]) {
  if (hub->count == hub->capacity) {
    size_t capacity = hub->capacity ? hub->capacity * 2 : 4;
    sfemu_hub_client *clients = realloc(hub->clients, capacity * sizeof(*clients));
    if (clients == NULL) {
      return -1;
    }
    hub->clients = clients;
    hub->capacity = capacity;
  }

  sfemu_hub_client *client = &hub->clients[hub->count];
  memset(client, 0, sizeof(*client));
  snprintf(client->uid, sizeof(client->uid), "%s", uid);
  client->pid = -1;
  client->socket = -1;

  client->program = strdup(program);
  if (client->program == NULL) {
    return -1;
  }
  size_t argc = 0;
  while (argv[argc] != NULL) {
    argc++;
  }
  client->argv = malloc((argc + 1) * sizeof(*client->argv));
  if (client->argv == NULL) {
    free(client->program);
    client->program = NULL;
    return -1;
  }
  for (size_t i = 0; i < argc; i++) {
    client->argv[i] = strdup(argv[i]);
    if (client->argv[i] == NULL) {
      client->argv[i] = NULL;
      client_free_argv(client);
      return -1;
    }
  }
  client->argv[argc] = NULL;

  hub->count++;
  return (int)(hub->count - 1);
}

static int write_all(int fd, const uint8_t *data, size_t size) {
  size_t written = 0;
  int waited_ms = 0;
  while (written < size) {
    ssize_t sent = write(fd, data + written, size - written);
    if (sent < 0) {
      if (errno == EINTR) {
        continue;
      }
      if (errno == EAGAIN && waited_ms < 2000) {
        /* A full send buffer is transient (the module is mid-burst); wait
         * for writability instead of failing the grant. */
        struct pollfd writable = {fd, POLLOUT, 0};
        poll(&writable, 1, 20);
        waited_ms += 20;
        continue;
      }
      return -1;
    }
    written += (size_t)sent;
  }
  return 0;
}

static int send_message(int fd, uint32_t type, int64_t time_ns, const uint8_t *payload,
                        uint32_t size) {
  uint8_t header[SFEMU_PROTOCOL_HEADER_SIZE];
  sfemu_proto_encode_header(header, type, size, time_ns);
  if (write_all(fd, header, sizeof(header)) != 0) {
    return -1;
  }
  if (size > 0 && write_all(fd, payload, size) != 0) {
    return -1;
  }
  return 0;
}

int sfemu_hub_start(sfemu_hub *hub) {
  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) {
      return -1;
    }

    /* The hub end must not leak into later exec'd clients, and must be
     * non-blocking: the service loop reads every client in index order
     * and relies on EAGAIN for the sockets without pending data. */
    int flags = fcntl(pair[0], F_GETFD);
    fcntl(pair[0], F_SETFD, flags | FD_CLOEXEC);
    flags = fcntl(pair[0], F_GETFL);
    fcntl(pair[0], F_SETFL, flags | O_NONBLOCK);

    pid_t pid = fork();
    if (pid < 0) {
      close(pair[0]);
      close(pair[1]);
      return -1;
    }
    if (pid == 0) {
      close(pair[0]);
      if (pair[1] != SFEMU_HUB_FD) {
        dup2(pair[1], SFEMU_HUB_FD);
        close(pair[1]);
      }
      execv(client->program, client->argv);
      _exit(127);
    }

    close(pair[1]);
    client->pid = pid;
    client->socket = pair[0];
    client->inlen = 0;
    client->alive = 1;
    client->boot = vclock_now(hub->clock);
  }
  return 0;
}

int sfemu_hub_reap(sfemu_hub *hub) {
  int stopped = 0;
  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    if (!client->alive || client->pid <= 0) {
      continue;
    }
    int status = 0;
    pid_t result = waitpid(client->pid, &status, WNOHANG);
    if (result == client->pid || (result < 0 && errno == ECHILD)) {
      client->alive = 0;
      client_close_socket(client);
      stopped++;
    }
    /* result == 0: still running. */
  }
  return stopped;
}

/* Dispatch one fully framed message from a client's buffer. Returns 1 when it
 * was consumed, 0 when no full frame is buffered, -1 on protocol violation or
 * allocation failure. */
static int client_dispatch_frame(sfemu_hub *hub, sfemu_hub_client *client) {
  uint32_t type = 0;
  uint32_t size = 0;
  int64_t time_ns = 0;
  if (sfemu_proto_decode_header(client->inbuf, &type, &size, &time_ns) != 0) {
    uint32_t first_word = sfemu_proto_decode_u32(client->inbuf);
    fprintf(stderr, "hub-debug: undecodable frame, first word=%u inlen=%zu\n", first_word,
            client->inlen);
    return -1;
  }
  if (client->inlen < SFEMU_PROTOCOL_HEADER_SIZE + (size_t)size) {
    return 0;
  }

  if (type == SFEMU_MSG_GREET) {
    /* (Re)boot: the hub's current time is this instance's boot time. */
    client->boot = vclock_now(hub->clock);
    client->generations++;
  } else if (type == SFEMU_MSG_EVENT) {
    /* Convert the client's local time onto the global timeline. */
    vclock_client_t view = {client->boot};
    vclock_time_t global_at = vclock_client_target_global(&view, time_ns);
    uint8_t *payload = client->inbuf + SFEMU_PROTOCOL_HEADER_SIZE;
    if (sfemu_equeue_push(&hub->events, global_at, type, payload, size) != 0) {
      return -1;
    }
  }
  /* Hub-to-client types arriving inbound are ignored, not trusted. */

  size_t consumed = SFEMU_PROTOCOL_HEADER_SIZE + (size_t)size;
  memmove(client->inbuf, client->inbuf + consumed, client->inlen - consumed);
  client->inlen -= consumed;
  return 1;
}

/* Read what arrived on one client's socket and dispatch complete frames.
 * Returns messages handled, 0 when nothing was pending, -1 on error. */
static int client_read_step(sfemu_hub *hub, size_t index) {
  sfemu_hub_client *client = &hub->clients[index];
  int handled = 0;

  /* The socket drains straight into the framing buffer, and complete frames
   * dispatch as their bytes land, which frees space for the next read: no
   * byte of a recv can ever be dropped, so the frame alignment survives any
   * burst. The loop ends when the socket says nothing more is pending
   * (EAGAIN, or a short read that is normally all of it). */
  for (;;) {
    while (handled < SFEMU_MAX_DRAIN_PER_ROUND && client->inlen >= SFEMU_PROTOCOL_HEADER_SIZE) {
      int progressed = client_dispatch_frame(hub, client);
      if (progressed < 0) {
        return -1;
      }
      if (progressed == 0) {
        break;
      }
      handled++;
    }
    if (handled >= SFEMU_MAX_DRAIN_PER_ROUND) {
      break;
    }

    size_t space = SFEMU_INBUF_SIZE - client->inlen;
    if (space == 0) {
      break; /* one partial frame fills the buffer: wait for dispatch room */
    }
    ssize_t received = recv(client->socket, client->inbuf + client->inlen, space, 0);
    if (received < 0) {
      if (errno == EINTR || errno == EAGAIN) {
        break;
      }
      return -1;
    }
    if (received == 0) {
      /* EOF: the client has gone; the reaper confirms the process exit. */
      client->alive = 0;
      client_close_socket(client);
      break;
    }
    client->inlen += (size_t)received;
    if ((size_t)received < space) {
      /* A short read usually means nothing more is pending right now; the
       * next readable round picks up the rest. */
      break;
    }
  }
  return handled;
}

int sfemu_hub_service(sfemu_hub *hub, int timeout_ms) {
  struct pollfd *polls = calloc(hub->count, sizeof(*polls));
  if (polls == NULL) {
    return -1;
  }
  size_t polled = 0;
  for (size_t i = 0; i < hub->count; i++) {
    if (hub->clients[i].socket >= 0) {
      polls[polled].fd = hub->clients[i].socket;
      polls[polled].events = POLLIN;
      polls[polled].revents = 0;
      polled++;
    }
  }
  if (polled == 0) {
    free(polls);
    return 0;
  }

  int ready = poll(polls, (nfds_t)polled, timeout_ms);
  if (ready < 0) {
    if (errno != EINTR) {
      return -1;
    }
    free(polls);
    return 0;
  }

  /* Dispatch in client index order: under the lockstep protocol each grant
   * leaves at most one report outstanding, so index order is the one
   * deterministic arrival order. */
  int handled = 0;
  for (size_t i = 0; i < hub->count; i++) {
    if (hub->clients[i].socket < 0) {
      continue;
    }
    int counted = client_read_step(hub, i);
    if (counted < 0) {
      free(polls);
      return -1;
    }
    handled += counted;
  }
  free(polls);
  return handled;
}

int sfemu_hub_deliver_advance(sfemu_hub *hub, vclock_time_t local_deadline) {
  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    if (!client->alive || client->socket < 0) {
      continue;
    }
    if (send_message(client->socket, SFEMU_MSG_ADVANCE, local_deadline, NULL, 0) != 0) {
      return -1;
    }
  }
  return 0;
}

int sfemu_hub_deliver_shutdown(sfemu_hub *hub) {
  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    if (client->alive && client->socket >= 0) {
      if (send_message(client->socket, SFEMU_MSG_SHUTDOWN, 0, NULL, 0) != 0) {
        return -1;
      }
    }
  }
  return 0;
}

int sfemu_hub_reset_client(sfemu_hub *hub, size_t index, int timeout_ms) {
  sfemu_hub_client *client = &hub->clients[index];
  if (index >= hub->count || !client->alive || client->socket < 0) {
    return -1;
  }

  uint64_t generations_before = client->generations;
  if (send_message(client->socket, SFEMU_MSG_RESET, 0, NULL, 0) != 0) {
    return -1;
  }

  /* The fresh instance GREETs once exec has replaced it, bumping its
   * generation; bounded polling of the sockets detects it. */
  int waited = 0;
  while (client->generations == generations_before && client->alive) {
    if (waited >= timeout_ms) {
      return -1;
    }
    sfemu_hub_service(hub, SFEMU_WAIT_SLICE_MS);
    sfemu_hub_reap(hub);
    waited += SFEMU_WAIT_SLICE_MS;
  }
  return client->generations != generations_before ? 0 : -1;
}

int sfemu_hub_shutdown(sfemu_hub *hub, int timeout_ms) {
  sfemu_hub_deliver_shutdown(hub);

  int waited = 0;
  while (waited < timeout_ms) {
    sfemu_hub_reap(hub);
    size_t alive = 0;
    for (size_t i = 0; i < hub->count; i++) {
      if (hub->clients[i].alive) {
        alive++;
      }
    }
    if (alive == 0) {
      return 0;
    }
    msleep(SFEMU_WAIT_SLICE_MS);
    waited += SFEMU_WAIT_SLICE_MS;
  }

  for (size_t i = 0; i < hub->count; i++) {
    sfemu_hub_client *client = &hub->clients[i];
    if (client->alive && client->pid > 0) {
      kill(client->pid, SIGKILL);
      client->alive = 0;
      client_close_socket(client);
    }
  }
  return -1;
}

int sfemu_hub_pop_event(sfemu_hub *hub, sfemu_event *out) {
  return sfemu_equeue_pop(&hub->events, out);
}
