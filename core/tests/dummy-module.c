/* A scripted module client for hub tests.
 *
 * Spawned by the hub; finds its hub socket at SFEMU_HUB_FD (which survives
 * its own re-exec reset). The script is fixed: GREET once, then for every
 * ADVANCE report one EVENT at exactly the granted local deadline, carrying a
 * payload that names the client uid, the generation (how many times it has
 * re-exec'd), and how many grants it has served. RESET re-execs this same
 * program (same pid, fresh image); SHUTDOWN exits cleanly. Nothing here
 * depends on timing, so the exchange is byte-for-byte reproducible.
 */

/* POSIX interfaces (execv) live behind the feature-test macro because the
 * build keeps strict C11, no extensions. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "protocol.h"

static int read_full(int fd, uint8_t *data, size_t size) {
  size_t have = 0;
  while (have < size) {
    ssize_t got = read(fd, data + have, size - have);
    if (got <= 0) {
      return -1;
    }
    have += (size_t)got;
  }
  return 0;
}

static void send_message(int fd, uint32_t type, int64_t time_ns, const uint8_t *payload,
                         uint32_t size) {
  uint8_t header[SFEMU_PROTOCOL_HEADER_SIZE];
  sfemu_proto_encode_header(header, type, size, time_ns);
  size_t sent = 0;
  while (sent < sizeof(header)) {
    sent += (size_t)write(fd, header + sent, sizeof(header) - sent);
  }
  sent = 0;
  while (sent < size) {
    sent += (size_t)write(fd, payload + sent, size - sent);
  }
}

static void re_exec_self(char *const argv[], int generation) {
  char generation_text[16];
  snprintf(generation_text, sizeof(generation_text), "%d", generation);
  char *child_argv[4] = {argv[0], argv[1], generation_text, NULL};
  execv(argv[0], child_argv);
  _exit(127);
}

int main(int argc, char *argv[]) {
  if (argc < 2) {
    return 2;
  }
  const char *uid = argv[1];
  int generation = argc > 2 ? atoi(argv[2]) : 0;
  int served = 0;

  uint8_t greet[SFEMU_PROTOCOL_UID_SIZE] = {0};
  strncpy((char *)greet, uid, sizeof(greet) - 1);
  send_message(SFEMU_HUB_FD, SFEMU_MSG_GREET, 0, greet, sizeof(greet));

  for (;;) {
    uint8_t header[SFEMU_PROTOCOL_HEADER_SIZE];
    if (read_full(SFEMU_HUB_FD, header, sizeof(header)) != 0) {
      return 3;
    }
    uint32_t type = 0;
    uint32_t size = 0;
    int64_t time_ns = 0;
    if (sfemu_proto_decode_header(header, &type, &size, &time_ns) != 0) {
      return 4;
    }
    uint8_t payload[SFEMU_PROTOCOL_MAX_PAYLOAD];
    if (size > 0 && read_full(SFEMU_HUB_FD, payload, size) != 0) {
      return 3;
    }
    (void)payload;

    if (type == SFEMU_MSG_ADVANCE) {
      char report[SFEMU_PROTOCOL_MAX_PAYLOAD];
      int report_size =
          snprintf(report, sizeof(report), "event:%s:%d:%d", uid, generation, served++);
      send_message(SFEMU_HUB_FD, SFEMU_MSG_EVENT, time_ns, (const uint8_t *)report,
                   (uint32_t)report_size);
    } else if (type == SFEMU_MSG_RESET) {
      re_exec_self(argv, generation + 1);
    } else if (type == SFEMU_MSG_SHUTDOWN) {
      return 0;
    }
  }
}
